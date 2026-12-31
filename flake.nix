# SPDX-License-Identifier: GPL-3.0-or-later
{
  description = "Russet: runs macOS from an Apple Silicon IPSW on x86-64 Linux";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.11";

    # Upstream sources, each at the commit UPSTREAM.md names. Submodules of this repository would do the same, but Nix
    # leaves those out of a flake's source.
    dynarmic = {
      url = "git+https://github.com/x86sim/dynarmic?ref=x86sim&rev=d3dec14873c0a363994692b3b947d3415214d085&submodules=1&shallow=1";
      flake = false;
    };

    # iDroid, x86Sim's fork: ikernel and fwprep
    idroid = {
      url = "git+https://github.com/x86sim/iDroid?ref=x86sim&rev=b243b5db1b9424b5e3fba52b77021ea4874bad8a&shallow=1";
      flake = false;
    };

    # The GPU: the commits of x86Sim's release 0.23.0 (its build/retail.sh and submodules). With those of 2026-12-30
    # (iDroid b243b5db, reims-vgpu 54088c08, metal2vulkan b1921742) macOS left pieces of old pictures on the screen.
    idroid-gpu = {
      url = "git+https://github.com/x86sim/iDroid?ref=x86sim&rev=f55fc94a5c0b0ff2c6cace4fcc7bc36dc0aca907&shallow=1";
      flake = false;
    };
    reims-vgpu = {
      url = "github:steelbrain/reims-vgpu/3b899cbdf39314775630789ea9969b660c89e82a";
      flake = false;
    };
    metal2vulkan = {
      url = "git+https://github.com/x86sim/metal2vulkan?ref=x86sim&rev=a2e72842e32bce81ba3cdfef6c4d99bea8be97f4&shallow=1";
      flake = false;
    };
    # Its patches to reims-vgpu
    x86sim = {
      url = "git+https://github.com/x86sim/x86sim?rev=6f5f799262bb87d4187921adf78808625ace73f8&shallow=1";
      flake = false;
    };
    # Rust, at the dated nightly reims-vgpu asks for
    fenix = {
      url = "github:nix-community/fenix";
      inputs.nixpkgs.follows = "nixpkgs";
    };
  };

  outputs =
    {
      self,
      nixpkgs,
      dynarmic,
      idroid,
      idroid-gpu,
      reims-vgpu,
      metal2vulkan,
      x86sim,
      fenix,
    }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      # ikernel is a static program that also builds a small arm64 image, so it needs clang, lld and llvm-objcopy.
      llvm = pkgs.llvmPackages;
      # For the arm64 Linux test programs only
      arm64 = pkgs.pkgsCross.aarch64-multiplatform-musl;
      fwprep = pkgs.callPackage ./nix/fwprep.nix { inherit idroid; };
      guest-tools = pkgs.callPackage ./nix/guest-tools.nix { };
      gpu = pkgs.callPackage ./nix/gpu.nix {
        idroid = idroid-gpu;
        inherit
          reims-vgpu
          metal2vulkan
          x86sim
          ;
        rustToolchain =
          (fenix.packages.${system}.toolchainOf {
            channel = "nightly";
            date = "2026-11-03";
            sha256 = "sha256-YBRRjkJanullPenQIepYOzPqMjXfi4TvrS0RW3kCYlc=";
          }).minimalToolchain;
      };
      russet = pkgs.callPackage ./nix/russet.nix {
        inherit
          fwprep
          gpu
          guest-tools
          dynarmic
          ;
        source = ./.;
      };
      shell = more: pkgs.mkShell.override { stdenv = llvm.stdenv; } ({
        packages = [
          pkgs.cmake
          pkgs.ninja
          pkgs.git
          pkgs.python3
          pkgs.boost
          pkgs.curl
          pkgs.zlib
          pkgs.sdl3
          pkgs.qt6.qtbase
          pkgs.qt6.qtsvg
          pkgs.qt6.qtwayland
          pkgs.go
          # For the window's test
          pkgs.xvfb
          pkgs.xdotool
          pkgs.libx11
          llvm.lld
          llvm.llvm
          llvm.clang-tools
        ];
        # Read by CMakeLists.txt
        RUSSET_DYNARMIC = "${dynarmic}";
        RUSSET_STATIC_LIBC = "${pkgs.glibc.static}";
        RUSSET_IDROID = "${idroid}";
        RUSSET_FWPREP = "${fwprep}/bin/fwprep";
        RUSSET_GUEST_TOOLS = "${guest-tools}";
        RUSSET_ARM64_CC = "${arm64.stdenv.cc}/bin/${arm64.stdenv.cc.targetPrefix}cc";
        shellHook = ''
          export RUSSET_DEV_SHELL=1
        '';
      } // more);
    in
    {
      packages.${system} = {
        inherit
          fwprep
          gpu
          guest-tools
          russet
          ;
        default = russet;
        appimage = pkgs.callPackage ./nix/appimage.nix {
          inherit russet;
          source = ./.;
        };
      };

      devShells.${system} = {
        # Builds and tests Russet; tools/dev.sh's also has the graphics parts, which take long to build
        ci = shell { };
        default = shell { RUSSET_GPU_HOST = "${gpu}/bin/gpu-host"; };
      };

      formatter.${system} = pkgs.nixfmt;
    };
}
