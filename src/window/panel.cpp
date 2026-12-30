// SPDX-License-Identifier: GPL-3.0-or-later
// Follows x86Sim's tools/launcher/core/src/retail/panel.rs (GPL-3.0-or-later).
#include "window/panel.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <bit>
#include <chrono>
#include <cstring>
#include <ctime>

#include "session/links.hpp"

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace russet {
namespace {

constexpr uint32_t magic(const char (&s)[5]) {
  return static_cast<uint32_t>(s[0]) | static_cast<uint32_t>(s[1]) << 8 | static_cast<uint32_t>(s[2]) << 16 |
         static_cast<uint32_t>(s[3]) << 24;
}

// The frame ring: a page of header, then three frames
constexpr size_t kHeader = 4096;
constexpr uint32_t kSlots = 3;
constexpr size_t kSlotSize = 12, kWidth = 16, kHeight = 20, kSequence = 32, kLatest = 40, kWanted = 48, kRecords = 64;
constexpr uint32_t kMaxSide = 8192;

uint64_t now() {
  timespec t;
  clock_gettime(CLOCK_REALTIME, &t);
  return static_cast<uint64_t>(t.tv_sec) * 1000000000u + static_cast<uint64_t>(t.tv_nsec);
}

template <typename T>
T* at(uint8_t* ring, size_t offset) {
  return reinterpret_cast<T*>(ring + offset);
}

}  // namespace

Panel::Panel(fs::path run_folder, std::function<void()> changed)
    : folder_(std::move(run_folder)), changed_(std::move(changed)), thread_([this] { serve(); }) {}

Panel::~Panel() {
  alive_ = false;
  thread_.join();
  close_ring();
}

void Panel::serve() {
  while (alive_) {
    const int s = connect_to(folder_ / "panel");
    if (s >= 0) {
      {
        const std::lock_guard hold(lock_);
        socket_ = s;
      }
      send({magic("IDCU"), 1, 0, 0, 0});  // the cursor apart from the picture
      keep_watching();
      while (alive_ && read_messages(s)) {}
      const std::lock_guard hold(lock_);
      socket_ = -1;
      close(s);
      place_.shown = false;
      changed_();
    }
    for (int i = 0; i < 5 && alive_; ++i) std::this_thread::sleep_for(50ms);
  }
}

// One message; false when the link has ended
bool Panel::read_messages(int s) {
  pollfd p{s, POLLIN, 0};
  if (poll(&p, 1, 200) == 0) return true;
  uint32_t w[4];
  const auto read_all = [&](void* to, size_t size) { return recv(s, to, size, MSG_WAITALL) == static_cast<ssize_t>(size); };
  if (!read_all(w, sizeof w)) return false;
  if (w[0] == magic("IDFN")) {
    const std::lock_guard hold(lock_);
    return make_ring(w[1], w[2]);
  }
  if (w[0] == magic("IDPW")) {
    on_ = w[1] != 0;
  } else if (w[0] == magic("IDCB")) {
    if (w[1] > 1024 || w[2] > 1024) return false;
    std::vector<uint32_t> pixels(size_t{w[1]} * w[2]);
    if (!read_all(pixels.data(), pixels.size() * 4)) return false;
    const std::lock_guard hold(lock_);
    cursor_ = {w[1], w[2], std::move(pixels)};
    cursor_new_ = true;
  } else if (w[0] == magic("IDCP")) {
    const std::lock_guard hold(lock_);
    place_ = {static_cast<int16_t>(w[1] & 0xffff), static_cast<int16_t>(w[1] >> 16), w[2] & 0xffff, w[2] >> 16,
              w[3] & 0xffff, w[3] >> 16 & 0x7fff, (w[3] >> 31) != 0};
  } else if (w[0] == magic("IDFB")) {
    // Not with a ring; its picture follows it and would be taken for messages.
    return false;
  }
  changed_();
  return true;
}

// iCore asks for one of the size it draws in. Made aside and moved into place: whoever has the old one keeps it whole.
bool Panel::make_ring(uint32_t width, uint32_t height) {
  if (!width || !height || width > kMaxSide || height > kMaxSide) return false;
  const size_t slot = (size_t{width} * height * 4 + 4095) & ~size_t{4095};
  const fs::path file = folder_ / "frames", part = folder_ / ("frames." + std::to_string(getpid()));
  const int fd = open(part.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (fd < 0) return false;
  uint32_t head[11] = {magic("SFBR"), 2, kSlots, static_cast<uint32_t>(slot), width, height, width * 4, 0, 0, 0, kSlots - 1};
  const bool ok = ftruncate(fd, static_cast<off_t>(kHeader + kSlots * slot)) == 0 && pwrite(fd, head, sizeof head, 0) == sizeof head;
  close(fd);
  if (!ok || rename(part.c_str(), file.c_str()) != 0) return false;
  close_ring();
  return open_ring();
}

bool Panel::open_ring() {
  const int fd = open((folder_ / "frames").c_str(), O_RDWR | O_CLOEXEC);
  if (fd < 0) return false;
  struct stat s;
  void* m = fstat(fd, &s) == 0 && s.st_size > static_cast<off_t>(kHeader)
                ? mmap(nullptr, static_cast<size_t>(s.st_size), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)
                : MAP_FAILED;
  close(fd);
  if (m == MAP_FAILED) return false;
  ring_ = static_cast<uint8_t*>(m);
  ring_size_ = static_cast<size_t>(s.st_size);
  seen_ = 0;
  *at<uint64_t>(ring_, kWanted) = now() + 2'000'000'000;
  return true;
}

void Panel::close_ring() {
  if (ring_) munmap(ring_, ring_size_);
  ring_ = nullptr;
}

void Panel::keep_watching() {
  const std::lock_guard hold(lock_);
  if (ring_ || open_ring()) __atomic_store_n(at<uint64_t>(ring_, kWanted), now() + 2'000'000'000, __ATOMIC_RELAXED);
}

bool Panel::take_frame(const std::function<bool(const uint32_t*, uint32_t, uint32_t)>& use) {
  const std::lock_guard hold(lock_);
  if (!ring_) return false;
  const uint64_t sequence = __atomic_load_n(at<uint64_t>(ring_, kSequence), __ATOMIC_ACQUIRE);
  if (sequence == seen_) return false;
  const uint32_t slot = __atomic_load_n(at<uint32_t>(ring_, kLatest), __ATOMIC_ACQUIRE) % kSlots;
  const uint32_t width = *at<uint32_t>(ring_, kWidth), height = *at<uint32_t>(ring_, kHeight);
  const size_t start = kHeader + size_t{slot} * *at<uint32_t>(ring_, kSlotSize);
  if (width > kMaxSide || height > kMaxSide || start + size_t{width} * height * 4 > ring_size_) return false;
  const uint64_t record = __atomic_load_n(at<uint64_t>(ring_, kRecords + 32 * slot), __ATOMIC_ACQUIRE);
  if (!use(at<const uint32_t>(ring_, start), width, height)) return false;
  // Written over meanwhile, by a writer two frames ahead: the next call gets the newer one.
  if (record && __atomic_load_n(at<uint64_t>(ring_, kRecords + 32 * slot), __ATOMIC_ACQUIRE) == record) seen_ = sequence;
  return true;
}

bool Panel::take_cursor(CursorPicture& picture) {
  const std::lock_guard hold(lock_);
  if (!cursor_new_) return false;
  picture = cursor_;
  cursor_new_ = false;
  return true;
}

CursorPlace Panel::cursor_place() {
  const std::lock_guard hold(lock_);
  return place_;
}

void Panel::send(const uint32_t (&words)[5]) {
  const std::lock_guard hold(lock_);
  if (socket_ < 0) return;
  // A record is taken whole or not at all, unless the buffer has less room left than it: then the link is of no use.
  const ssize_t n = ::send(socket_, words, sizeof words, MSG_DONTWAIT | MSG_NOSIGNAL);
  if (n > 0 && n < static_cast<ssize_t>(sizeof words)) shutdown(socket_, SHUT_RDWR);
}

void Panel::key(uint32_t page, uint32_t usage, bool down) { send({magic("IDKY"), page, usage, down, 0}); }

void Panel::pointer(float x, float y, uint32_t buttons) {
  send({magic("IDPT"), buttons, 1 /* absolute */, std::bit_cast<uint32_t>(x), std::bit_cast<uint32_t>(y)});
}

void Panel::wheel(float right, float up) {
  constexpr float kNotch = 3;  // in the wheel's units, as iDroid's app sends a notch
  send({magic("IDCR"), std::bit_cast<uint32_t>(up * kNotch), std::bit_cast<uint32_t>(right * kNotch), 0 /* a wheel */, 0});
}

}  // namespace russet
