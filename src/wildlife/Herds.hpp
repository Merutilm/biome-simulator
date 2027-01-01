//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <array>
#include <glm/glm.hpp>
#include <optional>
#include <random>
#include <span>
#include <vector>
#include "MammalPlan.hpp"
#include "MammalRig.hpp"
#include "NearGround.hpp"
#include "Obstacles.hpp"
#include "SettledCells.hpp"
#include "terrain/BiomeTable.hpp"

namespace merutilm::biome {

    /** What the animals notice of the world around the camera. */
    struct WildlifeSurroundings {
        glm::dvec3 camera = {};

        // m/s, of whoever walks there
        float speed = 0;

        // height of the sun, -1 .. 1
        float sun = 1;

        // WeatherCycle::getLevel
        float storm = 0;

        // false: they look at whoever walks there but do not run away (debug mode)
        bool frightens = true;

        // s, MammalRig::State::time
        float time = 0;

        // FloodHistory::getField
        calc::FloodField flood = {};
    };

    /** One mammal as it is drawn. */
    struct Beast {
        Mammal mammal = Mammal::DEER;
        bool male = false;

        // between its feet on the ground
        glm::dvec3 at = {};

        // m/s
        glm::vec3 velocity = {};

        // rad, direction of the head as FlyCamera::yaw
        float yaw = 0;

        // m/s for scale 1, and the others as in MammalRig::State
        float speed = 0;
        float phase = 0;
        float head = 0;
        float look = 0;
        float slope = 0;
        float luck = 0;
        float flies = 0;
        float alert = 0;
        float drinks = 0;
        float water = 0;
        float breath = 0;
        float effort = 0;
        std::array<float, 4> floors = {};
        float turf = 0;
        float scale = 1;

        // its own share of the colours, and 0 .. 1 how white it is in winter
        glm::vec3 tint = glm::vec3(1.0f);
        float pale = 0;

        // white spots on its back and flanks, as of a fawn
        bool spotted = false;

        [[nodiscard]] MammalRig::State stateAt(float time) const;
    };

    /** The mammals around the camera: herds that graze, look at whoever comes and run away, each kind in its own way. */
    class Herds {
    public:
        /** A foot that has just been put down. */
        struct Footfall {
            glm::dvec2 at;
            float yaw;
            Mammal mammal;
            float scale;
            bool hind;

            // 0 .. 1, walking .. at full speed
            float force;
        };

        /** A voice. */
        struct Cry {
            glm::dvec3 at;
            Mammal mammal;
            float scale;

            // startled instead of calling the others
            bool alarm;
        };

        /** Where a mouth touches the water. */
        struct Ripple {
            glm::dvec2 at;

            // m, of the water, and how strong it is (0 .. 1)
            float level;
            float strength;
        };

        /** A mouth that drinks, or has just done so: one ring after the other runs away from there. */
        struct Drinker {
            glm::dvec2 at;

            // m, of the water, and m/s as the strength of Ripple
            float level;
            float strength;

            // s, for which it has drunk, and since it stopped
            float since;
            float over;

            // 0 .. 1, its own rhythm
            float dice;
        };

        /** Warm breath in the cold air. */
        struct Puff {
            glm::dvec3 at;

            // m/s when it came out
            glm::vec3 velocity;

            // s
            float age;

            // m, of the mouth it comes from, and 0 .. 1 how cold it is
            float size;
            float strength;

            // 0 .. 1, its own form
            float dice;
        };

        static constexpr size_t MAX_BEASTS = 240;
        static constexpr size_t MAX_PUFFS = 80;

        // s, after which the rings of one that has stopped are gone
        static constexpr float RINGS_LAST = 5.0f;

        // s, that a puff is seen
        static constexpr float PUFF_LIFE = 1.6f;

        // m, edge of the cells of the small herds and of those that are seen from afar, and how far from the camera they live
        static constexpr double NEAR_CELL = 62.0;
        static constexpr double NEAR_REACH = 170.0;
        static constexpr double FAR_CELL = 260.0;
        static constexpr double FAR_REACH = 800.0;

    private:
        /** Of a kind: what it does when, and how many of them live together. */
        struct Habits {
            // share of the cells of its land in which there is a herd
            float density;
            uint32_t least;
            uint32_t most;

            // m between two of them, and from the middle at which one goes back
            float spacing;
            float roam;

            // m to someone who runs, at which it looks up, and at which it goes away
            float watch;
            float flee;

            // m/s for scale 1, at which it flees
            float run;

            // rise per m it still climbs
            float steep;

            // shares of its time
            float eats;
            float looks;

            // s between two calls of a herd
            float quiet;

            enum class Flight : uint8_t { BOLT, ZIGZAG, CLIMB, LEAVE, FACE } flight;
        };

        /** How high the shoulders of a kind are (m): of the body for scale 1, and the least and most of the grown and of the young ones. */
        struct Stature {
            float body;
            glm::vec2 male;
            glm::vec2 female;

            // of those that walk with the herd, not of the newborn
            glm::vec2 young;
        };

        struct Resident {
            Mammal mammal;
            float weight;
        };

        /** The colours of a breed: factors of those of its MammalPlan::coat. */
        struct Coat {
            glm::vec3 tint;
            bool spotted = false;
        };

        /** What it is about to do, instead of what comes to its mind. */
        enum class Errand : uint32_t { NONE, DRINK, TRAIL };

        /** Where one can drink. */
        struct Bank {
            // where the body stands, for scale 1: moved back along the way to the water for a large one
            glm::dvec2 edge;

            // rad, toward the water, and its level (m)
            float yaw;
            float level;

            // m that one stands nearer to the water, or in it, because the bank is steep
            float closer = 0;
        };

        using Ground = NearGround::Point;

        struct Member {
            glm::dvec2 at;

            // m, of the ground, how high it stands, and the rise per m toward its head
            float ground = 0;
            float height = 0;
            float slope = 0;

            // m, of the water over its front feet, and MammalRig::State::floors and turf
            float deep = 0;
            std::array<float, 4> floors = {};
            float turf = 0;

            // s, that its feet have been on the ground without a step
            float rested = 0;
            float yaw = 0;
            float wantedYaw = 0;

            // m/s
            float speed = 0;
            float wantedSpeed = 0;
            float phase = 0;
            float head = 0;
            float wantedHead = 0;
            float look = 0;
            float wantedLook = 0;
            float alert = 0;

            // s until it does something else
            float pause = 0;

            Errand errand = Errand::NONE;

            // DRINK: which of the banks, how far it has come, s since it set out, and 0 .. 1 whether its mouth goes to the water
            uint32_t bank = 0;
            uint32_t stage = 0;
            float busy = 0;
            float drinks = 0;

            // whether its mouth or trunk is in the water now; Drinker::since and over
            bool sips = false;
            float since = 0;
            float over = 1e9f;

            // s until it looks at the path again, or while it goes around something
            float renew = 0;
            float detour = 0;

            // cycles, and 0 .. 1 after a run
            float breath = 0;
            float effort = 0;

            // it stands in no stone or trunk; rad, how far it turns aside for the one before it, and s until it looks again
            bool clear = false;
            float bypass = 0;
            float peek = 0;

            // s, for which something has been in its way
            float stuck = 0;

            // how often that was of late
            float hemmed = 0;

            // s that it has stood while the rivers are high, since it looked at its feet
            float waited = 0;

            // m walked since the ground was looked at
            float walked = 1e9f;

            // where that look found no deep water and no wall, and how high it stood there (m)
            glm::dvec2 safe = {};
            float stood = 0;

            // the ground was that of the mesh, not of the world
            bool drawn = false;
            float scale = 1;
            uint32_t dice = 0;
            bool male = false;
            bool young = false;
        };

        struct Herd {
            glm::ivec2 cell;
            Mammal mammal = Mammal::DEER;
            uint32_t dice = 0;

            // empty: nothing lives here
            std::vector<Member> members = {};

            // s, for which it still runs, and from where
            float alarm = 0;
            glm::dvec2 danger = {};

            // whether that is a person, else a wolf
            bool person = false;

            // horizontal, up the hill
            glm::dvec2 uphill = {};

            // s until the next call
            float quiet = 0;
            bool watching = false;
            float pale = 0;

            // degrees C, where it was born
            float temperature = 0;

            // places at the next water, and s until they go there
            std::vector<Bank> banks = {};
            float thirst = 0;

            // a point of a trodden path nearby
            std::optional<glm::dvec2> path = {};
        };

        std::minstd_rand random{771u};
        SettledCells<Herd> close{NEAR_CELL, NEAR_REACH};
        SettledCells<Herd> wide{FAR_CELL, FAR_REACH};
        std::vector<Beast> beasts = {};
        std::vector<Footfall> footfalls = {};
        std::vector<Cry> cries = {};
        std::vector<Ripple> ripples = {};
        std::vector<Drinker> drinkers = {};
        std::vector<Puff> puffs = {};
        std::vector<glm::dvec2> wolves = {};

        // s that whoever is there has stood still
        float still = 0;
        NearGround land = {};
        Obstacles obstacles = {};

        // m, how much farther up the beach the waves run than in calm weather
        float surge = 0;

    public:
        /** Forgets all of them, as in another world. */
        void clear();

        /** Once per frame. */
        void update(float dt, uint32_t seed, const WildlifeSurroundings &around);

        [[nodiscard]] const std::vector<Beast> &getBeasts() const { return beasts; }

        /** Whether all herds around the camera of the last update are born: they are in the background, one after the other. */
        [[nodiscard]] bool isSettled() const { return close.isSettled() && wide.isSettled(); }

        /** Of the last update, near the camera. */
        [[nodiscard]] const std::vector<Footfall> &getFootfalls() const { return footfalls; }

        /** Of the last update. */
        [[nodiscard]] const std::vector<Cry> &getCries() const { return cries; }

        /** Of the last update, where one drinks. */
        [[nodiscard]] const std::vector<Ripple> &getRipples() const { return ripples; }

        /** All of the moment, as far as their rings are seen. */
        [[nodiscard]] const std::vector<Drinker> &getDrinkers() const { return drinkers; }

        [[nodiscard]] const std::vector<Puff> &getPuffs() const { return puffs; }

        /** The mammals of a biome, in small herds or in those that are seen from afar. */
        static std::vector<Mammal> livingIn(Biome biome, bool far);

        /** Scale of one animal. luck: 0 .. 1, from the smallest to the largest of its kind */
        [[nodiscard]] static float scaleOf(Mammal mammal, bool male, bool young, float luck);

    private:
        [[nodiscard]] float share();

        [[nodiscard]] static const Habits &habitsOf(Mammal mammal);

        [[nodiscard]] static const Stature &statureOf(Mammal mammal);

        [[nodiscard]] static std::span<const Resident> residentsOf(Biome biome, bool far);

        /** The breed that dice give to an animal or to a whole herd. */
        [[nodiscard]] static Coat coatOf(Mammal mammal, uint32_t dice);

        /** The herd of a cell; without members when nothing lives there. */
        [[nodiscard]] static Herd born(glm::ivec2 cell, bool far, uint32_t seed);

        /** Where another member than self stands nearer to a place than reach, if one does. */
        [[nodiscard]] static std::optional<glm::dvec2> crowded(const Herd &herd, const glm::dvec2 &at, double reach, const Member *self);

        /** Finds the banks and the path near a new herd. */
        static void explore(Herd &herd, const glm::dvec2 &home, uint32_t seed);

        void live(Herd &herd, float dt, uint32_t seed, const WildlifeSurroundings &around);

        void cry(const Herd &herd, bool alarm);

        /** Decides what a member does next. middle: of the herd; nearest: m to whoever is there */
        void decide(Member &member, const Herd &herd, glm::dvec2 middle, float dt, uint32_t seed, const WildlifeSurroundings &around);

        /** One step of DRINK: goes to the bank, looks around, drinks with a pause or two. */
        void drink(Member &member, const Herd &herd, float dt, float time);

        /** Keeps account of the rings around its mouth. away: m from the camera */
        void ring(Member &member, const Herd &herd, float dt, double away);

        /** Follows the path under it, a little faster than it strolls. */
        void followPath(Member &member, float dt, uint32_t seed);

        void breathe(Member &member, const Herd &herd, float dt, double away);

        void walk(Member &member, const Herd &herd, float dt, uint32_t seed, glm::dvec2 eye);

        /** Turns aside before a stone or a trunk, while those around it are known. */
        void avoid(Member &member, const Herd &herd, float dt);

        /** The way (m) that it has to give way to the stones and trunks it touches. */
        [[nodiscard]] glm::dvec2 pushed(Member &member, const Herd &herd, float dt);

        /** Puts each foot on the ground under it, where that is seen. away: m to the camera */
        void stand(Member &member, Mammal mammal, float dt, double away);

        /** The feet that come down between two moments of the gait. */
        void tread(const Member &member, Mammal mammal, const GaitPlan &gait, float before);

        void show(const Herd &herd);
    };
} // namespace merutilm::biome
