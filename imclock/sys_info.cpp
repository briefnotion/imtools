#include "sys_info.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace imclock
{

namespace
{

std::string read_text(const std::string &Path)
{
  std::ifstream file(Path);
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

std::string first_line(const std::string &Path)
{
  std::string line;
  std::ifstream file(Path);
  std::getline(file, line);
  while (line.empty() == false && (line.back() == '\r' || line.back() == ' '))
  {
    line.pop_back();
  }
  return line;
}

void keep_last(std::vector<float> &History, float Value)
{
  History.push_back(Value);
  if (History.size() > HISTORY_LENGTH)
  {
    History.erase(History.begin(), History.begin() + (History.size() - HISTORY_LENGTH));
  }
}

}   // namespace

bool parse_cpu_times(const std::string &Text, CPU_TIMES &Into)
{
  std::istringstream lines(Text);
  std::string line;
  while (std::getline(lines, line))
  {
    if (line.compare(0, 4, "cpu ") != 0)
    {
      continue;
    }
    std::istringstream fields(line.substr(4));
    unsigned long long value[8] = {0, 0, 0, 0, 0, 0, 0, 0};       // user nice system idle iowait irq softirq steal
    int count = 0;
    while (count < 8 && (fields >> value[count]))
    {
      count++;
    }
    if (count < 4)
    {
      return false;
    }
    CPU_TIMES got;
    for (int i = 0; i < count; i++)
    {
      got.TOTAL += value[i];
    }
    got.IDLE = value[3] + (count > 4 ? value[4] : 0);
    Into = got;
    return true;
  }
  return false;
}

std::vector<NET_COUNTERS> parse_net_dev(const std::string &Text)
{
  std::vector<NET_COUNTERS> counters;
  std::istringstream lines(Text);
  std::string line;
  while (std::getline(lines, line))
  {
    const size_t colon = line.find(':');
    if (colon == std::string::npos)
    {
      continue;                                       // (the two heading lines)
    }
    NET_COUNTERS one;
    const size_t start = line.find_first_not_of(' ');
    one.NAME = line.substr(start, colon - start);
    std::istringstream fields(line.substr(colon + 1));
    unsigned long long value[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
    int count = 0;
    while (count < 9 && (fields >> value[count]))
    {
      count++;
    }
    if (count == 9 && one.NAME.empty() == false)
    {
      one.RX_BYTES = value[0];
      one.TX_BYTES = value[8];
      counters.push_back(one);
    }
  }
  return counters;
}

std::string default_route_interface(const std::string &Text)
{
  std::istringstream lines(Text);
  std::string line;
  std::string best;
  long best_metric = 0;
  while (std::getline(lines, line))
  {
    std::istringstream fields(line);
    std::string iface, destination, gateway, flags, refs, use, metric;
    if (!(fields >> iface >> destination >> gateway >> flags >> refs >> use >> metric) || destination != "00000000")
    {
      continue;                                       // (the heading, or a route to somewhere)
    }
    const long flag_bits = std::strtol(flags.c_str(), nullptr, 16);
    if ((flag_bits & 0x3) != 0x3)                     // up, and by a gateway
    {
      continue;
    }
    const long value = std::strtol(metric.c_str(), nullptr, 10);
    if (best.empty() || value < best_metric)
    {
      best = iface;
      best_metric = value;
    }
  }
  return best;
}

HOTSPOT hottest_sensor(const std::string &Root)
{
  namespace fs = std::filesystem;
  HOTSPOT hot;
  const auto consider = [&hot](const std::string &Raw, const std::string &Name)
  {
    if (Raw.empty())
    {
      return;
    }
    const double celsius = std::strtod(Raw.c_str(), nullptr) / 1000.0;
    if (celsius > 1.0 && celsius < 150.0 && (hot.FOUND == false || celsius > hot.CELSIUS))
    {
      hot.FOUND = true;
      hot.CELSIUS = celsius;
      hot.NAME = Name;
    }
  };
  std::error_code ignore;
  for (const fs::directory_entry &zone : fs::directory_iterator(Root + "/sys/class/thermal", ignore))
  {
    if (zone.path().filename().string().rfind("thermal_zone", 0) == 0)
    {
      consider(first_line(zone.path().string() + "/temp"), first_line(zone.path().string() + "/type"));
    }
  }
  for (const fs::directory_entry &chip : fs::directory_iterator(Root + "/sys/class/hwmon", ignore))
  {
    const std::string name = first_line(chip.path().string() + "/name");
    std::error_code inner;
    for (const fs::directory_entry &file : fs::directory_iterator(chip.path(), inner))
    {
      const std::string leaf = file.path().filename().string();
      if (leaf.rfind("temp", 0) == 0 && leaf.size() > 6 && leaf.compare(leaf.size() - 6, 6, "_input") == 0)
      {
        consider(first_line(file.path().string()), name);
      }
    }
  }
  return hot;
}

void SYSTEM_SAMPLER::sample(double Now, SYSTEM &Into)
{
  // The processor: the share of the ticks since the last sample that were not idle.
  CPU_TIMES cpu;
  if (parse_cpu_times(read_text(ROOT + "/proc/stat"), cpu))
  {
    if (HAVE_CPU_BEFORE && cpu.TOTAL > CPU_BEFORE.TOTAL)
    {
      const double total = (double)(cpu.TOTAL - CPU_BEFORE.TOTAL);
      const double idle = (double)(cpu.IDLE >= CPU_BEFORE.IDLE ? cpu.IDLE - CPU_BEFORE.IDLE : 0);
      Into.CPU_PERCENT = std::clamp(100.0 * (total - idle) / total, 0.0, 100.0);
      Into.HAVE_CPU = true;
      keep_last(Into.CPU_HISTORY, (float)Into.CPU_PERCENT);
    }
    CPU_BEFORE = cpu;
    HAVE_CPU_BEFORE = true;
  }

  Into.HOT = hottest_sensor(ROOT);

  // The adapter: the one the default route goes out by, and what it carried since the last sample.
  const std::string adapter = default_route_interface(read_text(ROOT + "/proc/net/route"));
  NET_COUNTERS now;
  bool found = false;
  if (adapter.empty() == false)
  {
    for (const NET_COUNTERS &counters : parse_net_dev(read_text(ROOT + "/proc/net/dev")))
    {
      if (counters.NAME == adapter)
      {
        now = counters;
        found = true;
      }
    }
  }
  if (found == false)
  {
    Into.HAVE_NET = false;
    Into.HAVE_RATE = false;
    HAVE_NET_BEFORE = false;
    return;
  }
  if (adapter != Into.ADAPTER)                        // (a different adapter: its history is not the other's)
  {
    Into.RX_HISTORY.clear();
    Into.TX_HISTORY.clear();
    Into.HAVE_RATE = false;
  }
  Into.HAVE_NET = true;
  Into.ADAPTER = adapter;
  const double speed = std::strtod(first_line(ROOT + "/sys/class/net/" + adapter + "/speed").c_str(), nullptr);
  Into.LINK_MBPS = speed > 0 ? speed : 0;             // (-1 or an error for an adapter that does not say)
  if (HAVE_NET_BEFORE && ADAPTER_BEFORE == adapter && Now > NET_BEFORE_AT && now.RX_BYTES >= NET_BEFORE.RX_BYTES && now.TX_BYTES >= NET_BEFORE.TX_BYTES)
  {
    const double seconds = Now - NET_BEFORE_AT;
    Into.RX_BYTES_PER_S = (double)(now.RX_BYTES - NET_BEFORE.RX_BYTES) / seconds;
    Into.TX_BYTES_PER_S = (double)(now.TX_BYTES - NET_BEFORE.TX_BYTES) / seconds;
    Into.HAVE_RATE = true;
    keep_last(Into.RX_HISTORY, (float)Into.RX_BYTES_PER_S);
    keep_last(Into.TX_HISTORY, (float)Into.TX_BYTES_PER_S);
  }
  NET_BEFORE = now;
  NET_BEFORE_AT = Now;
  ADAPTER_BEFORE = adapter;
  HAVE_NET_BEFORE = true;
}

}   // namespace imclock
