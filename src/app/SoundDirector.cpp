//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "SoundDirector.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include "WeatherCycle.hpp"
#include "terrain/Climate.hpp"
#include "terrain/Drainage.hpp"

namespace merutilm::biome {

    float SoundDirector::panOf(const glm::vec2 direction, const float yaw) {
        const float length = glm::length(direction);
        return length > 1e-4f ? glm::dot(direction / length, glm::vec2(-std::cos(yaw), std::sin(yaw))) : 0.0f;
    }

    SoundDirector::Survey SoundDirector::look(const uint32_t seed, const glm::vec2 xz) {
        Survey result;
        const calc::TerrainColumn column = calc::terrain_column(xz, seed);
        const float ground = calc::surface_height(column, seed);
        const BiomeSample sample = climate::sample(xz, ground, 1.0f, seed);
        result.temperature = sample.temperature;
        result.humidity = sample.humidity;
        const auto treesOf = [](const Biome biome) { return std::min(BIOME_VEGETATION[static_cast<size_t>(biome)].trees * 130.0f, 1.0f); };
        const bool land = ground > 0.5f;
        if (land) {
            const float trees = glm::mix(treesOf(sample.primary), treesOf(sample.secondary), sample.blend);
            const Ground under = Footsteps::groundAt({xz.x, ground, xz.y}, seed, false);
            result.meadow = under == Ground::GRASS ? 1.0f : under == Ground::LEAVES ? 0.6f : 0.0f;
            result.leaves = std::max(trees, 0.35f * result.meadow);
        }

        // the sea in 12 directions; only the shore roars, neither the open sea nor the land far from it
        constexpr int DIRECTIONS = 12;
        for (int i = 0; i < DIRECTIONS; ++i) {
            const float angle = 6.2831853f * static_cast<float>(i) / DIRECTIONS;
            const glm::vec2 way = {std::sin(angle), std::cos(angle)};
            bool before = land;
            float reached = 0;
            for (const float distance: {15.0f, 40.0f, 90.0f, 180.0f, 320.0f}) {
                float mountain = 0;
                const bool dry = calc::base_height_dry(xz + way * distance, seed, &mountain) > 0.0f;
                if (dry != before && reached == 0.0f) reached = distance;
                before = dry;
            }
            if (reached > 0.0f) result.surf += way * (land ? 1.0f : -1.0f) / (1.0f + reached * reached / 3600.0f);
        }

        // a bay is louder than a straight coast
        const float loud = glm::length(result.surf);
        result.surf *= loud > 0.0f ? std::min(loud / 2.6f, 1.0f) / loud : 0.0f;

        // the nearest stream, and the falls of all of them
        const calc::WaterNearby nearby = calc::water_nearby(xz, seed);
        float nearest = 1e9f;
        glm::vec2 stream = {};
        for (const uint32_t index: nearby.channels) {
            const calc::ChannelSegment &segment = nearby.tile->segments[index];
            const glm::vec2 along = segment.to - segment.from;
            const float share = std::clamp(glm::dot(xz - segment.from, along) / std::max(glm::dot(along, along), 1e-3f), 0.0f, 1.0f);
            const glm::vec2 way = segment.from + along * share - xz;
            const float bank = std::max(glm::length(way) - glm::mix(segment.halfWidth.x, segment.halfWidth.y, share), 0.0f);
            if (bank < nearest) {
                nearest = bank;
                stream = way;
            }
        }
        if (nearest < 200.0f) result.river = glm::normalize(stream + 1e-4f) / (1.0f + nearest * nearest / 400.0f);
        if (nearby.tile != nullptr) {
            for (const calc::ChannelLip &lip: nearby.tile->lips) {
                const glm::vec2 way = lip.xz - xz;
                const float distance = glm::length(way), drop = lip.upper - lip.lower;
                const float strength = std::min(0.25f + drop / 40.0f, 1.0f) / (1.0f + distance * distance / (900.0f + 90.0f * drop));
                if (distance < 700.0f && strength > glm::length(result.fall)) result.fall = strength * way / std::max(distance, 1e-3f);
            }
        }
        return result;
    }

    void SoundDirector::step(const Footsteps::Step &step, const Ground ground) {
        scape.play({.kind = audio::SoundEvent::Kind::STEP,
                    .pan = step.left ? -0.15f : 0.15f,
                    .strength = 0.25f + 0.75f * step.strength,
                    .dice = static_cast<uint32_t>(random()),
                    .ground = ground});
    }

    void SoundDirector::update(const float dt, const double time, const uint32_t seed, const Listener &listener, const Weather &weather,
                               const Lightning &lightning, const Wildlife &wildlife) {
        const glm::vec2 xz = {listener.at.x, listener.at.z};
        if (pending.valid() && pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) survey = pending.get();
        surveyPause -= dt;
        if (!pending.valid() && surveyPause <= 0.0f) {
            surveyPause = 0.5f;
            pending = std::async(std::launch::async, look, seed, xz);
        }

        // the ground sounds fade with the height, the wind grows; a flight makes wind of its own
        const float below = 1.0f / (1.0f + std::pow(std::max(listener.height - 2.0f, 0.0f) / 45.0f, 2.0f));
        const float high = glm::smoothstep(400.0f, 5000.0f, static_cast<float>(listener.at.y));
        const float storm = glm::smoothstep(0.35f, 1.0f, weather.level);
        const float moving = glm::smoothstep(10.0f, 120.0f, listener.speed);
        const float rain = survey.temperature > 0.5f ? WeatherCycle::rainAt(xz, survey.humidity, static_cast<float>(time), seed, weather.level) : 0.0f;
        const float cave = glm::smoothstep(4.0f, 14.0f, listener.depth);
        const auto source = [&](const glm::vec2 way) {
            const float strength = glm::length(way) * below * (1.0f - cave);

            // right beside it the sound comes from everywhere
            return audio::Source{.strength = strength, .pan = panOf(way, listener.yaw) * (1.0f - 0.7f * glm::smoothstep(0.5f, 1.0f, strength))};
        };
        const float warm = glm::smoothstep(9.0f, 17.0f, survey.temperature), night = glm::smoothstep(0.02f, -0.12f, listener.sun);
        audio::SoundState state;
        state.volume = listener.volume;
        state.wind = std::clamp(0.13f + 0.8f * storm + 0.35f * high + 0.5f * moving, 0.0f, 1.0f);
        state.leaves = survey.leaves * below;
        state.rain = rain * (1.0f - high);
        state.surf = source(survey.surf);
        state.sea = weather.sea;
        state.river = source(survey.temperature > -4.0f ? survey.river : glm::vec2(0.0f));
        state.fall = source(survey.temperature > -4.0f ? survey.fall : glm::vec2(0.0f));
        state.crickets = survey.meadow * warm * night * below * (1.0f - storm) * (1.0f - rain);
        state.cave = cave;
        state.underwater = listener.underwater ? 1.0f : 0.0f;
        scape.set(state);
        hearThunder(time, listener, lightning);
        if (!listener.underwater && cave < 0.5f) hearAnimals(dt, listener, weather, wildlife);
    }

    void SoundDirector::hearThunder(const double time, const Listener &listener, const Lightning &lightning) {
        // m/s
        constexpr double SOUND = 340.0;
        const auto &strike = lightning.getStrike();
        if (strike && strike->start != lastStrike) {
            lastStrike = strike->start;
            const glm::dvec3 way = strike->foot - listener.at;
            const double distance = glm::length(glm::dvec2(way.x, way.z));
            const float deep = glm::smoothstep(4.0f, 60.0f, listener.depth);
            rumbles.push_back({.due = time + distance / SOUND,
                               .event = {.kind = audio::SoundEvent::Kind::THUNDER,
                                         .distance = static_cast<float>(distance) * (strike->bolt ? 1.0f : 1.6f) + 3000.0f * deep,
                                         .pan = panOf({way.x, way.z}, listener.yaw) * 0.6f,
                                         .strength = 1.0f - 0.8f * deep,
                                         .dice = strike->dice}});
        }
        for (const Rumble &rumble: rumbles) {
            if (rumble.due <= time) scape.play(rumble.event);
        }
        std::erase_if(rumbles, [&](const Rumble &rumble) { return rumble.due <= time; });
    }

    void SoundDirector::hearAnimals(const float dt, const Listener &listener, const Weather &weather, const Wildlife &wildlife) {
        const bool quiet = listener.sun < -0.05f || weather.level > 0.6f;

        // songbirds sit hidden in the trees; most of them sing in the morning
        songPause -= dt;
        if (songPause <= 0.0f) {
            const float trees = std::max(survey.leaves - 0.2f, 0.0f) / 0.8f;
            const bool sings = !quiet && listener.height < 60.0f && survey.temperature > 2.0f && share() < trees;
            const float eager = 1.0f + 1.5f * (1.0f - glm::smoothstep(0.0f, 0.5f, listener.sun));
            songPause = (0.5f + 4.5f * share() * share()) / eager;
            if (sings) {
                scape.play({.kind = audio::SoundEvent::Kind::SONG, .distance = 8.0f + 60.0f * share(), .pan = 2.0f * share() - 1.0f, .strength = 0.6f + 0.4f * share(), .dice = static_cast<uint32_t>(random())});
            }
        }

        // one of the birds in the sky
        callPause -= dt;
        if (callPause <= 0.0f) {
            callPause = 0.6f + 2.5f * share();
            std::vector<const Animal *> callers;
            for (const Animal &animal: wildlife.getAnimals()) {
                if (animal.call != BirdCall::NONE && glm::distance(animal.at, listener.at) < 420.0) callers.push_back(&animal);
            }
            if (!callers.empty()) {
                const Animal &caller = *callers[static_cast<size_t>(share() * 0.999f * static_cast<float>(callers.size()))];
                const glm::vec3 way = caller.at - listener.at;
                using Kind = audio::SoundEvent::Kind;
                const Kind kind = caller.call == BirdCall::HONK ? Kind::HONK : caller.call == BirdCall::GULL ? Kind::GULL : caller.call == BirdCall::EAGLE ? Kind::EAGLE : Kind::SONG;
                scape.play({.kind = kind, .distance = glm::length(way), .pan = panOf({way.x, way.z}, listener.yaw), .strength = 0.8f, .dice = static_cast<uint32_t>(random())});

                // an eagle calls seldom
                if (kind == Kind::EAGLE) callPause += 8.0f + 10.0f * share();
            }
        }
    }
} // namespace merutilm::biome
