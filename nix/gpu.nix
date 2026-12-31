# SPDX-License-Identifier: GPL-3.0-or-later
# macOS's Metal on this computer's GPU: reims-vgpu (its host library, on metal2vulkan) and iDroid's gpu-host around
# it. Follows x86Sim's build/retail.sh: the same commits, and iDroid's and x86Sim's patches in the same order.
{
  lib,
  stdenv,
  runCommand,
  makeRustPlatform,
  rustToolchain,
  pkg-config,
  cmake,
  python3,
  git,
  patchelf,
  sdl3,
  vulkan-loader,
  vulkan-headers,
  libx11,
  libxext,
  libxscrnsaver,
  libxtst,
  libxcursor,
  libxfixes,
  libxi,
  libxrandr,
  libxkbcommon,
  libxcb,
  reims-vgpu,
  metal2vulkan,
  idroid,
  x86sim,
}:
let
  rustPlatform = makeRustPlatform {
    cargo = rustToolchain;
    rustc = rustToolchain;
  };

  src =
    runCommand "reims-vgpu-src"
      {
        nativeBuildInputs = [
          python3
          git
        ];
      }
      ''
        mkdir $out
        cp -r ${reims-vgpu} $out/reims-vgpu
        cp -r ${metal2vulkan} $out/metal2vulkan
        chmod -R u+w $out
        cd $out/reims-vgpu
        p=${idroid}/gpu/patches/reims-vgpu
        bash $p/prepare.sh > /dev/null
        grep -vE '^(#|$)' $p/series | while read -r f; do
          git apply --whitespace=nowarn "$p/$f" || { echo "does not apply: $f"; exit 1; }
        done
        for f in ${x86sim}/build/retail-patches/reims-vgpu/*.patch; do git apply --whitespace=nowarn "$f"; done
      '';

  library = rustPlatform.buildRustPackage {
    pname = "reims-vgpu";
    version = "0-unstable-${builtins.substring 0 7 reims-vgpu.rev}";
    inherit src;
    sourceRoot = "${src.name}/reims-vgpu";
    cargoHash = "sha256-zzMuO+3pTuus+VS/b5Nvc+W0sH+hpGuuHAEAcU+SJPU=";
    nativeBuildInputs = [
      pkg-config
      cmake
      python3
    ];
    dontUseCmakeConfigure = true;
    buildInputs = [
      sdl3
      vulkan-loader
      vulkan-headers
      libx11
      libxext
      libxscrnsaver
      libxtst
      libxcursor
      libxfixes
      libxi
      libxrandr
      libxkbcommon
      libxcb
    ];
    env.REIMS_VGPU_HEADLESS = "1";
    buildPhase = ''
      runHook preBuild
      unset JEMALLOC_OVERRIDE # set for other builds, to a path that is not here; the crate builds its own
      cargo rustc --offline --release -j "$NIX_BUILD_CORES" -p reims-vgpu-c --lib --crate-type cdylib \
        --no-default-features -- -C link-arg=-Wl,-soname,libreims_vgpu.so
      cargo build --offline --release -j "$NIX_BUILD_CORES" -p reims-vgpu-c -p reims-vgpu-vulkan --no-default-features \
        --bin reims-vgpu-compile
      runHook postBuild
    '';
    installPhase = ''
      runHook preInstall
      install -D target/release/libreims_vgpu_c.so $out/lib/libreims_vgpu.so
      install -D target/release/reims-vgpu-compile $out/bin/reims-vgpu-compile
      mkdir -p $out/include $out/share/licenses/reims-vgpu
      cp crates/reims-vgpu-graphics/include/*.h crates/reims-vgpu-c/include/*.h $out/include/
      cp -r guest/kext/src $out/include/kext
      cp -r LICENSE LICENSES $out/share/licenses/reims-vgpu/
      runHook postInstall
    '';
    doCheck = false; # its tests want a GPU
  };
in
stdenv.mkDerivation {
  pname = "russet-gpu";
  inherit (library) version;
  dontUnpack = true;
  nativeBuildInputs = [ patchelf ];
  buildInputs = [
    stdenv.cc.cc.lib
    vulkan-headers
  ];
  buildPhase = ''
    mkdir -p inc/android inc/media
    for h in android/data_space.h android/hardware_buffer.h android/native_window.h media/NdkImageReader.h; do
      printf '#pragma once\n#include "%s"\n' ${idroid}/gpu/host/linux/android_stubs.h > inc/$h
    done
    host=${idroid}/gpu/host
    $CXX -std=c++17 -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-missing-field-initializers \
      -I inc -I ${library}/include -I ${library}/include/kext -I ${idroid}/kernel \
      $host/gpu-host.cpp $host/linux/android_stubs.cpp $host/linux/keepalive.cpp \
      -o gpu-host -L ${library}/lib -lreims_vgpu -lpthread -ldl
  '';
  installPhase = ''
    install -D gpu-host $out/bin/gpu-host
    ln -s ${library}/bin/reims-vgpu-compile $out/bin/
    install -D ${library}/lib/libreims_vgpu.so -t $out/lib
    ln -s ${library}/share $out/share
  '';
  # The Vulkan loader is loaded by name at run time, by libreims_vgpu.so: only that file's own path counts for it. So the
  # library is copied here and gets it. After the fixup, which removes paths no needed library is in.
  postFixup = ''
    patchelf --add-rpath ${vulkan-loader}/lib $out/lib/libreims_vgpu.so
    patchelf --set-rpath $out/lib:$(patchelf --print-rpath $out/bin/gpu-host) $out/bin/gpu-host
  '';
  doInstallCheck = true;
  installCheckPhase = ''
    patchelf --print-rpath $out/lib/libreims_vgpu.so | grep -q ${vulkan-loader}/lib || { echo "no Vulkan loader"; exit 1; }
    patchelf --print-rpath $out/bin/gpu-host | grep -q $out/lib || { echo "gpu-host would load another library"; exit 1; }
  '';
  passthru = { inherit library src; };
  meta.mainProgram = "gpu-host";
}
