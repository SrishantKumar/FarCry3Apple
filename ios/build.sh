#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
sdk=build/ios-sdk-source
mkdir -p build
if [[ ! -d "$sdk/.git" ]]; then
  git clone --depth 1 --branch v0.13.1 https://github.com/rexglue/rexglue-sdk.git "$sdk"
fi
test "$(git -C "$sdk" rev-parse HEAD)" = 0834472ee354e10b90555019c89a921dc14369f0
git -C "$sdk" submodule update --init --depth 1 --jobs 2
for patch in tools/rexglue-0.13.1-*.patch ios/rexglue-ios.patch; do
  if ! git -C "$sdk" apply --reverse --check "$root/$patch" 2>/dev/null; then
    git -C "$sdk" apply "$root/$patch"
  fi
done
if [[ ! -d build/ios-vulkan/MoltenVK ]]; then
  curl --fail --location --retry 2 https://github.com/KhronosGroup/MoltenVK/releases/download/v1.4.1/MoltenVK-ios.tar -o build/MoltenVK-ios.tar
  mkdir -p build/ios-vulkan
  tar xf build/MoltenVK-ios.tar -C build/ios-vulkan
fi
cmake -G 'Unix Makefiles' -S ios -B build/iphone-device -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=18.0 -DCMAKE_BUILD_TYPE=Release
cmake --build build/iphone-device --target FarCry3Mobile --parallel 2
