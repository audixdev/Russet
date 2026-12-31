# SPDX-License-Identifier: GPL-3.0-or-later
# Russet itself, with the parts the other files here build.
{
  lib,
  llvmPackages,
  cmake,
  ninja,
  python3,
  boost,
  curl,
  zlib,
  sdl3,
  qt6,
  glibc,
  systemd,
  fwprep,
  gpu,
  guest-tools,
  dynarmic,
  source,
}:
llvmPackages.stdenv.mkDerivation {
  pname = "russet";
  version = builtins.head (builtins.match ".*project\\(russet VERSION ([0-9.]+).*" (builtins.readFile "${source}/CMakeLists.txt"));
  src = lib.fileset.toSource {
    root = source;
    fileset = lib.fileset.unions (
      map (p: source + "/${p}") [
        "CMakeLists.txt"
        "src"
        "icore"
        "packaging"
        "branding"
        "tools/arm64-run"
        "tools/panel"
        "LICENSE"
        "NOTICE"
        "UPSTREAM.md"
      ]
    );
  };
  nativeBuildInputs = [
    cmake
    ninja
    python3
    llvmPackages.lld
    llvmPackages.llvm
    qt6.wrapQtAppsHook
  ];
  buildInputs = [
    boost
    curl
    zlib
    sdl3
    qt6.qtbase
    qt6.qtsvg
    qt6.qtwayland
  ];
  env = {
    RUSSET_DYNARMIC = "${dynarmic}";
    RUSSET_STATIC_LIBC = "${glibc.static}";
  };
  hardeningDisable = [ "all" ]; # iCore lays out its own address space, and has no use for the checks
  cmakeFlags = [ "-DBUILD_TESTING=OFF" ];
  dontWrapQtApps = true;
  postInstall = ''
    ln -s ${fwprep}/bin/fwprep ${guest-tools} ${gpu} $out/libexec/russet/
    mv $out/libexec/russet/*-russet-guest-tools $out/libexec/russet/guest-tools
    mv $out/libexec/russet/*-russet-gpu-* $out/libexec/russet/gpu
  '';
  # systemd-run holds macOS to its share of memory
  postFixup = ''
    wrapQtApp $out/bin/russet --prefix PATH : ${lib.makeBinPath [ systemd ]}
  '';
  meta = {
    description = "Runs macOS from an Apple Silicon IPSW on x86-64 Linux";
    homepage = "https://github.com/audixdev/Russet";
    license = lib.licenses.gpl3Plus;
    platforms = [ "x86_64-linux" ];
    mainProgram = "russet";
  };
}
