// SPDX-License-Identifier: GPL-3.0-or-later
// russet-window: macOS's screen, full screen, with its keyboard, mouse and sound. Apart from macOS and iCore, and never
// waiting for them: the release keys work when macOS is frozen. russet-session starts it, and reads its output: "close"
// asks for macOS to be shut down, "kill" for it to be ended at once, and "here" is a sign of life.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "session/links.hpp"
#include "session/starting.hpp"
#include "version.h"
#include "window/capture.hpp"
#include "window/panel.hpp"

namespace fs = std::filesystem;
using namespace russet;

namespace {

constexpr unsigned char kIcon[] = {
#embed "icon-256.png"
};

struct Options {
  fs::path machine;
  std::string release = "Ctrl+Alt+G";
  bool swap = false, windowed = false, sound = true;
};

int usage() {
  std::fputs(
      "usage: russet-window --machine FOLDER [--release-key KEYS] [--swap-command-option] [--no-sound] [--windowed]\n"
      "\n"
      "Shows the macOS that runs in the machine's FOLDER, and gives it the keyboard and mouse. KEYS (Ctrl+Alt+G) give\n"
      "them back; a click in the window gives them to macOS again.\n",
      stderr);
  return 2;
}

// "Ctrl+Alt+G": any of Ctrl, Shift, Alt and Meta, at least one, and a key by SDL's name for it
struct KeyChoice {
  unsigned modifiers = 0;
  SDL_Keycode key = SDLK_UNKNOWN;
};

std::optional<KeyChoice> parse_keys(const std::string& text) {
  KeyChoice out;
  for (size_t at = 0; at <= text.size();) {
    const size_t plus = std::min(text.find('+', at), text.size());
    const std::string word = text.substr(at, plus - at);
    at = plus + 1;
    const auto is = [&](const char* name) { return SDL_strcasecmp(word.c_str(), name) == 0; };
    if (is("Ctrl") || is("Control")) out.modifiers |= kControl;
    else if (is("Shift")) out.modifiers |= kShift;
    else if (is("Alt")) out.modifiers |= kAlt;
    else if (is("Meta") || is("Super")) out.modifiers |= kSuper;
    else if (out.key == SDLK_UNKNOWN) {
      out.key = SDL_GetKeyFromName(word.c_str());
      if (out.key == SDLK_UNKNOWN) return {};
    } else return {};
  }
  if (!out.modifiers || out.key == SDLK_UNKNOWN) return {};
  return out;
}

// The key's place on the keyboard as it is laid out now; SDL's scancodes are HID usages.
ReleaseKeys on_this_keyboard(const KeyChoice& k) {
  return {k.modifiers, static_cast<uint32_t>(SDL_GetScancodeFromKey(k.key, nullptr))};
}

// macOS's sound: 'IDAU', rate, channels and bits per sample, then samples
class Sound {
 public:
  explicit Sound(fs::path socket) : socket_(std::move(socket)), thread_([this] { serve(); }) {}
  ~Sound() {
    alive_ = false;
    thread_.join();
  }

 private:
  void serve() {
    while (alive_) {
      const int s = connect_to(socket_);
      if (s >= 0) {
        play(s);
        close(s);
      }
      for (int i = 0; i < 5 && alive_; ++i) SDL_Delay(100);
    }
  }

  // Between 1 and `size` bytes, or 0 at the end
  size_t receive(int s, void* to, size_t size) {
    while (alive_) {
      pollfd p{s, POLLIN, 0};
      if (poll(&p, 1, 200) <= 0) continue;
      const ssize_t n = recv(s, to, size, 0);
      return n > 0 ? static_cast<size_t>(n) : 0;
    }
    return 0;
  }

  void play(int s) {
    uint32_t head[4];
    for (size_t have = 0; have < sizeof head;) {
      const size_t n = receive(s, reinterpret_cast<char*>(head) + have, sizeof head - have);
      if (!n) return;
      have += n;
    }
    if (std::memcmp(head, "IDAU", 4) != 0 || head[1] < 8000 || head[1] > 192000 || head[2] < 1 || head[2] > 8 ||
        (head[3] != 16 && head[3] != 32))
      return;
    const SDL_AudioSpec spec{head[3] == 16 ? SDL_AUDIO_S16LE : SDL_AUDIO_F32LE, static_cast<int>(head[2]), static_cast<int>(head[1])};
    SDL_AudioStream* out = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (out) SDL_ResumeAudioStreamDevice(out);
    else SDL_Log("no sound: %s", SDL_GetError());
    const size_t frame = size_t{head[2]} * head[3] / 8;
    const int late = static_cast<int>(frame * head[1] / 4);  // a quarter of a second
    std::vector<char> held(1 << 16);
    size_t have = 0;
    // Without a sound device the samples are read and dropped, so that macOS does not wait.
    while (const size_t n = receive(s, held.data() + have, held.size() - have)) {
      have += n;
      const size_t whole = have / frame * frame;
      if (out) {
        if (SDL_GetAudioStreamQueued(out) > late) SDL_ClearAudioStream(out);
        SDL_PutAudioStreamData(out, held.data(), static_cast<int>(whole));
      }
      std::memmove(held.data(), held.data() + whole, have - whole);
      have -= whole;
    }
    if (out) SDL_DestroyAudioStream(out);
  }

  const fs::path socket_;
  std::atomic<bool> alive_ = true;
  std::thread thread_;
};

class Window {
 public:
  explicit Window(const Options& o)
      : options_(o), keys_(*parse_keys(o.release)),
        capture_({[this](uint32_t page, uint32_t usage, bool down) { panel_->key(page, usage, down); },
                  [this](float x, float y, uint32_t buttons) { panel_->pointer(x, y, buttons); },
                  [this](float right, float up) { panel_->wheel(right, up); }, [this](bool on) { captured(on); }},
                 {}, o.swap) {}

  ~Window() {
    sound_.reset();
    panel_.reset();
    if (picture_) SDL_DestroyTexture(picture_);
    if (cursor_) SDL_DestroyTexture(cursor_);
    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
  }

  bool open() {
    const SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY | (options_.windowed ? SDL_WINDOW_RESIZABLE : SDL_WINDOW_FULLSCREEN);
    window_ = SDL_CreateWindow("Russet", 1280, 800, flags);
    if (!window_ || !(renderer_ = SDL_CreateRenderer(window_, nullptr))) return false;
    // As the launcher does: without it, a desktop that has no desktop file of Russet's shows Wayland's own icon.
    if (SDL_Surface* icon = SDL_LoadPNG_IO(SDL_IOFromConstMem(kIcon, sizeof kIcon), true)) {
      SDL_SetWindowIcon(window_, icon);
      SDL_DestroySurface(icon);
    }
    // Drawn when macOS has a new picture; on Wayland the desktop keeps pictures whole. Waiting for the screen could
    // hold the release keys up while the window is covered.
    SDL_SetRenderVSync(renderer_, 0);
    changed_ = SDL_RegisterEvents(1);
    capture_.set_release_keys(on_this_keyboard(keys_));
    const fs::path run = options_.machine / "run";
    panel_ = std::make_unique<Panel>(run, [this] {
      if (told_.exchange(true)) return;
      SDL_Event e{};
      e.type = changed_;
      SDL_PushEvent(&e);
    });
    if (options_.sound && SDL_InitSubSystem(SDL_INIT_AUDIO)) sound_ = std::make_unique<Sound>(run / "audio");
    return true;
  }

  int loop() {
    Uint64 watched = 0;
    for (;;) {
      SDL_Event e;
      if (SDL_WaitEventTimeout(&e, 250)) {
        do {
          if (e.type == SDL_EVENT_TERMINATING) return 0;
          handle(e);
        } while (SDL_PollEvent(&e));
      }
      const Uint64 now = SDL_GetTicks();
      if (now - watched >= 500) {
        panel_->keep_watching();
        say("here");  // russet-session replaces a window that has stopped saying so
        watched = now;
      }
      if (panel_->connected() != connected_) {
        connected_ = !connected_;
        if (connected_) seen_ = true;
        redraw_ = true;
      }
      follow_start();
      draw();
    }
  }

 private:
  enum class Asking { No, Close, Kill };

  void handle(const SDL_Event& e) {
    if (e.type == changed_) {
      told_ = false;
      redraw_ = true;
      return;
    }
    switch (e.type) {
      case SDL_EVENT_KEY_DOWN:
      case SDL_EVENT_KEY_UP:
        used_ = true;
        if (e.key.repeat || e.key.scancode == SDL_SCANCODE_UNKNOWN || e.key.scancode > 0xff) break;
        if (asking_ != Asking::No) {
          if (e.key.down) answer(e.key.scancode);
          break;
        }
        capture_.key(static_cast<uint32_t>(e.key.scancode), e.key.down);
        break;
      case SDL_EVENT_KEYMAP_CHANGED:
        capture_.set_release_keys(on_this_keyboard(keys_));
        break;
      case SDL_EVENT_MOUSE_MOTION:
        move(e.motion.x, e.motion.y);
        break;
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
      case SDL_EVENT_MOUSE_BUTTON_UP: {
        if (asking_ != Asking::No || closing_) break;
        static constexpr uint32_t bits[] = {0, 1, 4, 2, 8, 16};  // SDL's: left, middle, right, two more
        if (e.button.button >= std::size(bits)) break;
        used_ = true;
        const bool before = capture_.captured();
        capture_.button(bits[e.button.button], e.button.down);
        if (!before) move(e.button.x, e.button.y);
        break;
      }
      case SDL_EVENT_MOUSE_WHEEL:
        capture_.wheel(e.wheel.x, e.wheel.y);
        break;
      case SDL_EVENT_WINDOW_FOCUS_GAINED:
        // As the window opens, which may take the desktop more than one turn; once it is in use a click decides.
        if (!used_) capture_.take();
        break;
      case SDL_EVENT_WINDOW_FOCUS_LOST:
        capture_.give_back();
        break;
      case SDL_EVENT_QUIT:
        capture_.give_back();
        asking_ = closing_ ? Asking::Kill : Asking::Close;
        redraw_ = true;
        break;
      case SDL_EVENT_WINDOW_EXPOSED:
      case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
      case SDL_EVENT_RENDER_TARGETS_RESET:
        redraw_ = true;
        break;
      case SDL_EVENT_RENDER_DEVICE_RESET:
        picture_ = cursor_ = nullptr;
        redraw_ = true;
        break;
      default: break;
    }
  }

  void answer(SDL_Scancode key) {
    if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER) {
      say(asking_ == Asking::Kill ? "kill" : "close");
      closing_ = true;
      asking_ = Asking::No;
    } else if (key == SDL_SCANCODE_ESCAPE) {
      asking_ = Asking::No;
    }
    redraw_ = true;
  }

  static void say(const char* word) {
    std::puts(word);
    std::fflush(stdout);
  }

  void captured(bool on) {
    SDL_SetWindowKeyboardGrab(window_, on);
    SDL_SetWindowMouseGrab(window_, on);
    if (on) SDL_HideCursor();
    else SDL_ShowCursor();
    redraw_ = true;
  }

  void move(float x, float y) {
    float px = x, py = y;
    SDL_RenderCoordinatesFromWindow(renderer_, x, y, &px, &py);
    if (area_.w > 0 && area_.h > 0) capture_.move((px - area_.x) / area_.w, (py - area_.y) / area_.h);
  }

  // Reads what russet-session writes until macOS shows something. A restart writes it anew.
  void follow_start() {
    if (lit_ && picture_ && connected_) return;
    const auto now = read_starting(starting_file());
    if (now && (!starting_ || now->since != starting_->since)) {
      lit_ = false;
      if (picture_) SDL_DestroyTexture(picture_);  // the last one before the restart
      picture_ = nullptr;
    }
    if (now != starting_) redraw_ = true;
    starting_ = now;
    if (!starting_) return;
    if (const uint64_t s = seconds_now(); s != second_) {
      second_ = s;
      redraw_ = true;
    }
  }

  fs::path starting_file() const { return options_.machine / "run" / "starting"; }

  // macOS's screen is on, and black, for a good part of its start.
  void look_for_light(const uint32_t* pixels, size_t count) {
    if (lit_ || !starting_ || std::all_of(pixels, pixels + count, [](uint32_t p) { return (p & 0xffffff) == 0; })) return;
    lit_ = true;
    starting_.reset();
    std::error_code ignored;
    fs::remove(starting_file(), ignored);
  }

  bool take_picture(const uint32_t* pixels, uint32_t width, uint32_t height) {
    const int w = static_cast<int>(width), h = static_cast<int>(height);
    if (!picture_ || picture_->w != w || picture_->h != h) {
      if (picture_) SDL_DestroyTexture(picture_);
      picture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
      if (!picture_) return false;
    }
    if (!SDL_UpdateTexture(picture_, nullptr, pixels, w * 4)) return false;
    look_for_light(pixels, size_t{width} * height);
    return true;
  }

  void draw() {
    if (panel_->take_frame([this](auto... a) { return take_picture(a...); })) redraw_ = true;
    CursorPicture c;
    if (panel_->take_cursor(c) && c.width && c.height) {
      if (cursor_) SDL_DestroyTexture(cursor_);
      cursor_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, static_cast<int>(c.width), static_cast<int>(c.height));
      if (cursor_) SDL_UpdateTexture(cursor_, nullptr, c.pixels.data(), static_cast<int>(c.width * 4));
      redraw_ = true;
    }
    if (!redraw_) return;
    redraw_ = false;

    int w = 0, h = 0;
    SDL_GetCurrentRenderOutputSize(renderer_, &w, &h);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    const bool shown = picture_ && connected_;
    if (shown) {
      const float scale = std::min(static_cast<float>(w) / static_cast<float>(picture_->w), static_cast<float>(h) / static_cast<float>(picture_->h));
      const float pw = std::round(static_cast<float>(picture_->w) * scale), ph = std::round(static_cast<float>(picture_->h) * scale);
      area_ = {std::floor((static_cast<float>(w) - pw) / 2), std::floor((static_cast<float>(h) - ph) / 2), pw, ph};
      SDL_RenderTexture(renderer_, picture_, nullptr, &area_);
      const CursorPlace at = panel_->cursor_place();
      if (cursor_ && at.shown && at.panel_width && at.panel_height) {
        const float sx = area_.w / static_cast<float>(at.panel_width), sy = area_.h / static_cast<float>(at.panel_height);
        const SDL_FRect to{area_.x + static_cast<float>(at.x) * sx, area_.y + static_cast<float>(at.y) * sy,
                           static_cast<float>(at.width) * sx, static_cast<float>(at.height) * sy};
        SDL_RenderTexture(renderer_, cursor_, nullptr, &to);
      }
    }
    if (asking_ == Asking::Close) text(w, h, 0.5f, {"Shut macOS down and close Russet?", "Enter: shut down    Esc: go on"});
    else if (asking_ == Asking::Kill) text(w, h, 0.5f, {"macOS is still shutting down. End it now? Unsaved work is lost.", "Enter: end it now    Esc: wait"});
    else if (closing_) text(w, h, 0.5f, {"macOS is shutting down..."});
    else if (starting_)
      text(w, h, 0.5f, {connected_ ? "Starting the desktop" : starting_->step,
                        clock_text(seconds_now() - std::min(seconds_now(), starting_->since)),
                        options_.release + " gives your keyboard and mouse back"});
    else if (!shown) text(w, h, 0.5f, {seen_ ? "Waiting for macOS..." : "macOS is starting...", options_.release + " gives your keyboard and mouse back"});
    else if (!capture_.captured()) text(w, h, 0.04f, {"Keyboard and mouse are yours. Click to give them to macOS, " + options_.release + " to get them back."});
    SDL_RenderPresent(renderer_);
  }

  // Lines in the middle of a dark box; `place` is how far down it is
  void text(int w, int h, float place, const std::vector<std::string>& lines) {
    const float scale = std::max(1.0f, std::round(static_cast<float>(h) / 540.0f));
    constexpr float glyph = SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE, line = glyph * 2;
    size_t longest = 0;
    for (const auto& l : lines) longest = std::max(longest, l.size());
    const float sw = static_cast<float>(w) / scale, sh = static_cast<float>(h) / scale;
    const SDL_FRect box{(sw - static_cast<float>(longest) * glyph) / 2 - glyph * 2,
                        (sh - static_cast<float>(lines.size()) * line - glyph) * place,
                        static_cast<float>(longest) * glyph + glyph * 4, static_cast<float>(lines.size()) * line + glyph};
    SDL_SetRenderScale(renderer_, scale, scale);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 20, 20, 20, 225);
    SDL_RenderFillRect(renderer_, &box);
    SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
    float y = box.y + glyph;
    for (const auto& l : lines) {
      SDL_RenderDebugText(renderer_, (sw - static_cast<float>(l.size()) * glyph) / 2, y, l.c_str());
      y += line;
    }
    SDL_SetRenderScale(renderer_, 1, 1);
  }

  const Options options_;
  const KeyChoice keys_;
  SDL_Window* window_ = nullptr;
  SDL_Renderer* renderer_ = nullptr;
  SDL_Texture *picture_ = nullptr, *cursor_ = nullptr;
  SDL_FRect area_{};
  Uint32 changed_ = 0;
  std::atomic<bool> told_ = false;
  std::unique_ptr<Panel> panel_;
  std::unique_ptr<Sound> sound_;
  Capture capture_;
  Asking asking_ = Asking::No;
  std::optional<Starting> starting_;  // while macOS starts and shows nothing yet
  uint64_t second_ = 0;
  bool lit_ = false;  // macOS has shown something since it started
  bool redraw_ = true, connected_ = false, seen_ = false, used_ = false, closing_ = false;
};

}  // namespace

int main(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--machine" && i + 1 < argc) o.machine = argv[++i];
    else if (a == "--release-key" && i + 1 < argc) o.release = argv[++i];
    else if (a == "--swap-command-option") o.swap = true;
    else if (a == "--windowed") o.windowed = true;
    else if (a == "--no-sound") o.sound = false;
    else return usage();
  }
  if (o.machine.empty()) return usage();
  SDL_SetAppMetadata("Russet", RUSSET_VERSION, "io.github.audixdev.Russet");
  SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
  SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
  // russet-session ends this with SIGTERM, which is not the user closing the window.
  SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
  if (!parse_keys(o.release)) {
    std::fprintf(stderr, "russet-window: not a key with Ctrl, Shift, Alt or Meta: %s\n", o.release.c_str());
    return 2;
  }
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "russet-window: %s\n", SDL_GetError());
    return 1;
  }
  int result = 1;
  {
    Window w(o);
    if (w.open()) result = w.loop();
    else std::fprintf(stderr, "russet-window: %s\n", SDL_GetError());
  }
  SDL_Quit();
  return result;
}
