//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>
#include "Animal.hpp"
#include "Herds.hpp"
#include "SettledCells.hpp"

namespace merutilm::biome {

    /**
     * Butterflies and bees where flowers grow, dragonflies over slow water, moths at night, also around the headlamp. Each one
     * goes from place to place of its patch on a path that is known for all times.
     */
    class Insects {
    public:
        static constexpr size_t MAX_INSECTS = 64;

        // m from the camera at which the last of them is gone, by kind: farther away they are smaller than a pixel
        static constexpr float BUTTERFLY_REACH = 20.0f;
        static constexpr float BEE_REACH = 7.0f;
        static constexpr float DRAGONFLY_REACH = 18.0f;
        static constexpr float MOTH_REACH = 8.0f;

        /** What they notice of the world, besides WildlifeSurroundings. */
        struct Notice {
            // where the camera looks
            glm::vec3 forward = {0, 0, 1};

            // 0 .. 1, WeatherCycle::rainAt
            float rain = 0;

            // the headlamp shines, under the open sky
            bool lamp = false;
        };

        /** A place to go to, on the ground or on the water. */
        struct Station {
            glm::dvec3 at;

            // m of rise per m
            glm::vec2 slope;
        };

        /** What lives in one cell. */
        struct Patch {
            glm::ivec2 cell;
            uint32_t dice = 0;
            std::vector<Station> blooms = {};
            std::vector<Station> waters = {};

            // 0 .. 1: how many of the plants flower
            float share = 0;

            // m, of the flowers
            float tall = 0;

            // degrees C
            float temperature = 0;

            // moths live there
            bool leafy = false;
        };

    private:
        // m, edge of a cell and how far from the camera they are known
        static constexpr double EDGE = 14.0;
        static constexpr double REACH = 26.0;

        // tries for a place in each cell
        static constexpr uint32_t TRIES = 8;
        SettledCells<Patch> patches{EDGE, REACH};
        Notice around = {};
        glm::dvec3 camera = {};
        uint32_t seed = 0;
        double time = 0;

        // 0 .. 1, how many are out by day and by night, as the weather lets them
        float day = 0;
        float night = 0;

        // where the moths meet in the light of the lamp, how fast it moves (m/s), and how many of them have come, 0 .. 1
        glm::dvec3 meeting = {};
        glm::vec3 drift = {};
        float gathered = 0;

    public:
        void notice(const Notice &now) { around = now; }

        /** Once per frame. time: s, scene time */
        void update(float dt, double now, uint32_t worldSeed, const WildlifeSurroundings &surroundings);

        /** Appends those that are near enough to be seen, sorted by kind. */
        void addTo(std::vector<Animal> &animals) const;

        /** Forgets all of them, as in another world. */
        void clear() { patches.clear(); }

        /** What lives in a cell. */
        [[nodiscard]] static Patch born(glm::ivec2 cell, uint32_t seed);

        /** One insect of a patch at a time, without the camera that it gives way to. */
        [[nodiscard]] static Animal flightOf(const Patch &patch, AnimalKind kind, uint32_t index, double time);

    private:
        /** Share of the plants of a biome that flower at a place: grass_generate.comp. */
        [[nodiscard]] static float flowerShare(Biome biome, glm::vec2 xz, uint32_t seed);

        /** The k-th place an insect goes to. */
        [[nodiscard]] static glm::dvec3 spotOf(const Patch &patch, AnimalKind kind, uint32_t dice, int32_t k);

        /** Where it is, and in out how it holds itself. */
        [[nodiscard]] static glm::dvec3 pathOf(const Patch &patch, AnimalKind kind, uint32_t dice, double time, Animal *out);

        /** The index-th moth at the lamp. */
        [[nodiscard]] Animal lampMoth(uint32_t index) const;

        /** m from wing to wing, or of the body. */
        [[nodiscard]] static float sizeOf(AnimalKind kind, uint32_t dice, uint32_t pattern);
    };
} // namespace merutilm::biome
