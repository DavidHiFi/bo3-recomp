#!/bin/bash
# FFmpeg 7.1.1 for iOS arm64 (static, only the XMA2 decoder) -> thirdparty/ffmpeg-ios/{lib,include}. Needs macOS + Xcode.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VER=7.1.1
WORK="$ROOT/thirdparty/ffmpeg-ios-build"
OUT="$ROOT/thirdparty/ffmpeg-ios"
SDK="$(xcrun --sdk iphoneos --show-sdk-path)"
mkdir -p "$WORK" "$OUT"
cd "$WORK"
[ -f ffmpeg-$VER.tar.xz ] || curl -sL -o ffmpeg-$VER.tar.xz https://ffmpeg.org/releases/ffmpeg-$VER.tar.xz
[ -d ffmpeg-$VER ] || tar xf ffmpeg-$VER.tar.xz
cd ffmpeg-$VER
CF="-arch arm64 -miphoneos-version-min=16.0 -isysroot $SDK"
./configure --prefix="$OUT" --target-os=darwin --arch=arm64 --enable-cross-compile \
    --cc="xcrun --sdk iphoneos clang" --extra-cflags="$CF" --extra-ldflags="$CF" \
    --enable-static --disable-shared --disable-programs --disable-doc --disable-everything \
    --disable-avdevice --disable-avformat --disable-swscale --disable-swresample --disable-postproc --disable-avfilter \
    --disable-network --disable-iconv --disable-securetransport --disable-videotoolbox --disable-audiotoolbox \
    --enable-decoder=xma2 --enable-pic
make -j"$(sysctl -n hw.ncpu)"
make install
echo "FFmpeg for iOS in $OUT"
