// What imclock shows, as plain data, and what makes it from the files and pages it reads.  No ImGui and no threads here, so tests can feed it text.
#pragma once

#include <string>
#include <vector>

namespace imclock
{

// --- where we are: the GPS file (rasfled2 writes /dev/shm/exchange/gps.json about once a second; imweather reads the same) ---

struct GPS_FIX
{
  bool FIX = false;                // the position is good
  double LAT = 0;                  // degrees, north positive
  double LON = 0;                  // degrees, east positive
  double SPEED_KMPH = 0;
  double HEADING_DEG = 0;
  bool HEADING_VALID = false;      // moving, so the heading means something
  int SATELLITES = 0;
};

// From the text of the file ({"version":1,"fix":true,"lat":..,"lon":..,"speed_kmph":..,"heading_deg":..,"heading_valid":..,"satellites":..}).
//  False, and why, if it is not that; a position that cannot be on the earth is not accepted.
bool parse_gps(const std::string &Text, GPS_FIX &Into, std::string &Problem);

// --- the weather (Open-Meteo) ---

enum class SKY { CLEAR, PARTLY, CLOUDY, FOG, RAIN, SNOW, STORM };
SKY sky_of_code(int Wmo_code);     // the WMO weather code Open-Meteo gives, as one of the pictures

struct HOUR
{
  double AT = 0;                   // unix time of the hour
  double TEMP = 0;                 // in the unit asked for
  int RAIN_PERCENT = -1;           // chance of rain; -1 when not given
};

struct WEATHER
{
  bool VALID = false;
  double TAKEN_AT = 0;             // unix time it was fetched (set by the caller)
  double NOW_TEMP = 0;
  SKY NOW_SKY = SKY::CLEAR;
  bool HAVE_WIND = false;          // the page gave the wind (then the next two mean something)
  double WIND_SPEED = 0;           // in the unit asked for: miles an hour with Fahrenheit, kilometres an hour with Celsius
  double WIND_FROM_DEG = 0;        // the way it comes FROM, degrees clockwise from north (0 to under 360): 270 is a west wind
  std::vector<HOUR> HOURS;         // every hour from the first the page has
};

// The point of the compass a direction in degrees is nearest to, of eight: "N", "NE", "E", "SE", "S", "SW", "W", "NW".
std::string compass_point(double Degrees);

// The address to ask for (the position is rounded to about 1 km: no more is needed, and no more is sent).  Fahrenheit or Celsius.
std::string weather_url(double Lat, double Lon, bool Celsius);

// From the page.  False, and why, if it is not the shape expected.
bool parse_weather(const std::string &Text, WEATHER &Into, std::string &Problem);

// The hours to show: the next Count whole hours after Now (not the one we are in), from the page's list.
std::vector<HOUR> hours_ahead(const WEATHER &Weather, double Now_unix, int Count);

// --- alerts (api.weather.gov, United States only) ---

struct ALERT
{
  std::string EVENT;               // "Tornado Warning"
  std::string SEVERITY;            // "Extreme", "Severe", "Moderate", "Minor", "Unknown"
  std::string HEADLINE;
};

std::string alerts_url(double Lat, double Lon);
// From the page; the most severe first.  False, and why, if it is not the shape expected.
bool parse_alerts(const std::string &Text, std::vector<ALERT> &Into, std::string &Problem);

// --- places by name (Open-Meteo's place search) ---

struct PLACE
{
  std::string NAME;                // "Wichita"
  std::string REGION;              // "Kansas" (may be empty)
  std::string COUNTRY;             // "United States" (may be empty)
  double LAT = 0;
  double LON = 0;
  std::string label() const;       // "Wichita, Kansas, United States"
};

std::string url_encode(const std::string &Text);           // percent-encoding for a query string
std::string geocode_url(const std::string &Query);
// From the answer; no places found is fine (an empty list).  False, and why, if it is not the shape expected.
bool parse_places(const std::string &Text, std::vector<PLACE> &Into, std::string &Problem);

// --- the sun, worked out here from the position and the date: no page needed ---

struct SUN
{
  bool VALID = false;              // false near the poles when the sun does not rise or set that day
  bool ALWAYS_UP = false;          // (then) the sun does not set; otherwise it does not rise
  double RISE = 0;                 // unix times, for the local day Now falls in
  double SET = 0;
};

SUN sun_today(double Lat, double Lon, double Now_unix);

// Distance between two positions in kilometres (to know when the car has gone far enough to ask for the weather again).
double distance_km(double Lat1, double Lon1, double Lat2, double Lon2);

}   // namespace imclock
