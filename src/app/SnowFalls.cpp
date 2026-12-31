//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "SnowFalls.hpp"

#include <algorithm>
#include <cmath>
#include "terrain/Density.hpp"
#include "terrain/Wind.hpp"

namespace merutilm::biome {

    float SnowFalls::share() { return std::uniform_real_distribution(0.0f, 1.0f)(random); }

    bool SnowFalls::isBare(const uint64_t host, const uint32_t bough) const {
        const auto found = boughs.find(host);
        return found != boughs.end() && (found->second >> bough & 1u) != 0u;
    }

    void SnowFalls::update(const float dt, const float time, const float gale, const uint32_t seed, const glm::dvec3 &camera,
                           const std::span<const SnowHost> hosts, const std::optional<float> nearest) {
        // s between two of them in calm air
        constexpr float PAUSE = 42.0f;
        for (Fall &fall: falls) fall.age += dt;
        std::erase_if(falls, [](const Fall &fall) { return fall.age > DURATION; });
        regrow(dt, camera, hosts);
        if (hosts.empty()) return;
        if (nearest) {
            const SnowHost *best = nullptr;
            uint32_t chosen = 0;
            float error = 1e9f;
            for (const SnowHost &host: hosts) {
                for (uint32_t b = 0; b < host.boughs.size(); ++b) {
                    const float off = std::abs(static_cast<float>(glm::distance(host.endOf(b), camera)) - *nearest);
                    if (off < error && !isBare(SnowHost::keyOf(host.position), b)) {
                        error = off;
                        best = &host;
                        chosen = b;
                    }
                }
            }
            if (best != nullptr) letGo(*best, chosen, time, gale, seed);
            return;
        }

        // the gusts shake them, a gale all the more
        const float force = calc::wind_force({static_cast<float>(camera.x), static_cast<float>(camera.z)}, time, gale);
        patience -= dt / PAUSE * force / 0.6f * (1.0f + 1.6f * gale);
        const auto most = static_cast<size_t>(glm::mix(static_cast<float>(MOST_CALM), static_cast<float>(MOST), gale));
        if (patience > 0.0f || falls.size() >= most) return;
        patience = -std::log(1.0f - 0.95f * share());
        const SnowHost &host = hosts[std::min(static_cast<size_t>(share() * static_cast<float>(hosts.size())), hosts.size() - 1)];
        const auto bough = std::min(static_cast<uint32_t>(share() * static_cast<float>(host.boughs.size())), static_cast<uint32_t>(host.boughs.size()) - 1u);

        // none there: soon another is tried
        const bool heavy = !isBare(SnowHost::keyOf(host.position), bough) && bare.size() < REMEMBERED;
        if (!heavy || !letGo(host, bough, time, gale, seed)) patience = 0.02f;
    }

    void SnowFalls::regrow(const float dt, const glm::dvec3 &camera, const std::span<const SnowHost> hosts) {
        // m: nearer than that one would see it appear
        constexpr float WATCHED = 15.0f;
        const auto watched = [&](const Bare &b) {
            return glm::distance(b.at, camera) < WATCHED && std::ranges::any_of(hosts, [&b](const SnowHost &host) { return SnowHost::keyOf(host.position) == b.host; });
        };
        for (Bare &b: bare) b.left -= dt;
        const size_t before = bare.size();
        std::erase_if(bare, [&](const Bare &b) { return b.left <= 0.0f && !watched(b); });

        // room for the next one: the oldest that nobody watches, or the farthest one
        if (bare.size() >= REMEMBERED) {
            const auto oldest = std::ranges::find_if_not(bare, watched);
            bare.erase(oldest != bare.end() ? oldest : std::ranges::max_element(bare, {}, [&camera](const Bare &b) { return glm::distance(b.at, camera); }));
        }
        if (bare.size() == before) return;
        boughs.clear();
        for (const Bare &b: bare) boughs[b.host] |= 1u << b.bough;
    }

    bool SnowFalls::letGo(const SnowHost &host, const uint32_t bough, const float time, const float gale, const uint32_t seed) {
        // m above the ground
        constexpr float LOWEST = 0.8f;
        const glm::dvec3 from = host.endOf(bough);
        const glm::vec2 xz = {static_cast<float>(from.x), static_cast<float>(from.z)};
        const float ground = calc::surface_height(xz.x, xz.y, seed);
        if (from.y < ground + LOWEST) return false;
        falls.push_back({.from = from,
                         .ground = ground,
                         .drift = calc::WIND_DIRECTION * calc::wind_force(xz, time, gale) * glm::mix(0.7f, 2.2f, gale),
                         .size = host.boughs[bough].w * host.scale});
        const uint64_t key = SnowHost::keyOf(host.position);
        bare.push_back({.host = key, .bough = bough, .at = from, .left = glm::mix(240.0f, 480.0f, share())});
        boughs[key] |= 1u << bough;
        return true;
    }
} // namespace merutilm::biome
