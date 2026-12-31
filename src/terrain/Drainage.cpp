//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "Drainage.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <unordered_map>
#include "Density.hpp"
#include "Parallel.hpp"

namespace merutilm::biome::calc {

    namespace {

        // nodes around a hollow in which its water looks for a way out, and steps over which the water of a stream is summed up
        constexpr int32_t SEARCH = 7;
        constexpr int32_t COLLECT = 14;

        // m, the deepest gorge such a way may cut
        constexpr float DEEPEST_CUT = 130.0f;

        // m of fall per m on the way through a gorge
        constexpr float GORGE_SLOPE = 0.0002f;

        // m of fall per m that a river has where the land leaves it the choice: it does not stand still
        constexpr float LEAST_SLOPE = 0.002f;

        // squares that a stream collects its water from, at least
        constexpr float SPRING = 3.0f;
        constexpr float LAKE_WATER = 3.5f;

        constexpr std::array<glm::ivec2, 8> SIDES = {glm::ivec2(1, 0), {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}, {1, -1}, {-1, 1}};

        /** The lowest of some points of a square, or the middle of a lake. */
        struct Node {
            glm::vec2 xz = {};

            // m, the ground, or the water of the lake
            float height = 0;

            // m, 0: no lake
            float lake = 0;

            // m to the line of a rock wall (rock_wall), > 0 above it
            float wall = 1e9f;

            // 0 .. 1, how much water the square gives
            float rain = 0;

            // in a crater with a lake or lava: no water runs in or out
            bool crater = false;
        };

        /** Where the water of a node goes. */
        struct Flow {
            // step to the next node; 0: it stays here
            glm::ivec2 next = {};

            // m, the water at the node
            float level = 0;
        };

        /** The channels that start in a tile and the lakes in it. */
        struct Course {
            std::vector<std::vector<ChannelSegment>> channels = {};
            std::vector<Lake> lakes = {};
            std::vector<ChannelLip> lips = {};
        };

        template<typename T>
        using PerNode = std::array<T, TILE_NODES * TILE_NODES>;

        /** Tiles of one kind: made on demand, each of them once, by the thread that asks first. */
        template<typename T>
        class TileCache {
            struct Entry {
                std::once_flag made = {};
                T value = {};
            };

            std::mutex mutex = {};
            std::map<std::array<uint32_t, 3>, std::unique_ptr<Entry>> entries = {};

        public:
            template<typename Make>
            const T &get(const glm::ivec2 tile, const uint32_t seed, Make &&make) {
                Entry *entry;
                {
                    const std::scoped_lock lock(mutex);
                    std::unique_ptr<Entry> &slot = entries[{seed, static_cast<uint32_t>(tile.x), static_cast<uint32_t>(tile.y)}];
                    if (!slot) slot = std::make_unique<Entry>();
                    entry = slot.get();
                }
                std::call_once(entry->made, [&] { entry->value = make(tile, seed); });
                return entry->value;
            }
        };

        /** The nodes of a tile and its neighbours. at: from the first node of the tile, -TILE_NODES .. 2 * TILE_NODES - 1. */
        template<typename T>
        class Around {
            std::array<const PerNode<T> *, 9> tiles = {};

        public:
            Around(const glm::ivec2 tile, const uint32_t seed, const PerNode<T> &(*get)(glm::ivec2, uint32_t)) {
                for (int32_t k = 0; k < 9; ++k) tiles[k] = &get(tile + glm::ivec2(k % 3 - 1, k / 3 - 1), seed);
            }

            const T &operator[](const glm::ivec2 at) const {
                const glm::ivec2 p = at + TILE_NODES;
                return (*tiles[p.y / TILE_NODES * 3 + p.x / TILE_NODES])[p.y % TILE_NODES * TILE_NODES + p.x % TILE_NODES];
            }
        };

        constexpr bool inWindow(const glm::ivec2 at, const int32_t margin) {
            return at.x >= -margin && at.y >= -margin && at.x < TILE_NODES + margin && at.y < TILE_NODES + margin;
        }

        /** The ground the water runs on: without rivers, with the rock walls and the sea. wall, crater: of Node. */
        float groundAt(const glm::vec2 xz, const uint32_t seed, float *wall = nullptr, bool *crater = nullptr) {
            const Continent at = continent(xz, seed);
            const DryLand land = dry_land(xz, at, seed);
            if (crater != nullptr) *crater = land.crater.share < CRATER_REACH;
            if (wall != nullptr && land.wall.wall > 60.0f && shelf_share(at) <= 0.0f) *wall = land.wall.line.distance;

            // the sea drowns the land at the edge of a continent: there the rivers end
            const float deep = drowned_share(at);
            return deep > 0.0f ? glm::mix(land.height, drowned_floor(xz, deep, seed), deep) : land.height;
        }

        /** The lowest ground on the shore of a lake. */
        float rimOf(const glm::vec2 centre, const float radius, const uint32_t seed) {
            float rim = 1e9f;
            for (uint32_t k = 0; k < 8; ++k) {
                const float a = 0.7853982f * static_cast<float>(k);
                rim = std::min(rim, groundAt(centre + 1.2f * radius * glm::vec2(std::cos(a), std::sin(a)), seed));
            }
            return rim;
        }

        /** The lake whose middle lies in a square of nodes. */
        std::optional<Lake> lakeIn(const glm::ivec2 square, const uint32_t seed) {
            const glm::vec2 corner = glm::vec2(square) * NODE_SPACING;
            for (uint32_t k = 0; k < 4; ++k) {
                glm::vec2 centre;
                float radius;
                const glm::ivec2 cell = glm::ivec2(glm::floor((corner + NODE_SPACING * glm::vec2(k % 2, k / 2)) / LAKE_CELL));
                const bool here = lake_in_cell(cell, seed, centre, radius) && glm::ivec2(glm::floor(centre / NODE_SPACING)) == square;
                if (!here) continue;
                const Continent at = continent(centre, seed);
                const float ground = groundAt(centre, seed);
                const float level = std::min(ground - 1.5f, rimOf(centre, radius, seed) - 1.0f);
                const bool holds = at.flatness >= 1.0f && level > 2.0f && level < 6000.0f && ground - level < 40.0f;
                return holds ? std::optional(Lake{centre, radius, level}) : std::nullopt;
            }
            return std::nullopt;
        }

        /** Moves a node of dry land down into the valley beside it, inside of its square. */
        void descend(Node &node, const glm::ivec2 square, const uint32_t seed) {
            if (node.crater || node.height < 0.0f) return;

            // every square has its own margins: no row of nodes along a line
            const uint32_t h = hash_lattice({square.x, 26, square.y}, seed + 181u);
            const auto margin = [h](const uint32_t shift) { return 0.15f + 0.12f * static_cast<float>((h >> shift) & 255u) / 255.0f; };
            const glm::vec2 lo = (glm::vec2(square) + glm::vec2(margin(0), margin(8))) * NODE_SPACING;
            const glm::vec2 hi = (glm::vec2(square) + 1.0f - glm::vec2(margin(16), margin(24))) * NODE_SPACING;
            for (const float step: {240.0f, 120.0f}) {

                // down the slope of the ground a step away
                const glm::vec2 slope = {groundAt(node.xz + glm::vec2(step, 0.0f), seed) - node.height, groundAt(node.xz + glm::vec2(0.0f, step), seed) - node.height};
                const float steep = glm::length(slope);
                if (steep < 0.005f * step) continue;
                Node lower;
                lower.xz = glm::clamp(node.xz - 1.6f * step / steep * slope, lo, hi);
                lower.height = groundAt(lower.xz, seed, &lower.wall, &lower.crater);
                if (lower.height < node.height && lower.height >= 0.0f && !lower.crater) node = lower;
            }
        }

        PerNode<Node> makeNodes(const glm::ivec2 tile, const uint32_t seed) {
            PerNode<Node> nodes;
            for (int32_t i = 0; i < TILE_NODES * TILE_NODES; ++i) {
                const glm::ivec2 square = tile * TILE_NODES + glm::ivec2(i % TILE_NODES, i / TILE_NODES);
                Node &node = nodes[i];
                if (const auto lake = lakeIn(square, seed)) {
                    node = {.xz = lake->centre, .height = lake->level, .lake = lake->radius};
                } else {
                    // the lowest of some points: the nodes lie in the valleys
                    constexpr uint32_t TRIES = 4;
                    node.height = 1e9f;
                    for (uint32_t k = 0; k < TRIES; ++k) {
                        const uint32_t h = hash_lattice({square.x, 21 + k, square.y}, seed + 181u);
                        const glm::vec2 shift = glm::vec2(static_cast<float>(h & 255u), static_cast<float>((h >> 8) & 255u)) / 255.0f;
                        const glm::vec2 xz = (glm::vec2(square) + 0.22f + 0.56f * shift) * NODE_SPACING;
                        float wall = 1e9f;
                        bool crater = false;
                        const float height = groundAt(xz, seed, &wall, &crater);

                        // rather beside a crater than in it
                        const bool better = node.crater == crater ? height < node.height : node.crater;
                        if (k == 0 || better) node = {.xz = xz, .height = height, .wall = wall, .crater = crater};
                    }
                    descend(node, square, seed);
                }
                node.rain = node.height < 0.0f || node.crater ? 0.0f : glm::smoothstep(0.12f, 0.32f, climate_humidity(node.xz, seed)) + (node.lake > 0.0f ? LAKE_WATER : 0.0f);
            }
            return nodes;
        }

        const PerNode<Node> &nodesOf(const glm::ivec2 tile, const uint32_t seed) {
            static TileCache<PerNode<Node>> cache;
            return cache.get(tile, seed, makeNodes);
        }

        /** Whether water may run from a node to its neighbour. No two of these ways cross. */
        bool passable(const Around<Node> &nodes, const glm::ivec2 from, const glm::ivec2 side) {
            const Node &a = nodes[from], &b = nodes[from + side];
            if (a.crater || b.crater) return false;
            if (side.x != 0 && side.y != 0) {
                // of the diagonals of a square the one with the lowest node
                const float other = std::min(nodes[from + glm::ivec2(side.x, 0)].height, nodes[from + glm::ivec2(0, side.y)].height);
                if (std::min(a.height, b.height) >= other) return false;
            }

            // not over the edge of a rock wall
            if (std::abs(a.wall) < 3000.0f && std::abs(b.wall) < 3000.0f && (a.wall > 0.0f) != (b.wall > 0.0f)) return false;

            // not through the shore of another lake
            const glm::ivec2 lo = glm::min(from, from + side) - 1, hi = glm::max(from, from + side) + 1;
            const glm::vec2 d = b.xz - a.xz;
            for (int32_t z = lo.y; z <= hi.y; ++z) {
                for (int32_t x = lo.x; x <= hi.x; ++x) {
                    const Node &lake = nodes[{x, z}];
                    if (lake.lake <= 0.0f || &lake == &a || &lake == &b) continue;
                    const float u = glm::clamp(glm::dot(lake.xz - a.xz, d) / glm::dot(d, d), 0.0f, 1.0f);
                    if (glm::distance(lake.xz, a.xz + u * d) < 1.7f * lake.lake + 100.0f) return false;
                }
            }
            return true;
        }

        /** m, the water at a node that no gorge crosses. */
        float ownLevel(const Node &node) { return node.lake > 0.0f ? node.height : node.height < 0.0f ? 0.0f : std::max(node.height - 1.5f, 0.1f); }

        /** The lowest neighbour, by the slope towards it; 0: a hollow. */
        glm::ivec2 downhill(const Around<Node> &nodes, const glm::ivec2 from) {
            const Node &node = nodes[from];
            glm::ivec2 best = {};
            float steepest = 0.0f;
            for (const glm::ivec2 side: SIDES) {
                const Node &other = nodes[from + side];
                const float fall = node.height - std::max(other.height, 0.0f);
                const float slope = fall / glm::distance(node.xz, other.xz);
                if (fall > 0.5f && slope > steepest && passable(nodes, from, side)) {
                    steepest = slope;
                    best = side;
                }
            }
            return best;
        }

        /**
         * The way out of a hollow: over the lowest pass to lower ground, at most SEARCH nodes away. From the hollow to its
         * goal; empty where there is none.
         */
        std::vector<glm::ivec2> wayOut(const Around<Node> &nodes, const glm::ivec2 hollow) {
            struct Visit {
                float highest;
                uint32_t steps;
                glm::ivec2 at;
                glm::ivec2 from;
            };
            const auto later = [](const Visit &a, const Visit &b) {
                return std::tie(a.highest, a.steps, a.at.x, a.at.y) > std::tie(b.highest, b.steps, b.at.x, b.at.y);
            };
            constexpr int32_t SIDE = 2 * SEARCH + 1;
            std::array<glm::ivec2, SIDE * SIDE> cameFrom;
            std::array<bool, SIDE * SIDE> seen = {};
            const auto index = [&](const glm::ivec2 at) { return (at.y - hollow.y + SEARCH) * SIDE + at.x - hollow.x + SEARCH; };
            std::priority_queue<Visit, std::vector<Visit>, decltype(later)> open(later);
            const float height = nodes[hollow].height;
            open.push({height, 0, hollow, hollow});
            std::vector<glm::ivec2> way;
            while (!open.empty() && way.empty()) {
                const Visit here = open.top();
                open.pop();
                if (seen[index(here.at)]) continue;
                seen[index(here.at)] = true;
                cameFrom[index(here.at)] = here.from;
                const Node &node = nodes[here.at];
                const bool lower = here.at != hollow && (node.height < 0.0f || node.height < height - 4.0f);
                if (lower) {
                    if (here.highest - ownLevel(node) > DEEPEST_CUT) return {};
                    for (glm::ivec2 at = here.at; at != hollow; at = cameFrom[index(at)]) way.push_back(at);
                    way.push_back(hollow);
                    std::ranges::reverse(way);
                } else if (here.at == hollow || node.lake <= 0.0f) {
                    for (const glm::ivec2 side: SIDES) {
                        const glm::ivec2 to = here.at + side, away = glm::abs(to - hollow);
                        if (std::max(away.x, away.y) <= SEARCH && !seen[index(to)] && passable(nodes, here.at, side)) {
                            open.push({std::max(here.highest, nodes[to].height), here.steps + 1, to, here.at});
                        }
                    }
                }
            }
            return way;
        }

        PerNode<Flow> makeFlows(const glm::ivec2 tile, const uint32_t seed) {
            const Around nodes(tile, seed, nodesOf);
            PerNode<Flow> flows;
            for (uint32_t i = 0; i < TILE_NODES * TILE_NODES; ++i) {
                const glm::ivec2 at = {i % TILE_NODES, i / TILE_NODES};
                flows[i] = {.next = nodes[at].height < 0.0f ? glm::ivec2(0) : downhill(nodes, at), .level = ownLevel(nodes[at])};
            }

            // the gorges out of the hollows; where several pass, the one that leads lowest: so no water runs in circles
            std::array<float, TILE_NODES * TILE_NODES> lowest;
            lowest.fill(1e9f);
            for (int32_t z = -SEARCH; z < TILE_NODES + SEARCH; ++z) {
                for (int32_t x = -SEARCH; x < TILE_NODES + SEARCH; ++x) {
                    const glm::ivec2 hollow = {x, z};
                    if (nodes[hollow].height < 0.0f || downhill(nodes, hollow) != glm::ivec2(0)) continue;
                    const std::vector<glm::ivec2> way = wayOut(nodes, hollow);
                    if (way.empty()) continue;
                    float level = ownLevel(nodes[way.back()]);
                    for (size_t k = way.size() - 1; k-- > 0;) {
                        level += GORGE_SLOPE * glm::distance(nodes[way[k]].xz, nodes[way[k + 1]].xz);
                        const int32_t i = way[k].y * TILE_NODES + way[k].x;
                        if (inWindow(way[k], 0) && level < lowest[i]) {
                            lowest[i] = level;
                            flows[i] = {.next = way[k + 1] - way[k], .level = nodes[way[k]].lake > 0.0f ? nodes[way[k]].height : level};
                        }
                    }
                }
            }
            return flows;
        }

        const PerNode<Flow> &flowsOf(const glm::ivec2 tile, const uint32_t seed) {
            static TileCache<PerNode<Flow>> cache;
            return cache.get(tile, seed, makeFlows);
        }

        /** Squares whose water passes each node, of the last COLLECT steps. */
        PerNode<float> makeWater(const glm::ivec2 tile, const uint32_t seed) {
            const Around nodes(tile, seed, nodesOf);
            const Around flows(tile, seed, flowsOf);
            PerNode<float> water = {};
            for (int32_t z = -COLLECT; z < TILE_NODES + COLLECT; ++z) {
                for (int32_t x = -COLLECT; x < TILE_NODES + COLLECT; ++x) {
                    glm::ivec2 at = {x, z};
                    const float rain = nodes[at].rain;
                    bool runs = rain > 0.0f;
                    for (uint32_t step = 0; step <= COLLECT && runs; ++step) {
                        if (inWindow(at, 0)) water[at.y * TILE_NODES + at.x] += rain;
                        const glm::ivec2 next = flows[at].next;
                        at += next;
                        runs = next != glm::ivec2(0) && inWindow(at, TILE_NODES);
                    }
                }
            }
            return water;
        }

        const PerNode<float> &waterOf(const glm::ivec2 tile, const uint32_t seed) {
            static TileCache<PerNode<float>> cache;
            return cache.get(tile, seed, makeWater);
        }

        float halfWidthOf(const float water) { return std::min(1.6f + 1.5f * std::pow(std::max(water - SPRING, 0.0f), 0.62f), 36.0f); }

        /** Whether a node has enough water for a stream. */
        bool isStream(const Node &node, const float water) { return water >= SPRING && node.height >= 0.0f; }

        /**
         * A winding line between two points that keeps to the low ground, but not to ground below its end (goal: m, the
         * height there): the water would not come up from it again. sway: how far it may wind, 1: freely, < 0: to the
         * other side.
         */
        std::vector<glm::vec2> layCourse(const glm::vec2 from, const glm::vec2 to, const float goal, const float sway, const uint32_t seed) {
            constexpr float CLIMB = 3.0f;
            std::vector<glm::vec2> points = {from, to};
            for (int32_t level = 0; level < 3; ++level) {
                std::vector<glm::vec2> finer;
                for (size_t i = 0; i + 1 < points.size(); ++i) {
                    const glm::vec2 a = points[i], b = points[i + 1], d = b - a;
                    const uint32_t h = hash_lattice({static_cast<int32_t>(a.x), static_cast<int32_t>(b.y), static_cast<int32_t>(a.y + b.x)}, seed + 182u);
                    const float shift = 0.05f * (static_cast<float>(h & 255u) / 127.5f - 1.0f);
                    glm::vec2 best = {};
                    float lowest = 1e9f;
                    for (const float side: {-0.19f, -0.09f, 0.0f, 0.09f, 0.19f}) {
                        const glm::vec2 middle = 0.5f * (a + b) + sway * (side + shift) * glm::vec2(-d.y, d.x);
                        const float height = groundAt(middle, seed);
                        const float cost = height + (1.0f + CLIMB) * std::max(goal - height, 0.0f);
                        if (cost < lowest) {
                            lowest = cost;
                            best = middle;
                        }
                    }
                    finer.push_back(a);
                    finer.push_back(best);
                }
                finer.push_back(to);
                points = std::move(finer);
            }

            // without corners
            const std::vector<glm::vec2> sharp = points;
            for (size_t i = 1; i + 1 < points.size(); ++i) points[i] = 0.25f * sharp[i - 1] + 0.5f * sharp[i] + 0.25f * sharp[i + 1];

            // round
            constexpr uint32_t PIECES = 3;
            std::vector<glm::vec2> line;
            for (size_t i = 0; i + 1 < points.size(); ++i) {
                const glm::vec2 b = points[i], c = points[i + 1];
                const glm::vec2 a = i == 0 ? b : points[i - 1], d = i + 2 < points.size() ? points[i + 2] : c;
                for (uint32_t k = 0; k < PIECES; ++k) {
                    const float u = static_cast<float>(k) / PIECES;
                    line.push_back(0.5f * (2.0f * b + (c - a) * u + (2.0f * a - 5.0f * b + 4.0f * c - d) * u * u + (3.0f * b - a - 3.0f * c + d) * u * u * u));
                }
            }
            line.push_back(to);
            return line;
        }

        /** The centre line of a channel. */
        struct Way {
            std::vector<glm::vec2> line = {};

            // m from its start to each of the points
            std::vector<float> along = {};

            Way() = default;

            explicit Way(std::vector<glm::vec2> points) : line(std::move(points)), along(line.size(), 0.0f) {
                for (size_t i = 1; i < line.size(); ++i) along[i] = along[i - 1] + glm::distance(line[i - 1], line[i]);
            }

            [[nodiscard]] float length() const { return along.back(); }

            [[nodiscard]] glm::vec2 pointAt(const float s) const {
                size_t i = 1;
                while (i + 1 < line.size() && along[i] < s) ++i;
                return glm::mix(line[i - 1], line[i], glm::clamp((s - along[i - 1]) / std::max(along[i] - along[i - 1], 1e-3f), 0.0f, 1.0f));
            }

            /** m along the line to its point nearest to at; away: m between the two. */
            [[nodiscard]] float nearest(const glm::vec2 at, float &away) const {
                float s = 0.0f;
                away = 1e9f;
                for (size_t i = 1; i < line.size(); ++i) {
                    const glm::vec2 d = line[i] - line[i - 1];
                    const float u = glm::clamp(glm::dot(at - line[i - 1], d) / std::max(glm::dot(d, d), 1e-4f), 0.0f, 1.0f);
                    const float here = glm::distance(at, line[i - 1] + u * d);
                    if (here < away) {
                        away = here;
                        s = glm::mix(along[i - 1], along[i], u);
                    }
                }
                return s;
            }

            /** Not where they only meet at their ends. */
            [[nodiscard]] bool crosses(const Way &other) const {
                const auto side = [](const glm::vec2 a, const glm::vec2 b, const glm::vec2 p) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) > 0.0f; };
                for (size_t i = 1; i < line.size(); ++i) {
                    const glm::vec2 a = line[i - 1], b = line[i];
                    for (size_t k = 1; k < other.line.size(); ++k) {
                        const glm::vec2 c = other.line[k - 1], d = other.line[k];
                        const bool meet = a == c || a == d || b == c || b == d;
                        if (!meet && side(a, b, c) != side(a, b, d) && side(c, d, a) != side(c, d, b)) return true;
                    }
                }
                return false;
            }
        };

        /** What a course needs of the net around its tile. Not for several threads at once: it keeps what it worked out. */
        class Net {
            mutable std::map<std::pair<int32_t, int32_t>, Way> free = {};
            mutable std::map<std::pair<int32_t, int32_t>, Way> ways = {};
            mutable std::map<std::pair<int32_t, int32_t>, float> levels = {};

        public:
            uint32_t seed;
            Around<Node> nodes;
            Around<Flow> flows;
            Around<float> water;

            Net(const glm::ivec2 tile, const uint32_t seed) :
                seed(seed), nodes(tile, seed, nodesOf), flows(tile, seed, flowsOf), water(tile, seed, waterOf) {}

            [[nodiscard]] bool carries(const glm::ivec2 at) const { return isStream(nodes[at], water[at]); }

            /**
             * The line of the channel from a node to the next one, before it is cut short at a river. It winds less where it
             * would cross a greater stream, or the one it runs into.
             */
            [[nodiscard]] const Way &wayFrom(const glm::ivec2 at) const {
                const auto [place, fresh] = ways.try_emplace({at.x, at.y});
                if (fresh) place->second = wayBeside(at);
                return place->second;
            }

            /**
             * m, the water at a node. Lower than Flow::level where a stream comes over lower ground on its way there: the
             * river cuts into the land instead of standing on it.
             */
            [[nodiscard]] float levelAt(const glm::ivec2 at) const {
                const auto [place, fresh] = levels.try_emplace({at.x, at.y}, flows[at].level);
                if (fresh) place->second = cutLevel(at);
                return place->second;
            }

            /** No stream runs into it. */
            [[nodiscard]] bool isSource(const glm::ivec2 at) const {
                return std::ranges::none_of(SIDES, [&](const glm::ivec2 side) { return carries(at + side) && flows[at + side].next == -side; });
            }

            /** The lake at a node: one of the land, the tarn a stream starts in, or the end of one that finds no way out. */
            [[nodiscard]] std::optional<Lake> lakeAt(const glm::ivec2 at) const {
                const Node &node = nodes[at];
                if (node.lake > 0.0f) return Lake{node.xz, node.lake, node.height};
                if (!carries(at)) return std::nullopt;
                const bool ends = flows[at].next == glm::ivec2(0);
                if (!ends && !isSource(at)) return std::nullopt;
                const float size = static_cast<float>(hash_lattice({static_cast<int32_t>(node.xz.x), 25, static_cast<int32_t>(node.xz.y)}, seed + 181u) & 255u) / 255.0f;
                const float radius = ends ? std::min(90.0f + 9.0f * water[at], 320.0f) : 65.0f + 75.0f * size;
                const float level = std::min(node.height - 1.5f, rimOf(node.xz, radius, seed) - 1.0f);
                const bool holds = ends || (node.height - level < 35.0f && level > levelAt(at + flows[at].next) + 1.0f && level <= levelAt(at) + 0.01f);
                return holds && level > 0.5f ? std::optional(Lake{node.xz, radius, level}) : std::nullopt;
            }

        private:
            [[nodiscard]] Way layWay(const glm::ivec2 at, const float sway) const {
                const Node &from = nodes[at], &to = nodes[at + flows[at].next];
                return Way(layCourse(from.xz, to.xz, std::max(to.height, 0.0f), sway, seed));
            }

            /** The line of a channel as if it were alone. */
            [[nodiscard]] const Way &freeWay(const glm::ivec2 at) const {
                const auto [place, fresh] = free.try_emplace({at.x, at.y});
                if (fresh) place->second = layWay(at, 1.0f);
                return place->second;
            }

            [[nodiscard]] Way wayBeside(const glm::ivec2 at) const {
                constexpr int32_t REACH = 2, SIDE = 2 * REACH + 1;
                const auto rank = [&](const glm::ivec2 node) { return std::tuple(water[node], node.x, node.y); };

                // ways wind sideways by a quarter of their length at most
                const auto middle = [&](const glm::ivec2 node) { return 0.5f * (nodes[node].xz + nodes[node + flows[node].next].xz); };
                const auto reach = [&](const glm::ivec2 node) { return 0.56f * glm::distance(nodes[node].xz, nodes[node + flows[node].next].xz); };
                std::vector<glm::ivec2> greater;
                for (int32_t k = 0; k < SIDE * SIDE; ++k) {
                    const glm::ivec2 other = at + glm::ivec2(k % SIDE, k / SIDE) - REACH, next = flows[other].next;
                    const bool runs = next != glm::ivec2(0) && carries(other) && rank(other) > rank(at);
                    if (runs && glm::distance(middle(at), middle(other)) < reach(at) + reach(other)) greater.push_back(other);
                }
                Way way = freeWay(at);
                for (const float sway: {0.45f, -0.45f, 0.0f}) {
                    if (std::ranges::none_of(greater, [&](const glm::ivec2 other) { return way.crosses(freeWay(other)); })) return way;
                    way = layWay(at, sway);
                }
                return way;
            }

            [[nodiscard]] float cutLevel(const glm::ivec2 at) const {
                // m, the deepest cut
                constexpr float DEEPEST = 30.0f;
                constexpr uint32_t POINTS = 16;
                const Node &node = nodes[at];
                const Flow &flow = flows[at];
                if (node.lake > 0.0f || node.height < 0.0f || flow.next == glm::ivec2(0)) return flow.level;
                float wanted = flow.level;
                for (const glm::ivec2 side: SIDES) {
                    if (!carries(at + side) || flows[at + side].next != -side) continue;
                    const Way &way = wayFrom(at + side);
                    for (uint32_t k = 1; k < POINTS; ++k) {
                        const float s = way.length() * static_cast<float>(k) / POINTS;
                        wanted = std::min(wanted, groundAt(way.pointAt(s), seed) - 1.5f - LEAST_SLOPE * (way.length() - s));
                    }
                }

                // still above the next node, whose own cut can only make it lower
                const glm::ivec2 to = at + flow.next;
                const float next = nodes[to].height < 0.0f ? 0.1f : flows[to].level;
                const float least = next + LEAST_SLOPE * glm::distance(node.xz, nodes[to].xz);
                return std::min(flow.level, std::max({wanted, least, flow.level - DEEPEST}));
            }
        };

        /** The level of a channel at one point; at a lip the water above and below. */
        struct Mark {
            float s;
            float upper;
            float lower;
            bool lip = false;
        };

        /**
         * The water along a channel, from its start on: below the ground everywhere, never rising, at most as steep as
         * rapids (slope: their mean) between the waterfalls. ground: at equal steps along the channel of this length. startRest, endRest:
         * m without a waterfall at its ends.
         */
        std::vector<Mark> layLevels(const std::vector<float> &ground, const float length, const float first, const float last, const float slope, const float startRest, const float endRest, const uint32_t seed, const uint32_t salt) {
            constexpr float SPACING = 60.0f;
            const int32_t steps = static_cast<int32_t>(ground.size()) - 1;
            const float ds = length / static_cast<float>(steps);
            std::vector<float> limit(ground.size());
            float lowest = first;
            for (int32_t i = 0; i <= steps; ++i) {
                const float s = ds * static_cast<float>(i), here = std::max(ground[i] - 1.5f, last);
                const float cut = s < startRest ? lowest : lowest - LEAST_SLOPE * ds;
                lowest = std::min(lowest, std::max(std::min(cut, here), std::min(last + LEAST_SLOPE * (length - s), here)));
                limit[i] = lowest;
            }
            limit[steps] = last;

            // up from the end: the water rises like rapids, and where the ground is far above it by a waterfall
            uint32_t count = 0;
            const auto nextDrop = [&] {
                const float u = static_cast<float>(hash_lattice({static_cast<int32_t>(salt), 31, static_cast<int32_t>(count++)}, seed + 183u) & 255u) / 255.0f;

                // m, lower steps are rapids
                return 8.0f + 30.0f * u * u;
            };
            std::vector<Mark> marks = {{length, last, last}};
            float level = last, drop = nextDrop(), above = length + SPACING - endRest;
            for (int32_t i = steps - 1; i > 0; --i) {
                const float s = ds * static_cast<float>(i);

                // calm reaches between the rapids
                const float swift = 0.65f - 0.65f * std::cos(s / 40.0f + static_cast<float>(salt & 63u));
                level = std::min(limit[i], level + slope * swift * ds);
                Mark mark = {.s = s, .upper = level, .lower = level};
                if (limit[i] - level >= drop && above - s >= SPACING && s >= startRest) {
                    mark.upper = level = limit[i];
                    mark.lip = true;
                    above = s;
                    drop = nextDrop();
                }
                marks.push_back(mark);
            }

            // what is left at the start: one more waterfall, or steeper rapids down to the next one
            const float left = first - level;
            const int32_t spot = steps - static_cast<int32_t>(std::ceil(startRest / ds));
            if (left > 4.0f && spot > 0 && above - ds * static_cast<float>(steps - spot) >= SPACING - 15.0f) {
                for (size_t k = spot; k < marks.size(); ++k) marks[k].upper = first;
                for (size_t k = spot + 1; k < marks.size(); ++k) marks[k].lower = first;
                marks[spot].lip = true;
            } else if (left > 0.0f) {
                const float reach = std::min(above, startRest + 90.0f);
                for (Mark &mark: marks) {
                    const float share = std::max(1.0f - mark.s / reach, 0.0f);
                    mark.upper += left * share;
                    mark.lower += left * share * (mark.lip ? 0.0f : 1.0f);
                }
            }
            marks.push_back({0.0f, first, first});
            std::ranges::reverse(marks);
            return marks;
        }

        /** A channel with its water, before it is cut into pieces. */
        struct Laid {
            Way way = {};
            std::vector<Mark> marks = {};

            // m, half its width at both ends, and how far it runs before it reaches the sea
            float half0 = 0;
            float half1 = 0;
            float shore = 0;

            [[nodiscard]] float halfAt(const float s) const { return glm::mix(half0, half1, s / way.length()); }

            [[nodiscard]] float levelAt(const float s) const {
                size_t i = 1;
                while (i + 1 < marks.size() && marks[i].s < s) ++i;
                const Mark &a = marks[i - 1], &b = marks[i];
                return glm::mix(a.lower, b.upper, glm::clamp((s - a.s) / std::max(b.s - a.s, 1e-3f), 0.0f, 1.0f));
            }
        };

        /** The nodes whose channels run to the same one as that of at and carry more water: it may join them on the way. */
        std::vector<glm::ivec2> greaterBeside(const Net &net, const glm::ivec2 at) {
            const glm::ivec2 node = at + net.flows[at].next;
            const auto rank = [&](const glm::ivec2 from) { return std::tuple(net.water[from], from.x, from.y); };
            std::vector<glm::ivec2> out;
            for (const glm::ivec2 side: SIDES) {
                const glm::ivec2 from = node + side;
                if (net.carries(from) && net.flows[from].next == -side && rank(from) > rank(at)) out.push_back(from);
            }
            return out;
        }

        /** The channels laid so far, by the node they start at. */
        using LaidChannels = std::map<std::pair<int32_t, int32_t>, Laid>;

        /**
         * Shortens a tributary to where it first touches the bed of the river, a little downstream: side by side the two would
         * cut into each other. lowest: ground (m) along the tributary up to s. m along the river to the mouth; < 0: they only meet at
         * the node.
         */
        template<typename Lowest>
        float joinRiver(Way &way, const Laid &river, const float half, const Lowest &lowest) {

            // m between two tries, from the start, between the mouth and a waterfall or the end of the river, and
            // upstream at most to a mouth above a waterfall
            constexpr float STEP = 16.0f, FIRST = 150.0f, CLEAR = 45.0f, BACK = 110.0f;
            const float last = std::min(river.way.length(), river.shore) - CLEAR;

            // below a waterfall in the way, or else above it; < 0: nowhere
            const auto mouthAt = [&](const float beside, const float away, const float highest) {
                float below = beside + std::max(1.5f * away, 20.0f), above = below;
                for (const Mark &mark: river.marks) {
                    if (!mark.lip || std::abs(mark.s - below) >= CLEAR) continue;
                    above = std::min(above, mark.s - CLEAR);
                    below = mark.s + CLEAR;
                }
                if (below < last && river.levelAt(below) < highest) return below;
                return above >= std::max(beside - BACK, 0.0f) && above < last && river.levelAt(above) < highest ? above : -1.0f;
            };
            for (float s = FIRST; s < way.length() - CLEAR; s += STEP) {
                float away;
                const float beside = river.way.nearest(way.pointAt(s), away);
                const float mouth = away < river.halfAt(beside) + half + 12.0f ? mouthAt(beside, away, lowest(s) - 1.5f) : -1.0f;
                if (mouth >= 0.0f) {

                    // it leaves its course early enough to flow into the river, not against it
                    const float turn = mouth < beside + away ? std::max(s - (beside - mouth) - 1.5f * away, 0.5f * FIRST) : s;
                    std::vector<glm::vec2> line;
                    for (size_t i = 0; i < way.line.size() && way.along[i] < turn - 8.0f; ++i) line.push_back(way.line[i]);
                    line.push_back(way.pointAt(turn));
                    line.push_back(river.way.pointAt(mouth));
                    way = Way(std::move(line));
                    return mouth;
                }
            }
            return -1.0f;
        }

        /** The channel from a node to the next one, or into the river it joins before that. */
        const Laid &layChannel(const Net &net, const glm::ivec2 at, LaidChannels &known) {
            if (const auto found = known.find({at.x, at.y}); found != known.end()) return found->second;
            const std::optional<Lake> start = net.lakeAt(at);
            const uint32_t seed = net.seed;
            const glm::ivec2 to = at + net.flows[at].next;
            const Node &from = net.nodes[at], &next = net.nodes[to];
            Laid out = {.way = net.wayFrom(at)};
            constexpr uint32_t GROUND_STEPS = 48;
            std::vector<float> coarse(GROUND_STEPS + 1);
            const auto survey = [&] {
                for (uint32_t i = 0; i <= GROUND_STEPS; ++i) coarse[i] = groundAt(out.way.pointAt(out.way.length() * static_cast<float>(i) / GROUND_STEPS), seed);
            };
            survey();

            // inside of the lakes at the ends the water lies as high as they do
            const std::optional<Lake> end = net.flows[to].next == glm::ivec2(0) || next.lake > 0.0f ? net.lakeAt(to) : std::nullopt;
            float last = end ? end->level : next.height < 0.0f ? 0.1f : net.levelAt(to);
            const float source = start ? start->level : net.levelAt(at);
            out.half0 = halfWidthOf(net.water[at]);
            out.half1 = next.height < 0.0f ? 1.3f * out.half0 : std::max(halfWidthOf(net.water[to]), out.half0);
            const bool joins = !end && next.height >= 0.0f;
            RiverProfile river = {.land = next.height, .halfWidth = halfWidthOf(net.water[to])};
            const std::vector<glm::ivec2> greater = joins ? greaterBeside(net, at) : std::vector<glm::ivec2>();
            if (!greater.empty()) {
                out.half1 = 1.1f * out.half0;
                const Way whole = out.way;
                const auto lowest = [&](const float s) {
                    const auto steps = static_cast<uint32_t>(std::ceil(s / whole.length() * GROUND_STEPS));
                    return std::min(source, *std::min_element(coarse.begin(), coarse.begin() + std::min(steps, GROUND_STEPS) + 1));
                };

                // the one it touches first
                for (const glm::ivec2 other: greater) {
                    const Laid &into = layChannel(net, other, known);
                    Way way = whole;
                    const float mouth = joinRiver(way, into, out.half0, lowest);
                    if (mouth >= 0.0f && way.length() < out.way.length()) {
                        out.way = std::move(way);
                        last = into.levelAt(mouth);
                        river.halfWidth = into.halfAt(mouth);
                    }
                }
                survey();
                river.land = coarse.back();
            }
            const float length = out.way.length(), first = std::max(source, last);
            const uint32_t steps = static_cast<uint32_t>(std::ceil(length / 8.0f));
            std::vector<float> ground(steps + 1);
            out.shore = length;
            for (uint32_t i = 0; i <= steps; ++i) {
                const float s = length * static_cast<float>(i) / static_cast<float>(steps), u = s / length * GROUND_STEPS;
                const uint32_t k = std::min(static_cast<uint32_t>(u), GROUND_STEPS - 1);
                ground[i] = glm::mix(coarse[k], coarse[k + 1], u - static_cast<float>(k));
                if (start && s < 1.45f * start->radius) ground[i] = std::max(ground[i], first + 2.0f);
                if (ground[i] < -3.0f) out.shore = std::min(out.shore, s);
            }

            // the falls keep off the basins of the lakes, and off the valley of the river at the end: it would cut away the bed above them
            const auto restAt = [length](const std::optional<Lake> &lake) { return lake ? std::min(1.7f * lake->radius + 10.0f, 0.5f * length) : 34.0f; };
            const float endRest = joins ? std::min(river_valley(river, last) + 30.0f, 0.5f * length) : restAt(end);

            // streams are steeper than rivers
            const float slope = glm::mix(0.035f, 0.012f, glm::smoothstep(4.0f, 30.0f, out.half0));
            const uint32_t salt = hash_lattice({static_cast<int32_t>(from.xz.x), 27, static_cast<int32_t>(from.xz.y)}, seed);
            out.marks = layLevels(ground, length, first, last, slope, restAt(start), endRest, seed, salt);
            return known.emplace(std::pair(at.x, at.y), std::move(out)).first->second;
        }

        /** Adds the channel that starts at a node to the course. */
        void addChannel(const Net &net, const glm::ivec2 at, LaidChannels &known, Course &course) {
            const Laid &laid = layChannel(net, at, known);
            const std::vector<Mark> &marks = laid.marks;
            const bool hasLake = net.lakeAt(at).has_value();

            // pieces of some 60 m, cut at the lips and in the middle between two of them
            std::vector<size_t> lips, cuts = {0};
            for (size_t i = 0; i < marks.size(); ++i) {
                if (marks[i].lip) lips.push_back(i);
            }
            for (size_t i = 1; i + 1 < marks.size(); ++i) {
                const bool between = std::ranges::any_of(lips, [&, k = size_t{0}](const size_t lip) mutable {
                    ++k;
                    return k < lips.size() && (lip + lips[k]) / 2 == i;
                });
                if (marks[i].lip || between || marks[i].s - marks[cuts.back()].s >= 56.0f) cuts.push_back(i);
            }
            cuts.push_back(marks.size() - 1);
            const auto halfAt = [&](const float s) {
                const float spring = hasLake || !net.isSource(at) ? 1.0f : glm::smoothstep(0.0f, 300.0f, s + 20.0f);
                return laid.halfAt(s) * spring;
            };
            std::vector<ChannelSegment> &segments = course.channels.emplace_back();
            for (size_t k = 0; k + 1 < cuts.size() && marks[cuts[k]].s < laid.shore; ++k) {
                const Mark &a = marks[cuts[k]], &b = marks[cuts[k + 1]];
                ChannelSegment segment = {.from = laid.way.pointAt(a.s),
                                          .to = laid.way.pointAt(b.s),
                                          .level = {a.lower, b.upper},
                                          .halfWidth = {halfAt(a.s), halfAt(b.s)}};
                float nearest = 1e9f;
                for (const size_t lip: lips) {
                    const float away = std::abs(marks[lip].s - 0.5f * (a.s + b.s));
                    if (away < nearest) {
                        nearest = away;
                        segment.lip = {marks[lip].s - a.s, marks[lip].s - b.s};
                        segment.upper = marks[lip].upper;
                        segment.lower = marks[lip].lower;
                    }
                }
                segments.push_back(segment);
                if (b.lip) course.lips.push_back({.xz = segment.to, .upstream = glm::normalize(segment.from - segment.to), .upper = b.upper, .lower = b.lower, .halfWidth = segment.halfWidth.y});
            }
        }

        Course makeCourse(const glm::ivec2 tile, const uint32_t seed) {
            const Net net(tile, seed);
            Course course;
            LaidChannels known;
            for (uint32_t i = 0; i < TILE_NODES * TILE_NODES; ++i) {
                const glm::ivec2 at = {i % TILE_NODES, i / TILE_NODES};
                const std::optional<Lake> lake = net.lakeAt(at);
                if (lake) course.lakes.push_back(*lake);
                if (net.carries(at) && net.flows[at].next != glm::ivec2(0)) addChannel(net, at, known, course);
            }
            return course;
        }

        const Course &courseOf(const glm::ivec2 tile, const uint32_t seed) {
            static TileCache<Course> cache;
            return cache.get(tile, seed, makeCourse);
        }

        /**
         * Works out what a tile of the water needs on several threads, one kind after the other: the nodes around it, their
         * flows, the water in them and the courses. Seconds of work where nobody has been yet.
         */
        void prepareTile(const glm::ivec2 tile, const uint32_t seed) {
            // whoever comes meanwhile works alone: else every tile of a net would start threads of its own
            static std::mutex busy;
            const std::unique_lock lock(busy, std::try_to_lock);
            if (!lock) return;
            const auto around = [&](const int32_t reach, const auto &work) {
                const int32_t side = 2 * reach + 1;
                inParallel(static_cast<uint32_t>(side * side), allWorkers(), [&](const uint32_t k) { work(tile + glm::ivec2(k % side, k / side) - reach); });
            };
            around(4, [seed](const glm::ivec2 at) { nodesOf(at, seed); });
            around(3, [seed](const glm::ivec2 at) { flowsOf(at, seed); });
            around(2, [seed](const glm::ivec2 at) { waterOf(at, seed); });
            around(1, [seed](const glm::ivec2 at) { courseOf(at, seed); });
        }

        WaterTile makeTile(const glm::ivec2 tile, const uint32_t seed) {
            prepareTile(tile, seed);

            // m, how far a channel (with its warp) and a lake (in radii) change the ground
            constexpr float CHANNEL_REACH = 505.0f, LAKE_REACH = 3.0f;
            const glm::vec2 corner = glm::vec2(tile) * WATER_TILE;
            WaterTile out;
            const auto toBox = [](const glm::vec2 p, const glm::vec2 lo, const float size) {
                return glm::distance(p, glm::clamp(p, lo, lo + size));
            };
            for (int32_t k = 0; k < 9; ++k) {
                const Course &course = courseOf(tile + glm::ivec2(k % 3 - 1, k / 3 - 1), seed);
                if (k == 4) out.lips = course.lips;
                for (const Lake &lake: course.lakes) {
                    if (toBox(lake.centre, corner, WATER_TILE) < LAKE_REACH * lake.radius) out.lakes.push_back(lake);
                }
                uint32_t number = static_cast<uint32_t>(k) << 16;
                for (const std::vector<ChannelSegment> &channel: course.channels) {
                    ++number;
                    for (ChannelSegment segment: channel) {
                        segment.channel = number;
                        const float half = 0.5f * glm::distance(segment.from, segment.to);
                        if (toBox(0.5f * (segment.from + segment.to), corner, WATER_TILE) < CHANNEL_REACH + half) out.segments.push_back(segment);
                    }
                }
            }
            for (uint32_t i = 0; i < TILE_BINS * TILE_BINS; ++i) {
                const glm::vec2 lo = corner + glm::vec2(i % TILE_BINS, i / TILE_BINS) * WATER_BIN;
                WaterTile::Bin bin = {.firstChannel = static_cast<uint32_t>(out.channelList.size()), .firstLake = static_cast<uint32_t>(out.lakeList.size())};
                for (uint32_t k = 0; k < out.segments.size(); ++k) {
                    const ChannelSegment &segment = out.segments[k];
                    const float half = 0.5f * glm::distance(segment.from, segment.to);
                    if (toBox(0.5f * (segment.from + segment.to), lo, WATER_BIN) < CHANNEL_REACH + half) out.channelList.push_back(k);
                }
                for (uint32_t k = 0; k < out.lakes.size(); ++k) {
                    if (toBox(out.lakes[k].centre, lo, WATER_BIN) < LAKE_REACH * out.lakes[k].radius) out.lakeList.push_back(k);
                }
                bin.channels = static_cast<uint32_t>(out.channelList.size()) - bin.firstChannel;
                bin.lakes = static_cast<uint32_t>(out.lakeList.size()) - bin.firstLake;
                out.bins.push_back(bin);
            }
            return out;
        }
    } // namespace

    const WaterTile &water_tile(const glm::ivec2 tile, const uint32_t seed) {
        static TileCache<WaterTile> cache;
        return cache.get(tile, seed, makeTile);
    }
} // namespace merutilm::biome::calc
