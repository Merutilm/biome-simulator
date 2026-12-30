//
// Created by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//
// Part of the build: computes the bodies of the mammals and packs them into the file that MammalBuffer loads.

#include "wildlife/MammalMeshes.hpp"

#include <cstdint>
#include <cstdio>
#include <exception>

int main(const int32_t argc, char **argv) {
    using namespace merutilm::biome;
    if (argc != 2) {
        std::fprintf(stderr, "usage: BiomeSimMammalPack <output file>\n");
        return 2;
    }
    try {
        const std::filesystem::path output = argv[1];
        std::filesystem::create_directories(output.parent_path());
        MammalMeshes::computed().save(output);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
