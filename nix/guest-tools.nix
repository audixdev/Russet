# SPDX-License-Identifier: GPL-3.0-or-later
# The macOS programs a machine needs that only Xcode builds: iDroid's, taken from the release that x86Sim 0.23.0 also
# uses (its build/retail.sh). Laid out as macOS's folders; NOTICE says where their source is.
{
  runCommand,
  fetchurl,
  unzip,
}:
let
  release =
    version: hash:
    fetchurl {
      url = "https://github.com/tiann/iDroid/releases/download/${version}/iDroid-${version}.apk";
      inherit hash;
    };
  # The Metal driver has to speak the same version as reims-vgpu in the flake's inputs.
  apk = release "v0.12.0" "sha256-OZDQNvR66/U5H6qYEqebXKWlNvcMf5PItMn1KP8/rag=";
in
runCommand "russet-guest-tools" { nativeBuildInputs = [ unzip ]; } ''
  unzip -q ${apk} 'assets/gpu-mac/*' 'assets/daemons-mac/*' 'assets/audio-mac/iDroidAudio.driver/*'
  mkdir -p $out/usr/libexec $out/Library/Audio/Plug-Ins/HAL $out/System/Library/Extensions
  for d in dns mac-input; do install -m755 assets/daemons-mac/idroid-$d $out/usr/libexec/; done
  cp -r assets/audio-mac/iDroidAudio.driver $out/Library/Audio/Plug-Ins/HAL/
  cp -r assets/gpu-mac/reims-graphics.bundle $out/System/Library/Extensions/
  chmod -R u+w $out
''
