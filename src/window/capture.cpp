// SPDX-License-Identifier: GPL-3.0-or-later
#include "window/capture.hpp"

#include <algorithm>
#include <utility>

namespace russet {
namespace {

constexpr uint32_t kFirstModifier = 0xe0;  // left control, shift, alt, super, then the right ones

unsigned modifiers(const std::set<uint32_t>& held) {
  unsigned m = 0;
  for (const uint32_t u : held)
    if (u >= kFirstModifier && u < kFirstModifier + 8) m |= 1u << ((u - kFirstModifier) % 4);
  return m;
}

// The volume keys: an Apple keyboard has them on another page
std::pair<uint32_t, uint32_t> for_mac(uint32_t usage, bool swap) {
  switch (usage) {
    case 0x7f: return {12, 0xe2};
    case 0x80: return {12, 0xe9};
    case 0x81: return {12, 0xea};
    case 0xe2: return {7, swap ? 0xe3u : 0xe2u};
    case 0xe3: return {7, swap ? 0xe2u : 0xe3u};
    case 0xe6: return {7, swap ? 0xe7u : 0xe6u};
    case 0xe7: return {7, swap ? 0xe6u : 0xe7u};
    default: return {7, usage};
  }
}

}  // namespace

void Capture::take() {
  if (captured_) return;
  captured_ = true;
  ignored_ = held_;
  input_.captured(true);
}

void Capture::give_back() {
  if (!captured_) return;
  captured_ = false;
  for (const uint32_t usage : held_) {
    if (ignored_.contains(usage)) continue;
    const auto [page, code] = for_mac(usage, swap_);
    input_.key(page, code, false);
  }
  ignored_ = held_;
  if (buttons_) input_.pointer(x_, y_, buttons_ = 0);
  input_.captured(false);
}

void Capture::key(uint32_t usage, bool down) {
  if (down == held_.contains(usage)) return;
  if (down && captured_ && usage == release_.usage && (modifiers(held_) & release_.modifiers) == release_.modifiers) {
    held_.insert(usage);
    ignored_.insert(usage);
    give_back();
    return;
  }
  if (down) held_.insert(usage);
  else held_.erase(usage);
  const bool ignored = down ? !captured_ : ignored_.contains(usage) || !captured_;
  if (down && ignored) ignored_.insert(usage);
  if (!down) ignored_.erase(usage);
  if (ignored) return;
  const auto [page, code] = for_mac(usage, swap_);
  input_.key(page, code, down);
}

void Capture::move(float x, float y) {
  if (!captured_) return;
  x_ = std::clamp(x, 0.0f, 1.0f);
  y_ = std::clamp(y, 0.0f, 1.0f);
  input_.pointer(x_, y_, buttons_);
}

void Capture::button(uint32_t button, bool down) {
  if (!captured_) {
    if (down) take();
    return;
  }
  const uint32_t now = down ? buttons_ | button : buttons_ & ~button;
  if (now != buttons_) input_.pointer(x_, y_, buttons_ = now);
}

void Capture::wheel(float right, float up) {
  if (captured_) input_.wheel(right, up);
}

}  // namespace russet
