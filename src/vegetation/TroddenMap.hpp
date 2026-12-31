//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <vector>

namespace merutilm::biome {

    /** A foot that is put down in the grass, and the legs that push through it on their way there. */
    struct Tread {
        // m, where the foot comes from (the same place: it is only put down) and where it stands
        glm::dvec2 from = {};
        glm::dvec2 to = {};

        // rad, the way the blades are pushed, as FlyCamera::yaw
        float yaw = 0;

        // m around the foot that lie flat
        float radius = 0.2f;

        // 0 .. 1, how far they go down, and the share of it that the legs manage beside the foot
        float depth = 1;
        float legs = 0.7f;

        // s until a blade stands again
        float duration = 180;

        // s, scene time
        double time = 0;

        /** strength: Footsteps::Step::strength */
        static Tread ofWalker(glm::dvec2 from, glm::dvec2 to, float yaw, float strength, double time);

        /** size: of the foot, as for Footprints::add; force: Herds::Footfall::force */
        static Tread ofAnimal(glm::dvec2 at, float yaw, float size, float force, double time);
    };

    /** One texel of the map. */
    struct Press {
        // bits 0-19 its time (1/50 s, repeats every 5.8 h), 20-31 which tile of the world it lies in
        uint32_t place = 0;

        // bits 0-7 direction, 8-13 depth, 14-19 direction and 20-25 share before it was trodden, 26-31 duration (60 + 10 n s)
        uint32_t form = 0;
    };

    namespace calc {

        /**
         * 0 .. 1, how far a blade lies age s after a foot pressed it from before down to depth. duration: s until it stands, dice: 0 .. 1,
         * some blades are quicker. Mirror of trodden.glsl.
         */
        float trodden_share(float before, float depth, float duration, float age, float dice);

        /** 0 .. 1, how much of the depth of a tread arrives at p; toward: the way the blades go there. */
        float press_weight(const Tread &tread, glm::dvec2 p, glm::vec2 &toward);

        Press pack_press(glm::ivec2 texel, double time, glm::vec2 toward, float depth, glm::vec2 toward_before, float before, float duration);

        /** s since the press at a moment (scene time). */
        float press_age(const Press &press, double time);

        /** Share that lies at a moment, 0 if the texel belongs to another tile of the world. */
        float press_share(const Press &press, glm::ivec2 texel, double time, float dice, glm::vec2 &toward);
    } // namespace calc

    /**
     * Where the grass has been trodden down: a map of SIDE^2 texels of TEXEL m that repeats itself over the world, each with its last
     * press. grass_cull.comp reads a copy on the GPU (trodden.glsl): this side only remembers what has changed.
     */
    class TroddenMap {
    public:
        // trodden.glsl
        static constexpr uint32_t SIDE = 512;
        static constexpr double TEXEL = 0.25;

        // s after which nothing is left, not even in the dew
        static constexpr float FORGOTTEN = 1800;

        /** Changed texels of a row. */
        struct Span {
            uint32_t row = 0;
            uint32_t first = 0;
            uint32_t count = 0;
        };

    private:
        std::vector<Press> texels = std::vector<Press>(SIDE * SIDE);

        // of every row the first changed texel and the one behind the last; none: first >= last
        std::vector<glm::uvec2> changed = std::vector<glm::uvec2>(SIDE, glm::uvec2(SIDE, 0));

        // pressed texels in all rows, and the next row to be looked through for old ones
        uint32_t used = 0;
        uint32_t oldRow = 0;
        std::optional<glm::dvec2> lastStep = {};

    public:
        void press(const Tread &tread);

        /** A step of the walker, the legs coming from the last one. */
        void walk(glm::dvec2 at, float yaw, float strength, double time);

        /** Wipes what is older than FORGOTTEN out of one row, another one every time: the stamps repeat. */
        void forget(double time);

        /** The changes since the last call. */
        std::vector<Span> takeChanges();

        [[nodiscard]] const Press *row(const uint32_t z) const { return texels.data() + static_cast<size_t>(z) * SIDE; }

        [[nodiscard]] bool empty() const { return used == 0; }

    private:
        void set(uint32_t x, uint32_t z, const Press &press);
    };
} // namespace merutilm::biome
