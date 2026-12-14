#include "command.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>

#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace imtools
{

std::string COMMAND_RESULT::problem() const
{
  if (TIMED_OUT)
  {
    return "took too long";
  }
  if (CANCELLED)
  {
    return "stopped";
  }
  if (EXIT_CODE == 127)
  {
    return "could not be run (is it installed?)";
  }
  std::string line = ERR.empty() ? OUT : ERR;
  const size_t end = line.find_first_of("\r\n");
  if (end != std::string::npos)
  {
    line.resize(end);
  }
  return line.empty() ? "failed (exit code " + std::to_string(EXIT_CODE) + ")" : line;
}

namespace
{

void read_some(int Fd, std::string &Into, bool &Truncated, bool &Open)
{
  char buffer[8192];
  const ssize_t got = ::read(Fd, buffer, sizeof(buffer));
  if (got > 0)
  {
    if (Into.size() < MAX_OUTPUT)
    {
      Into.append(buffer, (size_t)got);
    }
    else
    {
      Truncated = true;             // (keep reading so that the program is never stuck on a full pipe)
    }
  }
  else if (got == 0 || (errno != EINTR && errno != EAGAIN))
  {
    Open = false;
  }
}

}   // namespace

COMMAND_RESULT run_command(const std::vector<std::string> &Argv, int Timeout_ms, const std::atomic<bool> *Cancel)
{
  COMMAND_RESULT result;
  if (Argv.empty())
  {
    result.EXIT_CODE = 127;
    return result;
  }

  // Everything the child needs is made here: after fork only plain system calls are safe in a program with threads.
  std::vector<char *> argv;
  for (const std::string &arg : Argv)
  {
    argv.push_back(const_cast<char *>(arg.c_str()));
  }
  argv.push_back(nullptr);
  std::vector<std::string> kept;
  for (char **e = environ; *e != nullptr; e++)
  {
    if (std::strncmp(*e, "LC_ALL=", 7) != 0 && std::strncmp(*e, "LANGUAGE=", 9) != 0)
    {
      kept.push_back(*e);
    }
  }
  kept.push_back("LC_ALL=C");
  std::vector<char *> envp;
  for (std::string &e : kept)
  {
    envp.push_back(&e[0]);
  }
  envp.push_back(nullptr);

  int out_pipe[2];
  int err_pipe[2];
  if (::pipe2(out_pipe, O_CLOEXEC) != 0)
  {
    return result;
  }
  if (::pipe2(err_pipe, O_CLOEXEC) != 0)
  {
    ::close(out_pipe[0]);
    ::close(out_pipe[1]);
    return result;
  }
  const pid_t child = ::fork();
  if (child < 0)
  {
    ::close(out_pipe[0]);
    ::close(out_pipe[1]);
    ::close(err_pipe[0]);
    ::close(err_pipe[1]);
    return result;
  }
  if (child == 0)
  {
    const int null = ::open("/dev/null", O_RDONLY);
    ::dup2(null, 0);
    ::dup2(out_pipe[1], 1);
    ::dup2(err_pipe[1], 2);
    ::execvpe(argv[0], argv.data(), envp.data());
    ::_exit(127);
  }
  ::close(out_pipe[1]);
  ::close(err_pipe[1]);

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(Timeout_ms);
  bool out_open = true;
  bool err_open = true;
  bool killed = false;
  auto killed_at = deadline;
  while (out_open || err_open)
  {
    if (killed && std::chrono::steady_clock::now() > killed_at + std::chrono::milliseconds(500))
    {
      break;                        // (something the program started still holds its pipes: do not wait for it)
    }
    if (killed == false)
    {
      if (Cancel != nullptr && Cancel->load())
      {
        result.CANCELLED = killed = true;
      }
      else if (std::chrono::steady_clock::now() >= deadline)
      {
        result.TIMED_OUT = killed = true;
      }
      if (killed)
      {
        killed_at = std::chrono::steady_clock::now();
        ::kill(child, SIGKILL);
      }
    }
    pollfd fds[2];
    fds[0] = {out_open ? out_pipe[0] : -1, POLLIN, 0};
    fds[1] = {err_open ? err_pipe[0] : -1, POLLIN, 0};
    if (::poll(fds, 2, 50) > 0)
    {
      if (out_open && fds[0].revents != 0)
      {
        read_some(out_pipe[0], result.OUT, result.TRUNCATED, out_open);
      }
      if (err_open && fds[1].revents != 0)
      {
        read_some(err_pipe[0], result.ERR, result.TRUNCATED, err_open);
      }
    }
  }
  ::close(out_pipe[0]);
  ::close(err_pipe[0]);
  int status = 0;
  while (::waitpid(child, &status, 0) < 0 && errno == EINTR)
  {
  }
  if (WIFEXITED(status))
  {
    result.EXIT_CODE = WEXITSTATUS(status);
  }
  return result;
}

}   // namespace imtools
