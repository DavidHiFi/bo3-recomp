#!/bin/bash
# MoltenVK (Vulkan on Metal) dynamic library for iOS arm64 -> thirdparty/MoltenVK-ios/MoltenVK.framework, bundled in the app
# (the official release archive MoltenVK-ios.tar). Dynamic: a static MoltenVK clashes with volk's vk* function pointers.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/thirdparty/MoltenVK-ios"
mkdir -p "$OUT" && cd "$OUT"
gh release download -R KhronosGroup/MoltenVK -p 'MoltenVK-ios.tar' --clobber
tar xf MoltenVK-ios.tar
FW="$(find . -path '*dynamic/MoltenVK.xcframework/ios-arm64/MoltenVK.framework' -type d | head -1)"
[ -n "$FW" ] || { echo "MoltenVK.framework (ios-arm64, dynamic) not found in the archive"; tar tf MoltenVK-ios.tar | head -30; exit 1; }
rm -rf "$OUT/MoltenVK.framework" && cp -R "$FW" "$OUT/MoltenVK.framework"
echo "MoltenVK for iOS: $OUT/MoltenVK.framework"
