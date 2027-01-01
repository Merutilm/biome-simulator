//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "TraceMeshes.hpp"

#include <array>
#include <span>
#include "terrain/Density.hpp"

namespace merutilm::biome::mesh {

    namespace {
        /** Two smooth triangles for every step of a grid of rings that close in themselves. at(ring, side): index of a vertex. */
        void joinRings(MeshBuilder &mb, const uint32_t first, const uint32_t rings, const uint32_t sides) {
            for (uint32_t r = 0; r + 1 < rings; ++r) {
                for (uint32_t s = 0; s < sides; ++s) {
                    const uint32_t a = first + r * sides + s, b = first + r * sides + (s + 1) % sides;
                    mb.triangle(a, a + sides, b);
                    mb.triangle(b, a + sides, b + sides);
                }
            }
        }

        /** Normals of the triangles around each point, weighted by their area. */
        std::vector<glm::vec3> ringNormals(const std::vector<glm::vec3> &points, const uint32_t rings, const uint32_t sides) {
            std::vector<glm::vec3> normals(points.size(), glm::vec3(0));
            for (uint32_t r = 0; r + 1 < rings; ++r) {
                for (uint32_t s = 0; s < sides; ++s) {
                    const uint32_t a = r * sides + s, b = r * sides + (s + 1) % sides, c = a + sides, d = b + sides;
                    const glm::vec3 n = glm::cross(points[c] - points[b], points[d] - points[a]);
                    for (const uint32_t i: {a, b, c, d}) normals[i] += n;
                }
            }
            return normals;
        }
    } // namespace

    BurrowShape burrowShape(const uint32_t variant) {
        BurrowShape shape;
        if (variant >= OLD_BURROW) {
            shape.height = 0.21f;
            shape.heap = 0.03f;
            shape.mouth = {0.12f, 0.042f};
            shape.middle = 0.105f;
            shape.extent = 0.68f;
            shape.depth = 0.16f;
        }
        if (variant % 2 == 1) {
            shape.height -= 0.03f;
            shape.slope = 0.105f;
        }
        return shape;
    }

    void buildBurrow(MeshBuilder &mb, Rng &rng, const glm::vec3 color, const uint32_t variant, const uint32_t lod) {
        const BurrowShape shape = burrowShape(variant);
        const uint32_t sides = lod == 0 ? 40 : (lod == 1 ? 18 : 8);
        const uint32_t inner = lod == 0 ? 4 : 3, outer = lod == 0 ? 13 : (lod == 1 ? 7 : 4);
        const uint32_t rings = inner + outer;
        const bool old = variant >= OLD_BURROW;
        const auto noiseSeed = static_cast<uint32_t>(rng.uniform(0, 1e6f));
        const float skew = rng.uniform(-0.16f, 0.16f);

        // the earth is thrown out in front, farther to one side, and washed out into tongues
        const auto border = [&](const glm::vec2 way) {
            const float tongues = calc::gradient_noise({way.x * 1.3f, way.y * 1.3f, 7.7f}, noiseSeed + 2u) + 0.5f * calc::gradient_noise({way.x * 3.1f, way.y * 3.1f, 3.3f}, noiseSeed + 2u) +
                                  0.25f * calc::gradient_noise({way.x * 7.0f, way.y * 7.0f, 5.9f}, noiseSeed + 2u);
            return shape.extent * (1.10f + 0.28f * way.y + 0.9f * skew * way.x * way.y) * (1.0f + 0.36f * tongues);
        };

        // height of the earth over the ground in the plan: a low hump behind the mouth, a fan in front of it with a trodden groove
        const auto earth = [&](const glm::vec2 p) {
            const glm::vec2 behind = (p - glm::vec2(0.5f * skew, -0.34f) * shape.extent) / (glm::vec2(0.50f, 0.44f) * shape.extent);
            const glm::vec2 front = (p - glm::vec2(-skew, 0.52f) * shape.extent) / (glm::vec2(0.48f, 0.50f) * shape.extent);
            const float away = glm::length(p), inside = glm::smoothstep(0.86f, 0.35f, away / border(p / std::max(away, 1e-3f)));
            const float groove = 0.045f * std::exp(-p.x * p.x / 0.012f) * glm::smoothstep(1.0f, 0.1f, p.y);
            const float lumps = 0.075f * calc::gradient_noise({p.x * 3.1f, 1.3f, p.y * 3.1f}, noiseSeed) + 0.045f * calc::gradient_noise({p.x * 8.0f, 4.1f, p.y * 8.0f}, noiseSeed);

            // where it has run out, crumbs still stick out of the ground here and there: no line around it
            const float crumbs = 0.030f * calc::gradient_noise({p.x * 7.0f, 2.9f, p.y * 7.0f}, noiseSeed + 3u);
            return crumbs + inside * (shape.height * std::exp(-glm::dot(behind, behind)) + (shape.heap - groove) * std::exp(-glm::dot(front, front)) + 0.02f + lumps * (old ? 0.6f : 1.0f));
        };
        std::vector<glm::vec3> points, tones;
        points.reserve(static_cast<size_t>(rings) * sides);
        for (uint32_t r = 0; r < rings; ++r) {
            for (uint32_t s = 0; s < sides; ++s) {
                const float angle = 2.0f * PI * static_cast<float>(s) / static_cast<float>(sides);
                const glm::vec2 around = {std::cos(angle), std::sin(angle)};
                const float ragged = 1.0f + 0.30f * calc::gradient_noise({around.x * 1.9f, around.y * 1.9f, 2.7f}, noiseSeed + 1u);
                const glm::vec2 rim = shape.mouth * around * glm::vec2(ragged, around.y > 0.0f ? ragged : 1.0f);

                // the upper edge of the mouth lies farther back than its sill
                const glm::vec3 edge = {rim.x, shape.middle + rim.y, -0.7f * rim.y};
                if (r < inner) {
                    // from the end of the tube, a point, to just inside of the edge
                    const float in = 1.0f - static_cast<float>(r) / static_cast<float>(inner);
                    const float narrow = r == 0 ? 0.0f : 1.0f - 0.25f * in;
                    points.push_back({edge.x * narrow + 0.3f * skew * in, shape.middle + rim.y * narrow + 0.03f * in, edge.z * narrow - shape.depth * in * (0.4f + 0.6f * in)});
                    tones.push_back(color * (0.08f + 0.40f * (1.0f - in) * (1.0f - in)));
                    continue;
                }
                const float t = static_cast<float>(r - inner) / static_cast<float>(outer - 1);
                const glm::vec2 way = {around.x, -around.y};
                const glm::vec2 plan = glm::mix(glm::vec2(edge.x, edge.z), way * border(way), std::pow(t, 1.35f));
                const float free = glm::smoothstep(0.0f, lod == 0 ? 0.32f : 0.45f, t);

                // the earth runs out under the ground
                const float y = glm::mix(edge.y + 0.05f * std::sin(PI * std::min(3.0f * t, 1.0f)) * std::max(around.y, 0.0f), earth(plan), free) - 0.13f * glm::smoothstep(0.62f, 1.0f, t);
                points.push_back({plan.x, y, plan.y});

                // damp earth from below is darker, the heap has been washed out; at the rim it is the trodden ground around it
                const float dried = glm::mix(0.72f, 0.98f, glm::smoothstep(0.0f, 0.5f, t)) * glm::mix(1.0f, 0.84f, glm::smoothstep(0.5f, 0.9f, t));
                const glm::vec3 tone = color * dried * (r == inner ? 0.70f : 1.0f);
                tones.push_back(old ? 0.92f * tone : tone);
            }
        }
        for (glm::vec3 &p: points) p.y -= shape.slope * p.z;
        const std::vector<glm::vec3> normals = ringNormals(points, rings, sides);
        const auto first = static_cast<uint32_t>(mb.mesh.vertices.size());
        for (size_t i = 0; i < points.size(); ++i) mb.vertex(points[i], normals[i], tones[i], VegetationMaterial::BARK);
        joinRings(mb, first, rings, sides);
        mb.mesh.flexibility = 0.0f;
    }

    void buildNest(MeshBuilder &mb, Rng &rng, const glm::vec3 color) {
        constexpr uint32_t SIDES = 14, STALKS = 152, TWIGS = 60, LOW = 24;
        const auto noiseSeed = static_cast<uint32_t>(rng.uniform(0, 1e6f));

        // how far it bulges toward a side at a height (m), the twigs on it as well
        const auto uneven = [noiseSeed](const glm::vec2 around, const float height) {
            return 1.0f + 0.30f * calc::gradient_noise({around.x * 1.7f, 9.0f * height, around.y * 1.7f}, noiseSeed);
        };

        // and how far it is raised there
        const auto uplift = [noiseSeed](const glm::vec2 around, const float height) {
            return 0.022f * calc::gradient_noise({around.x * 2.3f, 9.0f * height + 4.0f, around.y * 2.3f}, noiseSeed);
        };

        // the body from the middle of the underside over the rim to the middle of the hollow: m from the axis and up
        constexpr std::array<glm::vec2, 8> PROFILE = {{{0.0f, 0.0f}, {0.055f, 0.004f}, {0.108f, 0.030f}, {0.150f, 0.085f}, {0.143f, 0.124f}, {0.108f, 0.117f}, {0.075f, 0.070f}, {0.0f, 0.052f}}};
        std::vector<glm::vec3> points;
        for (const glm::vec2 &ring: PROFILE) {
            for (uint32_t s = 0; s < SIDES; ++s) {
                const float angle = 2.0f * PI * static_cast<float>(s) / SIDES;
                const glm::vec2 around = {std::cos(angle), std::sin(angle)};
                const float bulge = uneven(around, ring.y) + 0.14f * calc::gradient_noise({around.x * 5.3f, 31.0f * ring.y, around.y * 5.3f}, noiseSeed);
                const float lifted = uplift(around, ring.y) * std::min(ring.x / 0.1f, 1.0f);
                points.push_back({ring.x * bulge * around.x, ring.y * (0.6f + 0.4f * bulge) + lifted, ring.x * bulge * around.y});
            }
        }
        const std::vector<glm::vec3> normals = ringNormals(points, PROFILE.size(), SIDES);
        const auto first = static_cast<uint32_t>(mb.mesh.vertices.size());
        for (size_t i = 0; i < points.size(); ++i) {
            // what one sees of it between the stalks and the twigs is their shade
            const size_t ring = i / SIDES;
            const glm::vec3 tone = ring >= 5 ? glm::vec3(0.21f, 0.165f, 0.095f) * (ring == 7 ? 0.24f : ring == 6 ? 0.28f : 0.32f) : color * 0.11f;
            mb.vertex(points[i], glm::length(normals[i]) > 0.0f ? normals[i] : glm::vec3(0, 1, 0), tone * rng.uniform(0.75f, 1.2f), VegetationMaterial::BARK);
        }
        joinRings(mb, first, PROFILE.size(), SIDES);

        // woven of dry stalks and roots, flat strips that run around it, over and under each other, a third of them in the hollow, some on the rim
        for (uint32_t t = 0; t < STALKS; ++t) {
            const bool within = t % 3 == 0, onRim = t % 6 == 1;
            const float level = (static_cast<float>(t / 3) + rng.uniform()) / (STALKS / 3.0f), start = rng.uniform(0, 2.0f * PI);

            // where the body is at this height, from the underside to the rim
            const auto wall = [&](const float height) {
                constexpr std::array<glm::vec2, 5> OUTSIDE = {{{0.0f, 0.045f}, {0.012f, 0.078f}, {0.030f, 0.110f}, {0.085f, 0.152f}, {0.130f, 0.146f}}};
                constexpr std::array<glm::vec2, 3> HOLLOW = {{{0.050f, 0.030f}, {0.070f, 0.071f}, {0.126f, 0.110f}}};
                const std::span<const glm::vec2> line = within ? std::span<const glm::vec2>(HOLLOW) : std::span<const glm::vec2>(OUTSIDE);
                size_t k = 1;
                while (k + 1 < line.size() && line[k].x < height) ++k;
                return glm::mix(line[k - 1].y, line[k].y, std::clamp((height - line[k - 1].x) / (line[k].x - line[k - 1].x), 0.0f, 1.0f));
            };
            const float middle = within ? glm::mix(0.056f, 0.126f, level) : glm::mix(0.004f, 0.130f, std::pow(level, 0.8f));
            const float length = rng.uniform(0.11f, 0.26f) * (within ? 0.7f : 1.0f), lean = rng.uniform(-0.28f, 0.28f) + (rng.uniform() < 0.15f ? 0.5f : 0.0f);
            const float wide = rng.uniform(0.0016f, 0.0044f), off = rng.uniform(0.001f, 0.011f) * (within ? -1.0f : 1.0f), twisted = rng.uniform(-0.5f, 0.5f);
            const glm::vec3 pale = rng.uniform() < 0.45f ? glm::vec3(0.27f, 0.215f, 0.125f) : color;
            const glm::vec3 tone = pale * rng.uniform(0.45f, 1.45f) * (within ? glm::mix(0.5f, 1.0f, level) : 1.0f);
            const auto base = static_cast<uint32_t>(mb.mesh.vertices.size());
            for (int32_t k = -1; k <= 1; ++k) {
                const float along = 0.5f * static_cast<float>(k) * length, height = std::clamp(middle + lean * along, within ? 0.052f : 0.0f, 0.140f);
                const float angle = start + along / std::max(wall(middle), 0.06f);
                const glm::vec3 out = {std::cos(angle), 0, std::sin(angle)};

                // the ends stand off a little
                const float reach = wall(height) * uneven({out.x, out.z}, height) + off + (k == 0 ? 0.0f : rng.uniform(-0.002f, 0.010f) * (within ? -1.0f : 1.0f));
                const glm::vec3 above = glm::normalize(glm::vec3(0, 1, 0) + 0.3f * out);
                const glm::vec3 at = onRim ? out * (glm::mix(0.106f, 0.148f, level) * uneven({out.x, out.z}, 0.120f)) + glm::vec3(0, 0.121f + 0.6f * off + uplift({out.x, out.z}, 0.120f), 0)
                                           : out * reach + glm::vec3(0, height, 0);
                const glm::vec3 face = onRim ? above : glm::normalize((within ? -out : out) + glm::vec3(0, within ? 0.8f : height < 0.05f ? -0.8f : 0.1f, 0));
                const glm::vec3 across = glm::normalize(glm::cross(face, glm::vec3(-out.z, lean, out.x)) + twisted * face);
                const glm::vec3 end = tone * (k == 0 ? 1.0f : 0.8f);
                mb.vertex(at - across * wide, glm::normalize(face - 0.5f * across), end, VegetationMaterial::BARK);
                mb.vertex(at + across * wide, glm::normalize(face + 0.5f * across), end, VegetationMaterial::BARK);
            }
            for (uint32_t r = 0; r < 2; ++r) {
                mb.triangle(base + 2 * r, base + 2 * r + 2, base + 2 * r + 1);
                mb.triangle(base + 2 * r + 1, base + 2 * r + 2, base + 2 * r + 3);
            }
        }

        // the twigs lie around it, each a piece of a circle that leans and does not quite fit; the first ones are straight and carry it
        for (uint32_t t = 0; t < TWIGS; ++t) {
            const bool low = t < LOW;
            const float level = low ? 0.30f * (static_cast<float>(t) + rng.uniform()) / LOW : glm::mix(0.15f, 1.0f, (static_cast<float>(t - LOW) + rng.uniform()) / (TWIGS - LOW));

            // some of the upper ones are stalks in the hollow
            const bool within = !low && t % 3 == 0;
            const float height = within ? glm::mix(0.074f, 0.118f, level) : glm::mix(0.008f, 0.134f, std::sqrt(level));
            const float start = rng.uniform(0, 2.0f * PI);
            const float ring = (within ? glm::mix(0.050f, 0.102f, level) : glm::mix(0.075f, 0.156f, glm::smoothstep(0.0f, 0.6f, level))) * uneven({std::cos(start), std::sin(start)}, height);
            const float length = rng.uniform(0.17f, 0.36f) * (within ? 0.6f : 1.0f), turn = rng.uniform() < 0.5f ? 1.0f : -1.0f;
            const float lean = rng.uniform(-0.42f, 0.42f) * (within ? 0.5f : 1.0f), bent = rng.uniform(0.35f, 1.0f), radius = rng.uniform(0.0022f, 0.0050f);
            const glm::vec3 out = {std::cos(start), 0, std::sin(start)}, beside = {-turn * out.z, lean, turn * out.x};
            const glm::vec3 middle = out * (ring + rng.uniform(-0.012f, 0.016f)) + glm::vec3(0, height, 0), way = glm::normalize(beside);
            const glm::vec3 across = glm::normalize(glm::cross(way, out)), tone = (within ? glm::vec3(0.26f, 0.21f, 0.125f) : color) * rng.uniform(0.55f, 1.5f);
            const auto base = static_cast<uint32_t>(mb.mesh.vertices.size());
            for (int32_t k = -1; k <= 1; k += low ? 2 : 1) {
                const float u = 0.5f * static_cast<float>(k) * length;
                const glm::vec3 at = middle + way * u - out * (low ? 0.0f : 0.5f * bent * u * u / ring);
                for (uint32_t s = 0; s < 3; ++s) {
                    const float a = 2.0f * PI * static_cast<float>(s) / 3.0f;
                    const glm::vec3 n = std::cos(a) * out + std::sin(a) * across;
                    mb.vertex(at + n * radius * (k == 0 ? 1.0f : 0.55f), n, tone, VegetationMaterial::BARK);
                }
            }
            for (uint32_t r = 0; r < (low ? 1u : 2u); ++r) {
                for (uint32_t s = 0; s < 3; ++s) {
                    const uint32_t a = base + 3 * r + s, b = base + 3 * r + (s + 1) % 3;
                    mb.triangle(a, a + 3, b);
                    mb.triangle(b, a + 3, b + 3);
                }
            }
        }
        mb.mesh.flexibility = 0.0f;
        mb.mesh.castsShadow = false;
    }
} // namespace merutilm::biome::mesh
