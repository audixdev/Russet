// SPDX-License-Identifier: GPL-3.0-or-later
#include "window/capture.hpp"

#include <cstdio>
#include <string>
#include <utility>

#include "check.hpp"

using namespace russet;

namespace {

constexpr uint32_t kG = 0x0a, kA = 0x04, kCtrl = 0xe0, kLeftAlt = 0xe2, kMeta = 0xe3, kRightAlt = 0xe6;

struct Host {
  std::string said;
  Capture capture;
  explicit Host(ReleaseKeys keys = {}, bool swap = false)
      : capture({[this](uint32_t page, uint32_t usage, bool down) {
                   char b[32];
                   std::snprintf(b, sizeof b, "%s%u:%x ", down ? "+" : "-", page, usage);
                   said += b;
                 },
                 [this](float, float, uint32_t buttons) { said += "p" + std::to_string(buttons) + " "; },
                 [this](float, float) { said += "w "; }, [this](bool on) { said += on ? "take " : "back "; }},
                keys, swap) {}
  std::string take() { return std::exchange(said, ""); }
};

}  // namespace

int main() {
  {
    Host h;
    h.capture.key(kA, true);
    h.capture.key(kA, false);
    h.capture.move(0.5f, 0.5f);
    h.capture.wheel(0, 1);
    CHECK(h.take() == "");  // the host's until captured
    h.capture.button(1, true);
    h.capture.button(1, false);
    CHECK(h.take() == "take ");  // that click is not macOS's
    h.capture.button(1, true);
    h.capture.button(1, false);
    h.capture.key(kA, true);
    h.capture.key(kA, true);
    h.capture.key(kA, false);
    CHECK(h.take() == "p1 p0 +7:4 -7:4 ");

    // The release keys: macOS hears that all keys and buttons went up, and nothing of G
    h.capture.button(1, true);
    h.capture.key(kCtrl, true);
    h.capture.key(kLeftAlt, true);
    h.take();
    h.capture.key(kG, true);
    CHECK(h.take() == "-7:e0 -7:e2 p0 back ");
    CHECK(!h.capture.captured());
    h.capture.key(kG, false);
    h.capture.key(kLeftAlt, false);
    h.capture.key(kCtrl, false);
    h.capture.button(1, false);
    CHECK(h.take() == "");
    h.capture.button(1, true);
    CHECK(h.take() == "take ");
  }
  {
    // A key held while capturing is not macOS's, down or up
    Host h;
    h.capture.key(kA, true);
    h.capture.take();
    h.capture.key(kA, false);
    CHECK(h.take() == "take ");
    // G alone, or with one of the two, is macOS's
    h.capture.key(kG, true);
    h.capture.key(kG, false);
    h.capture.key(kCtrl, true);
    h.capture.key(kG, true);
    CHECK(h.capture.captured());
    h.capture.give_back();
    CHECK(h.take() == "+7:a -7:a +7:e0 +7:a -7:a -7:e0 back ");
  }
  {
    // The right Alt counts, and other keys can be chosen
    Host h;
    h.capture.take();
    h.capture.key(kRightAlt, true);
    h.capture.key(kCtrl, true);
    h.capture.key(kG, true);
    CHECK(!h.capture.captured());
    Host other({kSuper, kA});
    other.capture.take();
    other.capture.key(kMeta, true);
    other.capture.key(kA, true);
    CHECK(!other.capture.captured());
  }
  {
    Host h({}, true);
    h.capture.take();
    h.capture.key(kLeftAlt, true);
    h.capture.key(kLeftAlt, false);
    h.capture.key(kMeta, true);
    h.capture.key(0x80, true);
    CHECK(h.take() == "take +7:e3 -7:e3 +7:e2 +12:e9 ");
    // Swapped or not, the release keys are the host's
    h.capture.key(kMeta, false);
    h.capture.key(kCtrl, true);
    h.capture.key(kLeftAlt, true);
    h.capture.key(kG, true);
    CHECK(!h.capture.captured());
  }
  return check::result();
}
