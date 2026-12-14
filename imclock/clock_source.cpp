#include "clock_source.h"

#include <chrono>
#include <fstream>
#include <sstream>

#include <sys/stat.h>

#include "network.h"

namespace imclock
{

namespace
{

double unix_now()
{
  return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

const double GPS_STALE_S = 5.0;                  // the writer writes about once a second

// When to try again after a failure: soon, then less often.
double retry_after(int Failures)
{
  return Failures <= 1 ? 30 : Failures == 2 ? 60 : Failures == 3 ? 120 : 300;
}

}   // namespace

SOURCE::SOURCE(SOURCE_SETTINGS Settings) : S(std::move(Settings)), THREAD([this]() { work(); })
{
}

SOURCE::~SOURCE()
{
  {
    std::lock_guard<std::mutex> hold(LOCK);       // (set under the lock, or the thread could miss it between its check and its wait)
    STOP = true;
  }
  WAKE.notify_all();
  THREAD.join();
}

std::shared_ptr<const SNAPSHOT> SOURCE::latest() const
{
  std::lock_guard<std::mutex> hold(LOCK);
  return LATEST;
}

void SOURCE::search(const std::string &Query)
{
  {
    std::lock_guard<std::mutex> hold(LOCK);
    WANT_SEARCH = true;
    SEARCH_FOR = Query;
  }
  WAKE.notify_all();
}

void SOURCE::choose_city(const PLACE &City)
{
  {
    std::lock_guard<std::mutex> hold(LOCK);
    WANT_CITY = true;
    WANT_CITY_VALUE = true;
    WANT_CITY_PLACE = City;
  }
  WAKE.notify_all();
}

void SOURCE::clear_city()
{
  {
    std::lock_guard<std::mutex> hold(LOCK);
    WANT_CITY = true;
    WANT_CITY_VALUE = false;
  }
  WAKE.notify_all();
}

void SOURCE::publish(const SNAPSHOT &State)
{
  auto published = std::make_shared<const SNAPSHOT>(State);
  std::lock_guard<std::mutex> hold(LOCK);
  LATEST = published;
}

void SOURCE::read_gps(SNAPSHOT &Next, double Now)
{
  if (S.GPS_FILE.empty())
  {
    Next.GPS = GPS_STATE::OFF;
    return;
  }
  struct stat info;
  if (::stat(S.GPS_FILE.c_str(), &info) != 0)
  {
    Next.GPS = GPS_STATE::NO_FILE;
    return;
  }
  const double written = (double)info.st_mtim.tv_sec + info.st_mtim.tv_nsec / 1e9;
  std::ifstream file(S.GPS_FILE);
  std::stringstream text;
  text << file.rdbuf();
  if (info.st_size > 16 * 1024 || text.str().empty())
  {
    Next.GPS = GPS_STATE::BAD;
    Next.GPS_PROBLEM = "not our file";
    return;
  }
  GPS_FIX fix;
  if (parse_gps(text.str(), fix, Next.GPS_PROBLEM) == false)
  {
    Next.GPS = GPS_STATE::BAD;
    return;
  }
  Next.NEWEST = fix;
  if (Now - written > GPS_STALE_S)
  {
    Next.GPS = GPS_STATE::STALE;
  }
  else if (fix.FIX == false)
  {
    Next.GPS = GPS_STATE::NO_FIX;
  }
  else
  {
    Next.GPS = GPS_STATE::FIX;
    Next.GPS_HAVE = true;
    Next.GPS_LAT = fix.LAT;
    Next.GPS_LON = fix.LON;
    Next.GPS_AT = Now;
  }
}

void SOURCE::work()
{
  std::unique_ptr<imtools::NETWORK> net = S.THROUGH_PROGRAM.empty() ? imtools::make_network("imtools-imclock", &STOP) : imtools::make_network_through_program(S.THROUGH_PROGRAM, &STOP);

  SYSTEM_SAMPLER sampler(S.SYS_ROOT);
  SNAPSHOT state;                       // what is known; each tick publishes a copy
  bool city_beats_old_gps = false;
  state.HAVE_CITY = S.HAVE_CITY;
  state.CITY = S.CITY;
  double next_probe = 0;
  double next_weather = 0;
  double next_alerts = 0;
  int weather_failures = 0;
  int alerts_failures = 0;
  double weather_lat = 0;
  double weather_lon = 0;
  bool weather_asked_somewhere = false;

  while (STOP == false)
  {
    const double now = unix_now();
    read_gps(state, now);
    if (S.SAMPLE_SYSTEM)
    {
      sampler.sample(now, state.SYS);
    }

    // Notes left by the screen.
    bool want_search = false;
    std::string search_for;
    {
      std::lock_guard<std::mutex> hold(LOCK);
      if (WANT_CITY)
      {
        state.HAVE_CITY = WANT_CITY_VALUE;
        state.CITY = WANT_CITY_PLACE;
        city_beats_old_gps = WANT_CITY_VALUE;          // (chosen on purpose: a GPS position from a while ago does not hold it back; a fix that comes does)
        WANT_CITY = false;
      }
      want_search = WANT_SEARCH;
      search_for = SEARCH_FOR;
      WANT_SEARCH = false;
    }
    if (want_search && STOP == false)
    {
      state.SEARCH_BUSY = true;
      state.SEARCH_QUERY = search_for;
      state.SEARCH_RESULTS.clear();
      state.SEARCH_PROBLEM.clear();
      publish(state);
      std::vector<PLACE> found;
      std::string problem;
      const imtools::HTTP_RESULT page = net->get(geocode_url(search_for), "application/json");
      if (page.ok == false)
      {
        problem = page.error.empty() ? "no answer" : page.error;
      }
      else
      {
        parse_places(page.body, found, problem);
      }
      if (STOP == false)
      {
        state.SEARCH_BUSY = false;
        state.SEARCH_RESULTS = found;
        state.SEARCH_PROBLEM = problem;
        state.SEARCH_SERIAL++;
      }
    }

    // Where we are: the GPS, while it is good.
    {
      if (state.GPS == GPS_STATE::FIX)
      {
        city_beats_old_gps = false;
      }
      const bool gps_good = state.GPS_HAVE && (state.GPS == GPS_STATE::FIX || (city_beats_old_gps == false && now - state.GPS_AT < S.GPS_GOOD_FOR_S));
      if (gps_good)
      {
        state.HAVE_POSITION = true;
        state.FROM_CITY = false;
        state.LAT = state.GPS_LAT;
        state.LON = state.GPS_LON;
      }
      else if (state.HAVE_CITY)
      {
        state.HAVE_POSITION = true;
        state.FROM_CITY = true;
        state.LAT = state.CITY.LAT;
        state.LON = state.CITY.LON;
      }
      else if (state.GPS_HAVE)
      {
        state.HAVE_POSITION = true;
        state.FROM_CITY = false;
        state.LAT = state.GPS_LAT;
        state.LON = state.GPS_LON;
      }
      else
      {
        state.HAVE_POSITION = false;
        state.FROM_CITY = false;
      }
    }

    if (now >= next_probe)
    {
      const bool before = state.ONLINE;
      state.ONLINE = net->reachable();
      state.ONLINE_KNOWN = true;
      next_probe = now + S.PROBE_EVERY_S;
      if (state.ONLINE && before == false)
      {
        next_weather = next_alerts = 0;          // (back online: ask at once, not after the wait that failing set)
      }
    }

    // A different place (a city chosen, or none now), not a car on the road: the old forecast is wrong, not just old.
    {
      const double away = state.HAVE_POSITION ? (weather_asked_somewhere ? distance_km(weather_lat, weather_lon, state.LAT, state.LON) : 0) : 1e9;
      if (away > 200 && (weather_asked_somewhere || state.FORECAST.VALID))
      {
        state.FORECAST = WEATHER();
        state.ALERTS.clear();
        state.ALERTS_AVAILABLE = false;
        state.WEATHER_PROBLEM.clear();
        weather_asked_somewhere = false;
        next_weather = next_alerts = 0;
        weather_failures = alerts_failures = 0;
      }
    }

    if (state.HAVE_POSITION && state.ONLINE && STOP == false)
    {
      const bool moved = weather_asked_somewhere && distance_km(weather_lat, weather_lon, state.LAT, state.LON) > S.MOVED_KM;
      if (now >= next_weather || moved)
      {
        const double lat = state.LAT;
        const double lon = state.LON;
        const imtools::HTTP_RESULT page = net->get(weather_url(lat, lon, S.CELSIUS), "application/json");
        WEATHER forecast;
        std::string problem = page.error;
        if (page.ok && parse_weather(page.body, forecast, problem))
        {
          forecast.TAKEN_AT = unix_now();
          state.FORECAST = forecast;
          state.WEATHER_PROBLEM.clear();
          weather_failures = 0;
          next_weather = now + S.WEATHER_EVERY_S;
          weather_lat = lat;
          weather_lon = lon;
          weather_asked_somewhere = true;
        }
        else if (STOP == false)
        {
          state.WEATHER_PROBLEM = problem;
          next_weather = now + retry_after(++weather_failures);
        }
      }
      if ((now >= next_alerts || moved) && STOP == false)
      {
        const imtools::HTTP_RESULT page = net->get(alerts_url(state.LAT, state.LON), "application/geo+json");
        std::vector<ALERT> alerts;
        std::string problem;
        if (page.ok && parse_alerts(page.body, alerts, problem))
        {
          state.ALERTS = alerts;
          state.ALERTS_AVAILABLE = true;
          alerts_failures = 0;
          next_alerts = now + S.ALERTS_EVERY_S;
        }
        else if (STOP == false)
        {
          if (page.status == 404 || page.status == 400)       // (no alerts service for this place: not the United States)
          {
            state.ALERTS.clear();
            state.ALERTS_AVAILABLE = false;
            next_alerts = now + 1800;
          }
          else
          {
            next_alerts = now + retry_after(++alerts_failures);     // (the alerts it had stay: an old warning is better than none)
          }
        }
      }
    }

    publish(state);
    std::unique_lock<std::mutex> hold(LOCK);
    WAKE.wait_for(hold, std::chrono::milliseconds(S.TICK_MS), [this]() { return STOP.load() || WANT_SEARCH || WANT_CITY; });
  }
}

}   // namespace imclock
