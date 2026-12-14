// The worker thread of imclock: it reads the GPS file, checks that the internet is there, and asks for the weather and the alerts where the GPS
//  says we are, and publishes a SNAPSHOT of all of it.  frame() only takes the latest one (STANDARD.md: never block the main loop).
//  The time itself is not here: the clock reads it as it draws.
#pragma once

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "clock_data.h"
#include "sys_info.h"

namespace imclock
{

enum class GPS_STATE
{
  OFF,         // no file named
  NO_FILE,     // there is none: the program that writes it is not running, or has no fix to tell yet
  BAD,         // it could not be read
  STALE,       // not written for a while: the writer stopped, or the GPS was unplugged
  NO_FIX,      // the GPS is there but has no position yet
  FIX,         // a good position, fresh
};

struct SNAPSHOT
{
  GPS_STATE GPS = GPS_STATE::NO_FILE;
  std::string GPS_PROBLEM;
  GPS_FIX NEWEST;                      // the newest reading (speed and heading are from it)
  bool GPS_HAVE = false;               // a good GPS position has been seen (it stays, when the GPS is lost, as the last known)
  double GPS_LAT = 0;
  double GPS_LON = 0;
  double GPS_AT = 0;                   // unix time of that position

  // The position everything else is for: the GPS's while it is good (or was a few minutes ago), else the chosen city, else the last known GPS position.
  bool HAVE_POSITION = false;
  double LAT = 0;
  double LON = 0;
  bool FROM_CITY = false;              // (that position is the chosen city's)
  bool HAVE_CITY = false;              // a city is chosen (in use only when the GPS is not good)
  PLACE CITY;

  // The last search for a place by name (see SOURCE::search).
  bool SEARCH_BUSY = false;
  unsigned SEARCH_SERIAL = 0;          // counts searches finished, so the screen can tell a new answer from an old one
  std::string SEARCH_QUERY;            // what the answer below is for
  std::vector<PLACE> SEARCH_RESULTS;
  std::string SEARCH_PROBLEM;          // why it failed ("" if it did not)

  bool ONLINE_KNOWN = false;           // the first test of the internet is done
  bool ONLINE = false;

  SYSTEM SYS;                          // the processor, the hottest sensor, the connected adapter (see sys_info.h)

  WEATHER FORECAST;                    // VALID once one has come
  std::string WEATHER_PROBLEM;         // why the last try failed (the forecast above, if any, is older)
  bool ALERTS_AVAILABLE = false;       // an answer was understood (not outside the United States, where there is none)
  std::vector<ALERT> ALERTS;
};

struct SOURCE_SETTINGS
{
  std::string GPS_FILE = "/dev/shm/exchange/gps.json";     // "" is off
  bool CELSIUS = false;
  std::string THROUGH_PROGRAM;                             // for tests: the network is this program (see common/network.h)
  int TICK_MS = 1000;                                      // how often the GPS file is looked at
  double WEATHER_EVERY_S = 900;
  double ALERTS_EVERY_S = 300;
  double PROBE_EVERY_S = 15;
  bool SAMPLE_SYSTEM = true;                               // read /proc and /sys each tick
  std::string SYS_ROOT = "/";                              // (for tests: a folder of made-up files)
  double MOVED_KM = 10;                                    // the weather is asked again when the car has gone this far
  bool HAVE_CITY = false;                                  // the city chosen last time (kept by the caller)
  PLACE CITY;
  double GPS_GOOD_FOR_S = 600;                             // the GPS position stays in use this long after the last fix (a tunnel is not a move to the city)
};

class SOURCE
{
 public:
  explicit SOURCE(SOURCE_SETTINGS Settings);
  ~SOURCE();                                               // stops the thread: a fetch in progress is cancelled, so this is quick

  std::shared_ptr<const SNAPSHOT> latest() const;          // null until the first one is made; never waits for the network

  // Each of these only leaves a note for the thread, which does it next: none waits for the network.
  void search(const std::string &Query);                   // ask for places by this name: SEARCH_* in the snapshot say how it went
  void choose_city(const PLACE &City);
  void clear_city();

 private:
  void work();
  void read_gps(SNAPSHOT &Next, double Now);
  void publish(const SNAPSHOT &State);

  SOURCE_SETTINGS S;
  mutable std::mutex LOCK;                                 // guards LATEST, and only that
  std::condition_variable WAKE;
  std::shared_ptr<const SNAPSHOT> LATEST;
  bool WANT_SEARCH = false;                                // the notes (also under LOCK)
  std::string SEARCH_FOR;
  bool WANT_CITY = false;
  bool WANT_CITY_VALUE = false;
  PLACE WANT_CITY_PLACE;
  std::atomic<bool> STOP{false};
  std::thread THREAD;
};

}   // namespace imclock
