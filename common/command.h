// Runs a command-line program and collects what it prints.  No ImGui and no shell: the program and its arguments are a list, so nothing the
//  user typed or the program printed can be taken for shell syntax.  Meant for a worker thread (it waits for the program), never for frame().
#pragma once

#include <atomic>
#include <string>
#include <vector>

namespace imtools
{

struct COMMAND_RESULT
{
  int EXIT_CODE = -1;            // the program's exit code; 127 when it could not be run at all (not installed); -1 when it was killed
  bool TIMED_OUT = false;        // it ran longer than the time given and was killed
  bool CANCELLED = false;        // the cancel flag was set and it was killed
  bool TRUNCATED = false;        // it printed more than MAX_OUTPUT: the rest was read and thrown away
  std::string OUT;               // what it printed on stdout
  std::string ERR;               // what it printed on stderr

  bool ok() const { return EXIT_CODE == 0 && TIMED_OUT == false && CANCELLED == false; }
  std::string problem() const;   // a line for the user when it is not ok(): its stderr if it said something, else what happened
};

const size_t MAX_OUTPUT = 4u << 20;

// Run Argv (Argv[0] is looked up on PATH) with stdin closed, LC_ALL=C (so the words it prints do not change with the user's language, and the
//  parser can rely on them), and wait for it at most Timeout_ms.  If *Cancel becomes true the program is killed within about 50 ms.
COMMAND_RESULT run_command(const std::vector<std::string> &Argv, int Timeout_ms, const std::atomic<bool> *Cancel = nullptr);

}   // namespace imtools
