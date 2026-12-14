// What imclock remembers between runs: the city chosen for when there is no GPS.  One small file, which is yours:
//
//   {"city": {"name": "Wichita", "region": "Kansas", "country": "United States", "lat": 37.69, "lon": -97.34}}
//
// A file that cannot be read in full is never written over: it may be one you edited by hand, and saving would lose what could not be read.
#pragma once

#include <string>

#include "clock_data.h"

namespace imclock
{

// $XDG_CONFIG_HOME/imtools/imclock.json, else ~/.config/imtools/imclock.json; "" if there is no home folder.
std::string default_config_path();

struct CONFIG
{
  bool HAVE_CITY = false;
  PLACE CITY;
};

enum class CONFIG_STATE
{
  NO_FILE,        // none yet: no problem
  OK,
  UNREADABLE,     // there is a file and it could not be read in full (Problem says why): do not save over it
};

CONFIG_STATE load_config(const std::string &Path, CONFIG &Into, std::string &Problem);
// Written whole to a new file and moved into place, so a failure leaves the old one.  False, and why, if it cannot be.
bool save_config(const std::string &Path, const CONFIG &Config, std::string &Error);

}   // namespace imclock
