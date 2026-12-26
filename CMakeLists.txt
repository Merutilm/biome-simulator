#
# Modified by Claude Opus 5.6 on 2026-12-26.
#

cmake_minimum_required(VERSION 3.28)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
project(BiomeSim CXX C)

# BIOME_SIM_BIN_DIR: separate output for extra build trees (e.g. a validation build: -DVKH_FORCE_VALIDATION)
if(NOT DEFINED BIOME_SIM_BIN_DIR)
    set(BIOME_SIM_BIN_DIR ${CMAKE_SOURCE_DIR}/bin)
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${BIOME_SIM_BIN_DIR})
add_subdirectory(${CMAKE_SOURCE_DIR}/extern/vulkan-helper/src/vulkan-helper)

file(GLOB_RECURSE BIOME_SIM_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.cpp)
add_executable(BiomeSim ${BIOME_SIM_SOURCES})
target_link_libraries(BiomeSim PRIVATE vulkan-helper)
target_include_directories(BiomeSim PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/extern/vulkan-helper/include
        ${CMAKE_SOURCE_DIR}/extern/imgui)
# keep the CPU density reference bit-close to the GPU (no FMA contraction)
target_compile_options(BiomeSim PRIVATE -ffp-contract=off)

add_custom_target(BiomeSimShaders ALL
        COMMAND ${CMAKE_SOURCE_DIR}/shaders/compile.sh
        COMMENT "Compiling shaders")
add_dependencies(BiomeSim BiomeSimShaders)

# CPU tests of the pure functions (no Vulkan): cmake --build <dir> --target BiomeSimTests && ctest --test-dir <dir>
enable_testing()
add_executable(BiomeSimTests EXCLUDE_FROM_ALL
        ${CMAKE_SOURCE_DIR}/tests/placement_tests.cpp
        ${CMAKE_SOURCE_DIR}/src/app/WeatherCycle.cpp
        ${CMAKE_SOURCE_DIR}/src/terrain/Waterfalls.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/DripstonePlacement.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/PlantPlacement.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/RuinPlacement.cpp
        ${CMAKE_SOURCE_DIR}/src/vegetation/TreeGenerator.cpp)
target_include_directories(BiomeSimTests PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/extern/vulkan-helper/include)
target_compile_options(BiomeSimTests PRIVATE -ffp-contract=off)
add_test(NAME placement COMMAND BiomeSimTests)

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
