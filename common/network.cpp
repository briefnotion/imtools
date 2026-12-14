#include "network.h"

#include <cerrno>
#include <cstring>

#include <arpa/inet.h>
#include <curl/curl.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "command.h"

namespace imtools
{

namespace
{

const size_t MAX_BODY = 1u << 20;
const char *PROBE_ADDRESS = "1.1.1.1";           // a connection is made (and closed) at port 443; nothing is sent
const int PROBE_PORT = 443;

size_t collect(char *Data, size_t Size, size_t Count, void *User)
{
  std::string *body = static_cast<std::string *>(User);
  if (body->size() + Size * Count > MAX_BODY)
  {
    return 0;                                     // (too big: curl stops with an error)
  }
  body->append(Data, Size * Count);
  return Size * Count;
}

int progress(void *User, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
  const std::atomic<bool> *cancel = static_cast<const std::atomic<bool> *>(User);
  return (cancel != nullptr && cancel->load()) ? 1 : 0;
}

class REAL : public NETWORK
{
 public:
  REAL(std::string Agent, const std::atomic<bool> *Cancel) : AGENT(std::move(Agent)), CANCEL(Cancel)
  {
    static const bool once = (curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK);
    (void)once;
  }

  bool reachable() override
  {
    const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0)
    {
      return false;
    }
    sockaddr_in address;
    std::memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(PROBE_PORT);
    ::inet_pton(AF_INET, PROBE_ADDRESS, &address.sin_addr);
    bool connected = false;
    if (::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0)
    {
      connected = true;
    }
    else if (errno == EINPROGRESS)
    {
      pollfd wait = {fd, POLLOUT, 0};
      int error = 0;
      socklen_t length = sizeof(error);
      connected = (::poll(&wait, 1, 2000) == 1 && ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && error == 0);
    }
    ::close(fd);
    return connected;
  }

  HTTP_RESULT get(const std::string &Url, const std::string &Accept) override
  {
    HTTP_RESULT result;
    CURL *handle = curl_easy_init();
    if (handle == nullptr)
    {
      result.error = "could not start";
      return result;
    }
    curl_slist *headers = nullptr;
    if (Accept.empty() == false)
    {
      headers = curl_slist_append(headers, ("Accept: " + Accept).c_str());
    }
    curl_easy_setopt(handle, CURLOPT_URL, Url.c_str());
    curl_easy_setopt(handle, CURLOPT_USERAGENT, AGENT.c_str());
    curl_easy_setopt(handle, CURLOPT_HTTPHEADER, headers);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(handle, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(handle, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
    curl_easy_setopt(handle, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
    curl_easy_setopt(handle, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
#endif
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_MAXREDIRS, 3L);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(handle, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &result.body);
    curl_easy_setopt(handle, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(handle, CURLOPT_XFERINFOFUNCTION, progress);
    curl_easy_setopt(handle, CURLOPT_XFERINFODATA, const_cast<std::atomic<bool> *>(CANCEL));
    const CURLcode code = curl_easy_perform(handle);
    long status = 0;
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status);
    result.status = (int)status;
    result.ok = (code == CURLE_OK && status >= 200 && status < 300);
    if (code != CURLE_OK)
    {
      result.error = curl_easy_strerror(code);
    }
    else if (result.ok == false)
    {
      result.error = "HTTP " + std::to_string(status);
    }
    curl_slist_free_all(headers);
    curl_easy_cleanup(handle);
    return result;
  }

 private:
  std::string AGENT;
  const std::atomic<bool> *CANCEL;
};

class THROUGH_PROGRAM : public NETWORK
{
 public:
  THROUGH_PROGRAM(std::string Program, const std::atomic<bool> *Cancel) : PROGRAM(std::move(Program)), CANCEL(Cancel) {}

  bool reachable() override { return run_command({PROGRAM, "probe://internet"}, 5000, CANCEL).ok(); }

  HTTP_RESULT get(const std::string &Url, const std::string &) override
  {
    const COMMAND_RESULT run = run_command({PROGRAM, Url}, 15000, CANCEL);
    HTTP_RESULT result;
    result.ok = run.ok();
    result.status = run.ok() ? 200 : (run.EXIT_CODE == 4 ? 404 : 0);
    result.body = run.OUT;
    if (run.ok() == false)
    {
      result.error = run.EXIT_CODE == 4 ? "HTTP 404" : run.problem();
    }
    return result;
  }

 private:
  std::string PROGRAM;
  const std::atomic<bool> *CANCEL;
};

}   // namespace

std::unique_ptr<NETWORK> make_network(const std::string &User_agent, const std::atomic<bool> *Cancel)
{
  return std::make_unique<REAL>(User_agent, Cancel);
}

std::unique_ptr<NETWORK> make_network_through_program(const std::string &Program, const std::atomic<bool> *Cancel)
{
  return std::make_unique<THROUGH_PROGRAM>(Program, Cancel);
}

}   // namespace imtools
