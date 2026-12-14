// imnet without a screen: the parsers on text, the command runner on real programs, and the worker thread on scripts that print fixed text.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>
#include <sys/stat.h>
#include <unistd.h>

#include "command.h"
#include "net_data.h"
#include "net_source.h"

static int failures = 0;
#define CHECK(Condition) do { if (!(Condition)) { std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #Condition); failures++; } } while (0)

static void parsers()
{
  const std::vector<std::string> fields = imnet::split_terse("F0\\:1F\\:C7:bt:disconnected:");
  CHECK(fields.size() == 4);
  CHECK(fields[0] == "F0:1F:C7" && fields[1] == "bt" && fields[3].empty());
  CHECK(imnet::split_terse("a\\\\b:c").at(0) == "a\\b");           // an escaped backslash
  CHECK(imnet::split_terse("").size() == 1);

  std::vector<imnet::INTERFACE> faces;
  std::string problem;
  const std::string ip = R"([{"ifindex":1,"ifname":"lo","flags":["LOOPBACK","UP"],"mtu":65536,"operstate":"UNKNOWN","link_type":"loopback","address":"00:00:00:00:00:00",
    "addr_info":[{"family":"inet","local":"127.0.0.1","prefixlen":8,"scope":"host"},{"family":"inet6","local":"::1","prefixlen":128,"scope":"host"}]},
    {"ifindex":2,"ifname":"wlan0","operstate":"DOWN","mtu":1500,"addr_info":[]}, {"no_name":true}, 5])";
  CHECK(imnet::parse_ip_json(ip, faces, problem));
  CHECK(faces.size() == 2);
  CHECK(faces[0].NAME == "lo" && faces[0].ADDRESSES.size() == 2 && faces[0].ADDRESSES[0].ADDRESS == "127.0.0.1" && faces[0].ADDRESSES[0].PREFIX == 8);
  CHECK(faces[1].NAME == "wlan0" && faces[1].STATE == "DOWN" && faces[1].ADDRESSES.empty() && faces[1].MAC.empty());
  CHECK(imnet::parse_ip_json("not json", faces, problem) == false && problem.empty() == false);
  CHECK(imnet::parse_ip_json("{}", faces, problem) == false);
  CHECK(imnet::parse_ip_json("[]", faces, problem) && faces.empty());

  const auto devices = imnet::parse_devices("wlan0:wifi:connected:Home\\:5G\nlo:loopback:connected (externally):lo\nwarning: something\n\nenp3s0:ethernet:unavailable:\n");
  CHECK(devices.size() == 3);
  CHECK(devices[0].CONNECTION == "Home:5G" && devices[2].STATE == "unavailable" && devices[2].CONNECTION.empty());

  const auto wifis = imnet::parse_wifis("*:Home\\:5G:82:WPA2\n :Cafe:40:\n :--:30:WPA2\n :(hidden):20:WPA2\n:::\n");
  CHECK(wifis.size() == 4);                                           // (the line with no name is dropped; "--" and "(hidden)" are names as far as we can tell)
  CHECK(wifis[0].IN_USE && wifis[0].SSID == "Home:5G" && wifis[0].SIGNAL == 82 && wifis[0].SECURITY == "WPA2");
  CHECK(wifis[1].IN_USE == false && wifis[1].SECURITY.empty());
}

static void commands()
{
  imtools::COMMAND_RESULT r = imtools::run_command({"echo", "hello world"}, 2000);
  CHECK(r.ok() && r.OUT == "hello world\n");
  r = imtools::run_command({"sh", "-c", "echo out; echo err >&2; exit 3"}, 2000);
  CHECK(r.EXIT_CODE == 3 && r.OUT == "out\n" && r.ERR == "err\n" && r.ok() == false && r.problem() == "err");
  r = imtools::run_command({"imtools-no-such-program"}, 2000);
  CHECK(r.EXIT_CODE == 127 && r.problem().find("installed") != std::string::npos);
  CHECK(imtools::run_command({"sh", "-c", "echo $LC_ALL"}, 2000).OUT == "C\n");
  const auto start = std::chrono::steady_clock::now();
  r = imtools::run_command({"sleep", "5"}, 200);
  CHECK(r.TIMED_OUT && r.ok() == false);
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(2));
  std::atomic<bool> cancel{false};
  std::thread stopper([&cancel]() { std::this_thread::sleep_for(std::chrono::milliseconds(150)); cancel = true; });
  r = imtools::run_command({"sleep", "5"}, 10000, &cancel);
  stopper.join();
  CHECK(r.CANCELLED && std::chrono::steady_clock::now() - start < std::chrono::seconds(3));
  r = imtools::run_command({"sh", "-c", "head -c 6000000 /dev/zero"}, 5000);     // more than MAX_OUTPUT: read to the end, kept to the limit
  CHECK(r.ok() && r.TRUNCATED && r.OUT.size() >= imtools::MAX_OUTPUT && r.OUT.size() < imtools::MAX_OUTPUT + 8192);
  r = imtools::run_command({"sh", "-c", "sleep 3 & echo started"}, 300);          // a program that leaves a child holding its pipes does not hold us
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(4));
}

static std::string script(const char *Name, const std::string &Body)
{
  const std::string path = std::string("/tmp/imnet_test_") + std::to_string(getpid()) + "_" + Name;
  std::ofstream(path) << "#!/bin/sh\n" << Body;
  chmod(path.c_str(), 0755);
  return path;
}

static void source()
{
  const std::string ip = script("ip", "echo '[{\"ifname\":\"eth0\",\"operstate\":\"UP\",\"addr_info\":[]}]'\n");
  const std::string nm = script("nmcli", "case \"$*\" in *wifi*) echo '*:Home:70:WPA2';; *) echo 'eth0:ethernet:connected:Wired';; esac\n");
  {
    imnet::SOURCE::PROGRAMS programs;
    programs.IP = ip;
    programs.NMCLI = nm;
    imnet::SOURCE source(programs, 100000);
    std::shared_ptr<const imnet::SNAPSHOT> first;
    for (int i = 0; i < 100 && (first = source.latest()) == nullptr; i++)
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(first != nullptr);
    if (first != nullptr)
    {
      CHECK(first->INTERFACES.size() == 1 && first->DEVICES.size() == 1 && first->WIFIS.size() == 1 && first->IP_PROBLEM.empty() && first->NM_PROBLEM.empty());
      source.refresh();
      std::shared_ptr<const imnet::SNAPSHOT> second;
      for (int i = 0; i < 100 && ((second = source.latest()) == first); i++)
      {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }
      CHECK(second != first);                                     // (refresh() made a new one, and the old one is still whole)
      CHECK(first->INTERFACES.size() == 1);
    }
  }
  {
    imnet::SOURCE::PROGRAMS programs;                             // programs that are not there: a problem to show, not a crash
    programs.IP = "imtools-no-ip";
    programs.NMCLI = "imtools-no-nmcli";
    imnet::SOURCE source(programs, 100000);
    std::shared_ptr<const imnet::SNAPSHOT> snapshot;
    for (int i = 0; i < 100 && (snapshot = source.latest()) == nullptr; i++)
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(snapshot != nullptr && snapshot->IP_PROBLEM.find("ip:") == 0 && snapshot->NM_PROBLEM.find("nmcli:") == 0);
  }
  {
    imnet::SOURCE::PROGRAMS programs;                             // a program that hangs: the source still stops quickly
    programs.IP = script("slow", "sleep 30\n");
    programs.NMCLI = programs.IP;
    const auto start = std::chrono::steady_clock::now();
    {
      imnet::SOURCE source(programs, 100000);
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(3));
    unlink(programs.IP.c_str());
  }
  unlink(ip.c_str());
  unlink(nm.c_str());
}

int main()
{
  parsers();
  commands();
  source();
  std::printf(failures == 0 ? "imnet tests: all passed\n" : "imnet tests: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
