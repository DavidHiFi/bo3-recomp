#!/bin/bash
# Release packages -> dist/:
#   BO3Recomp-<ver>-x86_64.AppImage   Linux, one AppImage with the launcher and both modes (no game files)
#   BO3Recomp-<ver>-Android.apk        Multiplayer + Zombies (one app, two icons, one copy of the data)
# The online backend (Supabase URL + publishable key) comes from release.conf (not in git).
#   tools/make_release.sh v0.1.0
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
VER="${1:?usage: tools/make_release.sh <version>}"
[ -f release.conf ] && . ./release.conf
DEFS=(-DBO3_PUBLIC=ON -DBO3_DEFAULT_SUPABASE_URL="${SUPABASE_URL:-}" -DBO3_DEFAULT_SUPABASE_KEY="${SUPABASE_KEY:-}")

# (the local build folders go back to private builds at their next compile)
cleanup() { cmake -S "$ROOT" -B "$ROOT/build" -DBO3_PUBLIC=OFF > /dev/null; cmake -S "$ROOT" -B "$ROOT/build-android" -DBO3_PUBLIC=OFF > /dev/null; }
trap cleanup EXIT

echo "==> Linux"
cmake -S . -B build "${DEFS[@]}" > /dev/null
cmake --build build -j"$(nproc)"
echo "==> Android"
cmake -S . -B build-android "${DEFS[@]}" > /dev/null
cmake --build build-android -j"$(nproc)"
BO3_PUBLIC=1 tools/package_android.sh > /dev/null

OUT=dist/$VER
rm -rf "$OUT"
mkdir -p "$OUT"

# Linux: a single AppImage (double-click; the binaries need only glibc/libm).
# appimagetool is downloaded once into tools/cache/ (not in git).
AIT=tools/cache/appimagetool-x86_64.AppImage
if [ ! -x "$AIT" ]; then
    mkdir -p tools/cache
    curl -sL -o "$AIT" "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage"
    chmod +x "$AIT"
fi
# One AppImage with both binaries: its entry is the launcher window (bo3_mp --launcher: play, account, server,
# settings, installation), which starts bo3_mp / bo3_zm as child processes.
D=$(mktemp -d)/BO3Recomp.AppDir
mkdir -p "$D/usr/bin"
for g in mp zm; do
    strip -o "$D/usr/bin/bo3_$g" build/bo3_$g
    chmod +x "$D/usr/bin/bo3_$g"
done
cp android/res/mipmap-xxxhdpi/ic_mp.png "$D/bo3recomp.png"
cp docs/appimage-AppRun.sh "$D/AppRun"
printf '[Desktop Entry]\nType=Application\nName=BO3 Recomp\nExec=bo3_mp --launcher\nIcon=bo3recomp\nCategories=Game;\nTerminal=false\n' > "$D/bo3recomp.desktop"
chmod +x "$D/AppRun"
ARCH=x86_64 "$AIT" --appimage-extract-and-run "$D" "$OUT/BO3Recomp-$VER-x86_64.AppImage" > /dev/null
cp build-android/bo3recomp.apk "$OUT/BO3Recomp-$VER-Android.apk"
( cd "$OUT" && sha256sum BO3Recomp-* > SHA256SUMS.txt )
ls -la "$OUT"
