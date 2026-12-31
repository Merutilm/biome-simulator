# biome-sim (vulkan-helper P0 demo)

Created by Claude Opus 5.5 on 2026-12-22.

## extern/ (git submodules)
| path | source |
|---|---|
| extern/vulkan-helper | merutilm/vulkan-helper |
| extern/imgui | ocornut/imgui @ 4ae4a14 |
| extern/stb | nothings/stb @ 2186693 (same as RFF-2.0) |
| extern/vma | GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator @ v3.5.0 (header only) |
| extern/Transvoxel | EricLengyel/Transvoxel @ 51a494f (MIT, tables -> shaders/include/transvoxel_tables.glsl) |

    git submodule update --init

## build / run
    cmake -S . -B cmake-build-release -DCMAKE_BUILD_TYPE=Release && cmake --build cmake-build-release -j
    ./cmake-build-release/bin/BiomeSim

Everything a build makes stays in its cmake-build-* directory: bin/BiomeSim, shaders/out/, res/ (a copy).

CPU tests (no GPU needed): cmake --build cmake-build-release --target BiomeSimTests && ctest --test-dir cmake-build-release -R placement
The same world in C++ and in the shaders (GPU, no window, 40 s): cmake --build cmake-build-release --target BiomeSimMirrorTests && ctest --test-dir cmake-build-release -R mirror

Requires glslangValidator (shaders/compile.sh runs as part of the build).

## keys
Esc 설정 · F3 디버그 모드 (켜져 있을 때만 비행과 순간이동 가능: Esc의 이동 탭, 지도 클릭. 비행 중 키를 누르고 있는 동안 점점 빨라짐, 최고 5 km/s) · WASD 이동 · 마우스/방향키 시점 · Space 점프/상승 · Space 두 번(또는 F) 비행 전환(F3) · Ctrl 천천히 걷기/하강 · Shift 달리기 1.5배 (걷기 6 m/s, 달리기 9 m/s 고정; F3이 켜져 있으면 설정의 이동 속도) · L 머리등 · M 전체 지도 (C 구름 표시, V 동굴 종류, 끌기 이동, 휠 확대·축소, F3이 켜져 있으면 클릭으로 순간이동)

## fonts
res/fonts: Pretendard (SIL Open Font License 1.1, see Pretendard-LICENSE.txt)

## materials
materials/: 26 scanned surfaces from Poly Haven (CC0, see materials/LICENSE.txt). The build packs them together with the
computed layers (tools/material_pack) into res/materials.bin: 32 layers of 1024 x 1024 texels, BC7 with mip levels, 85 MB.
A new layer: MaterialLayers.hpp, scannedMaterialName (tools/material_pack) and MAT_* in shaders/include/materials.glsl.

## sounds
res/sounds: recordings, see res/sounds/README.md for their names. A sound without one is computed (src/audio/SoundScape.cpp).

## mammals
Eleven bodies, computed from bones and flesh, nothing is downloaded: src/wildlife/SpeciesPlans.cpp holds the joints, the shape, the
look and the gaits of each. The build turns them into skins (tools/mammal_pack) in res/mammals.bin: 9 MB, 5 s on 16 threads.
MammalRig moves the bones, Herds decides where they live and what they do. Birds and fish: Wildlife.
