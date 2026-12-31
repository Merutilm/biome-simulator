//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "LeafTwig.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace merutilm::biome {

    namespace {
        constexpr float PI = std::numbers::pi_v<float>;

        // the mean colour of a sound leaf, as in the cards before the shapes
        constexpr glm::vec3 GREEN = {0.16f, 0.28f, 0.08f};

        float smooth(const float from, const float to, const float x) {
            const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        /** 1 on whole numbers, 0 half way between them. */
        float tooth(const float x) { return std::abs(2.0f * (x - std::floor(x)) - 1.0f); }

        struct Rng {
            uint32_t state;

            float next() {
                state = state * 747796405u + 2891336453u;
                const uint32_t w = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
                return static_cast<float>(((w >> 22u) ^ w) >> 8) / 16777216.0f;
            }

            float range(const float from, const float to) { return from + (to - from) * next(); }
        };

        float latticeValue(const int32_t x, const int32_t y, const uint32_t seed) {
            uint32_t h = static_cast<uint32_t>(x) * 0x9E3779B1u ^ static_cast<uint32_t>(y) * 0x85EBCA77u ^ seed * 0xC2B2AE3Du;
            h ^= h >> 15;
            h *= 0x2C1B3C6Du;
            h ^= h >> 13;
            return static_cast<float>(h >> 8) / 16777216.0f;
        }

        /** Smooth noise, -1 .. 1. */
        float noise(const float x, const float y, const uint32_t seed) {
            const float fx = std::floor(x), fy = std::floor(y);
            const auto ix = static_cast<int32_t>(fx), iy = static_cast<int32_t>(fy);
            const float u = smooth(0, 1, x - fx), v = smooth(0, 1, y - fy);
            const float low = std::lerp(latticeValue(ix, iy, seed), latticeValue(ix + 1, iy, seed), u);
            const float high = std::lerp(latticeValue(ix, iy + 1, seed), latticeValue(ix + 1, iy + 1, seed), u);
            return 2.0f * std::lerp(low, high, v) - 1.0f;
        }

        struct Shape {
            // share of the length that is stalk
            float stalk;

            // pairs of side veins, and how far they run toward the tip
            float veins, sweep;

            // no point of it lies farther from its middle line, in lengths of the blade
            float width;
        };

        constexpr std::array<Shape, static_cast<size_t>(LeafShape::COUNT)> SHAPES = {{
                {0.08f, 7, 1.4f, 0.38f}, {0.08f, 5, 1.0f, 0.47f}, {0.22f, 0, 0, 0.60f}, {0.05f, 5, 1.1f, 0.35f},
                {0.26f, 0, 0, 0.62f}, {0.30f, 0, 0, 0.83f}, {0.18f, 7, 1.6f, 0.45f}, {0.05f, 12, 1.6f, 0.145f}}};

        /** Reach of a lobed leaf (maple, ivy) in the direction phi from the middle of its blade. */
        float lobeReach(const bool ivy, const float phi) {
            static constexpr std::array<float, 5> TURNS = {0.0f, 1.03f, -1.03f, 2.10f, -2.10f};
            static constexpr std::array<float, 5> MAPLE = {1.0f, 0.90f, 0.90f, 0.52f, 0.52f}, IVY = {1.0f, 0.72f, 0.72f, 0.45f, 0.45f};
            float most = 0;
            for (size_t i = 0; i < TURNS.size(); ++i) {
                const float off = std::abs(phi - TURNS[i]) / (ivy ? 0.75f : 0.48f);
                most = std::max(most, (ivy ? IVY : MAPLE)[i] * std::pow(std::max(1.0f - off, 0.0f), ivy ? 0.75f : 0.95f));
            }
            const float body = ivy ? 0.44f : 0.40f;
            return 0.72f * (body + (1.0f - body) * most) * (ivy ? 1.0f : 1.0f + 0.10f * (tooth(phi * 3.6f + 0.5f) - 0.5f));
        }

        /** Where on a lobed leaf: direction and distance from the middle of its blade. */
        glm::vec2 lobePlace(const float b, const float t) {
            constexpr float MIDDLE = 0.28f;
            return {std::atan2(t, b - MIDDLE), std::hypot(b - MIDDLE, t)};
        }

        /** 0 at the midrib .. 1 at the rim of the blade, more outside of it. b: along the blade, t: across, in its lengths. */
        float bladeEdge(const LeafShape shape, const LeafCell cell, const float b, const float t) {
            if (shape == LeafShape::MAPLE || shape == LeafShape::NEEDLES) {
                const glm::vec2 at = lobePlace(b, t);
                return at.y / lobeReach(shape == LeafShape::NEEDLES, at.x);
            }
            if (shape == LeafShape::GINKGO) {
                // a fan: round rim with a notch in the middle
                const float r = std::hypot(b, t), phi = std::atan2(t, b);
                const float notch = 0.30f * std::exp(-std::pow(phi / 0.055f, 2.0f));
                const float rim = 0.93f * (1.0f - notch) * (1.0f + 0.035f * std::sin(phi * 17.0f) + 0.02f * std::sin(phi * 41.0f + 1.0f));
                return std::max(r / rim, std::abs(phi) / 1.02f);
            }
            if (b <= 0.0f || b >= 1.0f) return 2.0f;
            const auto bump = [b](const float early, const float power) { return std::pow(std::max(std::sin(PI * std::pow(b, early)), 0.0f), power); };
            float half = 0;
            switch (shape) {
                case LeafShape::OAK:
                    // rounded lobes, wider toward the tip
                    half = 0.31f * bump(1.25f, 0.75f) * (0.70f + 0.30f * std::cos(2.0f * PI * (4.6f * b + (t > 0.0f ? 0.13f : 0.0f)) + 0.7f));
                    break;
                case LeafShape::BIRCH: half = 0.36f * bump(0.62f, 1.05f) * (1.0f + 0.10f * (tooth(13.0f * b) - 0.5f) + 0.05f * tooth(39.0f * b)); break;
                case LeafShape::SMALL: half = 0.43f * bump(0.9f, 0.7f); break;
                case LeafShape::LANCE: half = 0.10f * bump(0.85f, 0.8f); break;
                default: half = 0.352f * bump(0.8f, 0.9f) * (1.0f - 0.15f * b) * (1.0f + 0.03f * tooth(15.0f * b)); break;
            }
            if (cell == LeafCell::YOUNG) half *= 0.75f;
            return std::abs(t) / std::max(half, 1e-4f);
        }

        /** Veins, 0 .. 1: x the strong ones, y the fine ones. */
        glm::vec2 veinsAt(const LeafShape shape, const LeafCell cell, const float b, const float t, const float edge) {
            const Shape &style = SHAPES[static_cast<size_t>(shape)];
            if (shape == LeafShape::MAPLE || shape == LeafShape::NEEDLES) {
                const glm::vec2 at = lobePlace(b, t);
                float beside = 1e9f;
                for (const float turn: {0.0f, 1.03f, -1.03f, 2.10f, -2.10f}) {
                    if (std::cos(at.x - turn) > 0.0f) beside = std::min(beside, std::abs(at.y * std::sin(at.x - turn)));
                }
                const float along = at.y * 13.0f + beside * 16.0f;
                return {1.0f - smooth(0.004f, 0.014f, beside), 0.6f * std::pow(tooth(along), 10.0f) * (1.0f - edge)};
            }
            if (shape == LeafShape::GINKGO) {
                const float phi = std::atan2(t, b);
                return {0.0f, 0.8f * std::pow(tooth(phi * 14.0f), 3.0f)};
            }
            const float turned = style.veins + (cell == LeafCell::SOUND_B ? 1.0f : cell == LeafCell::SOUND_C ? -0.6f : 0.0f);
            const float side = t > 0.0f ? 0.5f : 0.0f;
            const float vein = std::pow(tooth(b * turned - edge * style.sweep + side), 14.0f) * (1.0f - 0.8f * edge);
            return {1.0f - smooth(0.004f, 0.016f, std::abs(t)), 0.8f * vein};
        }

        float roundTone(const float tone) { return std::round(std::clamp(tone * 0.5f, 0.0f, 1.0f) * TWIG_TONE_STEPS) * 2.0f / TWIG_TONE_STEPS; }

        /** Which leaf a place on a twig gets; last: at the end of a shoot. */
        LeafCell drawCell(Rng &rng, const bool last) {
            constexpr float SOUND = 0.775f;
            const float lot = rng.next();
            if (last && lot < 0.40f) return LeafCell::YOUNG;
            if (lot > 0.970f) return LeafCell::DEAD_TIP;
            if (lot > 0.915f) return LeafCell::BITTEN;
            if (lot > 0.845f) return LeafCell::HOLES;
            if (lot > SOUND) return LeafCell::YELLOW_TIP;
            return static_cast<LeafCell>(std::min(static_cast<uint32_t>(lot / SOUND * 3.0f), 2u));
        }

        glm::vec2 drawTone(Rng &rng) {
            const float light = rng.range(0.78f, 1.20f), warm = rng.next();
            glm::vec2 tone = light * glm::vec2(std::lerp(0.94f, 1.26f, warm * warm), std::lerp(1.0f, 1.08f, warm * warm));

            // here and there one has turned yellow
            if (rng.next() < 0.022f) tone = {1.90f, 1.32f};
            return {roundTone(tone.x), roundTone(tone.y)};
        }

        /** How the shoots and the leaves of a shape stand on their card. */
        struct Habit {
            // side shoots, and leaves on each of them without the one at its end
            uint32_t shoots, leaves;

            // of the shoots at the base of the card, in its lengths
            glm::vec2 shootLength;

            // rad between the main shoot and the side ones, and between those and their leaves
            glm::vec2 shootTurn, leafTurn;
            glm::vec2 leafLength;

            // leaves that grow from one place
            uint32_t bunch;

            // where on the shoot the leaves begin
            float bare;
        };

        Habit habitOf(const LeafShape shape) {
            switch (shape) {
                case LeafShape::SMALL: return {9, 4, {0.15f, 0.28f}, {0.6f, 1.1f}, {0.35f, 1.1f}, {0.078f, 0.113f}, 1, 0.20f};
                case LeafShape::OAK: return {10, 7, {0.25f, 0.36f}, {0.65f, 1.15f}, {0.45f, 1.30f}, {0.117f, 0.164f}, 1, 0.24f};
                case LeafShape::MAPLE: return {7, 4, {0.20f, 0.30f}, {0.60f, 1.00f}, {0.65f, 1.15f}, {0.176f, 0.228f}, 2, 0.30f};
                case LeafShape::GINKGO: return {9, 6, {0.24f, 0.36f}, {0.70f, 1.15f}, {0.25f, 1.10f}, {0.118f, 0.151f}, 3, 0.30f};
                case LeafShape::BIRCH: return {10, 7, {0.27f, 0.38f}, {0.60f, 1.05f}, {0.60f, 1.15f}, {0.1075f, 0.1505f}, 1, 0.12f};
                case LeafShape::LANCE: return {9, 7, {0.24f, 0.38f}, {0.45f, 0.95f}, {0.28f, 0.62f}, {0.145f, 0.200f}, 1, 0.08f};
                default: return {10, 7, {0.27f, 0.38f}, {0.65f, 1.15f}, {0.55f, 1.15f}, {0.1015f, 0.1435f}, 1, 0.12f};
            }
        }
    } // namespace

    float leafHalfWidth(const LeafShape shape) {
        const Shape &style = SHAPES[static_cast<size_t>(shape)];
        return style.width * (1.0f - style.stalk);
    }

    float leafAtlasScale(const LeafShape shape) {
        // the rim of a cell stays empty for the mips
        constexpr float USED = 0.94f;
        return std::max(1.0f, 2.0f * leafHalfWidth(shape)) / USED;
    }

    glm::vec2 leafAtlasUv(const LeafShape shape, const LeafCell cell, const float s, const float t) {
        const float scale = leafAtlasScale(shape);
        const uint32_t number = static_cast<uint32_t>(shape) % 2 * static_cast<uint32_t>(LeafCell::COUNT) + static_cast<uint32_t>(cell);
        const glm::vec2 corner = glm::vec2(number % ATLAS_CELLS, number / ATLAS_CELLS);
        return (corner + 0.5f + glm::vec2(t, s - 0.5f) / scale) / static_cast<float>(ATLAS_CELLS);
    }

    LeafSample leafSample(const LeafShape shape, const LeafCell cell, const float s, const float t) {
        const Shape &style = SHAPES[static_cast<size_t>(shape)];
        const uint32_t own = static_cast<uint32_t>(shape) * 16u + static_cast<uint32_t>(cell);
        LeafSample out;
        if (s < 0.0f || s > 1.0f) return out;

        // no leaf is straight
        const float bend = 0.10f * (latticeValue(1, 2, own) - 0.5f);
        const float across = t - bend * std::sin(PI * s);

        // the stalk runs into the midrib
        constexpr float STALK_WIDTH = 0.011f;
        const float stalk = s < style.stalk + 0.02f ? 1.0f - smooth(0.7f * STALK_WIDTH, STALK_WIDTH, std::abs(across)) : 0.0f;
        const float b = (s - style.stalk) / (1.0f - style.stalk), side = across / (1.0f - style.stalk);
        const float ragged = 0.05f * noise(s * 9.0f, t * 9.0f, own + 7u);
        const float edge = bladeEdge(shape, cell, b, side) + (shape == LeafShape::LANCE ? 0.0f : ragged);

        // soft rim for the mips: a share of the way from the midrib, which is longer in broad leaves
        const bool broad = shape == LeafShape::MAPLE || shape == LeafShape::NEEDLES || shape == LeafShape::GINKGO;
        const float blade = 1.0f - smooth(broad ? 0.96f : 0.90f, 1.0f, edge);
        if (blade <= 0.0f && stalk <= 0.0f) return out;
        const float tn = std::min(edge, 1.0f);
        if (blade < stalk) {
            out.color = glm::vec3(0.24f, 0.26f, 0.09f);
            out.height = 0.06f;
            out.coverage = stalk;
            return out;
        }

        const glm::vec2 veins = veinsAt(shape, cell, b, side, tn);
        const float vein = std::max(veins.x * 0.85f, veins.y * 0.55f);
        const float mottle = noise(s * 14.0f, t * 14.0f, own) * 0.6f + noise(s * 37.0f, t * 37.0f, own + 1u) * 0.4f;
        const float light = cell == LeafCell::SOUND_B ? 0.90f : cell == LeafCell::SOUND_C ? 1.08f : 1.0f;
        glm::vec3 color = GREEN * light * (0.94f + 0.14f * s) * (1.0f - 0.20f * tn * tn) * (1.0f + 0.10f * mottle);
        color = glm::mix(color, color * 1.35f + glm::vec3(0.03f, 0.04f, 0.0f), vein);
        out.height = 0.05f * tn * tn + 0.020f * veins.x - 0.010f * veins.y + 0.006f * mottle;
        out.roughness = 0.52f + 0.18f * tn;
        out.fold = {0.22f * (1.0f - tn), 0.08f};
        out.coverage = std::max(blade, stalk);

        constexpr glm::vec3 YELLOW = {0.42f, 0.36f, 0.06f}, BROWN = {0.17f, 0.095f, 0.045f};
        const auto lot = [own](const uint32_t k) { return latticeValue(static_cast<int32_t>(k), 40, own); };
        const auto wither = [&](const float share) {
            color = glm::mix(color, BROWN * (0.85f + 0.35f * mottle), share);
            out.roughness = std::lerp(out.roughness, 0.80f, share);
        };
        switch (cell) {
            case LeafCell::YELLOW_TIP: {
                // from the tip and the rim inward, the veins stay green longest
                const float turned = smooth(0.62f, 0.95f, b * 0.72f + 0.30f * tn + 0.16f * mottle - 0.25f * vein);
                color = glm::mix(color, YELLOW * (0.95f + 0.25f * mottle), turned);
                wither(0.9f * smooth(0.90f, 1.02f, b * 0.72f + 0.30f * tn + 0.10f * mottle));
                break;
            }
            case LeafCell::HOLES: {
                const uint32_t holes = 4 + static_cast<uint32_t>(lot(0) * 3.0f);
                float gap = 1e9f;
                for (uint32_t k = 0; k < holes; ++k) {
                    // beside the midrib, on alternating sides
                    const float hb = 0.18f + 0.66f * (static_cast<float>(k) + lot(10 + k)) / static_cast<float>(holes);
                    const float reach = shape == LeafShape::LANCE ? 0.045f : 0.62f * leafHalfWidth(shape);
                    const glm::vec2 centre = {style.stalk + hb * (1.0f - style.stalk), (k % 2 ? 1.0f : -1.0f) * reach * (0.35f + 0.5f * lot(20 + k))};
                    const float size = (0.020f + 0.036f * lot(30 + k)) * (shape == LeafShape::LANCE ? 0.6f : 1.0f);
                    const glm::vec2 way = glm::vec2(s, across) - centre;
                    const float turn = std::atan2(way.y, way.x);
                    gap = std::min(gap, glm::length(way * glm::vec2(0.8f, 1.15f)) - size * (1.0f + 0.22f * std::sin(3.0f * turn + 6.0f * lot(50 + k))));
                }
                wither(1.0f - smooth(0.006f, 0.020f, gap));
                out.coverage *= smooth(-0.004f, 0.004f, gap);
                break;
            }
            case LeafCell::BITTEN: {
                const uint32_t bites = 3 + static_cast<uint32_t>(lot(0) * 2.0f);
                float gap = 1e9f;
                for (uint32_t k = 0; k < bites; ++k) {
                    // a row of round bites in the rim
                    const float hb = 0.25f + 0.55f * (static_cast<float>(k) + lot(10 + k)) / static_cast<float>(bites);
                    const float half = std::max(leafHalfWidth(shape), 0.06f);
                    const glm::vec2 centre = {style.stalk + hb * (1.0f - style.stalk), (k == 1 ? -1.0f : 1.0f) * half * (0.80f + 0.35f * lot(20 + k))};
                    const float size = half * (0.36f + 0.40f * lot(30 + k));
                    gap = std::min(gap, glm::length(glm::vec2(s, across) - centre) - size * (1.0f + 0.10f * noise(s * 30.0f, t * 30.0f, own + 3u)));
                }
                wither(0.8f * (1.0f - smooth(0.003f, 0.012f, gap)));
                out.coverage *= smooth(-0.004f, 0.004f, gap);
                break;
            }
            case LeafCell::DEAD_TIP: {
                const float border = b + 0.10f * tn + 0.14f * noise(s * 7.0f, t * 7.0f, own + 5u) + 0.05f * mottle;
                color = glm::mix(color, YELLOW, 0.8f * smooth(0.52f, 0.68f, border));
                wither(smooth(0.66f, 0.70f, border));
                break;
            }
            case LeafCell::YOUNG:
                // thin, not yet dark
                color = glm::mix(color, glm::vec3(0.30f, 0.38f, 0.09f), 0.75f);
                out.roughness = 0.42f;
                break;
            default: break;
        }
        out.color = color;
        return out;
    }

    TwigLayout twigLayout(const LeafShape shape) {
        TwigLayout twig;
        if (shape == LeafShape::NEEDLES) return twig;
        const Habit habit = habitOf(shape);
        Rng rng{880u + static_cast<uint32_t>(shape)};

        // the main shoot goes from the middle of the lower rim up, gently curved
        constexpr uint32_t PIECES = 5;
        constexpr float TOP = 0.73f;
        const float swing = rng.range(0.03f, 0.055f) * (rng.next() < 0.5f ? 1.0f : -1.0f);
        const auto mainAt = [&](const float t) { return glm::vec2(0.5f + swing * std::sin(t * 3.0f), TOP * t); };
        for (uint32_t k = 0; k < PIECES; ++k) {
            const float t = static_cast<float>(k) / PIECES;
            twig.shoots.push_back({mainAt(t), mainAt(t + 1.0f / PIECES), 0.0046f * (1.0f - 0.45f * t), k > 0 ? k - 1 : 0});
        }

        const auto leafOn = [&](const glm::vec2 at, const float angle, const float length, const uint32_t shoot, const bool last) {
            const LeafCell cell = drawCell(rng, last);
            const float size = cell == LeafCell::YOUNG ? 0.70f : 1.0f;
            twig.leaves.push_back({at, angle, length * size, cell, drawTone(rng), shoot});
        };

        // from the base to the tip: what is higher on the twig lies on top
        for (uint32_t k = 0; k < habit.shoots; ++k) {
            const float t = 0.05f + 0.93f * (static_cast<float>(k) + 0.4f * rng.next()) / static_cast<float>(habit.shoots);
            const float side = k % 2 ? 1.0f : -1.0f;
            const float turn = PI * 0.5f - side * rng.range(habit.shootTurn.x, habit.shootTurn.y) * (1.0f - 0.35f * t);
            const float length = rng.range(habit.shootLength.x, habit.shootLength.y) * (1.0f - 0.35f * t);
            const glm::vec2 along = {std::cos(turn), std::sin(turn)};
            const glm::vec2 foot = mainAt(t);
            const auto shoot = static_cast<uint32_t>(twig.shoots.size());
            twig.shoots.push_back({foot, foot + along * length, 0.0024f, std::min(static_cast<uint32_t>(t * PIECES), PIECES - 1)});
            const uint32_t places = habit.leaves / habit.bunch;
            for (uint32_t l = 0; l < places; ++l) {
                const float s = habit.bare + (0.97f - habit.bare) * (static_cast<float>(l) + 0.35f * rng.next()) / static_cast<float>(places);
                for (uint32_t b = 0; b < habit.bunch; ++b) {
                    // alternating, in pairs, or a fan of them
                    const float spread = habit.bunch > 2 ? 2.0f * static_cast<float>(b) / static_cast<float>(habit.bunch - 1) - 1.0f : (l + b) % 2 ? 1.0f : -1.0f;
                    const float away = habit.bunch > 2 ? spread * habit.leafTurn.y + rng.range(-0.2f, 0.2f) : spread * rng.range(habit.leafTurn.x, habit.leafTurn.y);
                    leafOn(foot + along * (length * s), turn + away, rng.range(habit.leafLength.x, habit.leafLength.y), shoot, l + 1 == places);
                }
            }
            leafOn(foot + along * length, turn + rng.range(-0.3f, 0.3f), rng.range(habit.leafLength.x, habit.leafLength.y), shoot, true);
        }
        leafOn(mainAt(1.0f), PI * 0.5f + rng.range(-0.3f, 0.3f), habit.leafLength.y, PIECES - 1, true);
        return twig;
    }

    LeafOutline leafOutline(const LeafShape shape, float &coverage) {
        constexpr uint32_t SIDE = 512;
        std::vector<uint8_t> covered(SIDE * SIDE, 0);
        const auto stamp = [&](const glm::vec2 foot, const glm::vec2 along, const float length, const float half, const auto &inside) {
            const glm::vec2 across = {-along.y, along.x};
            const float reach = length + half;
            for (int32_t y = static_cast<int32_t>((foot.y - reach) * SIDE); y <= static_cast<int32_t>((foot.y + reach) * SIDE); ++y) {
                for (int32_t x = static_cast<int32_t>((foot.x - reach) * SIDE); x <= static_cast<int32_t>((foot.x + reach) * SIDE); ++x) {
                    if (x < 0 || y < 0 || x >= static_cast<int32_t>(SIDE) || y >= static_cast<int32_t>(SIDE)) continue;
                    const glm::vec2 way = (glm::vec2(x, y) + 0.5f) / static_cast<float>(SIDE) - foot;
                    const float s = glm::dot(way, along), t = glm::dot(way, across);
                    if (s >= 0.0f && s <= length && std::abs(t) <= half && inside(s / length, t / length)) covered[static_cast<size_t>(y) * SIDE + static_cast<size_t>(x)] = 1;
                }
            }
        };
        const TwigLayout twig = twigLayout(shape);
        for (const TwigShoot &shoot: twig.shoots) {
            const float length = std::max(glm::distance(shoot.from, shoot.to), 1e-4f);
            stamp(shoot.from, (shoot.to - shoot.from) / length, length, shoot.radius, [](float, float) { return true; });
        }
        for (const TwigLeaf &leaf: twig.leaves) {
            stamp(leaf.base, {std::cos(leaf.angle), std::sin(leaf.angle)}, leaf.length, leaf.length * leafHalfWidth(shape),
                  [&](const float s, const float t) { return leafSample(shape, leaf.cell, s, t).coverage >= 0.5f; });
        }
        glm::dvec2 sum(0), squares(0);
        double count = 0;
        for (size_t i = 0; i < covered.size(); ++i) {
            if (covered[i] == 0) continue;
            const glm::dvec2 at = (glm::dvec2(static_cast<double>(i % SIDE), static_cast<double>(i / SIDE)) + 0.5) / static_cast<double>(SIDE);
            sum += at;
            squares += at * at;
            ++count;
        }
        coverage = static_cast<float>(count) / static_cast<float>(SIDE * SIDE);
        const glm::dvec2 centre = sum / std::max(count, 1.0);
        const glm::vec2 spread = glm::vec2(glm::sqrt(glm::max(squares / std::max(count, 1.0) - centre * centre, glm::dvec2(1e-9))));

        // the area is twice the product of the half diagonals
        const float half = std::sqrt(0.5f * coverage / (spread.x * spread.y));
        return {glm::vec2(centre), spread * half};
    }
} // namespace merutilm::biome
