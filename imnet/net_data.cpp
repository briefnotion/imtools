#include "net_data.h"

#include <cstdlib>
#include <sstream>

#include "nlohmann/json.hpp"

namespace imnet
{

std::vector<std::string> split_terse(const std::string &Line)
{
  std::vector<std::string> fields(1);
  for (size_t i = 0; i < Line.size(); i++)
  {
    if (Line[i] == '\\' && i + 1 < Line.size())
    {
      fields.back() += Line[++i];
    }
    else if (Line[i] == ':')
    {
      fields.emplace_back();
    }
    else
    {
      fields.back() += Line[i];
    }
  }
  return fields;
}

namespace
{

std::string text_of(const nlohmann::json &Object, const char *Key)
{
  const auto found = Object.find(Key);
  return (found != Object.end() && found->is_string()) ? found->get<std::string>() : std::string();
}

int number_of(const nlohmann::json &Object, const char *Key)
{
  const auto found = Object.find(Key);
  return (found != Object.end() && found->is_number_integer()) ? found->get<int>() : 0;
}

// The lines of terse output that have this many fields (nmcli prints nothing else, but a stray warning must not become a row).
template <class FILL>
void each_line(const std::string &Text, size_t Fields, FILL Fill)
{
  std::istringstream lines(Text);
  std::string line;
  while (std::getline(lines, line))
  {
    if (line.empty())
    {
      continue;
    }
    const std::vector<std::string> fields = split_terse(line);
    if (fields.size() == Fields)
    {
      Fill(fields);
    }
  }
}

}   // namespace

bool parse_ip_json(const std::string &Text, std::vector<INTERFACE> &Into, std::string &Problem)
{
  const nlohmann::json root = nlohmann::json::parse(Text, nullptr, false);
  if (root.is_array() == false)
  {
    Problem = "`ip -j` did not give a list";
    return false;
  }
  Into.clear();
  for (const nlohmann::json &item : root)
  {
    if (item.is_object() == false)
    {
      continue;
    }
    INTERFACE face;
    face.NAME = text_of(item, "ifname");
    face.STATE = text_of(item, "operstate");
    face.TYPE = text_of(item, "link_type");
    face.MAC = text_of(item, "address");
    face.MTU = number_of(item, "mtu");
    if (item.contains("flags") && item["flags"].is_array())
    {
      for (const nlohmann::json &flag : item["flags"])
      {
        if (flag.is_string())
        {
          face.FLAGS.push_back(flag.get<std::string>());
        }
      }
    }
    if (item.contains("addr_info") && item["addr_info"].is_array())
    {
      for (const nlohmann::json &info : item["addr_info"])
      {
        if (info.is_object())
        {
          face.ADDRESSES.push_back({text_of(info, "family"), text_of(info, "local"), number_of(info, "prefixlen"), text_of(info, "scope")});
        }
      }
    }
    if (face.NAME.empty() == false)
    {
      Into.push_back(face);
    }
  }
  return true;
}

std::vector<DEVICE> parse_devices(const std::string &Text)
{
  std::vector<DEVICE> devices;
  each_line(Text, 4, [&devices](const std::vector<std::string> &F) { devices.push_back({F[0], F[1], F[2], F[3]}); });
  return devices;
}

std::vector<WIFI> parse_wifis(const std::string &Text)
{
  std::vector<WIFI> wifis;
  each_line(Text, 4, [&wifis](const std::vector<std::string> &F)
  {
    WIFI wifi;
    wifi.IN_USE = (F[0] == "*");
    wifi.SSID = F[1];
    wifi.SIGNAL = std::atoi(F[2].c_str());
    wifi.SECURITY = F[3];
    if (wifi.SSID.empty() == false)             // (a hidden network has no name to show)
    {
      wifis.push_back(wifi);
    }
  });
  return wifis;
}

}   // namespace imnet
