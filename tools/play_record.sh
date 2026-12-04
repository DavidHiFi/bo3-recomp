#!/bin/bash
# Play normally and let the game record what it uses, to enlarge the shader base pack (tools/make_shader_pack.py):
#   tools/play_record.sh zm       (or mp)      then play a few rounds / several maps and close the game
# It leaves shaderdump/ (the microcode of every shader seen) and shadercache/pipelines_<game>_<map>.list; then:
#   tools/make_shader_pack.py zm shaderdump shadercache -o assets/shaderbase/shaderbase_zm.pack
cd "$(dirname "$0")/.."
G=${1:-zm}
mkdir -p shaderdump
BO3_DUMP_SHADERS=shaderdump BO3_SHADER_PRELOAD=1 BO3_NO_COMMUNITY_LISTS=1 exec build/bo3_$G "${@:2}"
