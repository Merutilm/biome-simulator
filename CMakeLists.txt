#
# Modified by Claude Opus 5.6 on 2026-12-28.
#

cmake_minimum_required(VERSION 3.28)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
project(BiomeSim CXX C)

# Everything a build makes stays in its own tree (cmake-build-debug, cmake-build-release, ...). The program finds its files
# relative to itself: bin/BiomeSim, shaders/out/*.spv, res/. BIOME_SIM_BIN_DIR: another place for bin, the others follow it
if(NOT DEFINED BIOME_SIM_BIN_DIR)
    set(BIOME_SIM_BIN_DIR ${CMAKE_BINARY_DIR}/bin)
endif()
cmake_path(GET BIOME_SIM_BIN_DIR PARENT_PATH BIOME_SIM_RUN_DIR)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${BIOME_SIM_BIN_DIR})
add_subdirectory(${CMAKE_SOURCE_DIR}/extern/vulkan-helper/src/vulkan-helper)

file(GLOB_RECURSE BIOME_SIM_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.cpp)
# stb_vorbis reads the recorded sounds
add_executable(BiomeSim ${BIOME_SIM_SOURCES} ${CMAKE_SOURCE_DIR}/extern/stb/stb_vorbis.c)
target_link_libraries(BiomeSim PRIVATE vulkan-helper)

# sound; without it the program is silent
find_package(ALSA)
if (ALSA_FOUND)
    target_link_libraries(BiomeSim PRIVATE ALSA::ALSA)
    target_compile_definitions(BiomeSim PRIVATE BIOME_SIM_ALSA)
endif ()
target_include_directories(BiomeSim PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/extern/vulkan-helper/include
        ${CMAKE_SOURCE_DIR}/extern/stb
        ${CMAKE_SOURCE_DIR}/extern/imgui)
# keep the CPU density reference bit-close to the GPU (no FMA contraction)
target_compile_options(BiomeSim PRIVATE -ffp-contract=off)

add_custom_target(BiomeSimShaders ALL
        COMMAND ${CMAKE_SOURCE_DIR}/shaders/compile.sh ${BIOME_SIM_RUN_DIR}/shaders/out
        COMMENT "Compiling shaders"
        VERBATIM)
add_dependencies(BiomeSim BiomeSimShaders)

if(NOT BIOME_SIM_RUN_DIR STREQUAL CMAKE_SOURCE_DIR)
    add_custom_target(BiomeSimResources ALL
            COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${CMAKE_SOURCE_DIR}/res ${BIOME_SIM_RUN_DIR}/res
            COMMENT "Copying resources"
            VERBATIM)
    add_dependencies(BiomeSim BiomeSimResources)
endif()

# the surface materials, compressed once here instead of at every start (3 s on 16 threads)
add_executable(BiomeSimMaterialPack
        ${CMAKE_SOURCE_DIR}/tools/material_pack/main.cpp
        ${CMAKE_SOURCE_DIR}/tools/material_pack/BlockCompression.cpp
        ${CMAKE_SOURCE_DIR}/tools/material_pack/MaterialBake.cpp
        ${CMAKE_SOURCE_DIR}/tools/material_pack/MaterialPack.cpp
        ${CMAKE_SOURCE_DIR}/tools/material_pack/ScannedMaterial.cpp
        ${CMAKE_SOURCE_DIR}/src/render/MaterialSet.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/LeafTwig.cpp)
target_include_directories(BiomeSimMaterialPack PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/extern/stb
        ${CMAKE_SOURCE_DIR}/extern/vulkan-helper/include)
# fast in debug builds, too
target_compile_options(BiomeSimMaterialPack PRIVATE -O2)
set_target_properties(BiomeSimMaterialPack PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools)
file(GLOB BIOME_SIM_SCANS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/materials/*.jpg)
add_custom_command(OUTPUT ${BIOME_SIM_RUN_DIR}/res/materials.bin
        COMMAND BiomeSimMaterialPack ${CMAKE_SOURCE_DIR}/materials ${BIOME_SIM_RUN_DIR}/res/materials.bin
        DEPENDS BiomeSimMaterialPack ${BIOME_SIM_SCANS}
        COMMENT "Packing materials"
        VERBATIM)
add_custom_target(BiomeSimMaterials ALL DEPENDS ${BIOME_SIM_RUN_DIR}/res/materials.bin)
add_dependencies(BiomeSim BiomeSimMaterials)

# the bodies of the mammals, computed once here instead of at every start (5 s on 16 threads)
set(BIOME_SIM_MAMMAL_SOURCES
        ${CMAKE_SOURCE_DIR}/src/wildlife/FleshField.cpp
        ${CMAKE_SOURCE_DIR}/src/wildlife/MammalMeshes.cpp
        ${CMAKE_SOURCE_DIR}/src/wildlife/SkinMesh.cpp
        ${CMAKE_SOURCE_DIR}/src/wildlife/SpeciesPlans.cpp)
add_executable(BiomeSimMammalPack ${CMAKE_SOURCE_DIR}/tools/mammal_pack/main.cpp ${BIOME_SIM_MAMMAL_SOURCES})
target_include_directories(BiomeSimMammalPack PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/extern/vulkan-helper/include)
target_compile_options(BiomeSimMammalPack PRIVATE -O2)
set_target_properties(BiomeSimMammalPack PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools)
add_custom_command(OUTPUT ${BIOME_SIM_RUN_DIR}/res/mammals.bin
        COMMAND BiomeSimMammalPack ${BIOME_SIM_RUN_DIR}/res/mammals.bin
        DEPENDS BiomeSimMammalPack
        COMMENT "Packing mammals"
        VERBATIM)
add_custom_target(BiomeSimMammals ALL DEPENDS ${BIOME_SIM_RUN_DIR}/res/mammals.bin)
add_dependencies(BiomeSim BiomeSimMammals)

# CPU tests of the pure functions (no Vulkan): cmake --build <dir> --target BiomeSimTests && ctest --test-dir <dir>
enable_testing()
add_executable(BiomeSimTests EXCLUDE_FROM_ALL
        ${CMAKE_SOURCE_DIR}/tests/placement_tests.cpp
        ${CMAKE_SOURCE_DIR}/src/app/FloodHistory.cpp
        ${CMAKE_SOURCE_DIR}/src/app/WeatherCycle.cpp
        ${CMAKE_SOURCE_DIR}/src/localization/Localization.cpp
        ${CMAKE_SOURCE_DIR}/src/terrain/ChunkKey.cpp
        ${CMAKE_SOURCE_DIR}/src/terrain/Drainage.cpp
        ${CMAKE_SOURCE_DIR}/src/terrain/SmokePlumes.cpp
        ${CMAKE_SOURCE_DIR}/src/app/Lightning.cpp
        ${CMAKE_SOURCE_DIR}/src/app/Footsteps.cpp
        ${CMAKE_SOURCE_DIR}/src/app/SoundDirector.cpp
        ${CMAKE_SOURCE_DIR}/src/app/WalkMotion.cpp
        ${CMAKE_SOURCE_DIR}/src/audio/AudioOutput.cpp
        ${CMAKE_SOURCE_DIR}/src/audio/Recordings.cpp
        ${CMAKE_SOURCE_DIR}/src/audio/SoundFile.cpp
        ${CMAKE_SOURCE_DIR}/src/audio/SoundScape.cpp
        ${CMAKE_SOURCE_DIR}/extern/stb/stb_vorbis.c
        ${CMAKE_SOURCE_DIR}/src/audio/Throat.cpp
        ${CMAKE_SOURCE_DIR}/src/wildlife/MammalRig.cpp
        ${CMAKE_SOURCE_DIR}/src/wildlife/NearGround.cpp
        ${CMAKE_SOURCE_DIR}/src/wildlife/Obstacles.cpp
        ${CMAKE_SOURCE_DIR}/src/wildlife/Herds.cpp
        ${CMAKE_SOURCE_DIR}/src/wildlife/Insects.cpp
        ${CMAKE_SOURCE_DIR}/src/wildlife/Wildlife.cpp
        ${BIOME_SIM_MAMMAL_SOURCES}
        ${CMAKE_SOURCE_DIR}/src/terrain/Waterfalls.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/CavePlacement.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/FarTrees.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/PlantPlacement.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/RuinPlacement.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/TreeGenerator.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/GroundMeshes.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/GroundPlacement.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/TroddenMap.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/LeafTwig.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/NearCards.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/TrunkParts.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/TwigMesh.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/WaterStonePlacement.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/WaterWeed.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/BurrowPlacement.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/TraceMeshes.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/Webs.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/NestPlacement.cpp
        ${CMAKE_SOURCE_DIR}/src/app/SnowFalls.cpp)
target_include_directories(BiomeSimTests PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/extern/stb
        ${CMAKE_SOURCE_DIR}/extern/vulkan-helper/include)
target_compile_options(BiomeSimTests PRIVATE -ffp-contract=off)
target_compile_definitions(BiomeSimTests PRIVATE BIOME_SIM_LOCALES="${CMAKE_SOURCE_DIR}/res/locale"
        BIOME_SIM_TEST_SOUNDS="${CMAKE_SOURCE_DIR}/tests/sounds")
# in parts, for ctest -j
foreach(PART RANGE 3)
    add_test(NAME placement${PART} COMMAND BiomeSimTests ${PART} 4)
endforeach()

# C++ and shaders must compute the same world (on the GPU, no window): cmake --build <dir> --target BiomeSimMirrorTests
file(GLOB BIOME_SIM_SHADER_INCLUDES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/shaders/include/*.glsl)
set(BIOME_SIM_TEST_SHADERS)
foreach(SHADER terrain_columns.comp biome_rules.comp
        grass_rules.comp
        wind_force.comp shooting_stars.comp snow_load.comp shore_waves.comp sand_memory.comp
        trails.comp)
    set(SPIRV ${BIOME_SIM_RUN_DIR}/shaders/out/${SHADER}.spv)
    add_custom_command(OUTPUT ${SPIRV}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${BIOME_SIM_RUN_DIR}/shaders/out
            COMMAND glslangValidator --target-env vulkan1.2 -I${CMAKE_SOURCE_DIR}/shaders/include -o ${SPIRV} ${CMAKE_SOURCE_DIR}/tests/shaders/${SHADER}
            DEPENDS ${CMAKE_SOURCE_DIR}/tests/shaders/${SHADER} ${BIOME_SIM_SHADER_INCLUDES}
            VERBATIM)
    list(APPEND BIOME_SIM_TEST_SHADERS ${SPIRV})
endforeach()
add_executable(BiomeSimMirrorTests EXCLUDE_FROM_ALL
        ${CMAKE_SOURCE_DIR}/tests/mirror_tests.cpp
        ${CMAKE_SOURCE_DIR}/tests/HeadlessCompute.cpp
        ${CMAKE_SOURCE_DIR}/src/terrain/Drainage.cpp
        ${CMAKE_SOURCE_DIR}/src/terrain/WaterNet.cpp
        ${CMAKE_SOURCE_DIR}/src/terrain/Waterfalls.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/TroddenMap.cpp
        ${BIOME_SIM_TEST_SHADERS})
add_dependencies(BiomeSimMirrorTests BiomeSimShaders)
find_package(Vulkan REQUIRED)
target_link_libraries(BiomeSimMirrorTests PRIVATE Vulkan::Vulkan)
target_include_directories(BiomeSimMirrorTests PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/extern/vulkan-helper/include)
target_compile_options(BiomeSimMirrorTests PRIVATE -ffp-contract=off)
add_test(NAME mirror COMMAND BiomeSimMirrorTests)
set_tests_properties(mirror PROPERTIES SKIP_RETURN_CODE 77)

# NVIDIA DLSS (NGX). The SDK is not redistributed here: clone https://github.com/NVIDIA/DLSS and point
# BIOME_SIM_DLSS_SDK at it. At run time libnvidia-ngx-dlss.so.* (SDK lib/Linux_x86_64/rel) must be next to the binary.
option(BIOME_SIM_DLSS "Build the DLSS upscaler (needs the DLSS SDK)" OFF)
set(BIOME_SIM_DLSS_SDK "" CACHE PATH "DLSS SDK root (contains include/ and lib/)")
if(BIOME_SIM_DLSS)
    if(NOT EXISTS ${BIOME_SIM_DLSS_SDK}/include/nvsdk_ngx_vk.h)
        message(FATAL_ERROR "BIOME_SIM_DLSS=ON but BIOME_SIM_DLSS_SDK (${BIOME_SIM_DLSS_SDK}) has no include/nvsdk_ngx_vk.h")
    endif()
    target_compile_definitions(BiomeSim PRIVATE BIOME_SIM_DLSS)
    target_include_directories(BiomeSim PRIVATE ${BIOME_SIM_DLSS_SDK}/include)
    target_link_libraries(BiomeSim PRIVATE ${BIOME_SIM_DLSS_SDK}/lib/Linux_x86_64/libnvsdk_ngx.a ${CMAKE_DL_LIBS})
    file(GLOB BIOME_SIM_DLSS_RUNTIME ${BIOME_SIM_DLSS_SDK}/lib/Linux_x86_64/rel/libnvidia-ngx-dlss.so.*)
    add_custom_command(TARGET BiomeSim POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${BIOME_SIM_DLSS_RUNTIME} ${BIOME_SIM_BIN_DIR})
endif()
