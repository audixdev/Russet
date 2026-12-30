# Upstream code

The exact version of every project Russet takes code from. Update a line here in the same change that updates the code.

| Project | Commit | Used for | In Russet |
|---|---|---|---|
| [x86sim/dynarmic](https://github.com/x86sim/dynarmic), branch `x86sim` | `d3dec14873c0a363994692b3b947d3415214d085` | arm64 to x86-64 translation | flake input `dynarmic`, unchanged |
| [x86sim/iDroid](https://github.com/x86sim/iDroid), branch `x86sim`, a fork of [tiann/iDroid](https://github.com/tiann/iDroid) | `b243b5db1b9424b5e3fba52b77021ea4874bad8a` | iCore: its `kernel/` | `icore/`, with the changes below |
| the same | the same | `fwprep`, which prepares Apple's files, and tests | flake input `idroid`, unchanged |
| the same | `f55fc94a5c0b0ff2c6cace4fcc7bc36dc0aca907` | `gpu-host`, and its patches to reims-vgpu | flake input `idroid-gpu`, unchanged |
| [steelbrain/reims-vgpu](https://github.com/steelbrain/reims-vgpu) | `3b899cbdf39314775630789ea9969b660c89e82a` | macOS's Metal on Vulkan | flake input `reims-vgpu`, with iDroid's and x86Sim's patches |
| [x86sim/metal2vulkan](https://github.com/x86sim/metal2vulkan), branch `x86sim`, a fork of steelbrain/metal2vulkan | `a2e72842e32bce81ba3cdfef6c4d99bea8be97f4` | the same | flake input `metal2vulkan`, unchanged |
| [x86sim/x86sim](https://github.com/x86sim/x86sim) | `6f5f799262bb87d4187921adf78808625ace73f8` (0.23.0) | its patches to reims-vgpu | flake input `x86sim` |
| the same | `bb8e5a0b82e57b47442718de73bc1c95f6ed764b` | the model for parts of `src/`: each file says so | rewritten in C++ |
| [tiann/iDroid's release v0.12.0](https://github.com/tiann/iDroid/releases/tag/v0.12.0) | tag `v0.12.0` | programs that run inside macOS: the Metal driver, name lookup, the mouse, the sound driver | `nix/guest-tools.nix`, by checksum |
| [AppImage/type2-runtime](https://github.com/AppImage/type2-runtime) | release `20251108` | mounts the AppImage | `nix/appimage.nix`, by checksum |

The graphics parts are those of x86Sim's release 0.23.0 on purpose. With the versions of 2026-12-30 (iDroid `b243b5db`,
reims-vgpu `54088c08`, metal2vulkan `b1921742`, driver v0.14.1) macOS left pieces of old pictures on the screen, on an
RTX 3050 Ti and on the Ryzen's own graphics. `gpu-host`, reims-vgpu and the driver have to change together.

## Changes to iCore

- `pthread_kill` works, and a fault signal or `SIGABRT` that a program sends itself ends it (`bsd.cpp`, `proc.cpp`,
  `signals.cpp`, `signals.h`).
- With `RUSSET_END_IDLE` set, macOS's idle services that allow it are ended after 45 seconds, to save memory
  (`proc.cpp`). launchd starts them again when they are needed.
- With `RUSSET_NO_DEFER` set, no surface is deferred, for finding faults (`gpu.cpp`).
- Includes that this compiler wants (`codesign_der.h`, `adhoc_sign.h`).
