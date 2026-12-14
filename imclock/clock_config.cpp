#include "clock_config.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

#include <nlohmann/json.hpp>

namespace imclock
{

using json = nlohmann::json;

std::string default_config_path()
{
  const char *xdg = std::getenv("XDG_CONFIG_HOME");
  if (xdg != nullptr && xdg[0] == '/')
  {
    return std::string(xdg) + "/imtools/imclock.json";
  }
  const char *home = std::getenv("HOME");
  if (home != nullptr && home[0] == '/')
  {
    return std::string(home) + "/.config/imtools/imclock.json";
  }
  return "";
}

CONFIG_STATE load_config(const std::string &Path, CONFIG &Into, std::string &Problem)
{
  Into = CONFIG();
  std::error_code none;
  if (Path.empty() || std::filesystem::exists(Path, none) == false)
  {
    return CONFIG_STATE::NO_FILE;
  }
  std::ifstream file(Path);
  std::stringstream text;
  text << file.rdbuf();
  if (file.is_open() == false)
  {
    Problem = "cannot be opened";
    return CONFIG_STATE::UNREADABLE;
  }
  const json root = json::parse(text.str(), nullptr, false);
  if (root.is_object() == false)
  {
    Problem = "not JSON";
    return CONFIG_STATE::UNREADABLE;
  }
  const auto city = root.find("city");
  if (city != root.end())
  {
    if (city->is_object() == false || city->contains("name") == false || (*city)["name"].is_string() == false || city->contains("lat") == false ||
        (*city)["lat"].is_number() == false || city->contains("lon") == false || (*city)["lon"].is_number() == false)
    {
      Problem = "\"city\" needs a name, lat and lon";
      return CONFIG_STATE::UNREADABLE;
    }
    PLACE place;
    place.NAME = (*city)["name"].get<std::string>();
    place.LAT = (*city)["lat"].get<double>();
    place.LON = (*city)["lon"].get<double>();
    if (place.LAT < -90 || place.LAT > 90 || place.LON < -180 || place.LON > 180)
    {
      Problem = "\"city\" is not on the Earth";
      return CONFIG_STATE::UNREADABLE;
    }
    if (city->contains("region") && (*city)["region"].is_string())
    {
      place.REGION = (*city)["region"].get<std::string>();
    }
    if (city->contains("country") && (*city)["country"].is_string())
    {
      place.COUNTRY = (*city)["country"].get<std::string>();
    }
    Into.HAVE_CITY = true;
    Into.CITY = place;
  }
  return CONFIG_STATE::OK;
}

bool save_config(const std::string &Path, const CONFIG &Config, std::string &Error)
{
  if (Path.empty())
  {
    Error = "no place to keep it (no home folder)";
    return false;
  }
  json root = json::object();
  if (Config.HAVE_CITY)
  {
    root["city"] = {{"name", Config.CITY.NAME}, {"region", Config.CITY.REGION}, {"country", Config.CITY.COUNTRY}, {"lat", Config.CITY.LAT}, {"lon", Config.CITY.LON}};
  }
  std::error_code problem;
  const std::filesystem::path path(Path);
  if (path.has_parent_path())
  {
    std::filesystem::create_directories(path.parent_path(), problem);
    if (problem)
    {
      Error = problem.message();
      return false;
    }
  }
  const std::string temporary = Path + ".tmp";
  {
    std::ofstream file(temporary, std::ios::trunc);
    file << root.dump(2) << "\n";
    file.flush();
    if (file.good() == false)
    {
      Error = "cannot write " + temporary;
      return false;
    }
  }
  std::filesystem::rename(temporary, path, problem);
  if (problem)
  {
    std::filesystem::remove(temporary, problem);
    Error = "cannot replace " + Path;
    return false;
  }
  return true;
}

}   // namespace imclock
