//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>
#include "Animal.hpp"
#include "Herds.hpp"
#include "Insects.hpp"
#include "SettledCells.hpp"

namespace merutilm::biome {

    /**
     * Herds, flocks and schools around the camera. Each lives in a cell of a grid of its kind; the seed decides where there is
     * one and what it is like. Birds and fish follow paths that are known for all times, mammals decide what to do next.
     */
    class Wildlife {
    public:
        static constexpr size_t MAX_BIRDS = 420;
        static constexpr size_t MAX_FISH = 240;

        // m, from the camera to a home; farther away by a quarter they are forgotten
        static constexpr float BIRD_REACH = 300.0f;
        static constexpr float FISH_REACH = 75.0f;

    private:
        enum class Species : uint32_t { NONE, SONGBIRD, GOOSE, GULL, EAGLE, REEF_FISH, SEA_FISH };

        struct Group {
            glm::ivec2 cell;
            Species species = Species::NONE;
            uint32_t dice = 0;
            uint32_t count = 0;

            // birds: the middle of their loops, fish: of their pool
            glm::dvec3 home = {};

            // 0 .. 1, birds that have left for the night or from the storm
            float gone = 0;
        };
        Herds herds = {};
        SettledCells<Group> flocks{95.0, BIRD_REACH};
        SettledCells<Group> schools{34.0, FISH_REACH};
        Insects insects = {};
        std::vector<Animal> animals = {};
        uint32_t seed = 0;

    public:
        /** Once per frame. time: s, scene time. */
        void update(float dt, double time, uint32_t worldSeed, const WildlifeSurroundings &around);

        /** Once per frame before update: what only the insects need to know. */
        void notice(const Insects::Notice &now) { insects.notice(now); }

        /** Sorted by kind in the order of AnimalKind. */
        [[nodiscard]] const std::vector<Animal> &getAnimals() const { return animals; }

        /** The mammals. */
        [[nodiscard]] const Herds &getHerds() const { return herds; }

    private:
        /** The flock of a cell; Species::NONE when nothing lives there. */
        [[nodiscard]] static Group bornFlock(glm::ivec2 cell, uint32_t seed);

        /** The school of a cell. */
        [[nodiscard]] static Group bornSchool(glm::ivec2 cell, uint32_t seed);

        void addBirds(Group &group, float dt, double time, const WildlifeSurroundings &around);

        void addFish(const Group &group, double time, const WildlifeSurroundings &around);

        /** Middle of a flock at a time, relative to its home. */
        static glm::dvec3 flockAt(const Group &group, double time);

        /** Place of one bird of the flock at a time, relative to the home. */
        static glm::dvec3 birdAt(const Group &group, uint32_t index, double time);

        /** Place of one fish of the school at a time, relative to its home. */
        static glm::dvec3 fishAt(const Group &group, uint32_t index, double time);
    };
} // namespace merutilm::biome
