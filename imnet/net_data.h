// What imnet shows, as plain data, and the parsers that make it from what `ip` and `nmcli` print.  No ImGui and no threads here, so the tests
//  can feed them text and look at the result.
#pragma once

#include <string>
#include <vector>

namespace imnet
{

struct ADDRESS
{
  std::string FAMILY;            // "inet" or "inet6"
  std::string ADDRESS;
  int PREFIX = 0;
  std::string SCOPE;             // "global", "link", "host"
};

struct INTERFACE
{
  std::string NAME;
  std::string STATE;             // "UP", "DOWN", "UNKNOWN" (a loopback)
  std::string TYPE;              // link_type: "ether", "loopback", ...
  std::string MAC;
  int MTU = 0;
  std::vector<std::string> FLAGS;
  std::vector<ADDRESS> ADDRESSES;
};

struct DEVICE                    // one line of `nmcli device status`
{
  std::string NAME;
  std::string TYPE;              // "wifi", "ethernet", "bt", ...
  std::string STATE;             // "connected", "disconnected", "unavailable", ...
  std::string CONNECTION;        // the connection's name, or empty
};

struct WIFI                      // one access point
{
  bool IN_USE = false;
  std::string SSID;
  int SIGNAL = 0;                // percent
  std::string SECURITY;          // empty for an open network
};

struct SNAPSHOT                  // everything shown, as of one moment: made whole by the worker thread and never changed after
{
  std::vector<INTERFACE> INTERFACES;
  std::string IP_PROBLEM;        // empty, or why `ip` gave nothing
  std::vector<DEVICE> DEVICES;
  std::vector<WIFI> WIFIS;
  std::string NM_PROBLEM;        // empty, or why `nmcli` gave nothing (not installed, NetworkManager not running)
  double TAKEN_AT = 0;           // seconds on the steady clock
};

// Splits one line of `nmcli -t` output.  Fields are separated by ':'; a ':' or '\' inside a value is written '\:' or '\\'.
std::vector<std::string> split_terse(const std::string &Line);

// From `ip -j addr`.  False, and why in Problem, if the text is not the list it should be.
bool parse_ip_json(const std::string &Text, std::vector<INTERFACE> &Into, std::string &Problem);
// From `nmcli -t -f DEVICE,TYPE,STATE,CONNECTION device status` and `nmcli -t -f IN-USE,SSID,SIGNAL,SECURITY device wifi list --rescan no`.  Lines that are
//  not in the shape (a warning nmcli printed) are skipped; no lines is an empty list.
std::vector<DEVICE> parse_devices(const std::string &Text);
std::vector<WIFI> parse_wifis(const std::string &Text);

}   // namespace imnet
