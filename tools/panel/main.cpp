// SPDX-License-Identifier: GPL-3.0-or-later
// russet-panel: a running macOS's screen, keyboard and mouse by command, for tests and for finding faults.
//   russet-panel MACHINE COMMAND...
//     shot FILE.png      the screen, with the cursor
//     wait SECONDS       lets macOS go on
//     move X Y           the pointer, in the display's pixels
//     click X Y | double X Y | right X Y
//     drag X Y X Y
//     wheel NOTCHES      up; negative: down
//     type TEXT          on a US keyboard
//     key NAME           such as Return, or Left_GUI+Q (_ for a space)
#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

#include "window/panel.hpp"

using namespace russet;

namespace {

struct Size {
  uint32_t width = 0, height = 0;
};

void hold(Panel& panel, double seconds) {
  for (; seconds > 0; seconds -= 0.5) {
    panel.keep_watching();
    SDL_Delay(static_cast<Uint32>(std::min(seconds, 0.5) * 1000));
  }
}

std::vector<uint32_t> frame(Panel& panel, Size& size, double seconds) {
  std::vector<uint32_t> pixels;
  for (int i = 0; i < seconds * 10 && pixels.empty(); ++i) {
    panel.take_frame([&](const uint32_t* p, uint32_t w, uint32_t h) {
      pixels.assign(p, p + size_t{w} * h);
      size = {w, h};
      return true;
    });
    if (pixels.empty()) hold(panel, 0.1);
  }
  if (pixels.empty()) throw std::runtime_error("macOS shows no picture");
  return pixels;
}

void press(Panel& panel, SDL_Scancode code, bool shift) {
  if (shift) panel.key(7, SDL_SCANCODE_LSHIFT, true);
  panel.key(7, code, true);
  SDL_Delay(25);
  panel.key(7, code, false);
  if (shift) panel.key(7, SDL_SCANCODE_LSHIFT, false);
  SDL_Delay(25);
}

void type(Panel& panel, const std::string& text) {
  static const std::string plain = "abcdefghijklmnopqrstuvwxyz1234567890\n\x1b\b\t -=[]\\\x01;'`,./";
  static const std::string shifted = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\x02\x02\x02\x02\x02_+{}|\x02:\"~<>?";
  for (const char c : text) {
    size_t i = plain.find(c);
    const bool shift = i == std::string::npos;
    if (shift) i = shifted.find(c);
    if (i == std::string::npos) throw std::runtime_error(std::string("no key for ") + c);
    press(panel, static_cast<SDL_Scancode>(SDL_SCANCODE_A + i), shift);
  }
}

void chord(Panel& panel, std::string names) {
  std::vector<SDL_Scancode> codes;
  for (size_t at = 0; at != std::string::npos;) {
    const size_t end = names.find('+', at);
    std::string name = names.substr(at, end - at);
    for (char& c : name)
      if (c == '_') c = ' ';
    const SDL_Scancode code = SDL_GetScancodeFromName(name.c_str());
    if (code == SDL_SCANCODE_UNKNOWN) throw std::runtime_error("no key is named " + name);
    codes.push_back(code);
    at = end == std::string::npos ? end : end + 1;
  }
  for (const auto c : codes) {
    panel.key(7, c, true);
    SDL_Delay(30);
  }
  for (auto c = codes.rbegin(); c != codes.rend(); ++c) {
    panel.key(7, *c, false);
    SDL_Delay(30);
  }
}

}  // namespace

int main(int argc, char** argv) try {
  if (argc < 3) throw std::runtime_error("usage: russet-panel MACHINE COMMAND... (see tools/panel/main.cpp)");
  Panel panel(std::filesystem::path(argv[1]) / "run", [] {});
  for (int i = 0; !panel.connected(); ++i) {
    if (i == 50) throw std::runtime_error("no macOS with a display runs in this machine");
    SDL_Delay(100);
  }
  int i = 2;
  const auto next = [&]() -> std::string {
    if (i >= argc) throw std::runtime_error("a word is missing");
    return argv[i++];
  };
  const auto number = [&] { return std::strtof(next().c_str(), nullptr); };
  Size size;
  const auto point = [&](uint32_t buttons, float x, float y) {
    if (!size.width) frame(panel, size, 10);
    panel.pointer(x / static_cast<float>(size.width), y / static_cast<float>(size.height), buttons);
    SDL_Delay(40);
  };
  while (i < argc) {
    const std::string c = next();
    if (c == "shot") {
      auto pixels = frame(panel, size, 10);
      SDL_Surface* s = SDL_CreateSurfaceFrom(static_cast<int>(size.width), static_cast<int>(size.height), SDL_PIXELFORMAT_XRGB8888,
                                             pixels.data(), static_cast<int>(size.width * 4));
      CursorPicture cursor;
      const CursorPlace at = panel.cursor_place();
      if (panel.take_cursor(cursor) && at.shown) {
        SDL_Surface* k = SDL_CreateSurfaceFrom(static_cast<int>(cursor.width), static_cast<int>(cursor.height), SDL_PIXELFORMAT_RGBA32,
                                               cursor.pixels.data(), static_cast<int>(cursor.width * 4));
        const SDL_Rect to{at.x, at.y, static_cast<int>(at.width), static_cast<int>(at.height)};
        SDL_BlitSurfaceScaled(k, nullptr, s, &to, SDL_SCALEMODE_LINEAR);
        SDL_DestroySurface(k);
      }
      const std::string file = next();
      if (!SDL_SavePNG(s, file.c_str())) throw std::runtime_error(SDL_GetError());
      SDL_DestroySurface(s);
      std::printf("%s: %ux%u\n", file.c_str(), size.width, size.height);
    } else if (c == "wait") {
      hold(panel, number());
    } else if (c == "move") {
      const float x = number(), y = number();
      point(0, x, y);
    } else if (c == "click" || c == "double" || c == "right") {
      const float x = number(), y = number();
      point(0, x, y);
      for (int n = 0; n < (c == "double" ? 2 : 1); ++n) {
        point(c == "right" ? 2 : 1, x, y);
        point(0, x, y);
      }
    } else if (c == "drag") {
      const float x = number(), y = number(), to_x = number(), to_y = number();
      point(0, x, y);
      for (int n = 0; n <= 20; ++n) point(1, x + (to_x - x) * static_cast<float>(n) / 20, y + (to_y - y) * static_cast<float>(n) / 20);
      point(0, to_x, to_y);
    } else if (c == "wheel") {
      panel.wheel(0, number());
      SDL_Delay(40);
    } else if (c == "type") {
      type(panel, next());
    } else if (c == "key") {
      chord(panel, next());
    } else {
      throw std::runtime_error("unknown command " + c);
    }
  }
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "russet-panel: %s\n", e.what());
  return 1;
}
