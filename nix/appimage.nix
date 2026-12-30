# SPDX-License-Identifier: GPL-3.0-or-later
# The AppImage: the Nix package with all it needs, and packaging/apprun.c to start it from there.
{
  runCommand,
  pkgsStatic,
  fetchurl,
  closureInfo,
  squashfsTools,
  mesa,
  russet,
  source,
}:
let
  # Mounts the image. Static, so it starts on NixOS as well.
  runtime = fetchurl {
    url = "https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64";
    sha256 = "2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d";
  };
  apprun = pkgsStatic.stdenv.mkDerivation {
    name = "russet-apprun";
    dontUnpack = true;
    buildPhase = ''
      icds=$(ls ${mesa}/share/vulkan/icd.d/{radeon,intel}_icd*.json | paste -sd:)
      $CC -O2 -Wall -static ${source}/packaging/apprun.c -DMESA=\"${mesa}\" "-DMESA_VULKAN=\"$icds\"" -o AppRun
    '';
    installPhase = "install -D AppRun $out";
  };
  closure = closureInfo {
    rootPaths = [
      russet
      mesa
    ];
  };
in
runCommand "Russet-${russet.version}-x86_64.AppImage" { nativeBuildInputs = [ squashfsTools ]; } ''
  mkdir -p dir/nix/store
  xargs cp -a -t dir/nix/store < ${closure}/store-paths
  cp ${apprun} dir/AppRun
  ln -s ${russet}/bin/russet dir/entry
  cp ${russet}/share/applications/*.desktop dir/
  cp ${russet}/share/icons/hicolor/scalable/apps/*.svg dir/
  ln -s io.github.audixdev.Russet.svg dir/.DirIcon
  mksquashfs dir image -root-owned -noappend -comp zstd -Xcompression-level 15 -b 1M -no-progress
  cat ${runtime} image > $out
  chmod +x $out
''
