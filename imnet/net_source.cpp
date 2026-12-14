#include "net_source.h"

#include <chrono>

#include "command.h"

namespace imnet
{

SOURCE::SOURCE(PROGRAMS Programs, int Every_ms) : P(std::move(Programs)), EVERY_MS(Every_ms), THREAD([this]() { work(); })
{
}

SOURCE::~SOURCE()
{
  {
    std::lock_guard<std::mutex> hold(LOCK);       // (set under the lock, or the thread could miss it between its check and its wait)
    STOP = true;
  }
  WAKE.notify_all();
  THREAD.join();
}

std::shared_ptr<const SNAPSHOT> SOURCE::latest() const
{
  std::lock_guard<std::mutex> hold(LOCK);
  return LATEST;
}

void SOURCE::refresh()
{
  {
    std::lock_guard<std::mutex> hold(LOCK);
    WANT_REFRESH = true;
  }
  WAKE.notify_all();
}

std::shared_ptr<const SNAPSHOT> SOURCE::take() const
{
  auto snapshot = std::make_shared<SNAPSHOT>();
  const int timeout_ms = 4000;

  // Ask for machine-readable text where the program has it (`ip -j`); for nmcli (no JSON) the terse mode, with the fields named, so that the
  //  columns do not depend on its defaults.  Read-only: nothing here changes the network.
  const imtools::COMMAND_RESULT ip = imtools::run_command({P.IP, "-j", "addr"}, timeout_ms, &STOP);
  if (ip.ok() == false)
  {
    snapshot->IP_PROBLEM = "ip: " + ip.problem();
  }
  else if (parse_ip_json(ip.OUT, snapshot->INTERFACES, snapshot->IP_PROBLEM) == false)
  {
    snapshot->IP_PROBLEM = "ip: " + snapshot->IP_PROBLEM;
  }

  const imtools::COMMAND_RESULT devices = imtools::run_command({P.NMCLI, "-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "device", "status"}, timeout_ms, &STOP);
  if (devices.ok() == false)
  {
    snapshot->NM_PROBLEM = "nmcli: " + devices.problem();
  }
  else
  {
    snapshot->DEVICES = parse_devices(devices.OUT);
    const imtools::COMMAND_RESULT wifis = imtools::run_command({P.NMCLI, "-t", "-f", "IN-USE,SSID,SIGNAL,SECURITY", "device", "wifi", "list", "--rescan", "no"}, timeout_ms, &STOP);
    if (wifis.ok())
    {
      snapshot->WIFIS = parse_wifis(wifis.OUT);
    }                                                      // (a machine with no Wi-Fi card gives an error here: that is no problem, just no list)
  }
  snapshot->TAKEN_AT = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  return snapshot;
}

void SOURCE::work()
{
  while (STOP == false)
  {
    BUSY = true;
    {
      std::lock_guard<std::mutex> hold(LOCK);
      WANT_REFRESH = false;
    }
    std::shared_ptr<const SNAPSHOT> snapshot = take();     // (the long part: no lock is held)
    if (STOP)
    {
      break;
    }
    {
      std::lock_guard<std::mutex> hold(LOCK);
      LATEST = snapshot;
    }
    BUSY = false;
    std::unique_lock<std::mutex> hold(LOCK);
    WAKE.wait_for(hold, std::chrono::milliseconds(EVERY_MS), [this]() { return STOP.load() || WANT_REFRESH; });
  }
}

}   // namespace imnet
