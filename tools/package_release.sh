#!/usr/bin/env bash
# Assemble the ReBirthNX release zip from local builds.
#
#   tools/package_release.sh [version]
#
# Expected build outputs (see README.md):
#   src/build-nx/gradius.nro     Switch 1
#   src/build-nx2/gradius.nro    Switch 2
#   src/build-mac/Gradius ReBirth.app
#
# The zip contains no game data. It is written to release/ReBirthNX-<version>.zip.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
version="${1:-1.0.0}"
out="$root/release/ReBirthNX-$version.zip"
stage="$root/release/stage/ReBirthNX-$version"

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
mkdir -p "$stage"
mkdir -p "$stage/switch/GradiusNX" "$stage/switch/GradiusNX2" "$stage/macOS"

# Switch 1
cp "$nro1" "$stage/switch/GradiusNX/gradius.nro"
sed "s/@VERSION@/$version/" "$root/dist/README-switch.txt" > "$stage/switch/GradiusNX/README.txt"

# Switch 2
cp "$nro2" "$stage/switch/GradiusNX2/gradius.nro"
sed "s/@VERSION@/$version/" "$root/dist/README-switch2.txt" > "$stage/switch/GradiusNX2/README.txt"

# macOS. Sign the bundle ad hoc so the arm64 app launches on a clean machine.
cp -R "$app" "$stage/macOS/"
if command -v codesign >/dev/null 2>&1; then
  codesign --force --deep --sign - "$stage/macOS/Gradius ReBirth.app" >/dev/null
fi
sed "s/@VERSION@/$version/" "$root/dist/README-macos.txt" > "$stage/macOS/README.txt"

# Shared documents
sed "s/@VERSION@/$version/" "$root/dist/README.txt" > "$stage/README.txt"
for d in "$stage/switch/GradiusNX" "$stage/switch/GradiusNX2" "$stage/macOS"; do
  cp "$root/LICENSE" "$root/THIRD_PARTY_NOTICES.md" "$root/src/runtime/ipl-font-licenses.txt" "$d/"
done

# No Finder metadata in the archive.
find "$stage" -name .DS_Store -delete

mkdir -p "$root/release"
rm -f "$out"
(cd "$root/release/stage" && cmake -E tar cf "$out" --format=zip "ReBirthNX-$version")

echo "wrote $out"
unzip -l "$out" | tail -n +1 | head -20
