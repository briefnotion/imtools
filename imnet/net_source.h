// The worker thread of imnet: it runs `ip` and `nmcli` now and then (and when asked), parses what they print, and publishes a SNAPSHOT.  The
//  window's frame() only takes the latest one: it never waits for a program (STANDARD.md: never block the main loop).
#pragma once

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

#include "net_data.h"

namespace imnet
{

class SOURCE
{
 public:
  // The programs to run (the names are looked up on PATH).  Tests and demos point these at scripts that print fixed text.
  struct PROGRAMS
  {
    std::string IP = "ip";
    std::string NMCLI = "nmcli";
  };

  explicit SOURCE(PROGRAMS Programs, int Every_ms = 5000);
  ~SOURCE();                                             // stops the thread: the program running is killed, so this is quick

  std::shared_ptr<const SNAPSHOT> latest() const;        // null until the first one is made.  Never waits for a program (only for the swap of a pointer)
  void refresh();                                        // run them again now
  bool busy() const { return BUSY.load(); }              // true while they run

 private:
  void work();
  std::shared_ptr<const SNAPSHOT> take() const;          // one run of both programs

  PROGRAMS P;
  int EVERY_MS;
  mutable std::mutex LOCK;                               // guards LATEST and WANT_REFRESH, and only that
  std::condition_variable WAKE;
  std::shared_ptr<const SNAPSHOT> LATEST;
  bool WANT_REFRESH = true;                              // (true: the first run is at once)
  std::atomic<bool> STOP{false};
  std::atomic<bool> BUSY{false};
  std::thread THREAD;
};

}   // namespace imnet
