#!/bin/bash
# Created by Claude Opus 5.5 on 2026-12-22.
# Compiles shaders/src/* to shaders/out/<name>.spv (vkh::ShaderModule loads <exe>/../shaders/out/<name>.spv).
set -e
cd "$(dirname "$0")"
mkdir -p out
fail=0
for f in src/*; do
    n=$(basename "$f")
    if ! glslangValidator --target-env vulkan1.2 -Iinclude -o "out/$n.spv" "$f" > "/tmp/glsl_$n.log" 2>&1; then
        echo "FAIL $n"; grep -E "ERROR" "/tmp/glsl_$n.log" | head -20; fail=1
    fi
done
exit $fail
