// SPDX-License-Identifier: GPL-3.0-or-later
// Who gets the keyboard and mouse: macOS or the host. Knows nothing of SDL or of macOS's state, so the release keys
// work whatever macOS does.
#pragma once

#include <cstdint>
#include <functional>
#include <set>

namespace russet {

// Keys as USB HID usages: page 7, or 12 for the volume keys
struct Input {
  std::function<void(uint32_t page, uint32_t usage, bool down)> key;
  std::function<void(float x, float y, uint32_t buttons)> pointer;  // 0..1 of the display
  std::function<void(float right, float up)> wheel;
  std::function<void(bool captured)> captured;  // to take or give back the host's keyboard and mouse
};

enum Modifier : unsigned { kControl = 1, kShift = 2, kAlt = 4, kSuper = 8 };

struct ReleaseKeys {
  unsigned modifiers = kControl | kAlt;
  uint32_t usage = 0x0a;  // G
};

class Capture {
 public:
  Capture(Input input, ReleaseKeys release, bool swap_command_and_option)
      : input_(std::move(input)), release_(release), swap_(swap_command_and_option) {}

  bool captured() const { return captured_; }
  void set_release_keys(ReleaseKeys keys) { release_ = keys; }

  void take();
  void give_back();

  void key(uint32_t usage, bool down);
  void move(float x, float y);
  // A button is 1 left, 2 right, 4 middle, 8, 16. The press that captures is not macOS's.
  void button(uint32_t button, bool down);
  void wheel(float right, float up);

 private:
  Input input_;
  ReleaseKeys release_;
  const bool swap_;
  bool captured_ = false;
  std::set<uint32_t> held_;     // keys down, as the host has them
  std::set<uint32_t> ignored_;  // and those of them macOS was not told of
  uint32_t buttons_ = 0;        // as macOS has them
  float x_ = 0.5f, y_ = 0.5f;
};

}  // namespace russet
