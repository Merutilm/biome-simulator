//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// The world is computed twice: in C++ (src/terrain) and in the shaders (shaders/include). This compares both at the places
// where they are most involved, on the GPU without a window.
//
//   BiomeSimMirrorTests                 all places of all seeds
//   BiomeSimMirrorTests <seed> <x> <z>  one place

#include <array>
#include <atomic>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <span>
#include <string>
#include <thread>
#include "HeadlessCompute.hpp"
#include "terrain/CaveBiome.hpp"
#include "terrain/Passages.hpp"
#include "terrain/Puddles.hpp"
#include "terrain/RegionSearch.hpp"
#include "terrain/TerrainLayout.hpp"
#include "terrain/WaterNet.hpp"

namespace {
    using namespace merutilm::biome;

    // ctest: skipped
    constexpr uint32_t NO_GPU = 77;

    // tiles along a side of the water net around a place, and m below the ground for the biome of the caves
    constexpr int32_t NET_SIDE = 3;
    constexpr float CAVE_DEPTH = 120.0f;

    constexpr uint32_t EVERY_BIOME_SEED = 1337;

    // columns along a side of the square around a place
    constexpr uint32_t COLUMN_SIDE = 40;
    constexpr uint32_t COLUMNS = COLUMN_SIDE * COLUMN_SIDE;

    struct Place {
        std::string name;
        uint32_t seed = 0;
        glm::vec3 at = {};

        // m between two columns
        float spacing = 47.0f;

        // its chunks, too, not only the columns
        bool chunks = true;
    };

    /** ColumnValues in terrain_columns.comp. */
    struct ColumnValues {
        float height = 0;
        float mountain = 0;
        float swamp = 0;
        float calm = 0;
        float mantleCeiling = 0;
        float waterLevel = 0;
        float waterWeight = 0;
        float waterReach = 0;
        float cliffLow = 0;
        float cliffRise = 0;
        float cliffDistance = 0;
        float mouthOpen = 0;
        float temperatureSea = 0;
        float humidity = 0;
        float zoneLevel = 0;
        float blend = 0;
        uint32_t primary = 0;
        uint32_t secondary = 0;
        uint32_t waterKind = 0;
        float flowX = 0;
        float flowZ = 0;
        float waterHeat = 0;
        float puddle = 0;
        float passage = 0;
        float floodRise = 0;
        float floodSpread = 0;
        float floodMud = 0;
        float floodDepth = 0;
        float floodCover = 0;
        std::array<float, static_cast<size_t>(CaveBiome::COUNT)> caves = {};
    };
    static_assert(sizeof(ColumnValues) == 38 * sizeof(float));

    struct ColumnPush {
        uint32_t seed;
        uint32_t count;
        float caveDepth;
    };

    /** An invented place: RuleInput in biome_rules.comp. */
    struct RuleInput {
        float height;
        float upY;
        float temperatureSea;
        float humidity;
        float zoneBlend;
        float zoneLevel;
        float waterWeight;
        float waterLevel;
        float geology;

        // zoneCode
        uint32_t first;
        uint32_t second;
    };

    /** RuleOutput in biome_rules.comp. */
    struct RuleOutput {
        uint32_t primary = 0;
        uint32_t secondary = 0;
        float blend = 0;

        // zoneCode
        uint32_t zone = 0;
    };

    /** As in biome_table.glsl: biome, + ZONE_YOUNG, + ZONE_SWAMPY. */
    uint32_t zoneCode(const climate::ZoneBiome &zone) {
        return static_cast<uint32_t>(zone.biome) + (zone.young ? 64u : 0u) + (zone.swampy ? 128u : 0u);
    }

    /** The differences of one value over all places. */
    struct Difference {
        // of the values of one place: that many may still fall on the other side of a jump
        static constexpr double BEYOND_SHARE = 0.001;
        static constexpr double BEYOND_COUNT = 4;
        float tolerance = 0;
        uint64_t compared = 0;
        uint64_t beyond = 0;

        // of the place that is being compared
        uint64_t comparedHere = 0;
        uint64_t beyondHere = 0;
        float largest = 0;
        std::string where = {};

        // where the largest difference is, one line for every place with too many of them
        std::vector<std::string> failed = {};

        void add(const float cpu, const float gpu, const Place &place, const glm::vec3 p, const float allowed) {
            const float difference = std::abs(cpu - gpu);
            tolerance = std::max(tolerance, allowed);
            ++comparedHere;

            // also true for a NaN
            if (!(difference <= allowed)) ++beyondHere;
            if (!(difference <= largest)) {
                largest = difference;
                char text[200];
                std::snprintf(text, sizeof(text), "%s, seed %u (%.1f, %.1f, %.1f): C++ %.5g, shader %.5g", place.name.c_str(), place.seed, p.x, p.y, p.z, cpu, gpu);
                where = text;
            }
        }

        /** Judges the place whose values were added since the last call. */
        void finishPlace() {
            if (static_cast<double>(beyondHere) > std::max(BEYOND_COUNT, BEYOND_SHARE * static_cast<double>(comparedHere))) {
                failed.push_back(std::to_string(beyondHere) + " of " + std::to_string(comparedHere) + ", most " + where);
            }
            compared += comparedHere;
            beyond += beyondHere;
            comparedHere = beyondHere = 0;
            largest = 0;
        }
    };

    std::map<std::string, Difference> differences;

    /**
     * Points next to xz. Where a value jumps (the edge of a cliff, of a cave mouth), rounding decides on which side a point falls:
     * the shader is right there if its value lies between those the C++ side has within some centimetres.
     */
    std::array<glm::vec2, 8> neighbours(const glm::vec2 xz) {
        const float reach = 0.03f + 4.0f * std::max(std::abs(xz.x), std::abs(xz.y)) * std::numeric_limits<float>::epsilon();
        std::array<glm::vec2, 8> around;
        for (uint32_t i = 0; i < 8; ++i) around[i] = xz + reach * glm::vec2(std::cos(0.785398f * i), std::sin(0.785398f * i));
        return around;
    }

    /** How far value lies outside of the range of these. */
    float outside(const float value, const std::span<const float> range) {
        const auto [low, high] = std::ranges::minmax(range);
        return std::max({low - value, value - high, 0.0f});
    }

    /** Calls work(i) for 0 .. count - 1 on all processors. */
    void inParallel(const uint32_t count, const auto &work) {
        std::atomic<uint32_t> next = 0;
        std::vector<std::jthread> threads;
        for (uint32_t t = 0; t < std::max(std::thread::hardware_concurrency(), 1u); ++t) {
            threads.emplace_back([&] {
                for (uint32_t i = next++; i < count; i = next++) work(i);
            });
        }
    }

    ColumnValues columnValues(const glm::vec2 xz, const uint32_t seed) {
        const calc::TerrainColumn column = calc::terrain_column(xz, seed);
        const climate::ClimateColumn weather = climate::climate_column(xz, seed);
        const BiomeSample biome = climate::sample(weather, column.height, 1.0f, column.water);
        const CaveSurroundings above = climate::cave_surroundings(weather, column.height);
        const Passage passage = calc::passage_at(column, column.height - CAVE_DEPTH, seed);
        const calc::FloodGround flood = calc::flood_ground(column, seed);

        // as flood.comp takes it: no depth where the water hardly rises
        const float flooded = glm::mix(-calc::FLOOD_SINK, std::max(calc::flood_depth(flood, column.height, 0.6f), -calc::FLOOD_SINK), calc::flood_begun(flood, 0.6f));
        return {.height = column.height,
                .mountain = column.mountain,
                .swamp = column.swamp,
                .calm = column.calm,
                .mantleCeiling = column.mantleCeiling,
                .waterLevel = column.water.level,
                .waterWeight = column.water.weight,
                .waterReach = column.water.reach,
                .cliffLow = column.cliff.low,
                .cliffRise = column.cliff.rise,
                .cliffDistance = column.cliff.line.distance,
                .mouthOpen = column.mouth.open,
                .temperatureSea = weather.temperatureSea,
                .humidity = weather.humidity,
                .zoneLevel = weather.level,
                .blend = biome.blend,
                .primary = static_cast<uint32_t>(biome.primary),
                .secondary = static_cast<uint32_t>(biome.secondary),
                .waterKind = column.water.kind,
                .flowX = column.water.flow.x,
                .flowZ = column.water.flow.y,
                .waterHeat = column.water.heat,
                .puddle = calc::rain_puddle({xz.x, 0.0f, xz.y}, 1.0f, 1.0f),
                .passage = passage.kind == Passage::Kind::OPEN      ? passage.ground - (column.height - CAVE_DEPTH)
                           : passage.kind == Passage::Kind::OUTSIDE ? 2000.0f
                                                                    : 1000.0f,
                .floodRise = flood.rise,
                .floodSpread = flood.spread,
                .floodMud = flood.mud,
                .floodDepth = flooded,
                .floodCover = calc::flood_cover(flood, flooded, 0.6f),
                .caves = climate::cave_shares({xz.x, column.height - CAVE_DEPTH, xz.y}, CAVE_DEPTH, above, seed).shares};
    }

    /** Largest difference of the share of a biome: which one comes first is arbitrary where both have a half. */
    template<typename Values>
    float biomeDifference(const Values &a, const Values &b) {
        const auto share = [](const Values &v, const uint32_t biome) {
            return (v.primary == biome ? 1.0f - v.blend : 0.0f) + (v.secondary == biome ? v.blend : 0.0f);
        };
        float largest = 0;
        for (const uint32_t biome: {a.primary, a.secondary, b.primary, b.secondary}) {
            largest = std::max(largest, std::abs(share(a, biome) - share(b, biome)));
        }
        return largest;
    }

    float caveDifference(const ColumnValues &a, const ColumnValues &b) {
        float largest = 0;
        for (size_t i = 0; i < a.caves.size(); ++i) largest = std::max(largest, std::abs(a.caves[i] - b.caves[i]));
        return largest;
    }

    void compareColumns(const Place &place, const glm::vec2 xz, const ColumnValues &cpu, const ColumnValues &gpu) {
        const glm::vec3 p = {xz.x, cpu.height, xz.y};
        std::vector<ColumnValues> around;
        const auto lookAround = [&] {
            if (!around.empty()) return;
            for (const glm::vec2 q: neighbours(xz)) around.push_back(columnValues(q, place.seed));
        };
        const auto add = [&](const char *name, const float ColumnValues::*value, const float allowed) {
            float a = cpu.*value;
            const float b = gpu.*value;
            if (!(std::abs(a - b) <= allowed)) {
                lookAround();
                std::vector range = {a};
                for (const ColumnValues &c: around) range.push_back(c.*value);
                if (outside(b, range) <= allowed) a = b;
            }
            differences[name].add(a, b, place, p, allowed);
        };

        // for shares: the smallest difference to any of the points
        const auto addShare = [&](const char *name, const auto &difference, const float allowed) {
            float smallest = difference(cpu, gpu);
            if (!(smallest <= allowed)) {
                lookAround();
                for (const ColumnValues &c: around) smallest = std::min(smallest, difference(c, gpu));
            }
            differences[name].add(0.0f, smallest, place, p, allowed);
        };
        add("height (m)", &ColumnValues::height, 0.1f);
        add("mountain", &ColumnValues::mountain, 0.01f);
        add("swamp", &ColumnValues::swamp, 0.01f);
        add("calm", &ColumnValues::calm, 0.01f);
        add("mantle ceiling (m)", &ColumnValues::mantleCeiling, 0.1f);
        add("water weight", &ColumnValues::waterWeight, 0.01f);
        add("water reach", &ColumnValues::waterReach, 0.01f);
        add("heat of the lava", &ColumnValues::waterHeat, 0.01f);

        // far from the origin one rounding of a coordinate moves the steep edge of a puddle
        add("puddle", &ColumnValues::puddle, 0.3f);

        // a wall that just touches the line may be missed on one side
        add("ground of the passages (m)", &ColumnValues::passage, 0.5f);
        if (std::min(cpu.waterWeight, gpu.waterWeight) > 0.01f) {
            add("water level (m)", &ColumnValues::waterLevel, 0.1f);
            add("flow (m/s)", &ColumnValues::flowX, 0.05f);
            add("flow, z (m/s)", &ColumnValues::flowZ, 0.05f);
            differences["water kind"].add(static_cast<float>(cpu.waterKind), static_cast<float>(gpu.waterKind), place, p, 0.0f);
        }
        add("rise of a flood (m)", &ColumnValues::floodRise, 0.02f);
        add("reach of a flood", &ColumnValues::floodSpread, 0.02f);
        add("mud of a flood", &ColumnValues::floodMud, 0.02f);
        add("depth of a flood (m)", &ColumnValues::floodDepth, 0.1f);
        add("cover of a flood", &ColumnValues::floodCover, 0.1f);
        add("cliff rise (m)", &ColumnValues::cliffRise, 0.1f);
        if (std::min(cpu.cliffRise, gpu.cliffRise) > 0.1f && std::abs(cpu.cliffDistance) < calc::CLIFF_REACH) {
            add("cliff foot (m)", &ColumnValues::cliffLow, 0.1f);
            add("cliff distance (m)", &ColumnValues::cliffDistance, 0.1f);
        }
        add("cave mouth", &ColumnValues::mouthOpen, 0.01f);
        add("temperature (deg C)", &ColumnValues::temperatureSea, 0.01f);
        add("humidity", &ColumnValues::humidity, 0.001f);
        add("level of the land (m)", &ColumnValues::zoneLevel, 0.1f);
        addShare("share of a biome", biomeDifference<ColumnValues>, 0.01f);
        addShare("share of a cave biome", caveDifference, 0.01f);
    }

    /** Places of every climate at every height, most of them near the sea and the banks, where most of the rules are. */
    std::vector<RuleInput> inventPlaces(const size_t count) {
        std::mt19937 random(7);
        const auto between = [&random](const float low, const float high) { return std::uniform_real_distribution(low, high)(random); };
        std::vector<RuleInput> places;
        while (places.size() < count) {
            const float temperature = between(-25.0f, 32.0f), humidity = between(0.0f, 1.0f), geology = between(-1.0f, 1.0f);

            // the kind of a zone follows from its climate; its neighbour has nearly the same
            const float level = between(0.0f, 1.0f) < 0.5f ? between(-200.0f, 120.0f) : between(120.0f, 6000.0f);
            const climate::ZoneBiome first = climate::zone_biome_of(temperature, level, humidity, geology);
            const climate::ZoneBiome second = climate::zone_biome_of(temperature + between(-4.0f, 4.0f), level, humidity + between(-0.1f, 0.1f), between(-1.0f, 1.0f));
            const float height = between(0.0f, 1.0f) < 0.6f ? between(-5.0f, 30.0f) : level + between(-50.0f, 3500.0f);
            const bool wet = between(0.0f, 1.0f) < 0.4f, whole = first == second;
            places.push_back({.height = height,
                              .upY = between(0.4f, 1.0f),
                              .temperatureSea = temperature,
                              .humidity = humidity,
                              .zoneBlend = whole ? 0.0f : between(0.0f, 0.5f),
                              .zoneLevel = level,
                              .waterWeight = wet ? between(0.0f, 1.0f) : 0.0f,
                              .waterLevel = height - between(-2.0f, 16.0f),
                              .geology = geology,
                              .first = zoneCode(first),
                              .second = zoneCode(second)});
        }
        return places;
    }

    /** Runs both sides for a place. */
    class Comparison {
        static constexpr uint32_t RULE_PLACES = 1 << 17;
        static constexpr std::array<uint32_t, 2> DENSITY_BINDINGS = {0, 1};
        static constexpr std::array<uint32_t, 3> COLUMN_BINDINGS = {0, 1, 2};
        HeadlessCompute gpu = {};
        HeadlessCompute::Pipeline densityPass;
        HeadlessCompute::Pipeline columnPass;
        HeadlessCompute::Pipeline rulePass;
        HeadlessCompute::Buffer net;
        HeadlessCompute::Buffer scratch;
        HeadlessCompute::Buffer places;
        HeadlessCompute::Buffer columns;
        HeadlessCompute::Buffer ruleInputs;
        HeadlessCompute::Buffer ruleOutputs;

    public:
        explicit Comparison(const std::filesystem::path &shaders) :
            densityPass(gpu.createPipeline(shaders / "chunk_density.comp.spv", DENSITY_BINDINGS, sizeof(ChunkPassParams))),
            columnPass(gpu.createPipeline(shaders / "terrain_columns.comp.spv", COLUMN_BINDINGS, sizeof(ColumnPush))),
            rulePass(gpu.createPipeline(shaders / "biome_rules.comp.spv", DENSITY_BINDINGS, sizeof(uint32_t))),
            net(gpu.createBuffer(16 << 20)), scratch(gpu.createBuffer(sizeof(float) * chunkScratchCount())),
            places(gpu.createBuffer(sizeof(glm::vec2) * COLUMNS)), columns(gpu.createBuffer(sizeof(ColumnValues) * COLUMNS)),
            ruleInputs(gpu.createBuffer(sizeof(RuleInput) * RULE_PLACES)), ruleOutputs(gpu.createBuffer(sizeof(RuleOutput) * RULE_PLACES)) {}

        /** The rules of the biomes alone. */
        void compareRules() {
            const std::vector<RuleInput> inputs = inventPlaces(RULE_PLACES);
            std::memcpy(ruleInputs.mapped, inputs.data(), ruleInputs.size);
            gpu.run(rulePass, DENSITY_BINDINGS, std::array{ruleInputs, ruleOutputs}, &RULE_PLACES, sizeof(RULE_PLACES), {RULE_PLACES / 64, 1, 1});
            const auto *result = static_cast<const RuleOutput *>(ruleOutputs.mapped);
            const auto zoneOf = [](const uint32_t code) {
                return climate::ZoneBiome{.biome = static_cast<Biome>(code % 64u), .swampy = (code & 128u) != 0, .young = (code & 64u) != 0};
            };
            for (uint32_t i = 0; i < RULE_PLACES; ++i) {
                const RuleInput &r = inputs[i];
                const climate::ZoneBiome first = zoneOf(r.first), second = zoneOf(r.second);
                const climate::ClimateColumn column = {.temperatureSea = r.temperatureSea,
                                                       .humidity = r.humidity,
                                                       .level = r.zoneLevel,
                                                       .zone = {.first = first,
                                                                .second = second,
                                                                .blend = r.zoneBlend,
                                                                .swamp = (first.swampy ? 1.0f - r.zoneBlend : 0.0f) + (second.swampy ? r.zoneBlend : 0.0f)}};
                const calc::InlandWater water = {.level = r.waterLevel,
                                                 .weight = r.waterWeight,
                                                 .kind = r.waterWeight > 0.0f ? calc::InlandWater::LAKE : calc::InlandWater::NONE,
                                                 .reach = r.waterWeight};
                const BiomeSample s = climate::sample(column, r.height, r.upY, water);
                const RuleOutput cpu = {.primary = static_cast<uint32_t>(s.primary),
                                        .secondary = static_cast<uint32_t>(s.secondary),
                                        .blend = s.blend,
                                        .zone = zoneCode(climate::zone_biome_of(r.temperatureSea, r.zoneLevel, r.humidity, r.geology))};

                // temperature and humidity in place of the coordinates
                const Place place = {.name = std::string("biome ") + BIOME_NAMES[cpu.primary] + " or " + BIOME_NAMES[result[i].primary % BIOME_NAMES.size()]};
                const glm::vec3 p = {r.temperatureSea, r.height, r.humidity};
                differences["rules of the biomes"].add(0.0f, biomeDifference(cpu, result[i]), place, p, 0.01f);
                differences["rules of the zones"].add(static_cast<float>(cpu.zone), static_cast<float>(result[i].zone), place, p, 0.0f);
            }
            for (auto &[name, difference]: differences) difference.finishPlace();
        }

        void compare(const Place &place) {
            const glm::vec2 xz = {place.at.x, place.at.z};
            const WaterNet water = WaterNet::assemble(glm::ivec2(glm::floor(xz / calc::WATER_TILE)), place.seed, NET_SIDE);
            const size_t bytes = water.words.size() * sizeof(glm::uvec4);
            if (bytes > net.size) throw std::runtime_error("the water net does not fit into its buffer");
            std::memcpy(net.mapped, water.words.data(), bytes);
            compareSquare(place);
            if (place.chunks) compareChunks(place);
            for (auto &[name, difference]: differences) difference.finishPlace();
        }

    private:
        void compareChunks(const Place &place) {
            const glm::vec2 xz = {place.at.x, place.at.z};

            // the ground, what is below it, the coarse levels, and where the place itself is (a cave, the top of a wall)
            const float ground = calc::terrain_column(xz, place.seed).height;
            std::vector<glm::ivec4> chunks;
            const auto addChunk = [&](const float y, const int32_t level) {
                const glm::ivec4 chunk = {glm::ivec3(glm::floor(glm::vec3(xz.x, y, xz.y) / static_cast<float>(chunkSize(level)))), level};
                if (std::ranges::find(chunks, chunk) == chunks.end()) chunks.push_back(chunk);
            };
            addChunk(ground, 0);
            addChunk(place.at.y, 0);
            addChunk(ground - 150.0f, 0);
            addChunk(ground, 2);
            addChunk(ground, 4);
            for (const glm::ivec4 &chunk: chunks) compareChunk(place, glm::ivec3(chunk), chunk.w);
        }

        void compareSquare(const Place &place) {
            std::vector<glm::vec2> points(COLUMNS);
            for (uint32_t i = 0; i < static_cast<uint32_t>(COLUMNS); ++i) {
                const glm::vec2 cell = glm::vec2(i % COLUMN_SIDE, i / COLUMN_SIDE) - 0.5f * static_cast<float>(COLUMN_SIDE - 1);
                points[i] = glm::vec2(place.at.x, place.at.z) + cell * place.spacing;
            }
            std::memcpy(places.mapped, points.data(), places.size);
            const ColumnPush push = {place.seed, COLUMNS, CAVE_DEPTH};
            gpu.run(columnPass, COLUMN_BINDINGS, std::array{places, net, columns}, &push, sizeof(push), {(COLUMNS + 15) / 16, 1, 1});
            std::vector<ColumnValues> cpu(COLUMNS);
            inParallel(COLUMN_SIDE, [&](const uint32_t row) {
                for (uint32_t i = row * COLUMN_SIDE; i < (row + 1) * COLUMN_SIDE; ++i) cpu[i] = columnValues(points[i], place.seed);
            });
            const auto *result = static_cast<const ColumnValues *>(columns.mapped);
            for (uint32_t i = 0; i < COLUMNS; ++i) compareColumns(place, points[i], cpu[i], result[i]);
        }

        void compareChunk(const Place &place, const glm::ivec3 coord, const int32_t level) {
            constexpr int32_t S = Constants::CHUNK_SAMPLES;
            const float voxel = voxelSize(level);
            const glm::vec3 origin = glm::vec3(glm::dvec3(coord) * chunkSize(level));
            const ChunkPassParams params = {.origin = glm::vec4(origin, voxel),
                                            .a = {place.seed, 0, 0, static_cast<uint32_t>(DensityMode::LATTICE)},
                                            .b = {0, 0, Constants::NO_TRANSITION, 0},
                                            .hole = glm::vec4(0.0f),
                                            .c = {}};

            // chunk_density.comp: 4 x 16 x 4 samples per group
            gpu.run(densityPass, DENSITY_BINDINGS, std::array{scratch, net}, &params, sizeof(params), {(S + 3) / 4, (S + 15) / 16, (S + 3) / 4});
            std::vector<float> cpu(chunkSampleCount());
            const auto point = [&](const int32_t x, const int32_t y, const int32_t z) { return origin + (glm::vec3(x, y, z) - 1.0f) * voxel; };
            inParallel(S * S, [&](const uint32_t i) {
                const int32_t x = i % S, z = i / S;
                const glm::vec3 foot = point(x, 0, z);
                const calc::TerrainColumn column = calc::terrain_column({foot.x, foot.z}, place.seed);
                for (int32_t y = 0; y < S; ++y) cpu[x + S * (y + S * z)] = calc::terrain_density(column, point(x, y, z).y, place.seed, voxel);
            });
            const auto *result = static_cast<const float *>(scratch.mapped);
            Difference &density = differences["density"];
            Difference &surface = differences["rock on one side, air on the other"];
            std::mutex adding;
            inParallel(S * S, [&](const uint32_t i) {
                const int32_t x = i % S, z = i / S;
                std::vector<calc::TerrainColumn> around;
                for (int32_t y = 0; y < S; ++y) {
                    const size_t sample = x + S * (y + S * z);
                    const float b = result[sample];
                    const glm::vec3 p = point(x, y, z);
                    float a = cpu[sample];
                    const float allowed = 1e-2f + 1e-4f * std::abs(a);
                    float apart = 0;
                    const bool suspicious = !(std::abs(a - b) <= allowed) || ((a > 0.0f) != (b > 0.0f) && std::abs(a) > 1e-3f);
                    if (suspicious) {
                        if (around.empty()) {
                            for (const glm::vec2 q: neighbours({p.x, p.z})) around.push_back(calc::terrain_column(q, place.seed));
                        }
                        std::vector range = {a};
                        for (const calc::TerrainColumn &c: around) range.push_back(calc::terrain_density(c, p.y, place.seed, voxel));
                        if (outside(b, range) <= allowed) a = b;
                        if ((a > 0.0f) != (b > 0.0f) && std::abs(a) > 1e-3f) apart = std::abs(a - b);
                    }
                    const std::scoped_lock lock(adding);
                    density.add(a, b, place, p, allowed);
                    surface.add(0.0f, apart, place, p, 0.0f);
                }
            });
        }
    };

    /** The involved places around a point of a world, and some squares anywhere. */
    std::vector<Place> placesOf(const uint32_t seed) {
        using Search = std::function<std::optional<glm::vec3>()>;
        constexpr glm::vec2 HERE = {};
        constexpr float EYE = 1.8f;

        // what one looks at from there is what was searched for
        const auto seen = [](const std::optional<SpawnPoint> &s) { return s ? std::optional(glm::vec3(s->lookAt)) : std::nullopt; };
        const auto stood = [](const std::optional<SpawnPoint> &s) { return s ? std::optional(glm::vec3(s->eye)) : std::nullopt; };
        std::vector<std::pair<std::string, Search>> searches = {
                {"waterfall", [=] { return seen(findWaterfall(seed, HERE, EYE)); }},
                {"river", [=] { return stood(findWaterSpot(seed, HERE, calc::InlandWater::RIVER, EYE, 100.0f)); }},
                {"lake", [=] { return stood(findWaterSpot(seed, HERE, calc::InlandWater::LAKE, EYE, 100.0f)); }},
                {"volcano", [=] { return seen(findCrater(seed, HERE, true, EYE)); }},
                {"crater lake", [=] { return seen(findCrater(seed, HERE, false, EYE)); }},
                {"valley", [=] { return seen(findValley(seed, HERE, EYE)); }},
                {"rock wall", [=] { return seen(findRockWall(seed, HERE, EYE)); }},
                {"cave mouth", [=] { return seen(findCaveMouth(seed, HERE, EYE)); }},
                {"cenote", [=] { return seen(findCenote(seed, HERE)); }},
                {"peak", [=] { return stood(findHighestPeak(seed, HERE, EYE)); }},
                {"sea", [=]() -> std::optional<glm::vec3> {
                     const auto xz = findSea(seed, HERE, 20.0f);
                     return xz ? std::optional(glm::vec3(xz->x, 0.0f, xz->y)) : std::nullopt;
                 }}};
        for (const CaveBiome biome: {CaveBiome::DRIPSTONE, CaveBiome::HALL, CaveBiome::BASALT}) {
            searches.emplace_back(CAVE_BIOME_NAMES[static_cast<size_t>(biome)], [=] { return stood(findCaveBiomeSpot(seed, HERE, biome, EYE)); });
        }
        const size_t involved = searches.size();

        // every biome once: the others differ in the numbers only
        if (seed == EVERY_BIOME_SEED) {
            for (size_t i = 0; i < BIOME_NAMES.size(); ++i) {
                searches.emplace_back(BIOME_NAMES[i], [=] { return stood(findBiomeSpot(seed, HERE, static_cast<Biome>(i), EYE)); });
            }
        }
        std::vector<std::optional<glm::vec3>> found(searches.size());
        inParallel(static_cast<uint32_t>(searches.size()), [&](const uint32_t i) { found[i] = searches[i].second(); });
        std::vector<Place> places;
        for (size_t i = 0; i < searches.size(); ++i) {
            if (found[i]) places.push_back({.name = searches[i].first, .seed = seed, .at = *found[i], .chunks = i < involved});
            else std::printf("       seed %u: no %s\n", seed, searches[i].first.c_str());
        }

        // spread over a tile of the water net, far from the origin, too
        std::mt19937 random(seed);
        std::uniform_real_distribution<float> anywhere(-300000.0f, 300000.0f);
        for (uint32_t i = 0; i < 8; ++i) {
            const float x = anywhere(random), z = anywhere(random);
            places.push_back({"anywhere", seed, {x, 0.0f, z}, 590.0f});
        }
        return places;
    }

    int32_t report() {
        uint32_t failures = 0;
        for (const auto &[name, difference]: differences) {
            const bool ok = difference.failed.empty();
            failures += ok ? 0 : 1;
            std::printf("[%s] %s: %" PRIu64 " of %" PRIu64 " differ by more than %.3g\n", ok ? "PASS" : "FAIL", name.c_str(),
                        static_cast<uint64_t>(difference.beyond), static_cast<uint64_t>(difference.compared), difference.tolerance);
            for (const std::string &line: difference.failed) std::printf("       %s\n", line.c_str());
        }
        std::printf("%u failed\n", failures);
        return failures == 0 ? 0 : 1;
    }
} // namespace

#include "grass_mirror.hpp"

#include "sky_mirror.hpp"
#include "shore_mirror.hpp"

#include "life_mirror.hpp"

int main(const int32_t argc, const char *const *argv) {
    std::unique_ptr<Comparison> comparison;
    try {
        comparison = std::make_unique<Comparison>(std::filesystem::path(argv[0]).parent_path().parent_path() / "shaders" / "out");
    } catch (const std::exception &e) {
        std::printf("no comparison: %s\n", e.what());
        return NO_GPU;
    }
    std::vector<Place> places;
    if (argc > 3) {
        const auto seed = static_cast<uint32_t>(std::strtoul(argv[1], nullptr, 10));
        const glm::vec2 xz = {std::strtof(argv[2], nullptr), std::strtof(argv[3], nullptr)};
        places.push_back({"the place", seed, {xz.x, calc::terrain_column(xz, seed).height, xz.y}});
    } else {
        for (const uint32_t seed: {EVERY_BIOME_SEED, 3806370u, 42u}) {
            const std::vector<Place> more = placesOf(seed);
            places.insert(places.end(), more.begin(), more.end());
        }

        // a pit under a river, one under a lake, and the meeting of two rivers whose water once hung in the air
        places.push_back({"pit under a river", 1337, {-56904.0f, 0.0f, -69379.0f}});
        places.push_back({"pit under a lake", 3806370, {33173.0f, 0.0f, -60150.0f}});
        places.push_back({"meeting of rivers", 1337, {162578.0f, 0.0f, -276936.0f}});
    }

    // the tiles of the water nets, which stay in memory, all at once: they take most of the time
    std::set<std::tuple<uint32_t, int32_t, int32_t>> tiles;
    for (const Place &place: places) {
        const glm::ivec2 centre = glm::ivec2(glm::floor(glm::vec2(place.at.x, place.at.z) / calc::WATER_TILE));
        for (int32_t k = 0; k < NET_SIDE * NET_SIDE; ++k) tiles.emplace(place.seed, centre.x + k % NET_SIDE - NET_SIDE / 2, centre.y + k / NET_SIDE - NET_SIDE / 2);
    }
    const std::vector<std::tuple<uint32_t, int32_t, int32_t>> all(tiles.begin(), tiles.end());
    inParallel(static_cast<uint32_t>(all.size()), [&](const uint32_t i) { calc::water_tile({std::get<1>(all[i]), std::get<2>(all[i])}, std::get<0>(all[i])); });
    comparison->compareRules();

    compareGrass(std::filesystem::path(argv[0]).parent_path().parent_path() / "shaders" / "out");

    const std::filesystem::path shaders = std::filesystem::path(argv[0]).parent_path().parent_path() / "shaders" / "out";
    compareWind(shaders);
    compareBreakers(shaders);
    compareSandMemory(shaders);
    compareSnowLoad(shaders);
    checkShootingStars(shaders);

    for (const uint32_t seed: {EVERY_BIOME_SEED, 3806370u, 42u}) compareTrails(std::filesystem::path(argv[0]).parent_path().parent_path() / "shaders" / "out", seed);

    for (const Place &place: places) comparison->compare(place);
    std::printf("%zu places\n", places.size());
    return report();
}
