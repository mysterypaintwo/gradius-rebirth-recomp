#!/usr/bin/env bash
# Assemble the ReBirthNX release zips from local builds.
#
#   tools/package_release.sh [version]
#
# Expected build outputs (see README.md):
#   src/build-nx/gradius.nro     Switch 1
#   src/build-nx2/gradius.nro    Switch 2
#   src/build-mac/Gradius ReBirth.app
#
# Three zips are written to release/:
#   ReBirthNX-<version>-switch.zip
#   ReBirthNX-<version>-switch2.zip
#   ReBirthNX-<version>-macos.zip
#
# They contain no game data.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
version="${1:-1.0.0}"
stage="$root/release/stage"

nro1="$root/src/build-nx/gradius.nro"
nro2="$root/src/build-nx2/gradius.nro"
app="$root/src/build-mac/Gradius ReBirth.app"

for f in "$nro1" "$nro2" "$app"; do
  if [ ! -e "$f" ]; then
    echo "missing build output: $f" >&2
    echo "build all targets first (README.md, Building)" >&2
    exit 1
  fi
done

rm -rf "$stage"
mkdir -p "$stage/switch1/switch/GradiusNX" "$stage/switch2/switch/GradiusNX2" "$stage/macos"

# Switch 1
cp "$nro1" "$stage/switch1/switch/GradiusNX/gradius.nro"
sed "s/@VERSION@/$version/" "$root/dist/README-switch.txt" > "$stage/switch1/switch/GradiusNX/README.txt"

# Switch 2
cp "$nro2" "$stage/switch2/switch/GradiusNX2/gradius.nro"
sed "s/@VERSION@/$version/" "$root/dist/README-switch2.txt" > "$stage/switch2/switch/GradiusNX2/README.txt"

# macOS. Sign the bundle ad hoc so the arm64 app launches on a clean machine.
cp -R "$app" "$stage/macos/"
if command -v codesign >/dev/null 2>&1; then
  codesign --force --deep --sign - "$stage/macos/Gradius ReBirth.app" >/dev/null
fi
sed "s/@VERSION@/$version/" "$root/dist/README-macos.txt" > "$stage/macos/README.txt"

# Shared documents
for d in "$stage/switch1/switch/GradiusNX" "$stage/switch2/switch/GradiusNX2" "$stage/macos"; do
  cp "$root/LICENSE" "$root/THIRD_PARTY_NOTICES.md" "$root/src/runtime/ipl-font-licenses.txt" "$d/"
done

# No Finder metadata in the archive.
find "$stage" -name .DS_Store -delete

mkdir -p "$root/release"
out_switch1="$root/release/ReBirthNX-$version-switch.zip"
out_switch2="$root/release/ReBirthNX-$version-switch2.zip"
out_macos="$root/release/ReBirthNX-$version-macos.zip"
rm -f "$out_switch1" "$out_switch2" "$out_macos"

(cd "$stage/switch1" && cmake -E tar cf "$out_switch1" --format=zip switch)
(cd "$stage/switch2" && cmake -E tar cf "$out_switch2" --format=zip switch)
(cd "$stage/macos" && cmake -E tar cf "$out_macos" --format=zip \
  "Gradius ReBirth.app" README.txt LICENSE THIRD_PARTY_NOTICES.md ipl-font-licenses.txt)

for out in "$out_switch1" "$out_switch2" "$out_macos"; do
  echo "wrote $out"
  unzip -l "$out" | tail -n +1 | head -12
done
