//
// Created by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <glm/glm.hpp>
#include <random>
#include <span>
#include <vector>
#include "MammalPlan.hpp"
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
        float scale = 1;

        // its own share of the colours, and 0 .. 1 how white it is in winter
        glm::vec3 tint = glm::vec3(1.0f);
        float pale = 0;

        // white spots on its back and flanks, as of a fawn
        bool spotted = false;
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

        static constexpr size_t MAX_BEASTS = 240;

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

        struct Member {
            glm::dvec2 at;

            // m, of the ground, how high it stands, and the rise per m toward its head
            float ground = 0;
            float height = 0;
            float slope = 0;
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

            // s until it does something else
            float pause = 0;

            // m walked since the ground was looked at
            float walked = 1e9f;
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

            // horizontal, up the hill
            glm::dvec2 uphill = {};

            // s until the next call
            float quiet = 0;
            bool watching = false;
            float pale = 0;
        };

        std::minstd_rand random{771u};
        SettledCells<Herd> close{NEAR_CELL, NEAR_REACH};
        SettledCells<Herd> wide{FAR_CELL, FAR_REACH};
        std::vector<Beast> beasts = {};
        std::vector<Footfall> footfalls = {};
        std::vector<Cry> cries = {};
        std::vector<glm::dvec2> wolves = {};

    public:
        /** Forgets all of them, as in another world. */
        void clear();

        /** Once per frame. */
        void update(float dt, uint32_t seed, const WildlifeSurroundings &around);

        [[nodiscard]] const std::vector<Beast> &getBeasts() const { return beasts; }

        /** Of the last update, near the camera. */
        [[nodiscard]] const std::vector<Footfall> &getFootfalls() const { return footfalls; }

        /** Of the last update. */
        [[nodiscard]] const std::vector<Cry> &getCries() const { return cries; }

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

        void live(Herd &herd, float dt, uint32_t seed, const WildlifeSurroundings &around);

        void cry(const Herd &herd, bool alarm);

        /** Decides what a member does next. middle: of the herd; nearest: m to whoever is there */
        void decide(Member &member, const Herd &herd, glm::dvec2 middle, float dt, const WildlifeSurroundings &around);

        void walk(Member &member, const Herd &herd, float dt, uint32_t seed, glm::dvec2 eye);

        /** The feet that come down between two moments of the gait. */
        void tread(const Member &member, Mammal mammal, const GaitPlan &gait, float before);

        void show(const Herd &herd);
    };
} // namespace merutilm::biome
