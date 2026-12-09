#!/bin/bash
# Package the personal device build for development signing.
set -euo pipefail
cd "$(dirname "$0")/.."
device=build/iphone-device
sdk=build/ios-sdk-source/out/mac-arm64
mvk=build/ios-vulkan/MoltenVK/MoltenVK/dynamic/MoltenVK.xcframework/ios-arm64/MoltenVK.framework
stage=$(mktemp -d "$PWD/build/iphone-stage.XXXXXX")
trap 'rm -rf "$stage"' EXIT
app="$stage/Payload/FarCry3Mobile.app"
main="$device/FarCry3Mobile.app/FarCry3Mobile"
test -x "$main"
mkdir -p "$app/Frameworks" "$app/game-performance" dist/ios
cp "$main" "$app/"
cp ios/Info.plist "$app/"
cp -R build/ios-sdk-source/docs/licenses "$app/licenses"
cp build/ios-sdk-source/LICENSE "$app/licenses/ReXGlue-LICENSE"
for spec in "120 AppIcon60@2x" "180 AppIcon60@3x" "152 AppIcon76@2x" "167 AppIcon83.5@2x"; do
  read -r size name <<< "$spec"
  sips -s format png -z "$size" "$size" resources/FarCry3.icns --out "$app/$name.png" >/dev/null
done
cp ios/FarCry3.toml resources/{gamecontrollerdb.txt,gamecontrollerdb-LICENSE.txt} "$app/"
python3 tools/prepare-opening-audio.py assets/worlds/fc3_main/fc3_main.dat "$app/opening-en.pcm" "$(command -v ffmpeg)"
for entry in assets/*; do
  [[ ${entry##*/} == '$SystemUpdate' ]] && continue
  cp -cR "$entry" "$app/game-performance/"
done
find "$app/game-performance" -name .DS_Store -delete
python3 tools/prepare-render-profile.py assets "$app/game-performance/"
cp -R "$mvk" "$app/Frameworks/"
for module in rexbase rexppc rexkernel rexxam rexxbdm rexapp rexfilesystem rexhid rexapu rexui rexgpu rexapu-sdl3 rexhid-sdl3 rexui-sdl3 rexgpu-xenos-vulkan SDL3.0; do
  lib="$app/Frameworks/lib$module.dylib"
  cp "$sdk/lib$module.dylib" "$lib"
  while read -r path; do
    case "$path" in
      /*) install_name_tool -delete_rpath "$path" "$lib" ;;
    esac
  done < <(otool -l "$lib" | awk '/cmd LC_RPATH/{getline; getline; print $2}')
done
for binary in "$app/FarCry3Mobile" "$app/Frameworks/"*.dylib "$app/Frameworks/MoltenVK.framework/MoltenVK"; do
  xcrun vtool -show-build "$binary" | grep -Eq 'platform IOS$'
  while read -r dependency; do
    case "$dependency" in
      @rpath/*) test -f "$app/Frameworks/${dependency#@rpath/}" ;;
      /usr/lib/*|/System/Library/*) ;;
      *) echo "Unexpected dependency: $dependency" >&2; exit 1 ;;
    esac
  done < <(otool -L "$binary" | tail -n +2 | awk '{print $1}')
done
identity=-
entitlements=${FC3_ENTITLEMENTS:-ios/FarCry3.entitlements}
archive=FarCry3-development
if [[ -n "${FC3_PROFILE:-}" ]]; then
  : "${FC3_SIGNING_IDENTITY:?Set to the SHA-1 of your Apple Development certificate}"
  security cms -D -i "$FC3_PROFILE" > "$stage/profile.plist"
  python3 - "$stage/profile.plist" "$entitlements" "$stage/sign.plist" "$FC3_SIGNING_IDENTITY" <<'PYPROFILE'
import datetime, fnmatch, hashlib, plistlib, sys
from pathlib import Path

profile_file, requested_file, output_file, identity = sys.argv[1:]
profile = plistlib.loads(Path(profile_file).read_bytes())
requested = plistlib.loads(Path(requested_file).read_bytes())
allowed = profile["Entitlements"]
prefix = profile["ApplicationIdentifierPrefix"][0]
app_id = prefix + ".local.srishantkumar.farcry3"
if profile["ExpirationDate"] <= datetime.datetime.now(datetime.timezone.utc).replace(tzinfo=None):
    sys.exit("The provisioning profile expired")
if identity.lower() not in {hashlib.sha1(cert).hexdigest() for cert in profile["DeveloperCertificates"]}:
    sys.exit("The provisioning profile does not authorize this development certificate")
if not fnmatch.fnmatchcase(app_id, allowed["application-identifier"]):
    sys.exit("The provisioning profile does not cover the Far Cry 3 bundle identifier")
if not all(allowed.get(key) is True for key in requested):
    sys.exit("The provisioning profile does not grant the requested guest memory capabilities")
requested["application-identifier"] = app_id
requested["com.apple.developer.team-identifier"] = allowed["com.apple.developer.team-identifier"]
requested["get-task-allow"] = allowed.get("get-task-allow", False)
Path(output_file).write_bytes(plistlib.dumps(requested))
PYPROFILE
  cp "$FC3_PROFILE" "$app/embedded.mobileprovision"
  entitlements="$stage/sign.plist"
  identity="$FC3_SIGNING_IDENTITY"
  archive=FarCry3-provisioned
fi
for library in "$app/Frameworks/"*.dylib "$app/Frameworks/MoltenVK.framework"; do
  codesign --force --sign "$identity" "$library"
done
codesign --force --sign "$identity" --entitlements "$entitlements" "$app"
codesign --verify --deep --strict "$app"
(cd "$stage" && COPYFILE_DISABLE=1 zip -q -1 -r FarCry3.ipa Payload)
unzip -tq "$stage/FarCry3.ipa"
mv "$stage/FarCry3.ipa" "dist/ios/$archive.ipa"
