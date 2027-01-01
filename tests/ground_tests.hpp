//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// What lies on the ground (GroundMeshes, GroundPlacement). Included by placement_tests.cpp, whose helpers it uses.

#pragma once
#include "vegetation/GroundMeshes.hpp"
#include "vegetation/GroundPlacement.hpp"

namespace {
    /** Whether every index of a mesh has a vertex and every vertex is a number. */
    bool sound(const VegetationMesh &mesh) {
        const bool inside = std::ranges::all_of(mesh.indices, [&mesh](const uint32_t i) { return i < mesh.vertices.size(); });
        return inside && std::ranges::all_of(mesh.vertices, [](const VegetationVertex &v) { return std::isfinite(v.position.x + v.position.y + v.position.z); });
    }

    /** Every piece fills the triangles of one tuft and lies flat on the ground. */
    void testGroundPieces() {
        bool whole = true, flat = true, seen = true;
        for (uint32_t v = 0; v < 4 * static_cast<uint32_t>(GroundPiece::COUNT); ++v) {
            const VegetationMesh mesh = generateGrassTuft(1337, GRASS_SPECIAL + v);
            whole &= mesh.indices.size() == 3 * GRASS_TUFT_TRIANGLES && sound(mesh);
            float low = 1, high = -1, wide = 0;
            for (const VegetationVertex &p: mesh.vertices) {
                low = std::min(low, p.position.y);
                high = std::max(high, p.position.y);
                wide = std::max(wide, std::hypot(p.position.x, p.position.z));
            }
            flat &= low > -0.03f && low < 0.02f && high < 0.075f && wide < 0.40f;
            seen &= wide > 0.03f && high > 0.001f;
            if (!(low > -0.03f && low < 0.02f && high < 0.075f && wide < 0.40f && wide > 0.03f)) std::printf("       piece %u: %.3f .. %.3f, %.3f wide\n", v, low, high, wide);
        }
        check(whole, "pieces have the triangles of a tuft");
        check(flat && seen, "pieces lie flat on the ground");
        const VegetationMesh weed = generateGrassTuft(1337, GRASS_SPECIAL + 4 * static_cast<uint32_t>(GroundPiece::COUNT));
        check(weed.indices.size() == 3 * GRASS_TUFT_TRIANGLES, "the kind behind them has a mesh, too");
    }

    /** Mounds go down into the ground all around, reach their height and stay cheap. */
    void testMounds() {
        const auto &all = defaultSpecies();
        bool shaped = true, buried = true, cheap = true, closed = true, even = true;
        uint32_t vertices = 0;
        for (uint32_t kind = 0; kind < static_cast<uint32_t>(MoundKind::COUNT); ++kind) {
            for (const float foot: {0.15f, 0.4f, 1.0f}) {
                const uint32_t index = moundSpecies(static_cast<MoundKind>(kind), foot);
                shaped &= all[index].archetype == TreeArchetype::MOUND && all[index].moundKind == kind && all[index].kind == InstanceKind::GROUND;
                for (uint32_t variant = 0; variant < 4; ++variant) {
                    for (const uint32_t lod: {0u, 1u}) {
                        const VegetationMesh mesh = generateTree(all[index], 1337, index, variant, lod);
                        vertices += static_cast<uint32_t>(mesh.vertices.size());
                        shaped &= sound(mesh) && !mesh.castsShadow;
                        cheap &= mesh.triangles() <= (lod == 0 ? 440u : 160u);

                        // the outermost ring, before what lies on it
                        const uint32_t sides = lod > 0 ? 13 : kind == static_cast<uint32_t>(MoundKind::DRIFT) ? 30 : 20, rim = 1 + (lod == 0 ? 5 : 3) * sides;
                        float highest = -1, inner = 0;
                        for (uint32_t k = 0; k < sides; ++k) buried &= mesh.vertices[rim + k].position.y < -0.25f;
                        for (uint32_t k = 0; k < rim; ++k) highest = std::max(highest, mesh.vertices[k].position.y);
                        shaped &= highest > 0.35f && highest < 1.5f;
                        for (uint32_t k = 0; k < sides; ++k) inner += mesh.vertices[1 + k].position.y / static_cast<float>(sides);
                        even &= std::abs(mesh.vertices[0].position.y - inner) < 0.25f;

                        // along each way from the middle it goes below the ground once: a dent down to it would be seen as a hole with an edge
                        for (uint32_t k = 0; k < sides; ++k) {
                            bool above = true;
                            for (uint32_t ring = 0; 1 + ring * sides <= rim; ++ring) {
                                const bool now = mesh.vertices[1 + ring * sides + k].position.y > 0.0f;
                                closed &= above || !now;
                                above &= now;
                            }
                        }
                    }
                }
            }
        }
        for (uint32_t k = 0; k < 8; ++k) {
            const uint32_t index = mudPlatesSpecies();
            const VegetationMesh mesh = generateTree(all[index], 1337, index, k % 4, k / 4);
            vertices += static_cast<uint32_t>(mesh.vertices.size());
            shaped &= sound(mesh) && mesh.triangles() > 100 && mesh.height < 0.12f;
        }
        std::printf("       %u vertices\n", vertices);
        check(shaped, "mounds and plates have their shape");
        check(buried, "the rim of a mound lies below the ground");
        check(closed, "and nothing else of it between that and its top");
        check(even, "no mound has a pit or a peak in the middle");
        check(cheap && vertices < 150000, "they are cheap");

        // a round post cut anywhere has its own radius
        const uint32_t column = static_cast<uint32_t>(std::ranges::find(all, std::string("야자수"), &TreeSpecies::name) - all.begin());
        const VegetationMesh palm = generateTree(all[column], 1337, column, 0, 0);
        check(palm.form.foot > 0.5f * all[column].trunkRadius && palm.form.foot < 2.0f * all[column].trunkRadius, "the foot of a palm is as wide as its trunk");
    }

    /** Thick trunks have roots that begin inside of them, reach out of the flare and end in the ground. */
    void testRoots() {
        const auto &all = defaultSpecies();
        uint32_t with = 0, vertices = 0;
        bool reaching = true, ending = true, none = true;
        for (uint32_t s = 0; s < all.size(); ++s) {
            const bool branching = (all[s].archetype == TreeArchetype::SPACE_COLONIZATION || all[s].archetype == TreeArchetype::CONIFER) && all[s].stems == 1;
            if (!branching) {
                none &= generateRoots(all[s], 1337, s, 0, 1).triangles() == 0;
                continue;
            }
            const VegetationMesh roots = generateRoots(all[s], 1337, s, 1, 1);
            vertices += static_cast<uint32_t>(roots.vertices.size());
            if (roots.triangles() > 0) {
                ++with;
                float low = 0, inner = 1e9f;
                for (const VegetationVertex &v: roots.vertices) {
                    low = std::min(low, v.position.y);
                    inner = std::min(inner, std::hypot(v.position.x, v.position.z));
                }
                reaching &= sound(roots) && !roots.castsShadow && roots.radius > 0.6f && roots.radius < 7.0f && inner < 0.8f;
                ending &= low < -0.08f && roots.height < 1.0f;
            }
        }
        std::printf("       %u species with roots, %u vertices\n", with, vertices);
        check(with > 10 && reaching, "thick trunks have roots");
        check(ending, "roots end in the ground");
        check(none, "nothing else has roots");
    }

    /** The soil that splashes against a trunk is one colour per triangle: SOIL_CARRIED in vegetation_common.glsl lies above the longest one from its foot. */
    void testTrunkFeet() {
        constexpr float SEEN = 1.4f, CARRIED = 5.0f;
        const auto &all = defaultSpecies();
        float highest = 0;
        for (uint32_t s = 0; s < all.size(); ++s) {
            if (all[s].kind != InstanceKind::PLANT || all[s].cave) continue;
            for (uint32_t lod = 0; lod < 3; ++lod) {
                const VegetationMesh mesh = generateTree(all[s], 1337, s, 1, lod);
                for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
                    const VegetationVertex &a = mesh.vertices[mesh.indices[i]], &b = mesh.vertices[mesh.indices[i + 1]], &c = mesh.vertices[mesh.indices[i + 2]];
                    const auto [low, high] = std::minmax({a.position.y, b.position.y, c.position.y});
                    if (a.packed >> 30 == 0 && low < SEEN) highest = std::max(highest, high);
                }
            }
        }
        std::printf("       triangles from the lowest %.1f m of a trunk end at %.1f m\n", SEEN, highest);

        // plants are drawn up to 1.4 times as large
        check(highest * 1.4f < CARRIED, "the soil reaches all corners of the triangles where it is seen");
    }

    /** The patches follow the surface that is drawn, and things lie only where they belong. */
    void testGroundSpots() {
        constexpr uint32_t SEED = 1337;
        struct Place {
            glm::vec2 at;
            bool wooded;
        };
        std::array<uint32_t, 3> counts = {};
        float worst = 0;
        bool fits = true, same = true;

        // logs: across steep ground, all, more than two thirds below the ground at some part, and the farthest that a part hangs over the ground (m)
        uint32_t steepLogs = 0, logs = 0, buried = 0, tilted = 0;
        float hangs = -1e9f, along = 0;
        DrawnGround drawn(SEED);
        for (const auto &[at, wooded]: {Place{{-154573, -41455}, true}, Place{{-32486, -219741}, false}, Place{{-82677, -96967}, true}}) {
            const glm::ivec2 middle = glm::floor(at / static_cast<float>(PLANT_CELL));
            uint32_t trees = 0;
            for (int32_t k = 0; k < 9; ++k) {
                const glm::ivec2 cell = middle + glm::ivec2(k % 3 - 1, k / 3 - 1);
                const std::vector<GroundThing> things = placeGroundThings(SEED, cell);
                if (k == 0) same &= placeGroundThings(SEED, cell).size() == things.size();
                for (const Plant &p: placePlants(SEED, cell, true)) {
                    const TreeSpecies &species = defaultSpecies()[p.species];
                    if (species.archetype != TreeArchetype::LOG) continue;
                    ++logs;
                    tilted += std::abs(p.tilt) > 0.09f ? 1 : 0;
                    const FallenTrunk trunk = fallenTrunk(species, SEED, p.species, p.variant);
                    bool deep = false;
                    for (const float u: {0.0f, 0.125f, 0.25f, 0.375f, 0.5f, 0.625f, 0.75f, 0.875f, 1.0f}) {
                        // the axis as vegetation.vert turns it
                        const float thick = trunk.radiusAt(u) * p.scale, c = std::cos(p.tilt), s = std::sin(p.tilt);
                        const glm::vec2 o = trunk.axis(u) * p.scale;
                        const float x = c * o.x - s * FallenTrunk::RISE * thick, y = s * o.x + c * FallenTrunk::RISE * thick;
                        const glm::dvec2 there = {p.position.x + std::cos(p.yaw) * x + std::sin(p.yaw) * o.y, p.position.z - std::sin(p.yaw) * x + std::cos(p.yaw) * o.y};
                        const float above = static_cast<float>(p.position.y) + y - drawn.height(there);
                        hangs = std::max(hangs, above - thick);
                        deep |= above < -0.34f * thick;
                    }
                    buried += deep ? 1 : 0;
                    if (glm::length(p.slope) < 0.55f) continue;
                    ++steepLogs;
                    along = std::max(along, std::abs(glm::dot(glm::vec2(std::cos(p.yaw), -std::sin(p.yaw)), glm::normalize(p.slope))));
                }
                for (size_t i = 0; i < things.size(); ++i) {
                    const GroundThing &thing = things[i];
                    ++counts[static_cast<size_t>(thing.part)];
                    trees += thing.part == GroundPart::ROOTS ? 1 : 0;
                    const float steep = glm::length(thing.ground.slope);
                    fits &= std::isfinite(thing.position.y) && steep < 2.0f && thing.soil < 1u << 24;
                    if (thing.part == GroundPart::MUD_PLATES) fits &= steep < 0.2f;

                    // beside its middle: the patch against the drawn density
                    const bool mound = thing.part == GroundPart::MOUND;
                    for (const glm::vec2 o: {glm::vec2(0.5f, -0.4f), glm::vec2(-1.3f, 1.5f)}) {
                        if (i % 16 != 0 || (!mound && o.x < 0.0f)) continue;

                        // a mound reaches farther, over the folds of the ground
                        const float expected = thing.ground.height(o) + (mound ? thing.relief.height(o) : 0.0f);
                        float low = expected - 1.0f, high = expected + 1.0f;
                        for (uint32_t b = 0; b < 12; ++b) {
                            const float y = 0.5f * (low + high);
                            (drawnDensity({static_cast<float>(thing.position.x) + o.x, y, static_cast<float>(thing.position.z) + o.y}, SEED) > 0.0f ? low : high) = y;
                        }
                        worst = std::max(worst, std::abs(0.5f * (low + high) - expected));
                    }
                }
            }
            if (wooded) check(trees > 20, "roots in a forest");
        }
        std::printf("       %u mounds, %u roots, %u plates, off the drawn ground by %.3f m at most\n", counts[0], counts[1], counts[2], worst);
        check(same && fits, "things on the ground lie where they belong");
        check(worst < 0.12f, "and follow the ground that is drawn");
        check(counts[2] > 0, "dried puddles in the badlands");
        std::printf("       %u logs, %u tilted, %u on steep ground, %u buried, a part %.2f m over the ground at most\n", logs, tilted, steepLogs, buried, hangs);
        check(steepLogs > 3 && along < 0.3f, "logs lie across steep slopes");
        check(logs > 170 && tilted > logs / 5 && hangs < 0.15f, "tilted as the ground beneath them, no part of them hangs in the air");
        check(buried == 0, "nor are they buried");
    }

    /** On a red coast the noise lifts the ground out of the beach: heaps and plants take the soil that is drawn there, not the one of the height before the noise. */
    void testSoilOfDrawnHeight() {
        constexpr uint32_t SEED = 1337;
        uint32_t mounds = 0, plants = 0, other = 0;
        const glm::ivec2 middle = glm::floor(glm::vec2(-142523.0f, -271823.0f) / static_cast<float>(PLANT_CELL));
        for (int32_t k = 0; k < 9; ++k) {
            const glm::ivec2 cell = middle + glm::ivec2(k % 3 - 1, k / 3 - 1);
            const climate::ClimateColumn local = climate::climate_column((glm::vec2(cell) + 0.5f) * static_cast<float>(PLANT_CELL), SEED);
            const auto strange = [&](const uint32_t soil, const glm::dvec3 foot, const glm::vec2 slope) {
                const calc::TerrainColumn column = calc::terrain_column({static_cast<float>(foot.x), static_cast<float>(foot.z)}, SEED);
                const float up = 1.0f / std::sqrt(1.0f + glm::dot(slope, slope)), height = calc::surface_height(column, SEED);

                // beside a border either of both may be the stronger one
                return std::ranges::none_of(std::array{-0.3f, 0.3f}, [&](const float d) { return static_cast<uint32_t>(climate::sample(local, height + d, up, column.water).primary) == (soil & 63u); });
            };
            for (const Plant &p: placePlants(SEED, cell, true)) {
                if (p.soil == UINT32_MAX) continue;
                ++plants;
                other += strange(p.soil, p.position, p.slope) ? 1 : 0;
            }
            for (const GroundThing &thing: placeGroundThings(SEED, cell)) {
                if (thing.part != GroundPart::MOUND) continue;
                ++mounds;
                other += strange(thing.soil, thing.position, thing.ground.slope) ? 1 : 0;
            }
        }
        std::printf("       %u mounds and %u plants on a red coast, %u with the soil of another height\n", mounds, plants, other);
        check(mounds > 5 && plants > 20 && other * 50 <= mounds + plants, "the soil at a foot is the one that is drawn there");
    }

    /** At cliffs: every plant has its foot on the mesh, none at a rim that the mesh cuts away or over the foot of an overhang. */
    void testPlantsAtCliffs() {
        constexpr uint32_t SEED = 1337;
        DrawnGround drawn(SEED);
        uint32_t plants = 0, loose = 0;
        for (const glm::vec2 at: {glm::vec2(-79603, 35403), glm::vec2(-60141, -39616), glm::vec2(-24761, -104282), glm::vec2(-44720, -142685), glm::vec2(96776, -120695)}) {
            for (int32_t k = 0; k < 18; ++k) {
                const glm::ivec2 cell = glm::ivec2(glm::floor(at / static_cast<float>(PLANT_CELL))) + glm::ivec2(k % 3 - 1, k / 3 % 3 - 1);
                for (const Plant &p: placePlants(SEED, cell, k >= 9)) {
                    const glm::vec2 xz = {static_cast<float>(p.position.x), static_cast<float>(p.position.z)};
                    if (calc::terrain_column(xz, SEED).cliff.rise <= 0.0f || defaultSpecies()[p.species].archetype == TreeArchetype::LOG || defaultSpecies()[p.species].afloat) continue;
                    ++plants;
                    const float gap = static_cast<float>(p.position.y) + p.ground - drawn.height({p.position.x, p.position.z});
                    loose += std::abs(gap) < 0.25f ? 0 : 1;
                }
            }
        }
        std::printf("       %u plants at cliffs, %u without a footing\n", plants, loose);
        check(plants > 300 && loose == 0, "plants at cliffs stand on the ground that is drawn");
    }

    /** A plane and a bowl are found again. */
    void testDrawnGround() {
        DrawnGround ground(1337);
        const glm::dvec2 at = {-154573.0, -41455.0};
        const auto patch = ground.patch(at, {1, 0}, 1.3f, 1.3f);
        check(patch.has_value() && std::abs(patch->level - ground.height(at)) < 0.1f, "a patch goes through its middle");
        const BiomeSample there = {Biome::HOT_SPRINGS, Biome::BLACK_BEACH, 0.5f, 10.0f, 1.0f};
        const uint32_t soil = groundSoil(there);
        check((soil & 63u) == static_cast<uint32_t>(there.primary) && (soil >> 6 & 63u) == static_cast<uint32_t>(there.secondary) && soil >> 18 == 63u &&
              static_cast<uint32_t>(static_cast<float>(soil)) == soil, "the soil comes through a float");
    }
} // namespace
