<p align="center">
  <img src="branding/banner.svg" alt="Russet: macOS on x86-64 Linux" width="100%">
</p>

<p align="center">
  <img src="https://img.shields.io/badge/macOS-27.3.1_(26C91)-e8763a?style=flat-square&labelColor=14171f" alt="macOS 27.3.1 (26C91)">
  <img src="https://img.shields.io/badge/Linux-x86--64-e8763a?style=flat-square&labelColor=14171f" alt="Linux on x86-64">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-e8763a?style=flat-square&labelColor=14171f" alt="License: GPL-3.0-or-later"></a>
</p>

<p align="center">
  Runs macOS from an Apple Silicon IPSW on x86-64 Linux, as a normal user program:<br>
  <b>no VM, root or kernel module.</b>
</p>

<p align="center">
  <a href="#install">Install</a> &nbsp;|&nbsp;
  <a href="#use">Use</a> &nbsp;|&nbsp;
  <a href="SETUP.md">Setup guide</a> &nbsp;|&nbsp;
  <a href="#build">Build</a> &nbsp;|&nbsp;
  <a href="#license">License</a>
</p>

## What you need

| For | You need |
| --- | --- |
| **macOS** | 27.3.1 (26C91), the one build Russet supports |
| **Computer** | x86-64 with 16 GB of memory and a Vulkan graphics card |
| **Linux** | Tried on NixOS with KDE Plasma, a Ryzen 7 5800H and an RTX 3050 Ti |

> [!IMPORTANT]
> Russet contains no Apple software: it downloads macOS from Apple, or takes an IPSW you have. Apple's licence allows
> macOS only on Apple-branded computers.

## Install

### Nix

Try it without installing:

```sh
nix run github:audixdev/Russet
```

Or add it to your system's flake:

```nix
inputs.russet.url = "github:audixdev/Russet";
# and in the configuration:
environment.systemPackages = [ inputs.russet.packages.x86_64-linux.default ];
```

### AppImage

Download it from [Releases](https://github.com/audixdev/Russet/releases), or [build it](#packages). Then make it executable
and start it.

**Add to app menu** puts it among your apps, with its icon.

It updates itself from its Updates screen, only when you say so, and keeps the version before. There you can also have it
look for a new version each time it opens.

## Use

1. Open Russet and choose **Install macOS...** and the folders for it.
2. Choose **Launch macOS**.
3. Log in. The login screen shows the account's first password.

[SETUP.md](SETUP.md) goes through it step by step, also for macOS on an external SSD.

### Keyboard and mouse

macOS runs full screen and has your keyboard and mouse.

| To do this | Do this |
| --- | --- |
| Get keyboard and mouse back | <kbd>Ctrl</kbd> + <kbd>Alt</kbd> + <kbd>G</kbd>, or another key you choose in Settings |
| Give them to macOS again | Click in the window |
| Command | <kbd>Meta</kbd> |
| Option | <kbd>Alt</kbd> |

### Stop macOS

Shutting macOS down closes it. Closing Russet's window asks, and then shuts macOS down.

### What it writes

| What | Where |
| --- | --- |
| macOS and its data | The folders chosen when installing, by default `~/.local/share/russet` |
| Settings | `~/.config/russet` |

**Settings > Remove macOS...** removes macOS alone, or all of it.

## Build

```sh
tools/dev.sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

`tools/dev.sh` opens the Nix dev shell. Once everything is committed, `nix develop` works too.

> [!WARNING]
> Don't use `nix develop path:.`: it copies this whole folder, downloads and all, into the Nix store each time.

### Packages

```sh
tools/nix-build.sh russet
tools/nix-build.sh appimage
```

### Release

1. Raise the version in the `project(russet VERSION ...)` line of `CMakeLists.txt`, and commit and push it.
2. Push a tag with that version, such as `v0.1.3`, or run the **Update** workflow by hand from the Actions tab.
3. The workflow builds the AppImage and makes a draft release with the pull requests and commits since the last one.
   Check it under Releases, and publish it. Russet's Updates screen finds a release only once it is published.

### Tests with macOS

Tests that need an installed macOS are skipped unless both of these are set:

| Variable | Folder |
| --- | --- |
| `RUSSET_TEST_SYSTEM` | The installed system, `systems/macOS-...` |
| `RUSSET_TEST_MACHINES` | An empty folder for the tests' own files |

## License

GPL-3.0-or-later. See [LICENSE](LICENSE), [NOTICE](NOTICE) and [UPSTREAM.md](UPSTREAM.md).

Russet is not affiliated with Apple. macOS is a trademark of Apple Inc.
