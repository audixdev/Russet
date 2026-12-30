# SPDX-License-Identifier: GPL-3.0-or-later
# iDroid's firmware tool, from x86Sim's fork. Its with-apfs.sh patches the go-apfs module at build time; Nix fetches
# modules beforehand, so the same patches go onto the vendored copy here.
{
  buildGoModule,
  idroid,
  patchutils,
  zlib,
}:
buildGoModule {
  pname = "fwprep";
  version = "0-unstable-${builtins.substring 0 7 idroid.rev}";
  src = "${idroid}/tools/fwprep";
  vendorHash = "sha256-5oQ2+JJSHsFWfAgEC8AYAQeuRvoqfEk512s6B6wqmHA=";
  preBuild = ''
    chmod -R u+w vendor
    for p in go-apfs.patch go-apfs-owner.patch go-apfs-meta.patch; do
      # vendoring leaves the module's tests out
      filterdiff -x "*_test.go" $p | patch -s -f -F 0 -d vendor/github.com/blacktop/go-apfs -p1
    done
  '';
  nativeBuildInputs = [ patchutils ];
  buildInputs = [ zlib ];
  overrideModAttrs = _: { preBuild = ""; };
  doCheck = false; # run in the dev shell: some of its tests need user namespaces, which the build sandbox may lack
  meta.mainProgram = "fwprep";
}
