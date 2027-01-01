//
// Created by Claude Opus 5.6 on 2027-01-01.
//

#include "Obstacles.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <tuple>
#include "WildlifeMath.hpp"
#include "vegetation/MeshBuilder.hpp"
#include "vegetation/RuinPlacement.hpp"
#include "vegetation/TreeGenerator.hpp"
#include "vegetation/WaterStonePlacement.hpp"

namespace merutilm::biome {

    namespace {
        // m: the position of a plant lies so far below the ground, and over lower stones one just steps
        constexpr float SUNK = 0.25f, STEPPED_OVER = 0.12f;

        /** A stone in its own frame, without its scale. */
        struct Outline {
            glm::vec2 from;
            glm::vec2 to;
            float radius;
            float top;
        };

        /** The narrowest line with round ends around what a stone shows above the ground. */
        Outline outlineOf(const uint32_t seed, const uint32_t index, const uint32_t variant) {
            static std::mutex mutex;
            static std::map<std::tuple<uint32_t, uint32_t, uint32_t>, Outline> known;
            const std::lock_guard lock(mutex);
            const auto key = std::tuple(seed, index, variant);
            if (const auto found = known.find(key); found != known.end()) return found->second;
            const VegetationMesh mesh = generateTree(defaultSpecies()[index], seed, index, variant, 1);
            std::vector<glm::vec2> points;
            Outline best = {.from = {}, .to = {}, .radius = 0.0f, .top = mesh.height};
            for (const VegetationVertex &v: mesh.vertices) {
                if (v.position.y > 0.6f * SUNK) points.emplace_back(v.position.x, v.position.z);
            }
            constexpr uint32_t TURNS = 12;
            float least = 1e9f;
            for (uint32_t i = 0; i < TURNS && !points.empty(); ++i) {
                const float a = 3.1415927f * static_cast<float>(i) / TURNS;
                const glm::vec2 along = {std::cos(a), std::sin(a)}, beside = {-along.y, along.x};
                glm::vec2 low(1e9f), high(-1e9f);
                for (const glm::vec2 &p: points) {
                    const glm::vec2 q = {glm::dot(p, along), glm::dot(p, beside)};
                    low = glm::min(low, q);
                    high = glm::max(high, q);
                }
                const glm::vec2 middle = 0.5f * (low + high), half = 0.5f * (high - low);
                if (half.x >= half.y && half.x * half.y < least) {
                    least = half.x * half.y;
                    const glm::vec2 centre = middle.x * along + middle.y * beside;
                    best.from = centre - (half.x - half.y) * along;
                    best.to = centre + (half.x - half.y) * along;
                    best.radius = half.y;
                }
            }
            return known.emplace(key, best).first->second;
        }

        /** m, at the ground, of a trunk of scale 1; 0: of something that animals push aside. */
        float trunkOf(const TreeSpecies &species, mesh::Rng &rng) {
            const float height = rng.uniform(species.height.x, species.height.y);
            switch (species.archetype) {
                case TreeArchetype::SPACE_COLONIZATION:
                case TreeArchetype::CONIFER: return species.stems == 1 ? 1.35f * height / (2.0f * species.slenderness) : 0.0f;
                case TreeArchetype::PALM: return 0.9f * species.trunkRadius;
                case TreeArchetype::CACTUS: return 0.055f * height;
                default: return 0.0f;
            }
        }

        /** grounded: false for one that lies on others */
        void addBlocks(const uint32_t seed, const Plant &plant, const bool grounded, std::vector<Obstacles::Block> &blocks) {
            // thinner stems give way
            constexpr float THIN = 0.045f;
            const TreeSpecies &species = defaultSpecies()[plant.species];
            const float c = std::cos(plant.yaw), s = std::sin(plant.yaw);
            const auto add = [&](const glm::vec2 from, const glm::vec2 to, const float radius) {
                const auto placed = [&](const glm::vec2 p) { return glm::dvec2(plant.position.x, plant.position.z) + glm::dvec2(plant.scale * glm::vec2(c * p.x + s * p.y, c * p.y - s * p.x)); };
                blocks.push_back({placed(from), placed(to), plant.scale * radius});
            };
            mesh::Rng rng(mesh::seedOf(seed, plant.species, plant.variant));
            if (species.archetype == TreeArchetype::LOG) {
                // the same draws as in buildLog
                const float length = rng.uniform(species.height.x, species.height.y), radius = length * rng.uniform(0.035f, 0.05f), bend = rng.uniform(-0.06f, 0.06f) * length;
                const auto centre = [&](const float u) { return glm::vec2((u - 0.5f) * length, bend * 4.0f * u * (1.0f - u)); };
                constexpr uint32_t PARTS = 3;
                for (uint32_t i = 0; i < PARTS; ++i) {
                    const float u = static_cast<float>(i) / PARTS;
                    add(centre(u), centre(u + 1.0f / PARTS), radius * (1.05f - 0.35f * u));
                }
            } else if (species.archetype == TreeArchetype::ROCK || species.archetype == TreeArchetype::HEWN_STONE) {
                const Outline stone = outlineOf(seed, plant.species, plant.variant);
                if (grounded && plant.scale * stone.top > SUNK + STEPPED_OVER) add(stone.from, stone.to, stone.radius);
            } else if (const float radius = trunkOf(species, rng); radius * plant.scale > THIN && !species.seaFloor) {
                add({}, {}, radius);
            }
        }

        /** The points of two lines where they are the closest to each other. */
        std::pair<glm::dvec2, glm::dvec2> closest(const glm::dvec2 &a, const glm::dvec2 &b, const glm::dvec2 &c, const glm::dvec2 &d) {
            const glm::dvec2 u = b - a, v = d - c, w = a - c;
            const double uu = glm::dot(u, u), vv = glm::dot(v, v), uv = glm::dot(u, v), uw = glm::dot(u, w), vw = glm::dot(v, w), area = uu * vv - uv * uv;
            double s = area > 1e-9 ? std::clamp((uv * vw - vv * uw) / area, 0.0, 1.0) : 0.5;
            const double t = vv > 1e-9 ? std::clamp((uv * s + vw) / vv, 0.0, 1.0) : 0.0;
            s = uu > 1e-9 ? std::clamp((uv * t - uw) / uu, 0.0, 1.0) : 0.0;
            return {a + s * u, c + t * v};
        }
    } // namespace

    void Obstacles::clear() {
        if (look.valid()) look.wait();
        look = {};
        wanted.clear();
        cells.clear();
    }

    void Obstacles::update(const uint32_t seed) {
        if (look.valid()) {
            if (look.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            if (cells.size() > MOST) cells.clear();
            cells.insert(look.get());
            std::erase_if(wanted, [&](const glm::ivec2 &cell) { return cells.contains(keyOf(cell)); });
        }
        if (wanted.empty()) return;
        look = std::async(std::launch::async, [seed, cell = wanted.front()] {
            Cell found;
            for (const Block &block: blocksIn(seed, cell)) {
                // one that reaches over the edge lies in the outer squares
                const glm::dvec2 corner = glm::dvec2(cell) * PLANT_CELL, low = (glm::min(block.from, block.to) - static_cast<double>(block.radius) - corner) / SQUARE,
                                 high = (glm::max(block.from, block.to) + static_cast<double>(block.radius) - corner) / SQUARE;
                const glm::ivec2 first = glm::clamp(glm::ivec2(glm::floor(low)), 0, SQUARES - 1), last = glm::clamp(glm::ivec2(glm::floor(high)), 0, SQUARES - 1);
                for (int32_t z = first.y; z <= last.y; ++z) {
                    for (int32_t x = first.x; x <= last.x; ++x) found[static_cast<size_t>(z * SQUARES + x)].push_back(block);
                }
            }
            return std::pair(keyOf(cell), std::move(found));
        });
        wanted.erase(wanted.begin());
    }

    bool Obstacles::knows(const glm::dvec2 &at, const double reach) {
        const glm::ivec2 low = glm::floor((at - reach) / PLANT_CELL), high = glm::floor((at + reach) / PLANT_CELL);
        bool known = true;
        for (int32_t z = low.y; z <= high.y; ++z) {
            for (int32_t x = low.x; x <= high.x; ++x) {
                const glm::ivec2 cell = {x, z};
                if (!cells.contains(keyOf(cell))) {
                    known = false;
                    if (wanted.size() < MOST && std::ranges::find(wanted, cell) == wanted.end()) wanted.push_back(cell);
                }
            }
        }
        return known;
    }

    template<typename Use>
    void Obstacles::eachWithin(const glm::dvec2 &low, const glm::dvec2 &high, const Use &use) const {
        // as far as a block may reach out of its cell
        constexpr double OVER = 4.0;
        const glm::ivec2 from = glm::floor((low - OVER) / PLANT_CELL), to = glm::floor((high + OVER) / PLANT_CELL);
        for (int32_t cz = from.y; cz <= to.y; ++cz) {
            for (int32_t cx = from.x; cx <= to.x; ++cx) {
                const auto cell = cells.find(keyOf({cx, cz}));
                if (cell == cells.end()) continue;
                const glm::dvec2 corner = glm::dvec2(cx, cz) * PLANT_CELL;
                const glm::ivec2 first = glm::clamp(glm::ivec2(glm::floor((low - corner) / SQUARE)), 0, SQUARES - 1),
                                 last = glm::clamp(glm::ivec2(glm::floor((high - corner) / SQUARE)), 0, SQUARES - 1);
                for (int32_t z = first.y; z <= last.y; ++z) {
                    for (int32_t x = first.x; x <= last.x; ++x) {
                        for (const Block &block: cell->second[static_cast<size_t>(z * SQUARES + x)]) use(block);
                    }
                }
            }
        }
    }

    glm::dvec2 Obstacles::wayOut(const glm::dvec2 &rump, const glm::dvec2 &muzzle, const float wide) const {
        // between two of them it may take some tries
        constexpr uint32_t TRIES = 6;
        glm::dvec2 way = {};
        bool free = false;
        for (uint32_t i = 0; i < TRIES && !free; ++i) {
            double deepest = 1e-4;
            glm::dvec2 out = {};
            const glm::dvec2 a = rump + way, b = muzzle + way;
            eachWithin(glm::min(a, b) - static_cast<double>(wide), glm::max(a, b) + static_cast<double>(wide), [&](const Block &block) {
                const auto [own, other] = closest(a, b, block.from, block.to);
                const glm::dvec2 apart = own - other;
                const double distance = glm::length(apart), deep = block.radius + wide - distance;
                if (deep <= deepest) return;
                deepest = deep;

                // one that lies across it: to the side of the block on which its middle is
                const glm::dvec2 line = block.to - block.from, body = b - a, across = glm::dot(line, line) > 1e-4 ? line : body;
                const glm::dvec2 normal = glm::dvec2(-across.y, across.x) / std::max(glm::length(across), 1e-6);
                const double side = glm::dot(0.5 * (a + b) - 0.5 * (block.from + block.to), normal);
                if (distance > 1e-3) out = deep * apart / distance;
                else out = (side < 0.0 ? -1.0 : 1.0) * (deep + std::min(std::abs(side), 0.5)) * normal;
            });
            free = deepest <= 1e-4;
            way += 1.02 * out;
        }
        return way;
    }

    std::optional<float> Obstacles::wayAround(const glm::dvec2 &at, const float yaw, const double far, const float wide, const float side) const {
        // rad between two directions, and how many of them on each side
        constexpr float STEP = 0.22f;
        constexpr int32_t STEPS = 9;
        static thread_local std::vector<Block> near;
        near.clear();
        eachWithin(at - far - static_cast<double>(wide), at + far + static_cast<double>(wide), [&](const Block &block) { near.push_back(block); });
        const auto openTo = [&](const float turn) {
            const glm::dvec2 way = {std::sin(yaw + turn), std::cos(yaw + turn)}, end = at + far * way;
            return std::ranges::none_of(near, [&](const Block &block) {
                const auto [own, other] = closest(at, end, block.from, block.to);
                const double room = block.radius + wide;

                // away from one that it touches already it may go
                const auto [here, there] = closest(at, at, block.from, block.to);
                const bool touches = glm::distance(here, there) < room;
                return glm::distance(own, other) < room && (!touches || glm::dot(way, there - at) > -1e-6);
            });
        };
        if (openTo(0.0f)) return yaw;
        const float first = side < 0.0f ? -1.0f : 1.0f;
        for (int32_t i = 1; i <= STEPS; ++i) {
            for (const float turn: {first * STEP * static_cast<float>(i), -first * STEP * static_cast<float>(i - 1)}) {
                // the other side only where it is clearly shorter
                if (turn != 0.0f && openTo(turn)) return wrapped(yaw + turn);
            }
        }
        return std::nullopt;
    }

    std::vector<Obstacles::Block> Obstacles::blocksIn(const uint32_t seed, const glm::ivec2 &cell) {
        std::vector<Block> blocks;
        for (const bool understory: {false, true}) {
            for (const Plant &plant: placePlants(seed, cell, understory)) addBlocks(seed, plant, true, blocks);
        }

        // a lintel has no soil
        for (const Plant &stone: placeRuins(seed, cell)) addBlocks(seed, stone, stone.soil != UINT32_MAX, blocks);
        for (const WaterStone &stone: placeWaterStones(seed, cell)) addBlocks(seed, stone.plant, true, blocks);
        return blocks;
    }

    uint64_t Obstacles::keyOf(const glm::ivec2 &cell) { return static_cast<uint64_t>(static_cast<uint32_t>(cell.x)) << 32 | static_cast<uint32_t>(cell.y); }
} // namespace merutilm::biome
