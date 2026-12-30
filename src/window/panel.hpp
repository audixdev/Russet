// SPDX-License-Identifier: GPL-3.0-or-later
// The other end of macOS's display, keyboard and mouse: iCore's panel link (icore/hostlink.h) and its frame ring.
// Nothing here waits for macOS: were it to freeze, a window using this would go on working.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace russet {

struct CursorPicture {
  uint32_t width = 0, height = 0;
  std::vector<uint32_t> pixels;  // bytes R, G, B, A
};

struct CursorPlace {
  int x = 0, y = 0;                       // its top left, in the display's pixels
  uint32_t width = 0, height = 0;         // as drawn there
  uint32_t panel_width = 0, panel_height = 0;
  bool shown = false;
};

class Panel {
 public:
  // `changed` is called, on another thread, when there may be a new frame, cursor or state.
  Panel(std::filesystem::path run_folder, std::function<void()> changed);
  ~Panel();
  Panel(const Panel&) = delete;
  Panel& operator=(const Panel&) = delete;

  bool connected() const { return socket_ >= 0; }
  bool display_on() const { return on_; }

  // Calls `use(pixels, width, height)` with the newest frame if it is not the one of the last call; pixels are
  // 0xffRRGGBB, without space between rows. `use` returns whether it could; false offers the frame again.
  bool take_frame(const std::function<bool(const uint32_t*, uint32_t, uint32_t)>& use);
  bool take_cursor(CursorPicture& picture);  // whether it changed since the last call
  CursorPlace cursor_place();
  // To be called at least once a second: macOS draws for nobody otherwise.
  void keep_watching();

  // Input. A record that does not fit into the link's buffer is left out.
  void key(uint32_t page, uint32_t usage, bool down);
  void pointer(float x, float y, uint32_t buttons);  // 0..1 of the display; buttons: 1 left, 2 right, 4 middle, 8, 16
  void wheel(float right, float up);                 // in notches

 private:
  void serve();
  bool read_messages(int socket);
  bool make_ring(uint32_t width, uint32_t height);
  bool open_ring();
  void close_ring();
  void send(const uint32_t (&words)[5]);

  const std::filesystem::path folder_;
  const std::function<void()> changed_;
  std::atomic<bool> alive_ = true, on_ = true;
  std::atomic<int> socket_ = -1;
  std::mutex lock_;  // of everything below, and of sending
  uint8_t* ring_ = nullptr;
  size_t ring_size_ = 0;
  uint64_t seen_ = 0;
  CursorPicture cursor_;
  bool cursor_new_ = false;
  CursorPlace place_;
  std::thread thread_;
};

}  // namespace russet
