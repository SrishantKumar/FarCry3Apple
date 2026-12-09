#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
app="build/FarCry3.app"
test -x "$app/Contents/MacOS/FarCry3"
test -s "$app/Contents/Resources/game/worlds/fc3_main/fc3_main.dat"
mkdir -p dist
target="${1:-dist/Far Cry 3.dmg}"
if [[ -e "$target" || -L "$target" ]]; then
  echo "Disk image already exists: $target. Supply a new release filename." >&2
  exit 1
fi
stage=$(mktemp -d "${TMPDIR:-/tmp}/farcry3-dmg.XXXXXX")
trap 'rm -rf "$stage"' EXIT
ditto "$app" "$stage/Far Cry 3.app"
contents="$stage/Far Cry 3.app/Contents"
# Keep the SDK's Vulkan discovery path while storing its JSON under Resources.
mv "$contents/MacOS/vulkan" "$contents/Resources/vulkan"
ln -s ../Resources/vulkan "$contents/MacOS/vulkan"
find "$stage/Far Cry 3.app" -name .DS_Store -delete
for lib in "$contents/MacOS/"*.dylib "$contents/Resources/vulkan/lib/"*.dylib; do
  codesign --force --sign - "$lib"
done
codesign --force --sign - "$stage/Far Cry 3.app"
codesign --verify --deep --strict "$stage/Far Cry 3.app"
ln -s /Applications "$stage/Applications"
image_dir=$(mktemp -d "$PWD/dist/package.XXXXXX")
trap 'rm -rf "$stage" "$image_dir"' EXIT
image="$image_dir/Far Cry 3.dmg"
hdiutil create -fs HFS+ -format ULFO -volname "Far Cry 3" -srcfolder "$stage" "$image"
hdiutil verify "$image"
# Publish atomically. A concurrent packager cannot replace an existing image.
ln "$image" "$target"
