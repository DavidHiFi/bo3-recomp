#!/bin/bash
# Syntax-checks the runtime (host side) for iOS arm64 without a Mac of our own: meant for the
# GitHub Actions macOS runner (.github/workflows/ios-check.yml). It lists what does not compile
# for Apple platforms; nothing is linked or run.
#   Needs: thirdparty/ (tools/fetch_deps.sh pieces: SDL3, Vulkan-Headers, volk, stb, zstd,
#   ffmpeg-src headers) and tools/XenonRecomp (XenonUtils headers).
# Locally (any clang) for the include paths only:  IOS_TARGET="--target=aarch64-linux-gnu" tools/ios_compile_check.sh
cd "$(dirname "$0")/.."
SDK_FLAGS=()
if [ -z "$IOS_TARGET" ]; then
    SDK_FLAGS=(-target arm64-apple-ios16.0 -isysroot "$(xcrun --sdk iphoneos --show-sdk-path)")
else
    SDK_FLAGS=($IOS_TARGET)
fi
CXX="${CXX:-clang++}"
INC=(-Iruntime/src -Itools/ios/ppc_stub -Itools/XenonRecomp/XenonUtils -Itools/XenonRecomp/thirdparty/disasm
     -Itools/XenonRecomp/thirdparty/simde -Iruntime/xenia -Ithirdparty/glslang -Ithirdparty/volk -Ithirdparty/stb
     -Ithirdparty/Vulkan-Headers/include -Ithirdparty/SDL3/include -Ithirdparty/ffmpeg-src -Ithirdparty/zstd/lib)
DEFS=(-DBO3_EXE_KIND=\"zm\" -DVK_NO_PROTOTYPES -DVK_USE_PLATFORM_METAL_EXT -DBO3_DEFAULT_SUPABASE_URL=\"\" -DBO3_DEFAULT_SUPABASE_KEY=\"\")
# Android / Windows only files
# (profiler: perf_event is Linux only, needs a stub)
SKIP='setup_jni\.cpp|hostos\.cpp|hostmem_win\.cpp|http_win\.cpp|net_win\.cpp|profiler\.cpp'
fail=0; total=0; : > ios_check_errors.txt
for f in $(ls runtime/src/*.cpp runtime/src/gpu/*.cpp runtime/src/zm/*.cpp | grep -Ev "$SKIP"); do
    total=$((total+1))
    if ! "$CXX" "${SDK_FLAGS[@]}" -std=c++20 -include runtime/src/apple_compat.h -fsyntax-only -w -ferror-limit=5 "${INC[@]}" "${DEFS[@]}" "$f" 2>>ios_check_errors.txt; then
        echo "FAIL $f"; fail=$((fail+1))
    fi
done
for f in $([ -z "$IOS_TARGET" ] && ls runtime/src/*.mm); do   # Objective-C++ (iOS glue; needs the Apple SDK)
    total=$((total+1))
    if ! "$CXX" "${SDK_FLAGS[@]}" -x objective-c++ -fobjc-arc -std=c++20 -include runtime/src/apple_compat.h -fsyntax-only -w -ferror-limit=5 "${INC[@]}" "${DEFS[@]}" "$f" 2>>ios_check_errors.txt; then
        echo "FAIL $f"; fail=$((fail+1))
    fi
done
echo "iOS syntax check: $((total-fail))/$total files compile (errors in ios_check_errors.txt)"
[ "$fail" -eq 0 ]
