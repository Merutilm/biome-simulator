//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

// CPU probe of the base height / density: ocean coverage, deepest trench, cave volume fraction.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "../src/terrain/Density.hpp"
using namespace merutilm::biome;
int main(int32_t argc, char **argv) {
    const uint32_t seed = argc > 1 ? std::atoi(argv[1]) : 1337;
    float minH = 1e9; glm::vec2 minAt{};
    uint32_t n = 0, ocean = 0, abyss = 0, trench = 0;
    for (int32_t z = -100; z <= 100; ++z)
        for (int32_t x = -100; x <= 100; ++x) {
            float m;
            const glm::vec2 p = glm::vec2(x, z) * 1000.0f;
            const float h = calc::base_height(p, seed, &m);
            ++n; ocean += h < 0; abyss += h < -4000; trench += h < -9000;
            if (h < minH) { minH = h; minAt = p; }
        }
    std::printf("200x200 km @1 km: ocean %.1f%%, abyss(<-4 km) %.1f%%, trench(<-9 km) %.2f%%, min %.0f m at (%.0f, %.0f)\n",
                100.0 * ocean / n, 100.0 * abyss / n, 100.0 * trench / n, minH, minAt.x, minAt.y);
    // refine the minimum on a 50 m grid
    for (int32_t z = -40; z <= 40; ++z)
        for (int32_t x = -40; x <= 40; ++x) {
            float m; const glm::vec2 p = minAt + glm::vec2(x, z) * 50.0f;
            const float h = calc::base_height(p, seed, &m);
            if (h < minH) { minH = h; minAt = p; }
        }
    std::printf("refined min %.0f m at (%.0f, %.0f)\n", minH, minAt.x, minAt.y);
    // cave volume fraction by depth below base height (LOD 0 density)
    for (float depth : {50.f, 500.f, 3000.f, 8000.f, 12000.f}) {
        uint32_t open = 0, total = 0;
        for (uint32_t i = 0; i < 20000; ++i) {
            const glm::vec2 xz = {11000.0f + (i % 141) * 37.0f, -18000.0f + (i / 141) * 41.0f};
            float m; const float h = calc::base_height(xz, seed, &m);
            const float y = h - depth;
            if (y < Constants::MANTLE_CEILING - 300) continue;
            ++total; open += calc::terrain_density({xz.x, y, xz.y}, seed) < 0;
        }
        std::printf("depth %5.0f m: open %.1f%% (%d samples)\n", depth, total ? 100.0 * open / total : 0.0, total);
    }
}
