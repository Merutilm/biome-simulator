#!/bin/bash
# Created by Claude Opus 5.5 on 2026-12-22.
# Modified by Claude Opus 5.6 on 2026-12-28.
# compile.sh <directory>: compiles shaders/src/* to <directory>/<name>.spv (vkh::ShaderModule loads
# <exe>/../shaders/out/<name>.spv).
set -e
mkdir -p "${1:?output directory missing}"
out=$(cd "$1" && pwd)
cd "$(dirname "$0")"
fail=0
for f in src/*; do
    n=$(basename "$f")
    if ! log=$(glslangValidator --target-env vulkan1.2 -Iinclude -o "$out/$n.spv" "$f" 2>&1); then
        echo "FAIL $n"; grep -E "ERROR" <<< "$log" | head -20; fail=1
    fi
done

# far plants need little of what the near ones do (FAR_PLANTS)
glslangValidator --target-env vulkan1.2 -Iinclude -DFAR_PLANTS -o "$out/far_plants.vert.spv" src/vegetation.vert > /dev/null || fail=1

# the grass shares the shading of the plants (GRASS_PASS)
glslangValidator --target-env vulkan1.2 -Iinclude -DGRASS_PASS -o "$out/grass.frag.spv" src/vegetation.frag > /dev/null || fail=1

# the driver takes 50 s for it, 20 s when its functions are inlined already; the others gain nothing (measured)
if command -v spirv-opt > /dev/null; then
    spirv-opt -O "$out/grass_generate.comp.spv" -o "$out/grass_generate.comp.spv" || fail=1
fi
exit $fail
