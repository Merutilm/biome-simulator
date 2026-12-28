//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <array>
#include <cstdint>
#include <future>
#include <glm/glm.hpp>
#include <optional>
#include <random>
#include <vector>

namespace merutilm::biome {

    enum class AnimalKind : uint32_t { DEER, BIRD, FISH };

    enum class BirdCall : uint32_t { NONE, SONG, HONK, GULL, EAGLE };

    /** One animal as it is drawn. */
    struct Animal {
        // deer: between the hooves on the ground; birds and fish: their middle
        glm::dvec3 at = {};

        // m/s
        glm::vec3 velocity = {};

        // rad; yaw: direction of the head as FlyCamera::yaw, pitch: up, roll: to the right
        float yaw = 0;
        float pitch = 0;
        float roll = 0;

        // cycles of the gait, the wings or the tail
        float phase = 0;

        // 0 .. 1: standing .. running, gliding .. flapping, drifting .. swimming
        float effort = 0;

        // 0 .. 1: head up .. at the ground
        float head = 0;
        float scale = 1;
        glm::vec3 colour = {};

        // with antlers
        bool stag = false;
        AnimalKind kind = AnimalKind::DEER;
        BirdCall call = BirdCall::NONE;
    };

    /** What the animals notice of the world around the camera. */
    struct WildlifeSurroundings {
        glm::dvec3 camera = {};

        // m/s, of whoever walks there
        float speed = 0;

        // height of the sun, -1 .. 1
        float sun = 1;

        // WeatherCycle::getLevel
        float storm = 0;
    };

    /**
     * Herds, flocks and schools around the camera. Each lives in a cell of a grid of its kind; the seed decides where there is
     * one and what it is like. Birds and fish follow paths that are known for all times, deer decide what to do next.
     */
    class Wildlife {
    public:
        /** A hoof that has just been put down. */
        struct Hoofprint {
            glm::dvec2 at;
            float yaw;
        };

        static constexpr size_t MAX_DEER = 130;
        static constexpr size_t MAX_BIRDS = 420;
        static constexpr size_t MAX_FISH = 240;

        // m, from the camera to a home; farther away by a quarter they are forgotten
        static constexpr float DEER_REACH = 170.0f;
        static constexpr float BIRD_REACH = 300.0f;
        static constexpr float FISH_REACH = 75.0f;

    private:
        enum class Species : uint32_t { NONE, DEER, REINDEER, ANTELOPE, SONGBIRD, GOOSE, GULL, EAGLE, REEF_FISH, SEA_FISH };

        struct Deer {
            glm::dvec2 at;

            // m, of the ground, and rad of its slope along the deer
            float ground = 0;
            float slope = 0;
            float yaw = 0;
            float wantedYaw = 0;
            float speed = 0;
            float wantedSpeed = 0;
            float phase = 0;
            float head = 0;
            float wantedHead = 0;

            // s until it does something else
            float pause = 0;

            // m walked since the ground was looked at
            float walked = 1e9f;
            uint32_t dice = 0;
        };

        struct Group {
            glm::ivec2 cell;
            AnimalKind kind;
            Species species = Species::NONE;
            uint32_t dice = 0;
            uint32_t count = 0;

            // birds: the middle of their loops, fish: of their pool; deer: where they were born
            glm::dvec3 home = {};
            std::vector<Deer> herd = {};

            // s, for which the herd still runs
            float alarm = 0;

            // 0 .. 1, birds that have left for the night or from the storm
            float gone = 0;
        };
        std::minstd_rand random{771u};

        // by AnimalKind: a look at new land may take 100 ms, longer than a frame
        std::array<std::future<Group>, 3> births = {};
        std::vector<Group> groups = {};
        std::vector<Animal> animals = {};
        std::vector<Hoofprint> prints = {};
        std::optional<glm::dvec2> bark = std::nullopt;
        uint32_t seed = 0;

    public:
        /** Once per frame. time: s, scene time. */
        void update(float dt, double time, uint32_t worldSeed, const WildlifeSurroundings &around);

        /** Sorted by kind in the order of AnimalKind. */
        [[nodiscard]] const std::vector<Animal> &getAnimals() const { return animals; }

        /** The hooves put down in the last update. */
        [[nodiscard]] const std::vector<Hoofprint> &getPrints() const { return prints; }

        /** Where a herd was startled in the last update. */
        [[nodiscard]] const std::optional<glm::dvec2> &getBark() const { return bark; }

    private:
        [[nodiscard]] float share();

        /** Forgets the groups that are far away and settles new cells of the kind around the camera, one after the other in the background. */
        void settle(AnimalKind kind, const glm::dvec3 &camera);

        /** The group of a cell; Species::NONE when nothing lives there. */
        [[nodiscard]] static Group born(AnimalKind kind, glm::ivec2 cell, uint32_t seed);

        void graze(Group &group, float dt, const WildlifeSurroundings &around);

        /** One step of one deer; the herd, its middle and whether it flees are known. */
        void walk(Deer &deer, const Group &group, glm::dvec2 middle, float dt, const WildlifeSurroundings &around);

        void addDeer(const Group &group);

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
