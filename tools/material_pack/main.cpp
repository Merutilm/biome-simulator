//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//
// Part of the build: packs the scans of materials/ and the computed layers into the file that MaterialTextures loads.

#include "MaterialPack.hpp"

#include <cstdint>
#include <cstdio>
#include <exception>

int main(const int32_t argc, char **argv) {
    using namespace merutilm::biome;
    if (argc != 3) {
        std::fprintf(stderr, "usage: BiomeSimMaterialPack <directory of the scans> <output file>\n");
        return 2;
    }
    try {
        const std::filesystem::path output = argv[2];
        std::filesystem::create_directories(output.parent_path());
        buildMaterials(argv[1], 1024).save(output);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
