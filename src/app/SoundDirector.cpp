//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "SoundDirector.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <glm/gtc/constants.hpp>
#include "WeatherCycle.hpp"
#include "terrain/Breakers.hpp"
#include "terrain/Climate.hpp"
#include "terrain/Drainage.hpp"
#include "terrain/SmokePlumes.hpp"

namespace merutilm::biome {

    namespace {
        using audio::SoundKey;

        template<typename... Biomes>
        bool isOne(const Biome biome, const Biomes... of) { return ((biome == of) || ...); }

        bool isBroadleaf(const Biome b) {
            return isOne(b, Biome::TEMPERATE_FOREST, Biome::AUTUMN, Biome::CHERRY, Biome::BIRCH, Biome::GINKGO, Biome::MOSS_FOREST, Biome::TEMPERATE_RAINFOREST);
        }

        bool isConiferous(const Biome b) { return isOne(b, Biome::CONIFEROUS, Biome::SNOWY_TAIGA, Biome::REDWOOD); }

        bool isWet(const Biome b) {
            return isOne(b, Biome::SWAMP, Biome::PEAT_BOG, Biome::MANGROVE, Biome::REEDS, Biome::RAINFOREST, Biome::CLOUD_FOREST, Biome::OASIS);
        }

        bool isIcy(const Biome b) { return isOne(b, Biome::GLACIER, Biome::ICE_SHELF); }

        /** Loose sand or snow without plants. */
        bool isBare(const Biome b) {
            return isOne(b, Biome::DESERT, Biome::DUNES, Biome::GRAVEL_DESERT, Biome::BADLANDS, Biome::CANYON, Biome::CACTUS_DESERT, Biome::SALT_FLAT,
                         Biome::SNOW, Biome::EXTREME, Biome::POLAR_DESERT, Biome::GLACIER, Biome::ICE_SHELF);
        }
    } // namespace

    SoundDirector::Survey SoundDirector::look(const uint32_t seed, const glm::vec2 xz) {
        Survey result;
        const calc::TerrainColumn column = calc::terrain_column(xz, seed);
        const float ground = calc::surface_height(column, seed);
        const BiomeSample sample = climate::sample(xz, ground, 1.0f, seed);
        result.temperature = sample.temperature;
        result.humidity = sample.humidity;
        result.biome = sample.primary;

        // only craters with lava glow
        for (const SmokePlume &plume: smokePlumesNear(seed, xz, 1800.0f, 4)) {
            const glm::vec2 way = glm::vec2(plume.vent.x, plume.vent.z) - xz;
            const float distance = glm::length(way), away = std::max(distance - plume.glow.x, 0.0f);
            const float strength = plume.glow.x > 0.0f ? 1.0f / (1.0f + away * away / 40000.0f) : 0.0f;
            if (strength > glm::length(result.lava)) result.lava = strength * way / std::max(distance, 1e-3f);
        }
        const auto treesOf = [](const Biome biome) { return std::min(BIOME_VEGETATION[static_cast<size_t>(biome)].trees * 130.0f, 1.0f); };
        const bool land = ground > 0.5f;
        if (land) {
            const float trees = glm::mix(treesOf(sample.primary), treesOf(sample.secondary), sample.blend);
            const Ground under = Footsteps::groundAt({xz.x, ground, xz.y}, seed, false);
            result.ground = under;
            result.meadow = under == Ground::GRASS ? 1.0f : under == Ground::LEAVES ? 0.6f : 0.0f;
            result.leaves = std::max(trees, 0.35f * result.meadow);
        }

        // the sea in 12 directions; only the shore roars, neither the open sea nor the land far from it
        constexpr uint32_t DIRECTIONS = 12;
        for (uint32_t i = 0; i < DIRECTIONS; ++i) {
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

    void SoundDirector::step(const Footsteps::Step &step, const Ground ground, const float water) {
        leftFoot = !leftFoot;
        const bool inWater = water > 0.35f || ground == Ground::WATER;
        if (inWater) soaked = 1.0f;

        // heard all the time: no louder than the land around
        constexpr float LOUDNESS = 0.5f;
        const float pan = leftFoot ? -0.15f : 0.15f, strength = LOUDNESS * (0.25f + 0.75f * step.strength);
        const Ground under = inWater ? Ground::WATER : ground;
        play(SoundKey::STEP, {.pan = pan, .strength = strength, .ground = under, .wet = soaked});

        // recorded steps are dry: a little of the recorded water goes with them until the shoes are, too. Takes for every ground
        // are the same ones for both
        const auto dry = recordings->find(SoundKey::STEP, under), wet = recordings->find(SoundKey::STEP, Ground::WATER);
        if (soaked > 0.0f && !wet.empty() && wet.data() != dry.data()) {
            play(SoundKey::STEP, {.pan = pan, .strength = 0.35f * soaked * strength, .ground = Ground::WATER});
        }
    }

    void SoundDirector::update(const float dt, const double time, const uint32_t seed, const Listener &listener, const Weather &weather,
                               const Lightning &lightning, const Wildlife &wildlife) {
        ear = listener.at;
        if (reading.valid() && reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            recordings = std::make_shared<const audio::Recordings>(reading.get());
            scape.setRecordings(recordings);
        }
        const glm::vec2 xz = {listener.at.x, listener.at.z};
        if (pending.valid() && pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) survey = pending.get();
        surveyPause -= dt;

        // s until wet shoes sound like dry ones again
        constexpr float DRYING = 10.0f;
        soaked = listener.underwater ? 1.0f : std::max(soaked - dt / DRYING, 0.0f);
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
            return audio::Source{.strength = strength, .way = way / std::max(glm::length(way), 1e-4f) * (1.0f - 0.7f * glm::smoothstep(0.5f, 1.0f, strength))};
        };
        const float warm = glm::smoothstep(9.0f, 17.0f, survey.temperature), night = glm::smoothstep(0.02f, -0.12f, listener.sun);
        audio::SoundState state;
        state.at = {listener.at.x, listener.at.z};
        state.right = {-std::cos(listener.yaw), std::sin(listener.yaw)};
        state.volume = listener.volume;
        state.wind = std::clamp(0.13f + 0.8f * storm + 0.35f * high + 0.5f * moving, 0.0f, 1.0f);
        state.leaves = survey.leaves * below;

        // above the clouds it is dry
        state.rain = rain * lightning.belowClouds(listener.at.y);
        state.grit = isBare(survey.biome) ? below : 0.0f;
        state.lava = source(survey.lava);
        state.cicadas = std::max(survey.leaves - 0.15f, 0.0f) * glm::smoothstep(19.0f, 26.0f, survey.temperature) *
                        glm::smoothstep(0.15f, 0.5f, listener.sun) * below * (1.0f - storm) * (1.0f - rain);
        state.surf = source(survey.surf);
        state.sea = weather.sea;
        state.waves = calc::shore_waves(calc::shore_shift(xz), 0.0f, weather.waves, weather.sea);
        state.period = calc::shore_period(weather.sea);
        state.river = source(survey.temperature > -4.0f ? survey.river * (1.0f + 0.8f * weather.flood) : glm::vec2(0.0f));
        state.fall = source(survey.temperature > -4.0f ? survey.fall : glm::vec2(0.0f));
        state.crickets = survey.meadow * warm * night * below * (1.0f - storm) * (1.0f - rain);
        state.cave = cave;
        state.underwater = listener.underwater ? 1.0f : 0.0f;
        scape.set(state);
        hearThunder(time, listener, lightning);
        hearThings(dt, listener, state.wind);
        if (!listener.underwater) hearAnimals(dt, listener, weather, wildlife);
    }

    void SoundDirector::hearThunder(const double time, const Listener &listener, const Lightning &lightning) {
        // m/s
        constexpr double SOUND = 340.0;
        const auto &strike = lightning.getStrike();
        if (strike && strike->start != lastStrike) {
            lastStrike = strike->start;
            const glm::dvec3 way = strike->foot - listener.at;
            const double distance = glm::length(way);
            const float deep = glm::smoothstep(4.0f, 60.0f, listener.depth);
            rumbles.push_back({.due = time + distance / SOUND,
                               .event = {.key = SoundKey::THUNDER,
                                         .distance = static_cast<float>(distance) * (strike->bolt ? 1.0f : 1.6f) + 3000.0f * deep,
                                         .at = {strike->foot.x, strike->foot.z},
                                         .aside = 0.6f,
                                         .strength = 1.0f - 0.8f * deep,
                                         .dice = strike->dice}});
        }

        // the thunder of a storm below the clouds does not come up through them
        const float heard = lightning.belowClouds(listener.at.y);
        for (Rumble &rumble: rumbles) {
            rumble.event.strength *= rumble.due <= time ? heard : 1.0f;
            if (rumble.due <= time && heard > 0.0f) send(rumble.event);
        }
        std::erase_if(rumbles, [&](const Rumble &rumble) { return rumble.due <= time; });
    }

    void SoundDirector::load(const std::filesystem::path &folder) { reading = std::async(std::launch::async, audio::Recordings::load, folder); }

    void SoundDirector::play(const SoundKey key, const glm::dvec3 &at, audio::SoundEvent more) {
        more.distance = static_cast<float>(glm::distance(at, ear));
        more.at = {at.x, at.z};
        more.aside = 1;
        play(key, more);
    }

    void SoundDirector::play(const SoundKey key, audio::SoundEvent more) {
        more.key = key;
        more.dice = static_cast<uint32_t>(random());
        send(more);
    }

    void SoundDirector::send(const audio::SoundEvent &event) {
        const bool computable = !audio::isCall(event.key) && !audio::isFootstep(event.key);
        if (computable || !recordings->find(event.key, event.ground).empty()) scape.play(event);
    }

    void SoundDirector::somewhere(const SoundKey key, const float nearest, const float farthest) {
        const float distance = nearest + (farthest - nearest) * share(), angle = glm::two_pi<float>() * share();
        play(key, ear + glm::dvec3(distance * std::cos(angle), 0.0f, distance * std::sin(angle)), {.strength = 0.7f + 0.3f * share()});
    }

    void SoundDirector::hearThings(const float dt, const Listener &listener, const float wind) {
        if (listener.underwater != wasUnderwater) {
            wasUnderwater = listener.underwater;
            play(SoundKey::SPLASH, {.strength = 0.3f + 0.7f * glm::smoothstep(1.0f, 12.0f, listener.speed)});
        }
        const bool land = listener.height < 40.0f && !listener.underwater;
        if (listener.depth > 10.0f) {
            if (happens(dt, 28.0f)) somewhere(SoundKey::PEBBLES, 5.0f, 60.0f);
        } else if (land) {
            if (survey.leaves > 0.4f && wind > 0.3f && happens(dt, 7.0f / wind)) somewhere(SoundKey::CREAK, 5.0f, 50.0f);
            if (isIcy(survey.biome) && happens(dt, 22.0f)) somewhere(SoundKey::ICE, 60.0f, 900.0f);
        }
    }

    void SoundDirector::hearAnimals(const float dt, const Listener &listener, const Weather &weather, const Wildlife &wildlife) {
        if (listener.depth > 8.0f) {
            if (happens(dt, 24.0f)) somewhere(SoundKey::BAT, 4.0f, 30.0f);
            return;
        }
        hearHerds(dt, listener, wildlife.getHerds());
        const float calm = 1.0f - glm::smoothstep(0.35f, 0.65f, weather.level);
        if (listener.height > 80.0f) return;
        const bool night = listener.sun < -0.05f;
        if (!night) {
            hearBirds(dt, listener, calm, wildlife);
        } else if (calm > 0.5f) {
            const bool forest = isBroadleaf(survey.biome) || isConiferous(survey.biome);
            const bool cold = isConiferous(survey.biome) || isOne(survey.biome, Biome::TUNDRA, Biome::MOSS_TUNDRA, Biome::HEATH);
            if (forest && happens(dt, 35.0f)) somewhere(SoundKey::OWL, 20.0f, 150.0f);
            if (cold && happens(dt, 90.0f)) somewhere(SoundKey::WOLF, 300.0f, 1500.0f);
        }

        // frogs like the dark and the rain, but not the cold
        const bool wet = isWet(survey.biome) || (glm::length(survey.river) > 0.3f && survey.meadow > 0.5f);
        if (wet && survey.temperature > 9.0f && (night || weather.level > 0.3f) && happens(dt, 1.4f)) somewhere(SoundKey::FROG, 5.0f, 70.0f);
    }

    std::optional<SoundKey> SoundDirector::voiceOf(const Mammal mammal, const bool alarm) {
        switch (mammal) {
            case Mammal::DEER: return alarm ? SoundKey::DEER : SoundKey::DEER_ROAR;
            case Mammal::REINDEER: return SoundKey::REINDEER;
            case Mammal::ANTELOPE: return alarm ? SoundKey::ANTELOPE : SoundKey::ANTELOPE_ROAR;
            case Mammal::BOAR: return alarm ? SoundKey::BOAR_WOOF : SoundKey::BOAR;
            case Mammal::WOLF: return alarm ? SoundKey::GROWL : SoundKey::WOLF;
            case Mammal::BEAR: return SoundKey::BEAR;
            case Mammal::IBEX: return SoundKey::IBEX;
            case Mammal::ELEPHANT: return alarm ? SoundKey::TRUMPET : SoundKey::RUMBLE;
            case Mammal::GIRAFFE: return SoundKey::GIRAFFE;
            case Mammal::CAMEL: return SoundKey::CAMEL;
            case Mammal::HARE: break;
        }
        return std::nullopt;
    }

    void SoundDirector::hearHerds(const float dt, const Listener &listener, const Herds &herds) {
        const glm::dvec2 eye = {listener.at.x, listener.at.z};
        hoofPause = std::max(hoofPause - dt, 0.0f);

        // the loudest step of the moment; large ones are heard from farther away
        const Herds::Footfall *loudest = nullptr;
        float strongest = 0;
        const auto sizeOf = [](const Herds::Footfall &step) { return std::sqrt(planOf(step.mammal).pelvis.y * step.scale); };
        const auto awayOf = [&](const Herds::Footfall &step) { return std::hypot(static_cast<float>(glm::distance(step.at, eye)), listener.height); };
        for (const Herds::Footfall &step: herds.getFootfalls()) {
            const float away = awayOf(step), size = sizeOf(step), strength = size * (0.35f + 0.65f * step.force) / (1.0f + away / 9.0f);
            if (away < 45.0f * size && strength > strongest) {
                strongest = strength;
                loudest = &step;
            }
        }
        if (loudest != nullptr && hoofPause <= 0.0f) {
            hoofPause = 0.035f;
            const MammalPlan &plan = planOf(loudest->mammal);
            const bool hard = plan.toes == 2 && loudest->mammal != Mammal::CAMEL;
            const float size = sizeOf(*loudest);
            const Ground ground = loudest->mammal == Mammal::IBEX ? Ground::ROCK : survey.ground;
            const glm::dvec3 at = {loudest->at.x, listener.at.y - static_cast<double>(listener.height), loudest->at.y};
            play(hard ? SoundKey::HOOF : SoundKey::PAD, at,
                 {.strength = std::min(size * (0.45f + 0.75f * loudest->force), 1.6f), .ground = ground, .size = size});

            // the sinews in the feet of a reindeer snap at each step
            if (loudest->mammal == Mammal::REINDEER && awayOf(*loudest) < 25.0f) play(SoundKey::CLICK, at, {.strength = 0.5f});
        }
        for (const Herds::Cry &cry: herds.getCries()) {
            const auto voice = voiceOf(cry.mammal, cry.alarm);
            if (voice && glm::distance(cry.at, listener.at) < 700.0) play(*voice, cry.at, {.strength = 0.8f, .size = cry.scale});
        }
    }

    void SoundDirector::hearBirds(const float dt, const Listener &listener, const float calm, const Wildlife &wildlife) {
        birdPause -= dt;
        if (birdPause > 0.0f || calm < 0.3f) return;
        const auto sing = [&](const SoundKey key, const float farthest) {
            somewhere(key, 10.0f, farthest);
            birdPause = 9.0f + 9.0f * share();
        };

        // hidden in the trees; most of them sing in the morning
        const float trees = std::max(survey.leaves - 0.2f, 0.0f) / 0.8f, morning = 1.0f - glm::smoothstep(0.0f, 0.5f, listener.sun);
        const bool warm = survey.temperature > 2.0f, leafy = isBroadleaf(survey.biome);
        if (warm && trees > 0.05f && happens(dt, (22.0f - 10.0f * morning) / trees)) {
            sing(SoundKey::SONG, 70.0f);
        } else if (warm && leafy && happens(dt, 110.0f)) {
            sing(SoundKey::CUCKOO, 220.0f);
        } else if (warm && leafy && happens(dt, 90.0f)) {
            sing(SoundKey::DOVE, 80.0f);
        } else if ((leafy || isConiferous(survey.biome)) && happens(dt, 80.0f)) {
            sing(SoundKey::WOODPECKER, 120.0f);
        } else if ((survey.meadow > 0.5f || isConiferous(survey.biome)) && survey.temperature < 20.0f && happens(dt, 100.0f)) {
            sing(SoundKey::CROW, 200.0f);
        } else if (happens(dt, 14.0f)) {
            // one of those in the sky
            std::vector<const Animal *> callers;
            for (const Animal &animal: wildlife.getAnimals()) {
                if (animal.call != BirdCall::NONE && glm::distance(animal.at, listener.at) < 260.0) callers.push_back(&animal);
            }
            if (!callers.empty()) {
                const Animal &caller = *callers[static_cast<size_t>(share() * 0.999f * static_cast<float>(callers.size()))];
                const SoundKey key = caller.call == BirdCall::HONK ? SoundKey::HONK : caller.call == BirdCall::GULL ? SoundKey::GULL : caller.call == BirdCall::EAGLE ? SoundKey::EAGLE : SoundKey::SONG;
                play(key, caller.at, {.strength = 0.7f});
                birdPause = 9.0f + 9.0f * share();
            }
        }
    }
} // namespace merutilm::biome
