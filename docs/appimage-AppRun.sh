#!/bin/sh
# Runs the launcher from the folder that holds the AppImage: "instalar/", the installed game data and
# bo3recomp.ini live there (the launcher starts bo3_mp / bo3_zm, which install the game on the first run).
HERE="$(dirname "$(readlink -f "$0")")"
cd "$(dirname "${APPIMAGE:-$0}")" || exit 1
exec "$HERE/usr/bin/bo3_mp" --launcher "$@"
