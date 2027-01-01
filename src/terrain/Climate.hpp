//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <algorithm>
#include <array>
#include "BiomeTable.hpp"
#include "Density.hpp"

namespace merutilm::biome {

    struct BiomeSample {
        Biome primary;
        Biome secondary;
        float blend;        // weight of the secondary biome (0 .. 0.5)
        float temperature;  // effective (lapse rate applied), deg C
        float humidity;     // 0 .. 1
    };

    namespace climate {
        inline float temperature_sea(const glm::vec2 xz, const uint32_t seed) { return calc::climate_temperature_sea(xz, seed); }

        inline float humidity(const glm::vec2 xz, const uint32_t seed) { return calc::climate_humidity(xz, seed); }

        /** The biomes of the zones at one point: at least 15 km wide, blended over calc::ZONE_BORDER. */
        struct Zone {
            ZoneBiome first;
            ZoneBiome second;
            float blend;  // weight of the second (0 .. 0.5)
            float swamp;  // share of swampy zones (0 .. 1)
        };

        inline Zone zone_at(const glm::vec2 xz, const uint32_t seed) {
            const calc::ZoneWeights zones = calc::zone_weights(xz, seed);
            std::array<ZoneBiome, 3> biomes = {};
            std::array<float, 3> weights = {zones.weights[0], zones.weights[1], zones.weights[2]};
            for (size_t i = 0; i < 3; ++i) {
                if (weights[i] > 0.0f) biomes[i] = calc::zone_biome(zones.centres[i], seed);
                for (size_t k = 0; k < i; ++k) { // neighbours of one kind are one zone
                    if (weights[i] > 0.0f && weights[k] > 0.0f && biomes[i] == biomes[k]) {
                        weights[k] += weights[i];
                        weights[i] = 0.0f;
                    }
                }
            }
            size_t a = 0;
            for (size_t i = 1; i < 3; ++i) if (weights[i] > weights[a]) a = i;
            size_t b = a == 0 ? 1 : 0;
            for (size_t i = 0; i < 3; ++i) if (i != a && weights[i] > weights[b]) b = i;
            if (weights[b] <= 0.0f) return {biomes[a], biomes[a], 0.0f, biomes[a].swampy ? 1.0f : 0.0f};
            const float blend = weights[b] / (weights[a] + weights[b]);
            return {biomes[a], biomes[b], blend, (biomes[a].swampy ? 1.0f - blend : 0.0f) + (biomes[b].swampy ? blend : 0.0f)};
        }

        /** What the biome of a place depends on besides its ground; hardly changes within 100 m. */
        struct ClimateColumn {
            float temperatureSea;
            float humidity;
            float level;  // height of the land without mountains and hills (m)
            Zone zone;
        };

        inline ClimateColumn climate_column(const glm::vec2 xz, const uint32_t seed) {
            ClimateColumn column;
            column.temperatureSea = calc::climate_temperature_sea(xz, seed, &column.level);
            column.humidity = humidity(xz, seed);
            column.zone = zone_at(xz, seed);
            return column;
        }

        /** Lays another biome with a weight (0 .. 1) over a sample; the stronger of the two shares stays visible. */
        inline void overlay(BiomeSample &s, const Biome biome, const float weight) {
            if (weight >= 0.5f) {
                s.secondary = s.primary;
                s.primary = biome;
                s.blend = 1.0f - weight;
            } else if (weight > s.blend) {
                s.secondary = biome;
                s.blend = weight;
            }
        }

        /**
         * Lays a third biome over a sample that shows two: of the three shares the two largest stay, less the third one, so that
         * nothing jumps where two of them change places.
         */
        inline void overlay_third(BiomeSample &s, const Biome biome, const float weight) {
            if (s.blend <= 0.0f || weight <= 0.0f || biome == s.primary || biome == s.secondary) {
                overlay(s, biome, weight);
                return;
            }
            const float first = (1.0f - weight) * (1.0f - s.blend), second = (1.0f - weight) * s.blend;
            const float least = std::min(weight, second), middle = std::max(std::min(weight, first), second);
            if (weight > second) s.secondary = weight > first ? s.primary : biome;
            if (weight > first) s.primary = biome;
            s.blend = (middle - least) / std::max(std::max(weight, first) + middle - 2.0f * least, 1e-5f);
        }

        // m, the coast has become the open sea there
        inline constexpr float DEEP_WATER = 40.0f;

        /** The kind of the coast: ice shelves, mangroves, coral sand or black sand; they change over about 1 km. */
        inline BiomeSample coast_sample(const ClimateColumn &column) {
            const Zone &zone = column.zone;
            const float t = column.temperatureSea;
            BiomeSample s = {Biome::COAST, Biome::COAST, 0.0f, t, column.humidity};
            const float warm = glm::smoothstep(21.8f, 22.2f, t);
            const float wet = glm::smoothstep(0.59f, 0.61f, column.humidity);
            overlay(s, Biome::MANGROVE, warm * wet);
            overlay(s, Biome::CORAL_COAST, warm * (1.0f - wet));
            overlay(s, Biome::BLACK_BEACH, (zone.first.young ? 1.0f - zone.blend : 0.0f) + (zone.second.young ? zone.blend : 0.0f));
            overlay(s, Biome::ICE_SHELF, glm::smoothstep(-6.8f, -7.2f, t));
            return s;
        }

        /** The kind of the banks of rivers and lakes; secondary: with its share. COAST: nothing special there. */
        inline BiomeSample shore_sample(const ClimateColumn &column, const float temperature) {
            const Zone &zone = column.zone;
            const float hum = column.humidity;
            BiomeSample s = {Biome::COAST, Biome::COAST, 0.0f, temperature, hum};
            overlay(s, Biome::REEDS, glm::smoothstep(4.8f, 5.2f, temperature) * glm::smoothstep(22.2f, 21.8f, temperature) * glm::smoothstep(0.44f, 0.46f, hum));
            overlay(s, Biome::OASIS, glm::smoothstep(20.8f, 21.2f, temperature) * glm::smoothstep(0.19f, 0.17f, hum));
            const auto hot = [](const ZoneBiome &z) { return z.biome == Biome::VOLCANIC; };
            overlay(s, Biome::HOT_SPRINGS, (hot(zone.first) ? 1.0f - zone.blend : 0.0f) + (hot(zone.second) ? zone.blend : 0.0f));
            return s;
        }

        /**
         * height: ground height (m, sea level 0); upY: ground normal y (1 = flat); water: river or lake there.
         * The biome of the zone; in the mountains, 400 - 900 m above the land around them (higher in the zones of volcanoes and
         * rocks), the biome of the climate at that height. The rules (ocean, coasts, banks, alpine, swamp, extreme) follow the
         * ground: the strongest is laid over it.
         */
        inline BiomeSample sample(const ClimateColumn &column, const float height, const float upY, const calc::InlandWater &water = {}) {
            const float tEff = column.temperatureSea - 0.0065f * std::max(height, 0.0f);
            const float hum = column.humidity;
            const Zone &zone = column.zone;
            BiomeSample s = {zone.first.biome, zone.second.biome, zone.blend, tEff, hum};

            const auto rocky = [](const Biome b) { return b == Biome::VOLCANIC || b == Biome::KARST || b == Biome::CANYON; };
            const float raised = 1300.0f * ((rocky(s.primary) ? 1.0f - s.blend : 0.0f) + (rocky(s.secondary) ? s.blend : 0.0f));
            const float mountain = glm::smoothstep(400.0f, 900.0f, height - column.level - raised);
            if (mountain > 0.0f) {
                const BiomePair belt = biome_of(tEff, hum, 0.0f);
                overlay(s, belt.first, mountain);
                if (mountain >= 0.5f && belt.blend > s.blend) {
                    s.secondary = belt.second;
                    s.blend = belt.blend;
                }
            }

            Biome rule = Biome::OCEAN;
            float w = 0;
            const auto consider = [&](const Biome b, const float weight) {
                if (weight > w) {
                    w = weight;
                    rule = b;
                }
            };
            BiomeSample edge = {Biome::COAST, Biome::COAST, 0.0f, tEff, hum};
            if (height < 8.0f) edge = coast_sample(column);

            // corals and beaches end where the light does; beyond that all seas are alike
            overlay(edge, Biome::OCEAN, 1.0f - glm::smoothstep(-DEEP_WATER, -0.5f * DEEP_WATER, height));

            // mangroves reach farther inland than sand
            const float tidal = edge.primary == Biome::MANGROVE ? 4.0f * (1.0f - edge.blend) : 0.0f;
            consider(edge.primary, 1.0f - glm::smoothstep(1.5f + tidal, 3.5f + tidal, height));

            // cliffs, and between the tree line and the lasting snow all slopes of a mountain: scree and bare rock
            const float scree = mountain * (1.0f - glm::smoothstep(1.0f, 4.0f, tEff)) * glm::smoothstep(-12.0f, -8.0f, tEff) * (1.0f - glm::smoothstep(0.90f, 0.96f, upY));
            consider(Biome::ALPINE, std::max(1.0f - glm::smoothstep(0.5f, 0.62f, upY), scree) * glm::smoothstep(15.0f, 30.0f, height));
            const bool peat = (zone.first.swampy ? zone.first : zone.second).biome == Biome::PEAT_BOG;
            consider(peat ? Biome::PEAT_BOG : Biome::SWAMP, calc::swamp_weight(height, zone.swamp) * calc::swamp_flat(upY));

            // in a crater the shore is of the same ash as the ground
            const bool ash = water.kind == calc::InlandWater::CRATER || water.kind == calc::InlandWater::LAVA;
            if (water.weight > 0.15f && !ash && height > 3.0f) {
                const BiomeSample bank = shore_sample(column, tEff);
                const float share = glm::smoothstep(0.15f, 0.5f, water.weight) * (1.0f - glm::smoothstep(8.0f, 14.0f, height - water.level));
                if (bank.primary != Biome::COAST) consider(bank.primary, share * (1.0f - bank.blend));
            }
            consider(Biome::EXTREME, glm::smoothstep(7800.0f, 8200.0f, height));
            overlay_third(s, rule, w);

            // along the coast one kind of beach turns into the other
            if (rule == edge.primary && w >= 0.5f && edge.blend > s.blend) {
                s.secondary = edge.secondary;
                s.blend = edge.blend;
            }
            return s;
        }

        inline BiomeSample sample(const glm::vec2 xz, const float height, const float upY, const uint32_t seed) {
            return sample(climate_column(xz, seed), height, upY);
        }

        /** One of the two biomes of a sample by its share. random: 0 .. 1 */
        inline Biome drawn_biome(const BiomeSample &s, const float random) { return random < s.blend ? s.secondary : s.primary; }

        /**
         * Share of the ground under snow, 0 .. 1, as the shader of the terrain has it on level ground. p: on the ground (world), heat:
         * InlandWater::heat. The same as snowCoverAt in climate.glsl.
         */
        inline float snow_cover(const BiomeSample &there, const glm::vec3 p, const float heat) {
            const auto share = [&there](const Biome biome) {
                if (there.primary == biome) return there.secondary == Biome::ALPINE ? 1.0f : 1.0f - there.blend;
                if (there.secondary != biome) return 0.0f;
                return there.primary == Biome::ALPINE ? 1.0f : there.blend;
            };
            float cover = std::max(1.0f - glm::smoothstep(-11.0f, -6.0f, there.temperature), 0.92f * share(Biome::SNOWY_TAIGA));
            if (cover <= 0.0f) return 0.0f;
            const float volcanic = share(Biome::VOLCANIC), dry = share(Biome::POLAR_DESERT);
            if (volcanic > 0.0f) cover *= 1.0f - volcanic * glm::mix(0.75f, 1.0f, glm::smoothstep(0.35f, 0.65f, calc::gradient_noise({p.x / 26.0f, p.z / 26.0f, 9.8f}, 162u) * 0.5f + 0.5f));
            if (dry > 0.0f) {
                cover *= 1.0f - dry * glm::smoothstep(-0.30f, 0.05f, calc::gradient_noise({p.x / 34.0f, p.z / 34.0f, 8.3f}, 158u) +
                                                                             0.4f * calc::gradient_noise({p.x / 7.0f, p.z / 7.0f, 8.7f}, 159u));
            }
            return cover * (1.0f - 0.6f * glm::smoothstep(4000.0f, 6000.0f, p.y)) * (1.0f - glm::smoothstep(0.10f, 0.45f, heat));
        }

        /**
         * Snow that lies on the trees and the stones of a place, 0 .. 1. The ground shows the material that is ahead of the others, so
         * that a third of snow is hardly seen on it: then these carry hardly any either. up: height of the normal of the ground. The
         * same as snowLoad in climate.glsl.
         */
        inline float snow_load(const BiomeSample &there, const glm::vec3 p, const float up, const float heat) {
            const float cover = snow_cover(there, p, heat), rock = glm::smoothstep(0.35f, 0.55f, 1.0f - up);
            const float ahead = cover * (1.0f - 0.5f * rock) - std::max((1.0f - cover) * (1.0f - rock) * std::max(1.0f - there.blend, there.blend), rock);
            return cover * glm::smoothstep(-0.5f, 0.2f, ahead);
        }

        // deg C, below it rain falls as snow (particles.vert)
        inline constexpr float SNOWFALL = 0.5f;

        /**
         * Temperature and humidity that decide which species grow at a place: mostly those typical of its biome (one of the two
         * of s), so that a whole zone has its trees. Coasts, cliffs: the real climate.
         */
        inline glm::vec2 species_climate(const BiomeSample &s, const Biome biome) {
            constexpr float LOCAL_SHARE = 0.3f;
            constexpr glm::vec2 SWAMP_CLIMATE = {20.0f, 0.95f};
            const glm::vec2 local = {s.temperature, s.humidity};
            if (biome == Biome::SWAMP) return glm::mix(SWAMP_CLIMATE, local, LOCAL_SHARE);
            const auto point = std::ranges::find(CLIMATE_POINTS, biome, &ClimatePoint::biome);
            return point == CLIMATE_POINTS.end() ? local : glm::mix(glm::vec2(point->t, point->h), local, LOCAL_SHARE);
        }
    } // namespace climate
} // namespace merutilm::biome
