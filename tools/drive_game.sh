#!/bin/bash
# Closed-loop driving of a running bo3_zm / bo3_mp (menus are not ready at the same second on every run, so a timed
# BO3_AUTOPRESS is fragile): start the game with
#   BO3_NO_ACCOUNT_PROMPT=1 BO3_RENDER_SCALE=1 BO3_PRESS_FILE=/tmp/bo3_press.txt BO3_SHOT_FILE=/tmp/bo3_shotreq build/bo3_mp &
# then, from another shell:   tools/drive_game.sh press "A,DOWN,DOWN"     (buttons: A B X Y UP DOWN LEFT RIGHT LB RB LT RT START LSU...; "A~1.5" = held 1.5 s)
#                             tools/drive_game.sh shot name              (writes /tmp/bo3_shots/name.ppm and a half size name.png; look at it, decide the next press)
# MP: main menu -> A (Multiplayer) -> DOWN,DOWN -> A (Freerun) -> A (Start run) -> the map loads in ~25 s.
mkdir -p /tmp/bo3_shots
case "$1" in
  press) echo "$2" > /tmp/bo3_press.txt; sleep 2.5;;
  shot) rm -f /tmp/bo3_shots/$2.ppm; echo "/tmp/bo3_shots/$2.ppm" > /tmp/bo3_shotreq
        for i in $(seq 1 40); do [ -f /tmp/bo3_shots/$2.ppm ] && break; sleep 0.5; done; sleep 0.5
        python3 -c "from PIL import Image; Image.open('/tmp/bo3_shots/$2.ppm').convert('RGB').resize((640,360)).save('/tmp/bo3_shots/$2.png')";;
esac
