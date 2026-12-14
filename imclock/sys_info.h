// System information for imclock, read from the files Linux keeps (/proc and /sys): how busy the processor is, the hottest sensor, and how much the
//  adapter that is connected to the network is carrying.  No programs are run.  Every path is looked up under a root (/ by default), so the tests
//  can point it at a folder of made-up files.
#pragma once

#include <string>
#include <vector>

namespace imclock
{

// --- plain parsers (text in, numbers out) ---

struct CPU_TIMES
{
  unsigned long long TOTAL = 0;       // all the time the processors had, in the kernel's ticks
  unsigned long long IDLE = 0;        // of which idle (and waiting for a disk)
};

// From /proc/stat: its first line, "cpu  user nice system idle iowait irq softirq steal ...".
bool parse_cpu_times(const std::string &Text, CPU_TIMES &Into);

struct NET_COUNTERS
{
  std::string NAME;
  unsigned long long RX_BYTES = 0;
  unsigned long long TX_BYTES = 0;
};

std::vector<NET_COUNTERS> parse_net_dev(const std::string &Text);          // from /proc/net/dev

// From /proc/net/route: the interface the default route (to everywhere) goes out by; the one with the lowest metric if there are several; "" if none.
std::string default_route_interface(const std::string &Text);

struct HOTSPOT
{
  bool FOUND = false;
  double CELSIUS = 0;
  std::string NAME;                   // the sensor's own name: "x86_pkg_temp", "cpu-thermal", "nvme"
};

// The hottest of the temperature sensors under Root (/sys/class/thermal and /sys/class/hwmon), ignoring a reading that cannot be real.
HOTSPOT hottest_sensor(const std::string &Root);

// --- what is shown ---

const size_t HISTORY_LENGTH = 60;     // samples kept for the little graphs (a sample a second: the last minute)

struct SYSTEM
{
  bool HAVE_CPU = false;              // the second sample has come: a percentage needs two
  double CPU_PERCENT = 0;
  std::vector<float> CPU_HISTORY;     // percent, oldest first

  HOTSPOT HOT;

  bool HAVE_NET = false;              // there is an adapter with the default route
  std::string ADAPTER;                // its name
  bool HAVE_RATE = false;             // two samples of it have come
  double RX_BYTES_PER_S = 0;          // coming in
  double TX_BYTES_PER_S = 0;          // going out
  double LINK_MBPS = 0;               // what the adapter says its link can do (a wired one; 0: not told, as Wi-Fi often does not)
  std::vector<float> RX_HISTORY;      // bytes a second, oldest first
  std::vector<float> TX_HISTORY;
};

// Takes a sample each time it is called (about once a second), keeping the last to make rates of the difference.
class SYSTEM_SAMPLER
{
 public:
  explicit SYSTEM_SAMPLER(std::string Root = "/") : ROOT(std::move(Root)) {}
  void sample(double Now_seconds, SYSTEM &Into);

 private:
  std::string ROOT;
  bool HAVE_CPU_BEFORE = false;
  CPU_TIMES CPU_BEFORE;
  std::string ADAPTER_BEFORE;
  bool HAVE_NET_BEFORE = false;
  NET_COUNTERS NET_BEFORE;
  double NET_BEFORE_AT = 0;
};

}   // namespace imclock
