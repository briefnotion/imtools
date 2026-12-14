// The one place a tool talks to the internet: a page fetched over https, and a quick "is the internet there" test.  Both wait (they are for a
//  worker thread, never for frame()).  A tool takes a NETWORK, so its tests and screen scripts can give it a stand-in that answers from a program
//  and needs no internet.
#pragma once

#include <atomic>
#include <memory>
#include <string>

namespace imtools
{

struct HTTP_RESULT
{
  bool ok = false;               // a 2xx answer arrived whole
  int status = 0;                // the HTTP status; 0 if there was no answer
  std::string body;
  std::string error;             // in words, when not ok
};

class NETWORK
{
 public:
  virtual ~NETWORK() {}
  virtual bool reachable() = 0;                                                         // can a connection be made to the internet at all (not a web page: about 2 s at most)
  virtual HTTP_RESULT get(const std::string &Url, const std::string &Accept) = 0;      // https only; at most 15 s and 1 MiB
};

// The real one (libcurl, and a TCP connect for reachable()).  User_agent names the tool to the sites it asks: give the tool's name, nothing of the user's.
//  *Cancel, when set, ends a fetch in progress within a moment.
std::unique_ptr<NETWORK> make_network(const std::string &User_agent, const std::atomic<bool> *Cancel);

// A stand-in for tests: get() runs  Program URL  and takes its output as the page (exit code 0: status 200; 4: status 404; any other: failed);
//  reachable() runs  Program probe://internet  (exit code 0: yes).
std::unique_ptr<NETWORK> make_network_through_program(const std::string &Program, const std::atomic<bool> *Cancel);

}   // namespace imtools
