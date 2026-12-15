// imclock without a screen or the internet: the parsers on text, the sun maths on places and dates it is known for, the worker thread on stand-in programs.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <thread>
#include <sys/stat.h>
#include <unistd.h>

#include "clock_config.h"
#include "clock_data.h"
#include "clock_source.h"
#include "sys_info.h"
#include <filesystem>

static int failures = 0;
#define CHECK(Condition) do { if (!(Condition)) { std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #Condition); failures++; } } while (0)

static double utc(int Y, int Mo, int D, int H, int Mi)
{
  tm t = {};
  t.tm_year = Y - 1900;
  t.tm_mon = Mo - 1;
  t.tm_mday = D;
  t.tm_hour = H;
  t.tm_min = Mi;
  return (double)timegm(&t);
}

static void gps()
{
  imclock::GPS_FIX fix;
  std::string problem;
  CHECK(imclock::parse_gps(R"({"version":1,"seq":5,"fix":true,"lat":37.69,"lon":-97.34,"speed_kmph":88.6,"heading_deg":87.0,"heading_valid":true,"satellites":9})", fix, problem));
  CHECK(fix.FIX && std::fabs(fix.LAT - 37.69) < 1e-9 && std::fabs(fix.LON + 97.34) < 1e-9 && fix.SPEED_KMPH > 88 && fix.HEADING_VALID && fix.SATELLITES == 9);
  CHECK(imclock::parse_gps(R"({"version":1,"fix":false,"lat":1,"lon":2})", fix, problem) && fix.FIX == false && fix.HEADING_VALID == false);
  CHECK(imclock::parse_gps("garbage", fix, problem) == false);
  CHECK(imclock::parse_gps(R"({"version":2,"fix":true,"lat":1,"lon":2})", fix, problem) == false);
  CHECK(imclock::parse_gps(R"({"version":1,"fix":true,"lat":91,"lon":2})", fix, problem) == false);
  CHECK(imclock::parse_gps(R"({"version":1,"fix":true,"lat":10})", fix, problem) == false);
  CHECK(imclock::parse_gps(R"({"version":1,"fix":"yes","lat":10,"lon":1})", fix, problem) == false);
}

static void weather()
{
  CHECK(imclock::weather_url(37.6912, -97.3401, false).find("latitude=37.69&longitude=-97.34") != std::string::npos);
  CHECK(imclock::weather_url(1, 2, true).find("temperature_unit=celsius") != std::string::npos);
  CHECK(imclock::weather_url(1, 2, true).find("wind_speed_unit=kmh") != std::string::npos && imclock::weather_url(1, 2, false).find("wind_speed_unit=mph") != std::string::npos);
  CHECK(imclock::weather_url(1, 2, false).find("wind_direction_10m") != std::string::npos);
  CHECK(imclock::compass_point(0) == "N" && imclock::compass_point(22.4) == "N" && imclock::compass_point(22.6) == "NE" && imclock::compass_point(90) == "E" &&
        imclock::compass_point(225) == "SW" && imclock::compass_point(270) == "W" && imclock::compass_point(315) == "NW" && imclock::compass_point(359) == "N" &&
        imclock::compass_point(-45) == "NW" && imclock::compass_point(720 + 180) == "S");
  CHECK(imclock::sky_of_code(0) == imclock::SKY::CLEAR && imclock::sky_of_code(2) == imclock::SKY::PARTLY && imclock::sky_of_code(63) == imclock::SKY::RAIN &&
        imclock::sky_of_code(73) == imclock::SKY::SNOW && imclock::sky_of_code(95) == imclock::SKY::STORM && imclock::sky_of_code(45) == imclock::SKY::FOG);

  imclock::WEATHER w;
  std::string problem;
  const std::string page = R"({"current":{"time":3600,"temperature_2m":54.3,"weather_code":61},
    "hourly":{"time":[0,3600,7200,10800,14400,18000],"temperature_2m":[50,54,null,57,58.5,59],"precipitation_probability":[0,10,20,null,40,50]}})";
  CHECK(imclock::parse_weather(page, w, problem));
  CHECK(w.VALID && std::fabs(w.NOW_TEMP - 54.3) < 1e-9 && w.NOW_SKY == imclock::SKY::RAIN);
  CHECK(w.HOURS.size() == 5);                                       // (the hour with no temperature is left out)
  CHECK(w.HOURS[2].AT == 10800 && w.HOURS[2].RAIN_PERCENT == -1);
  const auto ahead = imclock::hours_ahead(w, 3700, 3);              // now is just after 01:00: the next whole hours are 02:00 (no value), 03:00, 04:00 ...
  CHECK(ahead.size() == 3 && ahead[0].AT == 10800 && ahead[2].AT == 18000);
  CHECK(imclock::hours_ahead(w, 3600 * 100, 3).empty());
  CHECK(w.HAVE_WIND == false);                                      // (this page has no wind: none is shown)
  const std::string windy = R"({"current":{"time":3600,"temperature_2m":54.3,"weather_code":2,"wind_speed_10m":12.4,"wind_direction_10m":315},
    "hourly":{"time":[0,3600],"temperature_2m":[50,54]}})";
  CHECK(imclock::parse_weather(windy, w, problem) && w.HAVE_WIND && std::fabs(w.WIND_SPEED - 12.4) < 1e-9 && std::fabs(w.WIND_FROM_DEG - 315) < 1e-9);
  CHECK(imclock::parse_weather(R"({"current":{"temperature_2m":54,"wind_speed_10m":3,"wind_direction_10m":-90},"hourly":{"time":[0],"temperature_2m":[50]}})", w, problem) &&
        std::fabs(w.WIND_FROM_DEG - 270) < 1e-9);                   // (a direction is always 0 to under 360)
  CHECK(imclock::parse_weather(R"({"current":{"temperature_2m":54,"wind_speed_10m":"fast","wind_direction_10m":10},"hourly":{"time":[0],"temperature_2m":[50]}})", w, problem) &&
        w.HAVE_WIND == false);
  CHECK(imclock::parse_weather(R"({"current":{"temperature_2m":54,"wind_speed_10m":-5,"wind_direction_10m":10},"hourly":{"time":[0],"temperature_2m":[50]}})", w, problem) &&
        w.HAVE_WIND == false);
  CHECK(imclock::parse_weather("{}", w, problem) == false);
  CHECK(imclock::parse_weather(R"({"current":{"temperature_2m":"warm"},"hourly":{"time":[],"temperature_2m":[]}})", w, problem) == false);
  CHECK(imclock::parse_weather("<html>", w, problem) == false);
}

static void alerts()
{
  std::vector<imclock::ALERT> alerts;
  std::string problem;
  CHECK(imclock::alerts_url(37.69, -97.34) == "https://api.weather.gov/alerts/active?point=37.69,-97.34");
  const std::string page = R"({"features":[
    {"properties":{"event":"Wind Advisory","severity":"Minor","headline":"Wind Advisory until 6 PM"}},
    {"properties":{"event":"Tornado Warning","severity":"Extreme","headline":"Tornado Warning for Sedgwick County"}},
    {"properties":{"severity":"Severe"}}, {"nothing":1}, 7]})";
  CHECK(imclock::parse_alerts(page, alerts, problem));
  CHECK(alerts.size() == 2 && alerts[0].EVENT == "Tornado Warning" && alerts[1].EVENT == "Wind Advisory");   // (most severe first; the one with no event is left out)
  CHECK(imclock::parse_alerts(R"({"features":[]})", alerts, problem) && alerts.empty());
  CHECK(imclock::parse_alerts(R"({"title":"Not Found","status":404})", alerts, problem) == false);
}

static void places()
{
  CHECK(imclock::url_encode("Wichita Falls, TX") == "Wichita%20Falls%2C%20TX" && imclock::url_encode("a-b_c.d~e") == "a-b_c.d~e" && imclock::url_encode("S\xC3\xA3o") == "S%C3%A3o");
  CHECK(imclock::geocode_url("St. Louis") == "https://geocoding-api.open-meteo.com/v1/search?name=St.%20Louis&count=8&language=en&format=json");
  std::vector<imclock::PLACE> found;
  std::string problem;
  const std::string page = R"({"results":[{"id":1,"name":"London","latitude":51.5,"longitude":-0.12,"country":"United Kingdom","admin1":"England"},
    {"name":"Nowhere","latitude":91,"longitude":0},{"name":"No position"},{"name":"Paris","latitude":48.85,"longitude":2.35,"country":"France","admin1":"Paris"}],"generationtime_ms":0.3})";
  CHECK(imclock::parse_places(page, found, problem));
  CHECK(found.size() == 2 && found[0].label() == "London, England, United Kingdom" && found[1].label() == "Paris, France");     // (a region the same as the name is not said twice)
  CHECK(imclock::parse_places(R"({"generationtime_ms":0.07})", found, problem) && found.empty());                            // (nothing found has no "results" at all)
  CHECK(imclock::parse_places("<html>", found, problem) == false && imclock::parse_places(R"({"results":5})", found, problem) == false);
}

static void config()
{
  const std::string dir = "/tmp/imclock_test_" + std::to_string(getpid()) + "_cfg";
  std::filesystem::remove_all(dir);
  const std::string path = dir + "/imtools/imclock.json";
  imclock::CONFIG c;
  std::string problem;
  CHECK(imclock::load_config(path, c, problem) == imclock::CONFIG_STATE::NO_FILE && c.HAVE_CITY == false);
  c.HAVE_CITY = true;
  c.CITY.NAME = "Wichita";
  c.CITY.REGION = "Kansas";
  c.CITY.COUNTRY = "United States";
  c.CITY.LAT = 37.69224;
  c.CITY.LON = -97.33754;
  CHECK(imclock::save_config(path, c, problem));                     // (the folders are made)
  imclock::CONFIG back;
  CHECK(imclock::load_config(path, back, problem) == imclock::CONFIG_STATE::OK && back.HAVE_CITY && back.CITY.label() == "Wichita, Kansas, United States");
  CHECK(std::fabs(back.CITY.LAT - 37.69224) < 1e-9 && std::fabs(back.CITY.LON + 97.33754) < 1e-9);
  CHECK(std::filesystem::exists(path + ".tmp") == false);
  c.HAVE_CITY = false;
  CHECK(imclock::save_config(path, c, problem) && imclock::load_config(path, back, problem) == imclock::CONFIG_STATE::OK && back.HAVE_CITY == false);
  std::ofstream(path) << "{\"city\": {\"name\": \"x\"}}";               // a city with no position, or no JSON at all: unreadable (and the caller must not write)
  CHECK(imclock::load_config(path, back, problem) == imclock::CONFIG_STATE::UNREADABLE && problem.empty() == false);
  std::ofstream(path) << "not json";
  CHECK(imclock::load_config(path, back, problem) == imclock::CONFIG_STATE::UNREADABLE);
  std::ofstream(path) << "{}";
  CHECK(imclock::load_config(path, back, problem) == imclock::CONFIG_STATE::OK && back.HAVE_CITY == false);
  CHECK(imclock::save_config("/proc/nope/imclock.json", c, problem) == false && problem.empty() == false);
  std::filesystem::remove_all(dir);
}

static void sun()
{
  // Wichita, Kansas on 14 December: sunrise about 07:36 and sunset about 17:11, Central time (UTC-6) (solar noon is near 12:24 there: 97.3 degrees west of the 90 degree zone meridian is 29 minutes, less 5 for the equation of time; half the day is about 4 h 47).
  setenv("TZ", "America/Chicago", 1);
  tzset();
  imclock::SUN s = imclock::sun_today(37.69, -97.34, utc(2026, 12, 14, 18, 0));
  CHECK(s.VALID);
  CHECK(std::fabs(s.RISE - utc(2026, 12, 14, 13, 36)) < 6 * 60);
  CHECK(std::fabs(s.SET - utc(2026, 12, 14, 23, 11)) < 6 * 60);
  // The same day at 23:30 local is still that day's sun, not tomorrow's.
  imclock::SUN late = imclock::sun_today(37.69, -97.34, utc(2026, 12, 15, 5, 30));
  CHECK(late.VALID && std::fabs(late.RISE - s.RISE) < 3 * 60);
  // London on 21 June: sunrise about 04:43 and sunset about 21:21 British Summer Time (UTC+1).
  setenv("TZ", "Europe/London", 1);
  tzset();
  s = imclock::sun_today(51.5, -0.12, utc(2026, 6, 21, 11, 0));
  CHECK(s.VALID && std::fabs(s.RISE - utc(2026, 6, 21, 3, 43)) < 5 * 60 && std::fabs(s.SET - utc(2026, 6, 21, 20, 21)) < 5 * 60);
  // Tromsø, north of the arctic circle: midnight sun in June, polar night in December.
  setenv("TZ", "Europe/Oslo", 1);
  tzset();
  s = imclock::sun_today(69.65, 18.96, utc(2026, 6, 21, 10, 0));
  CHECK(s.VALID == false && s.ALWAYS_UP);
  s = imclock::sun_today(69.65, 18.96, utc(2026, 12, 21, 10, 0));
  CHECK(s.VALID == false && s.ALWAYS_UP == false);
  CHECK(std::fabs(imclock::distance_km(0, 0, 0, 1) - 111.2) < 0.5 && imclock::distance_km(10, 10, 10, 10) == 0);
}


static std::string gps_file(const char *Name, const std::string &Text)
{
  const std::string path = std::string("/tmp/imclock_test_") + std::to_string(getpid()) + "_" + Name;
  std::ofstream(path) << Text;
  return path;
}

static std::shared_ptr<const imclock::SNAPSHOT> wait_for(const imclock::SOURCE &Source, bool (*Ready)(const imclock::SNAPSHOT &))
{
  for (int i = 0; i < 200; i++)
  {
    const auto snapshot = Source.latest();
    if (snapshot != nullptr && Ready(*snapshot))
    {
      return snapshot;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
  }
  return Source.latest();
}

static void source()
{
  const std::string net = std::string(IMCLOCK_TEST_DIR) + "/fake_net.sh";
  const std::string fix = gps_file("fix", R"({"version":1,"fix":true,"lat":37.69,"lon":-97.34,"speed_kmph":0,"satellites":8})");
  auto settings = [&net](const std::string &File)
  {
    imclock::SOURCE_SETTINGS s;
    s.GPS_FILE = File;
    s.THROUGH_PROGRAM = net;
    s.TICK_MS = 30;
    return s;
  };
  {
    setenv("FAKE_OFFLINE", "0", 1);
    setenv("FAKE_ALERTS", "tornado", 1);
    imclock::SOURCE source(settings(fix));
    const auto got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.FORECAST.VALID && S.ALERTS_AVAILABLE; });
    CHECK(got != nullptr && got->GPS == imclock::GPS_STATE::FIX && got->HAVE_POSITION && std::fabs(got->LAT - 37.69) < 1e-9);
    CHECK(got->ONLINE_KNOWN && got->ONLINE && got->FORECAST.VALID && got->FORECAST.HOURS.size() == 48 && got->WEATHER_PROBLEM.empty());
    CHECK(got->ALERTS.size() == 2 && got->ALERTS[0].EVENT == "Tornado Watch");
  }
  {
    setenv("FAKE_ALERTS", "outside", 1);                           // no alerts service here: the forecast still comes
    imclock::SOURCE source(settings(fix));
    const auto got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.FORECAST.VALID; });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const auto later = source.latest();
    CHECK(got->FORECAST.VALID && later->ALERTS_AVAILABLE == false && later->ALERTS.empty());
  }
  {
    setenv("FAKE_OFFLINE", "1", 1);                                // no internet: nothing is asked, and the screen is told
    imclock::SOURCE source(settings(fix));
    const auto got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.ONLINE_KNOWN; });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(got->ONLINE == false && source.latest()->FORECAST.VALID == false);
    setenv("FAKE_OFFLINE", "0", 1);
  }
  {
    imclock::SOURCE source(settings(gps_file("nofix", R"({"version":1,"fix":false,"lat":0,"lon":0})")));      // a GPS with no fix: no position, no forecast
    const auto got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.GPS == imclock::GPS_STATE::NO_FIX; });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(got->GPS == imclock::GPS_STATE::NO_FIX && source.latest()->HAVE_POSITION == false && source.latest()->FORECAST.VALID == false && source.latest()->ONLINE);
  }
  {
    imclock::SOURCE source(settings("/tmp/imclock_no_such_file"));
    const auto got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.ONLINE_KNOWN; });
    CHECK(got->GPS == imclock::GPS_STATE::NO_FILE);
    imclock::SOURCE bad(settings(gps_file("bad", "not json")));
    CHECK(wait_for(bad, [](const imclock::SNAPSHOT &S) { return S.GPS == imclock::GPS_STATE::BAD; })->GPS == imclock::GPS_STATE::BAD);
    imclock::SOURCE_SETTINGS off = settings("");
    imclock::SOURCE none(off);
    CHECK(wait_for(none, [](const imclock::SNAPSHOT &S) { return S.GPS == imclock::GPS_STATE::OFF; })->GPS == imclock::GPS_STATE::OFF);
  }
  {
    // A file the GPS stopped writing: stale (and the last known position stays for the weather).
    const std::string old = gps_file("old", R"({"version":1,"fix":true,"lat":10,"lon":20})");
    const std::string past = "touch -d '1 minute ago' " + old;
    CHECK(std::system(past.c_str()) == 0);
    imclock::SOURCE source(settings(old));
    const auto got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.GPS == imclock::GPS_STATE::STALE; });
    CHECK(got->GPS == imclock::GPS_STATE::STALE && got->HAVE_POSITION == false);
  }
  {
    // Choosing a place by name.  With no GPS the chosen city is where we are; with a good GPS fix the GPS is.
    setenv("FAKE_ALERTS", "none", 1);
    imclock::SOURCE_SETTINGS nogps = settings("/tmp/imclock_no_such_file");
    imclock::SOURCE source(nogps);
    wait_for(source, [](const imclock::SNAPSHOT &S) { return S.ONLINE_KNOWN; });
    CHECK(source.latest()->HAVE_POSITION == false && source.latest()->HAVE_CITY == false);
    source.search("Wich");
    auto got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.SEARCH_SERIAL == 1; });
    CHECK(got->SEARCH_SERIAL == 1 && got->SEARCH_BUSY == false && got->SEARCH_QUERY == "Wich" && got->SEARCH_RESULTS.size() == 2 && got->SEARCH_PROBLEM.empty());
    CHECK(got->SEARCH_RESULTS[0].label() == "Wichita, Kansas, United States");
    source.search("zzz");                                           // found nothing: an answer, not a problem
    got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.SEARCH_SERIAL == 2; });
    CHECK(got->SEARCH_RESULTS.empty() && got->SEARCH_PROBLEM.empty());
    source.search("fail");
    got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.SEARCH_SERIAL == 3; });
    CHECK(got->SEARCH_RESULTS.empty() && got->SEARCH_PROBLEM.empty() == false);
    source.search("wich");
    got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.SEARCH_SERIAL == 4; });
    source.choose_city(got->SEARCH_RESULTS[0]);
    got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.FORECAST.VALID; });
    CHECK(got->HAVE_CITY && got->FROM_CITY && got->HAVE_POSITION && std::fabs(got->LAT - 37.69224) < 1e-9 && got->FORECAST.VALID && got->CITY.NAME == "Wichita");
    source.choose_city(imclock::PLACE{"London", "England", "United Kingdom", 51.50853, -0.12574});     // another place far away: the old forecast is gone at once, and a new one comes
    got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.FROM_CITY && std::fabs(S.LAT - 51.50853) < 1e-9 && S.FORECAST.VALID; });
    CHECK(got->CITY.NAME == "London" && got->FORECAST.VALID);
    source.clear_city();
    got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.HAVE_CITY == false && S.HAVE_POSITION == false; });
    CHECK(got->HAVE_CITY == false && got->HAVE_POSITION == false && got->FORECAST.VALID == false);
  }
  {
    // The city is only for when there is no GPS: a good fix wins, and a fix lost a moment ago still does.
    imclock::SOURCE_SETTINGS s = settings(fix);
    s.HAVE_CITY = true;
    s.CITY = imclock::PLACE{"London", "England", "United Kingdom", 51.50853, -0.12574};
    imclock::SOURCE source(s);
    const auto got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.FORECAST.VALID; });
    CHECK(got->HAVE_CITY && got->FROM_CITY == false && std::fabs(got->LAT - 37.69) < 1e-9 && got->GPS_HAVE);
    const std::string old = gps_file("old2", R"({"version":1,"fix":true,"lat":10,"lon":20})");
    CHECK(std::system(("touch -d '1 minute ago' " + old).c_str()) == 0);
    imclock::SOURCE_SETTINGS stale = settings(old);                 // (a GPS file that is old, and a city: the city, as the GPS has never given a position)
    stale.HAVE_CITY = true;
    stale.CITY = s.CITY;
    imclock::SOURCE other(stale);
    const auto city = wait_for(other, [](const imclock::SNAPSHOT &S) { return S.HAVE_POSITION; });
    CHECK(city->FROM_CITY && std::fabs(city->LAT - 51.50853) < 1e-9);
  }
  {
    // A GPS that was good a moment ago holds the city back, unless the city was chosen on purpose after that: then it takes over at once, until a fix comes.
    const std::string path = gps_file("fading", R"({"version":1,"fix":true,"lat":37.69,"lon":-97.34})");
    imclock::SOURCE source(settings(path));
    wait_for(source, [](const imclock::SNAPSHOT &S) { return S.GPS == imclock::GPS_STATE::FIX; });
    CHECK(std::system(("touch -d '1 minute ago' " + path).c_str()) == 0);
    auto got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.GPS == imclock::GPS_STATE::STALE; });
    CHECK(got->HAVE_POSITION && got->FROM_CITY == false && std::fabs(got->LAT - 37.69) < 1e-9);
    source.choose_city(imclock::PLACE{"London", "England", "United Kingdom", 51.50853, -0.12574});
    got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.FROM_CITY; });
    CHECK(got->FROM_CITY && std::fabs(got->LAT - 51.50853) < 1e-9);
    CHECK(std::system(("touch " + path).c_str()) == 0);               // the GPS is back: it wins again
    got = wait_for(source, [](const imclock::SNAPSHOT &S) { return S.GPS == imclock::GPS_STATE::FIX && S.FROM_CITY == false; });
    CHECK(got->FROM_CITY == false && std::fabs(got->LAT - 37.69) < 1e-9 && got->HAVE_CITY);
  }
  {
    // Shutting down while a fetch is under way is quick.
    setenv("FAKE_ALERTS", "none", 1);
    imclock::SOURCE_SETTINGS slow = settings(fix);
    slow.THROUGH_PROGRAM = gps_file("slow", "");
    chmod(slow.THROUGH_PROGRAM.c_str(), 0755);
    std::ofstream(slow.THROUGH_PROGRAM) << "#!/bin/sh\nsleep 30\n";
    const auto start = std::chrono::steady_clock::now();
    {
      imclock::SOURCE source(slow);
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(3));
  }
}

static void put(const std::string &Root, const std::string &Path, const std::string &Text)
{
  std::filesystem::create_directories(std::filesystem::path(Root + Path).parent_path());
  std::ofstream(Root + Path) << Text;
}

static void system_info()
{
  imclock::CPU_TIMES cpu;
  CHECK(imclock::parse_cpu_times("cpu  100 10 50 800 40 0 0 0 0 0\ncpu0 1 1 1 1 1 0 0 0 0 0\n", cpu));
  CHECK(cpu.TOTAL == 1000 && cpu.IDLE == 840);                      // (idle includes waiting for a disk)
  CHECK(imclock::parse_cpu_times("cpu  1 2 3 4\n", cpu) && cpu.TOTAL == 10 && cpu.IDLE == 4);
  CHECK(imclock::parse_cpu_times("cpu0 1 2 3 4\n", cpu) == false && imclock::parse_cpu_times("cpu  1 2\n", cpu) == false && imclock::parse_cpu_times("", cpu) == false);

  const std::string dev = "Inter-|   Receive                                                |  Transmit\n face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets errs drop fifo colls carrier compressed\n"
                          "    lo: 1000 10 0 0 0 0 0 0 1000 10 0 0 0 0 0 0\nwlp4s0: 5000 50 0 7 0 0 0 0 9000 90 0 4 0 0 0 0\nbroken: 1 2 3\n";
  const auto counters = imclock::parse_net_dev(dev);
  CHECK(counters.size() == 2 && counters[1].NAME == "wlp4s0" && counters[1].RX_BYTES == 5000 && counters[1].TX_BYTES == 9000);

  const std::string route = "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\tMTU\tWindow\tIRTT\n"
                            "eth1\t00000000\t0112A8C0\t0003\t0\t0\t700\t00000000\t0\t0\t0\n"
                            "wlan0\t00000000\t0112A8C0\t0003\t0\t0\t600\t00000000\t0\t0\t0\n"
                            "wlan0\t0012A8C0\t00000000\t0001\t0\t0\t600\t00FFFFFF\t0\t0\t0\n"
                            "down0\t00000000\t0112A8C0\t0002\t0\t0\t100\t00000000\t0\t0\t0\n";
  CHECK(imclock::default_route_interface(route) == "wlan0");        // (the lowest metric of the routes that are up with a gateway; not a route to a neighbour)
  CHECK(imclock::default_route_interface("Iface\tDestination\n").empty() && imclock::default_route_interface("").empty());

  namespace fs = std::filesystem;
  const std::string root = "/tmp/imclock_sys_" + std::to_string(getpid());
  fs::remove_all(root);
  put(root, "/sys/class/thermal/thermal_zone0/temp", "27800\n");
  put(root, "/sys/class/thermal/thermal_zone0/type", "acpitz\n");
  put(root, "/sys/class/thermal/thermal_zone1/temp", "61500\n");
  put(root, "/sys/class/thermal/thermal_zone1/type", "x86_pkg_temp\n");
  put(root, "/sys/class/thermal/cooling_device0/temp", "99000\n");        // (not a sensor)
  put(root, "/sys/class/hwmon/hwmon0/name", "nvme\n");
  put(root, "/sys/class/hwmon/hwmon0/temp1_input", "48000\n");
  put(root, "/sys/class/hwmon/hwmon0/temp1_max", "90000\n");               // (a limit, not a reading)
  put(root, "/sys/class/hwmon/hwmon1/name", "broken\n");
  put(root, "/sys/class/hwmon/hwmon1/temp1_input", "-273000\n");
  put(root, "/sys/class/hwmon/hwmon1/temp2_input", "0\n");
  imclock::HOTSPOT hot = imclock::hottest_sensor(root);
  CHECK(hot.FOUND && std::fabs(hot.CELSIUS - 61.5) < 1e-9 && hot.NAME == "x86_pkg_temp");
  put(root, "/sys/class/hwmon/hwmon0/temp3_input", "72250\n");
  hot = imclock::hottest_sensor(root);
  CHECK(hot.FOUND && std::fabs(hot.CELSIUS - 72.25) < 1e-9 && hot.NAME == "nvme");
  CHECK(imclock::hottest_sensor("/tmp/imclock_no_such_root").FOUND == false);

  // The sampler: two samples make a percentage and rates; the adapter comes from the route.
  put(root, "/proc/stat", "cpu  100 0 100 800 0 0 0 0\n");
  put(root, "/proc/net/route", route);
  put(root, "/proc/net/dev", "h1\nh2\nwlan0: 1000 1 0 0 0 0 0 0 2000 1 0 0 0 0 0 0\n");
  put(root, "/sys/class/net/wlan0/speed", "-1\n");
  imclock::SYSTEM_SAMPLER sampler(root);
  imclock::SYSTEM sys;
  sampler.sample(100.0, sys);
  CHECK(sys.HAVE_CPU == false && sys.HAVE_NET && sys.ADAPTER == "wlan0" && sys.HAVE_RATE == false && sys.LINK_MBPS == 0 && sys.HOT.FOUND);
  put(root, "/proc/stat", "cpu  200 0 150 850 0 0 0 0\n");              // 150 busy of 200 ticks: 75 percent
  put(root, "/proc/net/dev", "h1\nh2\nwlan0: 3000 1 0 0 0 0 0 0 2500 1 0 0 0 0 0 0\n");
  put(root, "/sys/class/net/wlan0/speed", "1000\n");
  sampler.sample(102.0, sys);                                          // 2 seconds later: 2000 bytes in, 500 out
  CHECK(sys.HAVE_CPU && std::fabs(sys.CPU_PERCENT - 75.0) < 1e-9 && sys.CPU_HISTORY.size() == 1);
  CHECK(sys.HAVE_RATE && std::fabs(sys.RX_BYTES_PER_S - 1000.0) < 1e-9 && std::fabs(sys.TX_BYTES_PER_S - 250.0) < 1e-9 && sys.LINK_MBPS == 1000);
  put(root, "/proc/net/dev", "h1\nh2\nwlan0: 100 1 0 0 0 0 0 0 100 1 0 0 0 0 0 0\n");     // counters went back (the adapter was reset): no rate from that
  double before = sys.RX_BYTES_PER_S;
  sampler.sample(103.0, sys);
  CHECK(sys.RX_HISTORY.size() == 1 && sys.RX_BYTES_PER_S == before);
  put(root, "/proc/net/route", "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\n");     // no default route: no adapter
  sampler.sample(104.0, sys);
  CHECK(sys.HAVE_NET == false && sys.HAVE_RATE == false);
  for (int i = 0; i < 100; i++)                                        // the history keeps the last minute only
  {
    put(root, "/proc/stat", "cpu  " + std::to_string(300 + i * 10) + " 0 150 850 0 0 0 0\n");
    sampler.sample(110.0 + i, sys);
  }
  CHECK(sys.CPU_HISTORY.size() == imclock::HISTORY_LENGTH);
  fs::remove_all(root);
}

int main()
{
  gps();
  places();
  config();
  weather();
  alerts();
  sun();
  system_info();
  source();
  std::printf(failures == 0 ? "imclock tests: all passed\n" : "imclock tests: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
