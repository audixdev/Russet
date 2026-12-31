# Russet: plan

Status: **approved and built** (30 December 2026). The rest of this file is the plan as approved; section 0 says how it
turned out.

## 0. Results

| Milestone | State | Checked by |
|---|---|---|
| 1 Flake and dev shell | done | `tools/dev.sh`, repository checks |
| 2 Static arm64 programs | done | `arm64.*` |
| 3 IPSW to a chosen folder | done | `install.installer`, one real install |
| 4 dyld runs a command-line program | done | `icore.macos-programs` |
| 5 launchd and a shell | done | `session.boot`, also with the Nix package |
| 6 Desktop, full screen, capture | done, faults below | `window.*`, runs with the real macOS on hidden displays |
| 7 Launcher and updater | done, gaps below | `launcher.launcher`, Nix package and AppImage built and opened; macOS launched twice with the Nix package's button |

Changed from the plan: D5 (trying x86Sim's own macOS) was dropped. The graphics parts are pinned to those of x86Sim
0.23.0, because newer ones left pieces of old pictures on the screen. macOS's screen has the size of the computer's.

The menu bar stayed away when macOS showed the desktop before its picture had loaded, which loginwindow does after 15 s.
iCore has it wait up to 4 minutes (`lengthen_desktop_waits` in `icore/loader.cpp`), for this build of macOS only.

**Known faults**

- macOS uses 7 to 10 GB. With a browser and other programs open, 16 GB runs out and all becomes slow. Russet warns below
  7 GB free, and limits macOS to 70% of the memory.
- `icore.upstream-host-tests` does not pass: `bluetoothtest` fails an assertion and two of upstream's tests do not link.

**Not tried yet**

- A person using it on the real KDE desktop. In a hidden KWin, the window got its full screen and KWin let it have the
  shortcuts.
- Sound through real speakers: the samples were checked, in a file.
- Updating a real AppImage from a GitHub release. There is none yet; a release needs an asset named `*x86_64.AppImage`.
- Launching macOS from the AppImage; only its launcher was opened. The AppImage on another Linux than NixOS.
- "Remove macOS..." on a machine that has been used, and macOS on the external SSD.

Written 2026-12-30 after reading the source and docs of the projects below and running read-only checks on this laptop.
Nothing from these projects has been built or run here yet. Claims about how they perform are their authors' own.

| Project | Commit read |
|---|---|
| [tiann/iDroid](https://github.com/tiann/iDroid) | `e81c97f` |
| [x86sim/x86sim](https://github.com/x86sim/x86sim) | `bb8e5a0` |
| [x86sim/iDroid](https://github.com/x86sim/iDroid), branch `x86sim` | `b243b5d` |
| [x86sim/dynarmic](https://github.com/x86sim/dynarmic), branch `x86sim` | `d3dec14` |
| [x86sim/metal2vulkan](https://github.com/x86sim/metal2vulkan), branch `x86sim` | `b192174` |
| [steelbrain/reims-vgpu](https://github.com/steelbrain/reims-vgpu) | `a985822` |

## 1. Summary

1. **The hard part already exists.** x86Sim ships an experimental "retail Mac": Apple's unmodified macOS 27.3.1 running
   on x86-64 Linux, up to the desktop, with no VM, KVM or root. It uses an x86-64 port of iDroid's `ikernel` with
   dynarmic built in.
2. **iCore should start from x86Sim's fork of `ikernel`, not from iDroid's original.** The original only runs on arm64
   processors. Porting it again would repeat finished work.
3. **Russet's own work** is the native fullscreen window with input capture, the Qt launcher, the installer, Nix
   packaging, the updater, and process and data management. x86Sim uses a browser-style hub instead.
4. **The biggest risk is this laptop's memory.** x86Sim asks for 16 GB, "better 32". You have 15 GB usable. With your normal
   desktop open, 8.6 GB of it was available (an earlier version of this plan said 13 GB was in use; that wrongly
   counted cache Linux gives back on demand).
5. **Expect it to feel slow in places.** On a Ryzen 9800X3D with an RTX 5090, x86Sim's authors measured about 1.2 s for
   a click in Weather. Your 5800H will be slower.

## 2. Decisions I need from you

| # | Question | My recommendation |
|---|---|---|
| D1 | Base iCore on x86Sim's `ikernel` fork instead of iDroid's original? | **Yes.** |
| D2 | Add Go and Rust as build languages? Two reused parts need them (section 4). | **Yes.** Rewriting them in C++ would be a huge project with no benefit. |
| D3 | Use iDroid's prebuilt macOS helper programs, pinned by checksum? They are the Metal driver, DNS, mouse input and sound driver. iDroid builds them on a Mac with Xcode. | **Yes**, fetched at build time and never committed. Building them on Linux needs Apple's SDK and is untested. |
| D4 | Support exactly one macOS version at first: 27.3.1, build 26C91? | **Yes.** Patches are tied to specific builds. Other IPSWs get a clear refusal. |
| D5 | Before Milestone 3, try x86Sim's own macOS on this laptop as a feasibility test? | **Yes** (section 3). |

## 3. Suggested feasibility test

This answers the memory, speed and NVIDIA questions before we build around them.

- **Cost:** a 244 MB AppImage, a 13.7 GB download from Apple, and about 44 GB of disk while preparing. You have 177 GB
  free.
- **Pass:** the desktop appears, Finder and Safari are usable, and the laptop does not swap heavily.
- **Possible blocker:** x86Sim's docs ask NixOS users to create `/opt`, which you don't have and which needs root. The
  docs tie this to its iPhone simulators, so macOS may not need it. If it does, I stop and tell you.
- **Side effect:** x86Sim writes to its own folders, such as `~/.local/share/x86sim`. I would list them for removal.

I won't start this without your yes.

## 4. Tech stack check

| Your choice | What iDroid and x86Sim use | Verdict |
|---|---|---|
| iCore: C++20 + dynarmic | `ikernel` is C++20, about 100,000 lines. x86Sim's fork builds dynarmic in. | **Keep**, using x86Sim's dynarmic fork. `ikernel` relies on its changes, such as pointer authentication and saved translations. |
| CMake, Ninja, Nix flake, AppImage | CMake and Ninja for `ikernel`; Cargo, Go and shell scripts for the rest. x86Sim ships an AppImage and no flake. | **Keep.** The flake drives all the toolchains. |
| Vulkan + metal2vulkan | Both use it, but it is only the translator. The virtual GPU around it is **reims-vgpu** (Rust), plus a small C++ `gpu-host`. | **Add reims-vgpu and gpu-host.** Needs a pinned Rust nightly (2026-11-03). |
| Not listed: firmware tool | `fwprep` (Go, about 22,000 lines) decrypts and unpacks the IPSW, patches the system and prepares the disk. | **Add Go** and reuse `fwprep`. |
| SDL3 window in its own process | iDroid uses an Android app; x86Sim streams to a web page. reims-vgpu uses SDL3 for its own window. | **Keep.** This is new Russet code. |
| Qt 6 launcher | x86Sim's is Rust and web based. | **Keep.** New code. |
| CTest | Shell, Python, Go and Cargo tests. | **Keep** as the single entry point; it calls the reused projects' own tests. |

x86Sim's Mac startup, screen, sound and network code is about 5,000 lines of Rust tied to its larger core. I would
rewrite the parts we need in C++20, crediting the originals.

## 5. How Russet fits together

```
russet (Qt 6)              launcher, installer, settings, updates
  └─ russet-session        starts, watches and stops everything below
       ├─ russet-window    SDL3: fullscreen picture, keyboard, mouse, release keybind
       ├─ gpu-host         reims-vgpu + metal2vulkan on Vulkan (RTX 3050 Ti)
       └─ icore            first process in its own process namespace
            └─ launchd → WindowServer, Finder, apps (each one a Linux process)
```

- **No root.** `russet-session` uses unprivileged user, mount and process namespaces. I tested these on your kernel,
  including the overlay filesystem, and they work.
- **Closing Russet stops macOS.** iCore is process 1 of its namespace. When it ends, Linux kills everything inside, even
  if Russet itself crashed.
- **The base system stays untouched.** macOS's changes go to a separate overlay folder, so a reset doesn't need a new
  download.
- **Two GPUs.** Your screen is wired to the AMD graphics, not the NVIDIA card. macOS will draw on the RTX 3050 Ti, and
  the window will show the finished frames through the AMD GPU. This avoids a known empty-window problem that
  reims-vgpu documents for KDE laptops with two GPUs. It costs a frame copy, which we can optimise later.

### Folders

```
<data folder you pick>/    firmware/  systems/<build>/  machines/<name>/  cache/  logs/  run/
~/.config/russet/          settings only
```

- Qt and the NVIDIA driver normally write caches under your home folder. Russet will redirect them into `cache/`.
- `appimage-run` keeps its own unpacked copy in `~/.cache/appimage-run`. Russet doesn't control that, so the uninstall
  screen will mention it.
- Uninstall lists exactly what it will delete, asks, and only removes folders carrying Russet's marker file.

## 6. Risks across the whole project

| Risk | Level | What we do |
|---|---|---|
| **Memory.** I found no published figure for the Mac's usage. x86Sim's iPhone uses about 5 GB. | High | Run the feasibility test. Check free memory before launch, cap macOS's memory, disable unneeded services, reuse saved translations, and draw at 1920x1080. |
| **Speed.** All arm64 code is translated. | High | Saved translations. Beyond that we depend on dynarmic. |
| **The upstream projects change daily.** | High | Pin exact commits, record them in `UPSTREAM.md`, and update deliberately. |
| **Apple changes macOS.** | High | One supported build at a time. macOS's own updater stays off. |
| **NVIDIA problems.** Your driver (620.73.04, Vulkan 1.4) lists the main features I checked. I haven't checked metal2vulkan's full requirements list. | Medium | Run its own device check in Milestone 6. The AMD GPU is the fallback. |
| **Case sensitivity.** Macs normally ignore upper and lower case in file names; your `/home` probably doesn't. | Medium | Test in Milestone 4. |
| **iCore is not a security sandbox.** macOS programs run as your user, and a flaw could expose your files. | Medium | Show only the chosen folders inside its namespace. Don't run untrusted Mac software. |
| **Apple's licence** allows macOS only on Apple-branded computers. | Your call | Russet never contains or redistributes Apple files. Publishing Russet publicly is also your decision. |

**What won't work, going by the upstream projects:** the App Store, DRM-protected video and music, and Bluetooth. Apple
Account sign-in is unreliable. I would not use your main Apple Account in Russet.

## 7. Licensing

- **Russet: GPL-3.0-or-later**, matching iDroid and x86Sim.
- Compatible: dynarmic (0BSD), metal2vulkan and reims-vgpu (GPL-2.0-or-later or LGPL-3.0-or-later), SDL3 (Zlib), Qt 6
  (LGPL-3.0). I will check dynarmic's bundled libraries when I add them.
- **Avoid x86Sim's `linux/dsc-builder` and Darling.** Both include code under Apple's APSL, which the GPL is not
  compatible with. macOS doesn't need either.
- Original copyright lines stay. `NOTICE` lists each source, commit and licence.
- The names and logos of iDroid and x86Sim can't be used as ours. "Based on iDroid" is allowed.
- Each GPL release needs matching source, including for the prebuilt helpers in D3.

## 8. Milestones

After each one I stop, list the changes and tests, suggest a commit message, and wait for you.

### Milestone 1: flake and dev shell

- **Build:** `.gitignore` first, then `flake.nix`, the CMake skeleton, `LICENSE`, `NOTICE`, `UPSTREAM.md` and one test.
- **`.gitignore` blocks:** IPSW, DMG and AEA files, shared caches, keys, `.env` files, data folders and build output. A
  CTest check also fails if such a file is ever tracked.
- **Could block:**
  - A flake inside a git repo ignores files git doesn't know about, and I may not stage files. I will use
    `tools/dev.sh`, which avoids this. After you commit, plain `nix develop` works.
  - Git submodules need staging too, so I will pin dependencies as flake inputs.
- **Done when:** the shell opens, and configure, build and `ctest` pass.

### Milestone 2: static arm64 Linux programs run on x86-64

- **Build:** a small test runner using dynarmic and a short list of Linux system calls.
- **Note:** iCore speaks macOS system calls, not Linux ones. This runner is a test tool to prove the translator and
  won't become part of iCore.
- **Could block:** building x86Sim's dynarmic fork under Nix; bugs in atomics, threads or floating point.
- **Done when:** arm64 test programs give the expected output and exit codes for files, threads, atomics, floating point
  and signals.

### Milestone 3: IPSW unpacks to the chosen folder

- **Build:** `fwprep`, plus an install command: choose folders, check space, download or use a local file, verify,
  unpack, resume.
- **Space:**

  | | Download or IPSW | Prepared system |
  |---|---|---|
  | Download from Apple | 13.7 GB (only the parts needed) | about 30 GB |
  | Your own IPSW file | 25.7 GB (the full file) | about 30 GB |

  I would require 65 GB free, the figure iDroid uses, to leave room for macOS's own data.
- **Could block:**
  - Apple encrypts the system images. The key comes from Apple's public key server, so the first unpack needs internet
    even with a local IPSW.
  - Apple could remove this build. Keep the IPSW if you want to be safe.
  - File ownership and special files without root. x86Sim handles this, but I haven't tested it on your disk.
- **Done when:** the system unpacks into a folder you picked, nothing is written elsewhere, and cancelling, resuming, low
  space and a damaged file all behave properly.

### Milestone 4: macOS dyld runs a command-line program through iCore

- **Build:** import x86Sim's `ikernel` as `icore/`, with its history and credit recorded.
- **Could block:** static linking under Nix; the fixed memory range macOS expects (4 to 192 GB of address space, not
  RAM); case-sensitive file names; crashes specific to Zen 3.
- **Done when:** Apple's own `/bin/echo`, `/bin/ls` and `/usr/bin/sw_vers` run with correct output, and upstream's
  system call tests pass where they can be built on Linux.

### Milestone 5: launchd and a shell

- **Build:** `russet-session`: namespaces, overlay, memory cap, logs, shutdown.
- **Could block:** a stuck system service. Upstream warns that slow boots usually mean one service is hanging or
  restarting. Memory use becomes real here.
- **Done when:** launchd stays up, `zsh` works interactively, networking works, and no process or mount is left after a
  normal exit, a crash and a forced kill.

### Milestone 6: graphical desktop, fullscreen and input

- **Build:** `gpu-host`, `russet-window`, sound, and the release keybind.
- **Could block:** memory, NVIDIA bugs, slow first start while shaders compile, and matching versions of the Metal driver
  and `gpu-host`.
- **Login:** iDroid's prepared macOS uses the account `darwin` with password `darwin`. Changing that is a later
  improvement.
- **Done when:** you can log in, use Finder, Safari and Terminal with mouse, keyboard and sound, and the keybind passes
  the freeze test in section 9.

### Milestone 7: launcher and updater

- **Build:** Launch, versions, Updates, Settings, the installer screens and uninstall.
- **AppImage updates:** check GitHub releases, ask first, download beside the old file, verify, then swap. The old
  version stays for rollback.
- **Nix updates:** show the commands only.
- **Could block:**
  - The updater needs published releases, and only you publish. I will test against a local fake server.
  - A checksum stored next to the download doesn't prove who made it. I recommend signing releases with a key only you
    hold.
  - An AppImage needs `appimage-run` on NixOS, which you have. Namespaces and the NVIDIA driver inside it need testing.
- **Done when:** updating and rolling back leave macOS data unchanged, and declining changes nothing.

## 9. Keyboard and mouse capture

### The release keybind

- `russet-window` checks every key **before** passing anything on, so Ctrl+Alt+G never depends on macOS.
- Sending input to macOS never waits. If macOS freezes, unsent input is dropped.
- On release, the window also sends "key up" for held keys, so Ctrl and Alt don't stick inside macOS.
- `russet-session` watches the window too. If the window itself stops responding, it is closed, and KDE then removes the
  capture automatically.
- **Freeze test:** pause iCore and gpu-host completely, then confirm that Ctrl+Alt+G still works.
- **Limit:** if the whole laptop is starved of memory, everything stalls, including this. The memory cap exists partly
  for that.

Ctrl+Alt+G doesn't clash with any shortcut in your current KDE settings.

### What your desktop won't let Russet capture

You run KDE Plasma 6.8.4 on Wayland. This comes from reading KWin 6.8.4's source and your shortcut settings. I will
confirm it by hand in Milestone 6.

| Input | Why |
|---|---|
| **Ctrl+Alt+F1 to F12** | KWin switches consoles before anything else sees the key. |
| **Power button** | KWin handles it before checking for capture. |
| **Touchpad swipes with 3 or more fingers** | Always used by KWin. macOS won't get these gestures. |
| **Alt+SysRq combinations** | Handled by the Linux kernel. |
| **Lid switch, and Fn combinations handled by the laptop** | They never arrive as normal keys. |
| **Meta + mouse drag, click or scroll** | KWin may use these to move windows. Needs testing. |

Your other keyboard shortcuts should reach macOS while captured, if KWin grants the capture request. That includes
Alt+Tab, Meta, Meta+L, Ctrl+Alt+Del, Alt+F4, and the volume and brightness keys. The reverse also applies: **F8 for
Hindsight and Ctrl+Alt+Space for Claude won't work until you release the keyboard.**

By default I would map the Meta (Windows) key to Command, configurable in Settings.

## 10. Your rules, and how the plan keeps them

| Rule | How |
|---|---|
| No commits, staging or publishing | I only use git status, diff and log. |
| No root, modules or NixOS changes | Nothing in the plan needs them. If that changes, I stop and ask. |
| Writes stay in the chosen folders | Checked by a test that records files written elsewhere. |
| Closing Russet stops everything | Process namespace, tested with crashes and forced kills. |
| Updates never delete macOS data | The updater has no access to the data folder's delete code. Tested. |
