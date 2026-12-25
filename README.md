# biome-sim (vulkan-helper P0 demo)

Created by Claude Opus 5.5 on 2026-12-22.

## extern/ (not included)
| path | source |
|---|---|
| extern/vulkan-helper | merutilm/vulkan-helper + 0001-feat-P0-extensions-for-GPU-driven-terrain-biome-sim.patch |
| extern/imgui | ocornut/imgui @ 4ae4a14 (same as RFF-2.0) |
| extern/stb | nothings/stb @ 2186693 (same as RFF-2.0) |
| extern/VulkanMemoryAllocator | GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator (header only) |
| extern/Transvoxel | EricLengyel/Transvoxel (MIT, tables -> shaders/include/transvoxel_tables.glsl) |

## build / run
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
    ./bin/BiomeSim

Requires glslangValidator (shaders/compile.sh runs as part of the build).

## keys
Esc 설정 · F3 디버그 정보 · WASD 이동 · Q/E 하강/상승 · Shift 4배 · 마우스 왼쪽 드래그/방향키 시점

## fonts
res/fonts: Pretendard (SIL Open Font License 1.1, see Pretendard-LICENSE.txt)
