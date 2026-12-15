#include "clock_data.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "nlohmann/json.hpp"

namespace imclock
{

namespace
{

using nlohmann::json;

double number_or(const json &Object, const char *Key, double Fallback)
{
  const auto found = Object.find(Key);
  return (found != Object.end() && found->is_number()) ? found->get<double>() : Fallback;
}

std::string text_or_empty(const json &Object, const char *Key)
{
  const auto found = Object.find(Key);
  return (found != Object.end() && found->is_string()) ? found->get<std::string>() : std::string();
}

const double PI = 3.14159265358979323846;
double radians(double Degrees) { return Degrees * PI / 180.0; }
double degrees(double Radians) { return Radians * 180.0 / PI; }

}   // namespace

bool parse_gps(const std::string &Text, GPS_FIX &Into, std::string &Problem)
{
  const json root = json::parse(Text, nullptr, false);
  if (root.is_object() == false)
  {
    Problem = "not a JSON object";
    return false;
  }
  if (number_or(root, "version", 0) != 1)
  {
    Problem = "not a version 1 file";
    return false;
  }
  const auto fix = root.find("fix");
  if (fix == root.end() || fix->is_boolean() == false || root.contains("lat") == false || root.contains("lon") == false)
  {
    Problem = "lacks fix, lat or lon";
    return false;
  }
  GPS_FIX got;
  got.FIX = fix->get<bool>();
  got.LAT = number_or(root, "lat", 1000);
  got.LON = number_or(root, "lon", 1000);
  if (got.LAT < -90 || got.LAT > 90 || got.LON < -180 || got.LON > 180)
  {
    Problem = "a position that is not on the earth";
    return false;
  }
  got.SPEED_KMPH = number_or(root, "speed_kmph", 0);
  got.HEADING_DEG = number_or(root, "heading_deg", 0);
  const auto valid = root.find("heading_valid");
  got.HEADING_VALID = (valid != root.end() && valid->is_boolean() && valid->get<bool>());
  got.SATELLITES = (int)number_or(root, "satellites", 0);
  Into = got;
  return true;
}

SKY sky_of_code(int Code)
{
  if (Code == 0 || Code == 1)
  {
    return SKY::CLEAR;
  }
  if (Code == 2)
  {
    return SKY::PARTLY;
  }
  if (Code == 3)
  {
    return SKY::CLOUDY;
  }
  if (Code == 45 || Code == 48)
  {
    return SKY::FOG;
  }
  if ((Code >= 51 && Code <= 67) || (Code >= 80 && Code <= 82))
  {
    return SKY::RAIN;
  }
  if ((Code >= 71 && Code <= 77) || Code == 85 || Code == 86)
  {
    return SKY::SNOW;
  }
  if (Code >= 95 && Code <= 99)
  {
    return SKY::STORM;
  }
  return SKY::CLOUDY;
}

std::string compass_point(double Degrees)
{
  static const char *const points[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  if (std::isfinite(Degrees) == false)
  {
    return "N";
  }
  const double wrapped = std::fmod(std::fmod(Degrees, 360.0) + 360.0, 360.0);
  return points[(int)std::floor((wrapped + 22.5) / 45.0) % 8];
}

std::string weather_url(double Lat, double Lon, bool Celsius)
{
  char url[400];
  std::snprintf(url, sizeof(url),
                "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f&current=temperature_2m,weather_code,wind_speed_10m,wind_direction_10m"
                "&hourly=temperature_2m,precipitation_probability&temperature_unit=%s&wind_speed_unit=%s&timeformat=unixtime&timezone=GMT&forecast_days=3",
                Lat, Lon, Celsius ? "celsius" : "fahrenheit", Celsius ? "kmh" : "mph");
  return url;
}

bool parse_weather(const std::string &Text, WEATHER &Into, std::string &Problem)
{
  const json root = json::parse(Text, nullptr, false);
  if (root.is_object() == false || root.contains("current") == false || root.contains("hourly") == false)
  {
    Problem = "not the forecast expected";
    return false;
  }
  const json &current = root["current"];
  const json &hourly = root["hourly"];
  if (current.is_object() == false || hourly.is_object() == false || current.contains("temperature_2m") == false || current["temperature_2m"].is_number() == false ||
      hourly.contains("time") == false || hourly["time"].is_array() == false || hourly.contains("temperature_2m") == false || hourly["temperature_2m"].is_array() == false)
  {
    Problem = "the forecast lacks the temperature";
    return false;
  }
  WEATHER got;
  got.VALID = true;

  got.NOW_TEMP = current["temperature_2m"].get<double>();
  got.NOW_SKY = sky_of_code((int)number_or(current, "weather_code", 3));
  if (current.contains("wind_speed_10m") && current["wind_speed_10m"].is_number() && current.contains("wind_direction_10m") &&
      current["wind_direction_10m"].is_number())
  {
    const double speed = current["wind_speed_10m"].get<double>();
    const double from = current["wind_direction_10m"].get<double>();
    if (std::isfinite(speed) && std::isfinite(from) && speed >= 0 && speed < 1000)         // (a wind that is not a number, or not a wind, is no wind shown)
    {
      got.HAVE_WIND = true;
      got.WIND_SPEED = speed;
      got.WIND_FROM_DEG = std::fmod(std::fmod(from, 360.0) + 360.0, 360.0);
    }
  }
  const json &times = hourly["time"];
  const json &temps = hourly["temperature_2m"];
  const json *rains = (hourly.contains("precipitation_probability") && hourly["precipitation_probability"].is_array()) ? &hourly["precipitation_probability"] : nullptr;
  for (size_t i = 0; i < times.size() && i < temps.size(); i++)
  {
    if (times[i].is_number() == false || temps[i].is_number() == false)
    {
      continue;                                       // (a null: no value for that hour)
    }
    HOUR hour;
    hour.AT = times[i].get<double>();
    hour.TEMP = temps[i].get<double>();
    if (rains != nullptr && i < rains->size() && (*rains)[i].is_number())
    {
      hour.RAIN_PERCENT = (int)(*rains)[i].get<double>();
    }
    got.HOURS.push_back(hour);
  }
  Into = got;
  return true;
}

std::vector<HOUR> hours_ahead(const WEATHER &Weather, double Now, int Count)
{
  std::vector<HOUR> hours;
  const double next = std::floor(Now / 3600.0) * 3600.0 + 3600.0;
  for (const HOUR &hour : Weather.HOURS)
  {
    if (hour.AT >= next && (int)hours.size() < Count)
    {
      hours.push_back(hour);
    }
  }
  return hours;
}


std::string PLACE::label() const
{
  std::string text = NAME;
  if (REGION.empty() == false && REGION != NAME)
  {
    text += ", " + REGION;
  }
  if (COUNTRY.empty() == false)
  {
    text += ", " + COUNTRY;
  }
  return text;
}

std::string url_encode(const std::string &Text)
{
  std::string out;
  for (const unsigned char letter : Text)
  {
    if (std::isalnum(letter) || letter == '-' || letter == '_' || letter == '.' || letter == '~')
    {
      out += (char)letter;
    }
    else
    {
      char hex[4];
      std::snprintf(hex, sizeof(hex), "%%%02X", letter);
      out += hex;
    }
  }
  return out;
}

std::string geocode_url(const std::string &Query)
{
  return "https://geocoding-api.open-meteo.com/v1/search?name=" + url_encode(Query) + "&count=8&language=en&format=json";
}

bool parse_places(const std::string &Text, std::vector<PLACE> &Into, std::string &Problem)
{
  const json root = json::parse(Text, nullptr, false);
  if (root.is_object() == false)
  {
    Problem = "not the answer expected";
    return false;
  }
  std::vector<PLACE> places;
  const auto results = root.find("results");               // (no "results" at all: nothing was found)
  if (results != root.end())
  {
    if (results->is_array() == false)
    {
      Problem = "not the answer expected";
      return false;
    }
    for (const json &item : *results)
    {
      if (item.is_object() == false || item.contains("name") == false || item["name"].is_string() == false || item.contains("latitude") == false ||
          item["latitude"].is_number() == false || item.contains("longitude") == false || item["longitude"].is_number() == false)
      {
        continue;
      }
      PLACE place;
      place.NAME = item["name"].get<std::string>();
      place.REGION = text_or_empty(item, "admin1");
      place.COUNTRY = text_or_empty(item, "country");
      place.LAT = item["latitude"].get<double>();
      place.LON = item["longitude"].get<double>();
      if (place.LAT >= -90 && place.LAT <= 90 && place.LON >= -180 && place.LON <= 180)
      {
        places.push_back(place);
      }
    }
  }
  Into = places;
  return true;
}

std::string alerts_url(double Lat, double Lon)
{
  char url[200];
  std::snprintf(url, sizeof(url), "https://api.weather.gov/alerts/active?point=%.2f,%.2f", Lat, Lon);
  return url;
}

bool parse_alerts(const std::string &Text, std::vector<ALERT> &Into, std::string &Problem)
{
  const json root = json::parse(Text, nullptr, false);
  if (root.is_object() == false || root.contains("features") == false || root["features"].is_array() == false)
  {
    Problem = "not the alerts expected";
    return false;
  }
  std::vector<ALERT> alerts;
  for (const json &feature : root["features"])
  {
    if (feature.is_object() == false || feature.contains("properties") == false || feature["properties"].is_object() == false)
    {
      continue;
    }
    const json &properties = feature["properties"];
    ALERT alert;
    alert.EVENT = text_or_empty(properties, "event");
    alert.SEVERITY = text_or_empty(properties, "severity");
    alert.HEADLINE = text_or_empty(properties, "headline");
    if (alert.EVENT.empty() == false)
    {
      alerts.push_back(alert);
    }
  }
  const auto rank = [](const std::string &Severity)
  {
    return Severity == "Extreme" ? 0 : Severity == "Severe" ? 1 : Severity == "Moderate" ? 2 : Severity == "Minor" ? 3 : 4;
  };
  std::stable_sort(alerts.begin(), alerts.end(), [&rank](const ALERT &A, const ALERT &B) { return rank(A.SEVERITY) < rank(B.SEVERITY); });
  Into = alerts;
  return true;
}

namespace
{

// The sunrise equation (as on Wikipedia, with the usual 0.833 degrees for the sun's size and the air's bending of its light) for solar day N:
//  false when the sun does not rise or set.
bool sun_events(double Lat, double Lon, double N, double &Rise, double &Set, bool &Always_up)
{
  const double mean_noon = N - Lon / 360.0;
  const double anomaly = std::fmod(357.5291 + 0.98560028 * mean_noon, 360.0);
  const double centre = 1.9148 * std::sin(radians(anomaly)) + 0.0200 * std::sin(radians(2 * anomaly)) + 0.0003 * std::sin(radians(3 * anomaly));
  const double longitude = std::fmod(anomaly + centre + 180.0 + 102.9372, 360.0);
  const double transit = 2451545.0 + mean_noon + 0.0053 * std::sin(radians(anomaly)) - 0.0069 * std::sin(radians(2 * longitude));
  const double declination = std::asin(std::sin(radians(longitude)) * std::sin(radians(23.4397)));
  const double cos_hour = (std::sin(radians(-0.833)) - std::sin(radians(Lat)) * std::sin(declination)) / (std::cos(radians(Lat)) * std::cos(declination));
  if (cos_hour < -1.0 || cos_hour > 1.0)
  {
    Always_up = (cos_hour < -1.0);
    return false;
  }
  const double half_day = degrees(std::acos(cos_hour)) / 360.0;
  Rise = (transit - half_day - 2440587.5) * 86400.0;
  Set = (transit + half_day - 2440587.5) * 86400.0;
  return true;
}

bool same_local_day(double A, double B)
{
  time_t a = (time_t)A;
  time_t b = (time_t)B;
  tm ta;
  tm tb;
  localtime_r(&a, &ta);
  localtime_r(&b, &tb);
  return ta.tm_year == tb.tm_year && ta.tm_yday == tb.tm_yday;
}

}   // namespace

SUN sun_today(double Lat, double Lon, double Now)
{
  SUN sun;
  const double julian = Now / 86400.0 + 2440587.5;
  const double n = std::ceil(julian - 2451545.0 + 0.0008);
  bool found_rise = false;
  bool found_set = false;
  for (int day = -1; day <= 1; day++)                 // (the solar days around now: the local day's sunrise and sunset are among them)
  {
    double rise = 0;
    double set = 0;
    bool always_up = false;
    if (sun_events(Lat, Lon, n + day, rise, set, always_up) == false)
    {
      sun.ALWAYS_UP = always_up;
      continue;
    }
    if (found_rise == false && same_local_day(rise, Now))
    {
      sun.RISE = rise;
      found_rise = true;
    }
    if (found_set == false && same_local_day(set, Now))
    {
      sun.SET = set;
      found_set = true;
    }
  }
  sun.VALID = found_rise && found_set;
  if (sun.VALID)
  {
    sun.ALWAYS_UP = false;
  }
  return sun;
}

double distance_km(double Lat1, double Lon1, double Lat2, double Lon2)
{
  const double a = std::sin(radians(Lat2 - Lat1) / 2) * std::sin(radians(Lat2 - Lat1) / 2) +
                   std::cos(radians(Lat1)) * std::cos(radians(Lat2)) * std::sin(radians(Lon2 - Lon1) / 2) * std::sin(radians(Lon2 - Lon1) / 2);
  return 6371.0 * 2.0 * std::asin(std::min(1.0, std::sqrt(a)));
}

}   // namespace imclock
