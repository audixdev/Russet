// SPDX-License-Identifier: GPL-3.0-or-later
// publish_network and serve_battery follow x86Sim's tools/launcher/core/src/retail/{net,run}.rs (GPL-3.0-or-later).
#include "session/links.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "install/files.hpp"

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace russet {
namespace {

// Waits, but not past the end of the session
void rest(std::chrono::milliseconds time, const std::atomic<bool>& alive) {
  for (; time > 0ms && alive; time -= 100ms) std::this_thread::sleep_for(100ms);
}

template <typename Use>
int at_address(const fs::path& path, Use use) {
  // By the folder's descriptor: an address holds 107 characters
  const int folder = open(path.parent_path().c_str(), O_PATH | O_DIRECTORY | O_CLOEXEC);
  if (folder < 0) return -1;
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  const int n = std::snprintf(a.sun_path, sizeof a.sun_path, "/proc/self/fd/%d/%s", folder, path.filename().c_str());
  const int s = n < static_cast<int>(sizeof a.sun_path) ? socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0) : -1;
  const bool ok = s >= 0 && use(s, reinterpret_cast<sockaddr*>(&a), sizeof a);
  close(folder);
  if (ok) return s;
  if (s >= 0) close(s);
  return -1;
}

bool write_all(int fd, const void* data, size_t size) {
  for (auto p = static_cast<const char*>(data); size;) {
    const ssize_t n = send(fd, p, size, MSG_NOSIGNAL);
    if (n <= 0) return false;
    p += n;
    size -= static_cast<size_t>(n);
  }
  return true;
}

// Both ways until both sides have ended their part
void relay(int a, int b) {
  bool a_open = true, b_open = true;
  std::array<char, 16384> buffer;
  const auto move = [&](int from, int to, bool& open) {
    const ssize_t n = recv(from, buffer.data(), buffer.size(), 0);
    if (n > 0 && write_all(to, buffer.data(), static_cast<size_t>(n))) return;
    open = false;
    shutdown(to, SHUT_WR);
  };
  while (b_open) {  // macOS's side decides: its program may still have output when the input has ended
    pollfd p[2] = {{a_open ? a : -1, POLLIN, 0}, {b, POLLIN, 0}};
    if (poll(p, 2, -1) < 0 && errno != EINTR) break;
    if (a_open && p[0].revents) move(a, b, a_open);
    if (p[1].revents) move(b, a, b_open);
  }
  close(a);
  close(b);
}

struct Address {
  in_addr address, mask, gateway;
  uint32_t index;
};

in_addr gateway_of(const std::string& interface) {
  std::ifstream routes("/proc/net/route");
  for (std::string line; std::getline(routes, line);) {
    std::istringstream in(line);
    std::string name, to, gateway, flags, uses, count, metric, mask;
    in >> name >> to >> gateway >> flags >> count >> uses >> metric >> mask;
    if (name == interface && to == "00000000" && mask == "00000000")
      return {static_cast<in_addr_t>(std::stoul(gateway, nullptr, 16))};
  }
  return {};
}

std::optional<Address> host_address() {
  // The address its default route leaves from; connecting a UDP socket sends nothing
  const int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (s < 0) return {};
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(9);
  inet_pton(AF_INET, "192.0.2.1", &a.sin_addr);
  socklen_t size = sizeof a;
  const bool ok = connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0 &&
                  getsockname(s, reinterpret_cast<sockaddr*>(&a), &size) == 0 && a.sin_addr.s_addr != 0;
  close(s);
  ifaddrs* list = nullptr;
  if (!ok || getifaddrs(&list) != 0) return {};
  std::optional<Address> found;
  for (const ifaddrs* i = list; i && !found; i = i->ifa_next) {
    if (!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET) continue;
    const auto& own = reinterpret_cast<const sockaddr_in*>(i->ifa_addr)->sin_addr;
    if (own.s_addr != a.sin_addr.s_addr) continue;
    found = Address{own, reinterpret_cast<const sockaddr_in*>(i->ifa_netmask)->sin_addr, gateway_of(i->ifa_name),
                    if_nametoindex(i->ifa_name)};
  }
  freeifaddrs(list);
  return found;
}

std::string name_servers(const char* file) {
  std::ifstream in(file);
  std::string out;
  for (std::string line; std::getline(in, line);) {
    std::istringstream words(line);
    std::string key, server;
    words >> key >> server;
    in_addr v4;
    in6_addr v6;
    // One of this computer's own (127.0.0.1) too: iCore asks it from the host's network.
    if (key == "nameserver" && (inet_pton(AF_INET, server.c_str(), &v4) == 1 || inet_pton(AF_INET6, server.c_str(), &v6) == 1))
      out += server + "\n";
  }
  return out;
}

void put32(std::string& out, uint32_t v) { out.append(reinterpret_cast<const char*>(&v), 4); }

}  // namespace

int listen_at(const fs::path& path) {
  unlink(path.c_str());
  return at_address(path, [](int s, const sockaddr* a, socklen_t n) { return bind(s, a, n) == 0 && listen(s, 8) == 0; });
}

int connect_to(const fs::path& path) {
  return at_address(path, [](int s, const sockaddr* a, socklen_t n) { return connect(s, a, n) == 0; });
}

void publish_network(const fs::path& machine, const std::atomic<bool>& alive) {
  // iCore takes the files for current while this is locked.
  const int lock = open((machine / "network-dns.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
  struct flock whole{};
  whole.l_type = F_WRLCK;
  whole.l_whence = SEEK_SET;
  if (lock < 0 || fcntl(lock, F_SETLK, &whole) != 0) {
    std::fprintf(stderr, "russet-session: macOS has no network: %s\n", std::strerror(errno));
    if (lock >= 0) close(lock);
    return;
  }
  std::string last_v4 = "-", last_dns = "-";
  while (alive) {
    std::string v4, dns;
    if (const auto a = host_address()) {
      put32(v4, a->address.s_addr);
      put32(v4, a->mask.s_addr);
      put32(v4, a->gateway.s_addr);
      // The default route, over Ethernet, of known cost; then the interface's number
      put32(v4, htonl(1 | 4 | 16 | 32 | (a->index & 0xffffff) << 8));
      dns = name_servers("/etc/resolv.conf");
    }
    try {
      if (dns != last_dns) write_file(machine / "network-dns", dns);
      if (v4 != last_v4) write_file(machine / "network-v4", v4);
      last_dns = dns;
      last_v4 = v4;
    } catch (const std::exception& e) {
      std::fprintf(stderr, "russet-session: the network's files: %s\n", e.what());
    }
    rest(5s, alive);
  }
  close(lock);
}

void serve_battery(const fs::path& socket, const std::atomic<bool>& alive) {
  std::string record = "IDBT";
  // Percent, status (full), plugged (mains), present, 0.1 °C, mV, mA, mAh left and cycles (not known)
  for (const int v : {100, 5, 1, 1, 250, 4300, 0, -1, -1}) put32(record, static_cast<uint32_t>(v));
  while (alive) {
    const int s = connect_to(socket);
    if (s >= 0) {
      if (write_all(s, record.data(), record.size()))
        while (alive) {  // held open: iCore ends it
          pollfd p{s, POLLIN, 0};
          char ignored[64];
          if (poll(&p, 1, 500) > 0 && recv(s, ignored, sizeof ignored, 0) <= 0) break;
        }
      close(s);
    }
    rest(500ms, alive);
  }
}

void forward(const fs::path& socket, const fs::path& guest, const std::atomic<bool>& alive) {
  const int l = listen_at(socket);
  if (l < 0) {
    std::fprintf(stderr, "russet-session: %s: %s\n", socket.c_str(), std::strerror(errno));
    return;
  }
  while (alive) {
    pollfd p{l, POLLIN, 0};
    if (poll(&p, 1, 500) <= 0) continue;
    const int from = accept4(l, nullptr, nullptr, SOCK_CLOEXEC);
    const int to = from >= 0 ? connect_to(guest) : -1;
    if (to >= 0) std::thread(relay, from, to).detach();
    else if (from >= 0) close(from);
  }
  close(l);
  unlink(socket.c_str());
}

}  // namespace russet
