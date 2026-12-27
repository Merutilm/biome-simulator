#!/bin/bash
# Created by Claude Opus 5.5 on 2026-12-23.
# Eye adaptation sequence: runs BiomeSim with BIOME_SIM_SWING, captures the screen after the listed swing frames.
# usage: FRAMES="0 3 9 19" tools/run_swing.sh prefix
set -u
PREFIX=${1:-swing}
W=${W:-2560}; H=${H:-1440}
Xvfb :99 -screen 0 ${W}x${H}x24 -nolisten tcp >/tmp/xvfb.log 2>&1 &
XVFB=$!
sleep 1
export DISPLAY=:99 VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json LP_NUM_THREADS=2
${BIN:-./cmake-build-release/bin/BiomeSim} > /tmp/biome.log 2>&1 &
APP=$!
for f in ${FRAMES:-0 3 9 19}; do
    next=$((f + 1)) # frame f is presented once frame f+1 starts
    for i in $(seq 1 5400); do
        grep -q "\[swing\] frame $next\$" /tmp/biome.log && break
        kill -0 $APP 2>/dev/null || { echo "app exited"; break 2; }
        sleep 1
    done
    import -window root "${PREFIX}_$f.png" && echo "captured ${PREFIX}_$f.png"
done
kill $APP 2>/dev/null; wait $APP 2>/dev/null
kill $XVFB 2>/dev/null
