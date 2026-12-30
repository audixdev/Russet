# Russet

Runs macOS from an Apple Silicon IPSW on x86-64 Linux, as a normal user program: no VM, root or kernel module.
For personal use, and in early development.

- **macOS:** 27.3.1 (26C91), the one build it supports.
- **Computer:** x86-64 with 16 GB of memory, a Vulkan graphics card, and about 65 GB of free disk to install (some 40 GB
  stay in use). Tried on NixOS with KDE Plasma, a Ryzen 7 5800H and an RTX 3050 Ti.

Russet contains no Apple software: it downloads macOS from Apple, or takes an IPSW you have. Apple's licence allows macOS
only on Apple-branded computers.

## Use

[SETUP.md](SETUP.md) goes through it step by step, also for macOS on an external SSD. In short:

Open Russet, choose **Install macOS...** and the folders for it, then **Launch macOS**. The login screen shows the
account's first password.

macOS runs full screen and has your keyboard and mouse. **Ctrl+Alt+G** gives them back; a click in the window gives them
to macOS again. Another key can be chosen in Settings. The Meta key is Command, and Alt is Option.

Shutting macOS down closes it. Closing Russet's window asks, and then shuts macOS down.

### Nix

```nix
inputs.russet.url = "github:audixdev/Russet";
# and in the configuration:
environment.systemPackages = [ inputs.russet.packages.x86_64-linux.default ];
```

Or without installing: `nix run github:audixdev/Russet`.

### AppImage

Make it executable and start it. It updates itself from its Updates screen, only
when you say so, and keeps the version before.

### What it writes

Everything goes into the folders chosen when installing (by default `~/.local/share/russet`), and the settings into
`~/.config/russet`. **Settings > Remove macOS...** removes macOS alone, or all of it.

## Build

```sh
tools/dev.sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

`tools/dev.sh` opens the Nix dev shell. Once everything is committed, `nix develop` works too. Don't use
`nix develop path:.`: it copies this whole folder, downloads and all, into the Nix store each time. In the same way,
`tools/nix-build.sh russet` and `tools/nix-build.sh appimage` build the packages.

Tests that need an installed macOS are skipped unless `RUSSET_TEST_SYSTEM` (the folder `systems/macOS-...`) and
`RUSSET_TEST_MACHINES` (an empty folder for the tests' own files) are set.

[PLAN.md](PLAN.md) has the design and the known risks.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE), [NOTICE](NOTICE) and [UPSTREAM.md](UPSTREAM.md).
