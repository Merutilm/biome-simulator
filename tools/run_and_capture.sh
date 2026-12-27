#!/bin/bash
# Created by Claude Opus 5.5 on 2026-12-22.
# Runs BiomeSim on a virtual X display (lavapipe), waits for BIOME_SIM_READY, captures the screen.
set -u
OUT=${1:-screenshot.png}
W=${W:-2560}; H=${H:-1440}
Xvfb :99 -screen 0 ${W}x${H}x24 -nolisten tcp >/tmp/xvfb.log 2>&1 &
XVFB=$!
sleep 1
export DISPLAY=:99
export VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json
export LP_NUM_THREADS=2
${BIN:-./cmake-build-release/bin/BiomeSim} > /tmp/biome.log 2>&1 &
APP=$!
for i in $(seq 1 ${WAIT:-900}); do
    if grep -q BIOME_SIM_READY /tmp/biome.log; then break; fi
    if ! kill -0 $APP 2>/dev/null; then echo "app exited"; break; fi
    sleep 1
done
sleep 2
import -window root "$OUT" && echo "captured $OUT"
kill $APP 2>/dev/null; wait $APP 2>/dev/null
kill $XVFB 2>/dev/null
cat /tmp/biome.log | tail -30
