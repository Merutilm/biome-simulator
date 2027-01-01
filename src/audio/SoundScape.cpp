//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "SoundScape.hpp"

#include <algorithm>
#include <cstdint>

namespace merutilm::biome::audio {

    namespace {
        constexpr float DT = 1.0f / SAMPLE_RATE;

        /** Share of a sound from one side for an ear, of the same power everywhere. */
        float side(const float pan, const bool left) {
            const float angle = (std::clamp(pan, -1.0f, 1.0f) * 0.8f + 1.0f) * 0.7853982f;
            return 1.4142136f * (left ? std::cos(angle) : std::sin(angle));
        }

        float smooth(const float from, const float to, const float x) {
            const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        /** A hump from 0 over 1 to 0 for t = 0 .. 1. */
        float hump(const float t) {
            const float s = t > 0.0f && t < 1.0f ? std::sin(3.14159265f * t) : 0.0f;
            return s * s;
        }

        Call callOf(const SoundKey key) {
            switch (key) {
                case SoundKey::HONK: return {.pitch = 430, .note = 0.32f, .pause = 0.10f, .least = 1, .most = 3, .glide = -0.15f, .breaks = 0.75f, .edge = 0.9f, .rough = 0.25f, .breath = 0.15f, .tract = 15, .open = 0.8f, .attack = 0.015f, .loudness = 0.49f, .carry = 30};
                case SoundKey::GULL: return {.pitch = 950, .spread = 0.13f, .note = 0.30f, .pause = 0.09f, .least = 3, .most = 8, .glide = -0.45f, .arch = 0.45f, .edge = 0.8f, .rough = 0.18f, .breath = 0.12f, .tract = 8.5f, .open = 0.9f, .attack = 0.02f, .loudness = 0.46f, .carry = 30};
                case SoundKey::EAGLE: return {.pitch = 2400, .spread = 0.08f, .note = 0.17f, .pause = 0.10f, .least = 4, .most = 9, .glide = -0.35f, .arch = 0.12f, .edge = 0.25f, .rough = 0.08f, .breath = 0.10f, .tract = 5, .attack = 0.012f, .decay = 0.8f, .loudness = 0.41f, .carry = 30};
                case SoundKey::OWL: return {.pitch = 350, .spread = 0.15f, .note = 0.42f, .pause = 0.38f, .least = 2, .most = 5, .glide = -0.08f, .arch = 0.10f, .edge = 0.06f, .rough = 0.03f, .breath = 0.05f, .tract = 22, .open = 0.1f, .attack = 0.06f, .loudness = 0.44f, .carry = 60};
                case SoundKey::CUCKOO: return {.pitch = 660, .spread = 0.05f, .note = 0.24f, .pause = 0.24f, .least = 6, .most = 14, .glide = -0.05f, .arch = 0.03f, .interval = 0.80f, .edge = 0.04f, .rough = 0.02f, .breath = 0.04f, .tract = 13, .open = 0.2f, .attack = 0.03f, .loudness = 0.34f, .carry = 70};
                case SoundKey::CROW: return {.pitch = 420, .spread = 0.12f, .note = 0.32f, .pause = 0.18f, .least = 2, .most = 5, .glide = -0.25f, .arch = 0.18f, .rough = 0.75f, .breath = 0.45f, .flutter = 70, .depth = 0.5f, .tract = 11, .open = 0.9f, .attack = 0.012f, .loudness = 0.60f, .carry = 60};
                case SoundKey::DOVE: return {.pitch = 470, .spread = 0.08f, .note = 0.36f, .pause = 0.14f, .least = 3, .most = 6, .glide = -0.10f, .arch = 0.16f, .interval = 0.88f, .edge = 0.05f, .rough = 0.05f, .breath = 0.05f, .flutter = 22, .depth = 0.20f, .tract = 17, .open = 0.1f, .attack = 0.05f, .loudness = 0.38f, .carry = 40};
                case SoundKey::FROG: return {.pitch = 130, .spread = 0.35f, .note = 0.24f, .pause = 0.22f, .least = 1, .most = 5, .glide = 0.15f, .rough = 0.35f, .breath = 0.15f, .flutter = 38, .depth = 0.75f, .tract = 9, .open = 0.4f, .attack = 0.02f, .loudness = 0.84f, .carry = 25};
                case SoundKey::WOLF: return {.pitch = 340, .spread = 0.18f, .note = 4.40f, .pause = 0.8f, .glide = -0.35f, .arch = 0.55f, .edge = 0.25f, .rough = 0.05f, .breath = 0.05f, .tract = 24, .stretch = 0.10f, .open = 0.5f, .attack = 0.35f, .decay = 0.2f, .loudness = 0.44f, .carry = 420};
                case SoundKey::DEER: return {.pitch = 480, .spread = 0.15f, .note = 0.30f, .pause = 0.55f, .least = 1, .most = 3, .glide = -0.70f, .arch = 0.10f, .rough = 0.60f, .breath = 0.60f, .tract = 24, .open = 0.9f, .attack = 0.008f, .decay = 2.0f, .loudness = 0.65f, .carry = 45};
                case SoundKey::BAT: return {.pitch = 8200, .spread = 0.15f, .note = 0.03f, .pause = 0.05f, .least = 5, .most = 12, .glide = -0.80f, .edge = 0, .rough = 0, .breath = 0, .attack = 0.003f, .loudness = 0.12f, .carry = 15};
                case SoundKey::DEER_ROAR: return {.pitch = 118, .spread = 0.18f, .note = 1.70f, .pause = 0.45f, .least = 1, .most = 5, .glide = -0.30f, .arch = 0.35f, .rough = 0.42f, .breath = 0.30f, .tract = 46, .stretch = 0.42f, .open = 0.8f, .attack = 0.09f, .loudness = 0.44f, .carry = 160};
                case SoundKey::REINDEER: return {.pitch = 52, .spread = 0.15f, .note = 0.24f, .pause = 0.20f, .least = 2, .most = 8, .glide = -0.25f, .arch = 0.10f, .rough = 0.70f, .breath = 0.55f, .flutter = 21, .depth = 0.5f, .tract = 38, .open = 0.35f, .attack = 0.02f, .decay = 0.9f, .loudness = 0.64f, .carry = 50};
                case SoundKey::ANTELOPE: return {.pitch = 260, .note = 0.17f, .pause = 0.45f, .least = 1, .most = 3, .glide = -0.5f, .rough = 0.8f, .voiced = 0.10f, .breath = 2.2f, .flutter = 55, .depth = 0.5f, .tract = 15, .open = 0.3f, .attack = 0.006f, .decay = 2.5f, .loudness = 0.49f, .carry = 45};
                case SoundKey::ANTELOPE_ROAR: return {.pitch = 50, .spread = 0.12f, .note = 0.42f, .pause = 0.16f, .least = 3, .most = 8, .glide = -0.20f, .arch = 0.20f, .interval = 1.12f, .rough = 0.55f, .breath = 0.55f, .flutter = 26, .depth = 0.35f, .tract = 31, .open = 0.8f, .attack = 0.03f, .loudness = 0.56f, .carry = 60};
                case SoundKey::BOAR: return {.pitch = 68, .spread = 0.20f, .note = 0.20f, .pause = 0.24f, .least = 2, .most = 8, .glide = -0.35f, .arch = 0.25f, .rough = 0.60f, .breath = 0.50f, .flutter = 32, .depth = 0.6f, .tract = 30, .open = 0.25f, .attack = 0.015f, .decay = 1.0f, .loudness = 0.81f, .carry = 30};
                case SoundKey::BOAR_WOOF: return {.pitch = 130, .spread = 0.15f, .note = 0.19f, .pause = 0.35f, .least = 1, .most = 2, .glide = -0.80f, .rough = 0.75f, .breath = 1.10f, .tract = 28, .open = 0.8f, .attack = 0.006f, .decay = 2.4f, .loudness = 0.70f, .carry = 45};
                case SoundKey::GROWL: return {.pitch = 62, .spread = 0.15f, .note = 1.60f, .pause = 0.35f, .least = 1, .most = 2, .glide = 0.10f, .arch = 0.20f, .rough = 0.80f, .breath = 0.40f, .flutter = 27, .depth = 0.45f, .tract = 22, .open = 0.35f, .attack = 0.15f, .decay = 0.2f, .loudness = 0.78f, .carry = 30};
                case SoundKey::BEAR: return {.pitch = 78, .spread = 0.15f, .note = 0.60f, .pause = 0.22f, .least = 1, .most = 4, .glide = -0.35f, .arch = 0.30f, .rough = 0.95f, .breath = 1.00f, .flutter = 24, .depth = 0.4f, .tract = 34, .open = 0.9f, .attack = 0.05f, .decay = 0.7f, .loudness = 0.66f, .carry = 45};
                case SoundKey::IBEX: return {.pitch = 3000, .spread = 0.08f, .note = 0.14f, .pause = 0.9f, .least = 1, .most = 2, .glide = -0.55f, .arch = 0.15f, .edge = 0.10f, .rough = 0.15f, .breath = 0.45f, .tract = 12, .attack = 0.006f, .decay = 1.8f, .loudness = 0.32f, .carry = 120};
                case SoundKey::TRUMPET: return {.pitch = 370, .spread = 0.12f, .note = 1.10f, .pause = 0.25f, .least = 1, .most = 2, .glide = -0.20f, .arch = 0.50f, .rough = 0.48f, .breath = 0.40f, .flutter = 44, .depth = 0.35f, .tract = 13, .open = 1.0f, .attack = 0.035f, .decay = 0.3f, .loudness = 0.67f, .carry = 200};
                case SoundKey::RUMBLE: return {.pitch = 19, .spread = 0.15f, .note = 3.20f, .pause = 0.7f, .least = 1, .most = 2, .glide = -0.10f, .arch = 0.35f, .rough = 0.15f, .breath = 0.12f, .tract = 105, .open = 0.4f, .attack = 0.40f, .decay = 0.2f, .loudness = 0.56f, .carry = 120};
                case SoundKey::GIRAFFE: return {.pitch = 85, .spread = 0.12f, .note = 0.42f, .pause = 0.5f, .least = 1, .most = 2, .glide = -0.4f, .rough = 0.8f, .voiced = 0.25f, .breath = 1.80f, .flutter = 31, .depth = 0.7f, .tract = 42, .open = 0.4f, .attack = 0.015f, .decay = 1.6f, .loudness = 0.62f, .carry = 40};
                case SoundKey::CAMEL: return {.pitch = 105, .spread = 0.18f, .note = 1.60f, .pause = 0.35f, .least = 1, .most = 3, .glide = -0.30f, .arch = 0.45f, .rough = 0.50f, .breath = 0.30f, .flutter = 15, .depth = 0.6f, .tract = 40, .stretch = -0.12f, .open = 0.9f, .attack = 0.12f, .decay = 0.4f, .loudness = 0.67f, .carry = 70};
                default: return {};
            }
        }

        /** m, at which a sound has half its strength. */
        float carryOf(const SoundKey key) {
            switch (key) {
                case SoundKey::THUNDER: return 5000.0f;
                case SoundKey::STEP:
                case SoundKey::HOOF:
                case SoundKey::PAD: return 9.0f;
                case SoundKey::ICE: return 250.0f;
                case SoundKey::SONG:
                case SoundKey::CLICK:
                case SoundKey::WOODPECKER:
                case SoundKey::SPLASH:
                case SoundKey::CREAK:
                case SoundKey::PEBBLES: return 30.0f;
                default: return callOf(key).carry;
            }
        }

        /** What is left of a sound at the place of the listener. */
        float leftOf(const SoundEvent &event) { return 1.0f / (1.0f + event.distance / carryOf(event.key)); }
    } // namespace

    void SoundScape::set(const SoundState &state) {
        const std::lock_guard lock(mutex);
        wanted = state;
    }

    void SoundScape::setRecordings(std::shared_ptr<const Recordings> next) {
        const std::lock_guard lock(mutex);
        offered = std::move(next);
    }

    void SoundScape::play(const SoundEvent &event) {
        const std::lock_guard lock(mutex);
        if (arrived.size() < MAX_VOICES) arrived.push_back(event);
    }

    void SoundScape::render(const std::span<float> interleaved) {
        // left and right of 5 ms
        constexpr size_t BLOCK = 2 * 256;
        for (size_t at = 0; at < interleaved.size(); at += BLOCK) {
            renderBlock(interleaved.subspan(at, std::min(BLOCK, interleaved.size() - at)));
        }
    }

    void SoundScape::renderBlock(const std::span<float> interleaved) {
        std::vector<SoundEvent> events;
        SoundState target;
        std::shared_ptr<const Recordings> latest;
        {
            const std::lock_guard lock(mutex);
            events.swap(arrived);
            target = wanted;
            latest = offered;
        }
        if (latest != recordings) {
            std::erase_if(voices, [](const Voice &voice) { return voice.recording != nullptr; });
            recordings = std::move(latest);
        }
        for (const SoundEvent &event: events) {
            // the oldest one makes room
            if (voices.size() >= MAX_VOICES) voices.erase(voices.begin());
            voices.push_back(begin(event));
            voices.back().sides = sidesOf(event);
        }
        const float dt = static_cast<float>(interleaved.size() / 2) * DT;
        const auto glide = [&](float &value, const float to, const float seconds) { value = Glide{value}.toward(to, dt, seconds); };
        const auto glideSource = [&](Source &source, const Source &to) {
            glide(source.strength, to.strength, 0.6f);
            glide(source.way.x, to.way.x, 0.25f);
            glide(source.way.y, to.way.y, 0.25f);
        };

        // the head turns between two frames of the picture, too
        now.at = target.at;
        glide(now.right.x, target.right.x, 0.02f);
        glide(now.right.y, target.right.y, 0.02f);
        const float volume = now.volume;
        glide(now.volume, target.volume, 0.25f);
        glide(now.wind, target.wind, 0.8f);
        glide(now.leaves, target.leaves, 0.8f);
        glide(now.rain, target.rain, 1.0f);
        glide(now.sea, target.sea, 2.0f);
        glide(now.crickets, target.crickets, 1.5f);
        glide(now.cave, target.cave, 0.5f);
        glide(now.underwater, target.underwater, 0.08f);
        glideSource(now.surf, target.surf);
        glideSource(now.river, target.river);
        glideSource(now.fall, target.fall);
        glideSource(now.lava, target.lava);
        glide(now.grit, target.grit, 1.0f);
        glide(now.cicadas, target.cicadas, 1.5f);
        tune(dt);

        std::vector<std::array<float, 2>> sides;
        sides.reserve(voices.size());
        for (const Voice &voice: voices) sides.push_back(sidesOf(voice.event));
        const size_t frames = interleaved.size() / 2;

        // in step with the breakers that one sees
        waves += std::remainder(static_cast<double>(target.waves) - waves, 1.0) * (1.0 - std::exp(-static_cast<double>(dt) / 0.5));
        for (size_t i = 0; i < frames; ++i) {
            const float share = static_cast<float>(i) / static_cast<float>(frames);

            // the waves run up the beach, each one of its own height, and roar most when they arrive
            waves += DT / target.period;
            const double beats = waves + 0.3, beat = beats - std::floor(beats);
            const auto wave = static_cast<float>(beat);
            const float height = 0.65f + 0.35f * static_cast<float>(std::sin(2.39996 * std::floor(beats)));
            const float roll = height * (wave < 0.3f ? smooth(0.0f, 0.3f, wave) * wave / 0.3f : std::exp(-(wave - 0.3f) * 4.5f));
            std::array<float, 2> mix = {}, sent = {};
            for (size_t e = 0; e < 2; ++e) mix[e] = ambience(ears[e], e == 0, roll);
            for (size_t v = 0; v < voices.size(); ++v) {
                Voice &voice = voices[v];
                const float x = sound(voice);

                // what comes from far away has been reflected on its way
                const bool far = voice.event.key == SoundKey::THUNDER || voice.event.key == SoundKey::WOLF || voice.event.key == SoundKey::OWL ||
                                 voice.event.key == SoundKey::DEER_ROAR || voice.event.key == SoundKey::TRUMPET;
                const float echoes = far ? 0.30f : 0.05f;
                for (size_t e = 0; e < 2; ++e) {
                    const float heard = x * (voice.sides[e] + (sides[v][e] - voice.sides[e]) * share);
                    mix[e] += heard;
                    sent[e] += heard * echoes;
                }
            }
            const float loud = volume + (now.volume - volume) * share;
            for (size_t e = 0; e < 2; ++e) {
                Ear &ear = ears[e];

                // in a cave everything comes back from the walls
                float out = mix[e] + ear.echo.feed(sent[e] + 0.45f * now.cave * mix[e]);
                if (now.underwater > 0.001f) {
                    ear.water.feed(out);
                    ear.water2.feed(ear.water.low);
                    out += (1.6f * ear.water2.low - out) * now.underwater;
                }
                interleaved[2 * i + e] = std::tanh(out * loud);
            }
            time += DT;
        }
        for (size_t v = 0; v < voices.size(); ++v) voices[v].sides = sides[v];
        std::erase_if(voices, [](const Voice &voice) { return voice.age >= voice.duration; });
    }

    std::array<float, 2> SoundScape::sidesOf(const SoundEvent &event) const {
        // beside the head no step may throw it from one ear to the other: within 1 m it comes from everywhere
        const auto way = glm::vec2(event.at - now.at);
        const float pan = event.pan + event.aside * glm::dot(way / std::max(glm::length(way), 1.0f), now.right);
        return {side(pan, true), side(pan, false)};
    }

    Character SoundScape::characterOf(const uint32_t type, const uint32_t variant) {
        // the factors share no divisor with VARIANTS: each one is a permutation
        const auto spread = [&](const uint32_t factor, const uint32_t shift) {
            return 2.0f * static_cast<float>((variant * factor + type * shift) % VARIANTS) / static_cast<float>(VARIANTS - 1) - 1.0f;
        };
        return {.pitch = spread(7u, 3u), .colour = spread(3u, 1u), .rhythm = spread(9u, 7u)};
    }

    std::array<uint32_t, SOUND_TYPES> SoundScape::filled() {
        std::array<uint32_t, SOUND_TYPES> result;
        result.fill(NONE);
        return result;
    }

    void SoundScape::tune(const float dt) {
        for (uint32_t i = 0; i < LAYERS; ++i) {
            layerPauses[i] -= dt;
            if (layerPauses[i] <= 0.0f) {
                layerPauses[i] = dice.between(20.0f, 50.0f);
                layerTargets[i] = characterOf(SOUND_TYPES + i, static_cast<uint32_t>(dice.share() * static_cast<float>(VARIANTS)));
            }
            const auto follow = [&](float &value, const float target) { value = Glide{value}.toward(target, dt, 6.0f); };
            follow(layers[i].pitch, layerTargets[i].pitch);
            follow(layers[i].colour, layerTargets[i].colour);
            follow(layers[i].rhythm, layerTargets[i].rhythm);
        }
        const auto bend = [](const float character, const float octaves) { return std::exp2(character * octaves); };
        gustPause -= dt;
        if (gustPause <= 0.0f) {
            gustPause = dice.between(0.6f, 3.0f) * bend(layers[WIND].rhythm, 1.0f);
            gustTarget = dice.share();
        }
        gust.toward(gustTarget, dt, 0.9f);
        flutter = Glide{flutter}.toward(dice.share(), dt, 0.03f);
        for (Ear &ear: ears) {
            ear.soft.tune(900.0f, 0.5f);
            ear.wind.tune((130.0f + 420.0f * now.wind * (0.4f + gust.value)) * bend(layers[WIND].pitch, 0.6f), 0.6f);
            ear.whistle.tune((520.0f + 480.0f * gust.value) * bend(layers[WIND].colour, 0.7f), 7.0f);
            ear.leaves.tune(3400.0f * bend(layers[LEAVES].pitch, 0.6f), 0.5f + 0.3f * std::abs(layers[LEAVES].colour));
            ear.rain.tune(3600.0f * bend(layers[RAIN].pitch, 0.6f), 0.4f);
            ear.surf.tune((450.0f + 700.0f * now.surf.strength) * bend(layers[SURF].pitch, 0.5f), 0.6f);
            ear.river.tune(620.0f * bend(layers[RIVER].pitch, 0.7f), 0.5f);
            ear.fall.tune((480.0f + 900.0f * now.fall.strength) * bend(layers[FALL].pitch, 0.5f), 0.5f);
            ear.water.tune(420.0f, 0.7f);
            ear.water2.tune(600.0f, 0.7f);
            for (size_t i = 0; i < 3; ++i) {
                // drops fall on leaves with a duller sound than on the ground
                ear.drops[i].tune((1900.0f - 900.0f * now.leaves) * bend(layers[RAIN].colour, 0.5f) * std::pow(1.7f, static_cast<float>(i)), 5.0f);

                // every block a bubble may have another size
                if (ear.noise.share() < 0.08f) ear.bubbles[i].tune(ear.noise.between(380.0f, 1500.0f) * bend(layers[RIVER].colour, 0.6f), 14.0f);
            }
            ear.grit.tune(5200.0f + 2500.0f * gust.value, 0.7f);
            ear.cicadas.tune(5400.0f, 9.0f);
            ear.lava.tune(95.0f, 0.7f);
            if (ear.noise.share() < 0.05f) ear.plop.tune(ear.noise.between(70.0f, 240.0f), 6.0f);
            if (ear.noise.share() < 0.01f) ear.drip.tune(ear.noise.between(900.0f, 2300.0f), 30.0f);
        }
    }

    float SoundScape::ambience(Ear &ear, const bool left, const float wave) {
        const float open = 1.0f - now.cave, white = ear.noise.sample();
        float sum = 0;

        // wind: a dull roar that swells with the gusts, a whistle when it gets strong
        ear.soft.feed(white);
        ear.wind.feed(ear.soft.low);
        ear.whistle.feed(white);
        const float blow = now.wind * (0.35f + 0.65f * gust.value) * open;
        sum += 1.1f * blow * ear.wind.band + 0.35f * std::max(now.wind - 0.55f, 0.0f) * gust.value * gust.value * open * ear.whistle.band;
        if (now.leaves > 0.001f) {
            ear.leaves.feed(white);
            sum += 0.30f * now.leaves * blow * (0.25f + 0.75f * gust.value) * (0.6f + 0.8f * flutter) * ear.leaves.band;
        }
        if (now.rain > 0.001f) {
            ear.rain.feed(white);
            sum += 0.15f * now.rain * open * ear.rain.band;
            for (Filter &drop: ear.drops) {
                drop.feed(ear.noise.happens(45.0f * now.rain * (1.0f + 0.5f * layers[RAIN].rhythm)) ? 15.0f * ear.noise.share() : 0.0f);
                sum += 0.35f * open * drop.band;
            }
        }
        if (now.surf.strength > 0.001f) {
            ear.surf.feed(white);
            const float distant = ear.surf.low, foam = -ear.surf.high * now.surf.strength;
            sum += side(glm::dot(now.surf.way, now.right), left) * now.surf.strength * (0.55f + 0.6f * now.sea) * ((0.18f + 0.82f * wave) * distant + 0.16f * wave * foam);
        }
        if (now.river.strength > 0.001f) {
            ear.river.feed(white);
            float brook = 0.22f * ear.river.band;
            for (Filter &bubble: ear.bubbles) {
                bubble.feed(ear.noise.happens(28.0f * (1.0f + 0.6f * layers[RIVER].rhythm)) ? 30.0f * ear.noise.share() : 0.0f);
                brook += 0.50f * bubble.band;
            }
            sum += side(glm::dot(now.river.way, now.right), left) * now.river.strength * brook;
        }
        if (now.fall.strength > 0.001f) {
            ear.fall.feed(0.8f * ear.soft.low + 0.2f * white);
            sum += side(glm::dot(now.fall.way, now.right), left) * now.fall.strength * (1.1f * ear.fall.low - 0.35f * now.fall.strength * ear.fall.high);
        }
        if (now.cave > 0.001f) {
            ear.drip.feed(ear.noise.happens(0.35f) ? 90.0f * ear.noise.share() : 0.0f);
            sum += 0.6f * now.cave * ear.drip.band;
        }
        if (now.crickets > 0.001f) {
            // each with its own pitch and rhythm: three pulses, a pause
            const float pitch = left ? 4350.0f : 4620.0f, rhythm = left ? 0.83f : 0.71f;
            const auto within = static_cast<float>(std::fmod(time, rhythm));
            const float pulses = within < 0.16f ? hump(std::fmod(within, 0.053f) / 0.040f) : 0.0f;
            sum += 0.05f * now.crickets * open * pulses * static_cast<float>(std::sin(static_cast<double>(TWO_PI * pitch) * time));
        }
        if (now.grit > 0.001f) {
            ear.grit.feed(white);
            sum += 0.22f * now.grit * now.wind * gust.value * gust.value * (0.5f + flutter) * open * ear.grit.band;
        }
        if (now.cicadas > 0.001f) {
            // they rattle fast, and all of them swell and fade together
            const auto seconds = static_cast<float>(std::fmod(time, 1000.0));
            const float rattle = 0.5f + 0.5f * std::sin(TWO_PI * (left ? 88.0f : 97.0f) * seconds);
            const float swell = 0.55f + 0.45f * std::sin(TWO_PI * (left ? 0.11f : 0.13f) * seconds);
            ear.cicadas.feed(white);
            sum += 0.30f * now.cicadas * open * rattle * rattle * swell * ear.cicadas.band;
        }
        if (now.lava.strength > 0.001f) {
            ear.lava.feed(white);
            ear.plop.feed(ear.noise.happens(5.0f) ? 90.0f * ear.noise.share() : 0.0f);
            sum += side(glm::dot(now.lava.way, now.right), left) * now.lava.strength * (1.3f * ear.lava.low * (0.6f + 0.8f * flutter) + 0.8f * ear.plop.band);
        }
        if (now.underwater > 0.001f) {
            // rising bubbles
            for (Filter &bubble: ear.bubbles) {
                bubble.feed(ear.noise.happens(3.0f) ? 40.0f * ear.noise.share() : 0.0f);
                sum += 0.6f * now.underwater * bubble.band;
            }

            // the hum of the deep
            sum *= 1.0f - 0.6f * now.underwater;
            sum += now.underwater * 0.5f * ear.wind.low;
        }
        return sum;
    }

    SoundScape::Sole SoundScape::soleOn(const Ground ground) {
        // all of them close to sand: short coarse grains crunch, a clear blow bounces
        switch (ground) {
            case Ground::SNOW: return {1150.0f, 0.8f, 0.23f, 900.0f, 0.38f, 0.10f, 0.85f};
            case Ground::SAND: return {850.0f, 0.7f, 0.21f, 200.0f, 0.15f, 0.12f, 0.8f};

            // the ground of a puddle is as soft; the water comes on top (SoundScape::water)
            case Ground::WATER:
            case Ground::GRASS: return {1350.0f, 0.6f, 0.19f, 260.0f, 0.14f, 0.12f, 0.7f};
            case Ground::LEAVES: return {1450.0f, 0.8f, 0.23f, 300.0f, 0.38f, 0.10f, 0.75f};
            case Ground::ROCK: break;
        }
        return {1050.0f, 0.9f, 0.13f, 320.0f, 0.14f, 0.24f, 0.9f};
    }

    SoundScape::Sole SoundScape::soleOf(const SoundEvent &event) {
        Sole sole = soleOn(event.ground);
        if (event.key == SoundKey::HOOF) {
            // short and firm, the heavier the duller
            sole.seconds *= 0.55f;
            sole.frequency *= 0.90f * std::pow(event.size, -0.35f);
            sole.quality *= 1.2f;
            sole.thump = 0.10f + 0.6f * sole.thump;
            sole.grainShare *= 0.8f;
        } else if (event.key == SoundKey::PAD) {
            // the weight rolls over soft skin
            sole.seconds *= 0.75f + 0.25f * event.size;
            sole.frequency *= 0.55f * std::pow(event.size, -0.25f);
            sole.thump *= 0.4f + 0.3f * event.size;
            sole.loudness *= 0.25f + 0.25f * event.size;
        }
        return sole;
    }

    void SoundScape::beginStep(Voice &voice) {
        Sole &sole = voice.sole = soleOf(voice.event);
        const bool boot = voice.event.key == SoundKey::STEP;

        // no two steps meet the same stones and stalks, those of animals differ the most
        const auto vary = [&](float &value, const float octaves) { value *= std::exp2(voice.noise.between(-octaves, octaves)); };
        const float wide = boot ? 0.5f : 1.0f;
        vary(sole.frequency, 0.45f * wide);
        vary(sole.quality, 0.40f * wide);
        vary(sole.seconds, 0.40f * wide);
        vary(sole.grains, 0.80f * wide);
        vary(sole.grainShare, 0.80f * wide);
        vary(sole.thump, 1.20f * wide);
        vary(sole.loudness, 0.45f * wide);
        sole.grainShare = std::min(sole.grainShare, 0.9f);

        // heel and toe, or the two claws of a hoof that spread one after the other
        voice.parts = 2;
        voice.weights[0] = 1.0f;
        if (voice.event.key == SoundKey::HOOF) {
            voice.starts[1] = voice.noise.between(0.008f, 0.045f);
            voice.weights[1] = voice.noise.between(0.15f, 0.90f);
        } else {
            voice.starts[1] = voice.noise.between(0.35f, 0.65f) * sole.seconds;
            voice.weights[1] = voice.noise.between(0.45f, 0.85f);
        }
        voice.duration = voice.starts[1] + 1.4f * sole.seconds;
        voice.filter.tune(sole.frequency * std::exp2(0.3f * voice.character.pitch), sole.quality);
        const float blow = (voice.event.key == SoundKey::HOOF ? 210.0f : 110.0f) * std::pow(voice.event.size, -0.4f);
        voice.second.tune(blow * std::exp2(voice.noise.between(-0.5f, 0.5f)), 0.8f);
        if (voice.event.wet > 0.0f) beginWater(voice);
    }

    void SoundScape::beginWater(Voice &voice) {
        Noise &noise = voice.noise;
        voice.slap.tune(1040.0f * std::exp2(noise.between(-0.35f, 0.35f)), 0.6f);
        Squish &squish = voice.squish;
        squish.seconds = 0.16f * std::exp2(noise.between(-0.4f, 0.4f));
        squish.start = voice.starts[1] * noise.between(0.9f, 1.2f) + 0.015f;
        squish.from = 480.0f * std::exp2(noise.between(-0.35f, 0.35f));
        squish.to = 1100.0f * std::exp2(noise.between(-0.35f, 0.35f));
        voice.duration = std::max(voice.duration, 1.25f * (squish.start + squish.seconds) + 0.02f);
    }

    uint32_t SoundScape::nextVariant(const uint32_t type, const uint32_t count, const uint32_t dice) {
        uint32_t &last = lastVariants[type];
        last = last >= count ? dice % count : count == 1 ? 0u : (last + 1u + dice % (count - 1u)) % count;
        return last;
    }

    SoundScape::Voice SoundScape::beginRecorded(const SoundEvent &event, const std::span<const Recording> takes) {
        Voice voice = {.event = event, .noise = Noise(event.dice * 2654435761u)};
        voice.noise.share();
        voice.recording = &takes[nextVariant(soundTypeOf(event.key, event.ground), static_cast<uint32_t>(takes.size()), event.dice)];

        // large animals sound deeper
        const float higher = std::exp2(voice.noise.between(-0.06f, 0.06f)) * std::pow(event.size, -0.4f);
        voice.stride = static_cast<double>(voice.recording->rate / SAMPLE_RATE * higher);
        voice.duration = static_cast<float>(static_cast<double>(voice.recording->samples.size()) / voice.stride) * DT;

        // the air swallows the high notes
        voice.filter.tune(300.0f + 19000.0f * std::exp(-event.distance / 900.0f), 0.7f);
        return voice;
    }

    SoundScape::Voice SoundScape::begin(const SoundEvent &event) {
        const auto takes = recordings ? recordings->find(event.key, event.ground) : std::span<const Recording>{};
        if (!takes.empty()) return beginRecorded(event, takes);
        const uint32_t type = soundTypeOf(event.key, event.ground), variant = nextVariant(type, VARIANTS, event.dice);
        const Character character = characterOf(type, variant);
        Voice voice = {.event = event, .character = character, .noise = Noise(event.dice * 2654435761u)};
        voice.noise.share();

        // the variant decides on the form, the dice only move the pitch a little
        Noise noise((type * VARIANTS + variant + 1u) * 2654435761u);
        noise.share();
        const float higher = voice.noise.between(0.97f, 1.03f);
        const auto notes = [&](const uint32_t least, const uint32_t most) { voice.parts = least + static_cast<uint32_t>(noise.share() * static_cast<float>(most - least + 1)); };
        switch (event.key) {
            case SoundKey::THUNDER: {
                // the sound of the far end of the channel arrives later
                const float spread = (0.8f + event.distance / 2200.0f) * std::exp2(0.6f * character.rhythm);
                voice.parts = 6 + static_cast<uint32_t>(2.0f * (character.colour + 1.0f));
                for (uint32_t i = 0; i < voice.parts; ++i) {
                    voice.starts[i] = i == 0 ? 0.0f : spread * noise.share() * 1.6f;
                    voice.weights[i] = i == 0 ? 1.0f : noise.between(0.25f, 0.9f);
                }
                voice.duration = 3.0f * spread + 4.0f;

                // the air swallows the high notes
                voice.filter.tune((90.0f + 2600.0f * std::exp(-event.distance / 900.0f)) * std::exp2(0.5f * character.pitch), 0.6f);
                voice.second.tune(160.0f + 5000.0f * std::exp(-event.distance / 1100.0f), 0.6f);
                break;
            }
            case SoundKey::STEP:
            case SoundKey::HOOF:
            case SoundKey::PAD:
                beginStep(voice);
                break;
            case SoundKey::SONG: {
                const float pitch = 3700.0f * std::exp2(0.5f * character.pitch) * higher, style = 0.5f * (character.colour + 1.0f);
                if (style < 0.45f) {
                    // a few notes, sung twice
                    notes(3, 6);
                    voice.pace = noise.between(0.09f, 0.16f);
                    for (uint32_t i = 0; i < voice.parts; ++i) {
                        voice.starts[i] = pitch * noise.between(0.75f, 1.3f);
                        voice.weights[i] = noise.between(-0.35f, 0.35f);
                    }
                    voice.duration = static_cast<float>(2 * voice.parts + 2) * voice.pace;
                } else if (style < 0.70f) {
                    // a trill of two notes
                    voice.parts = 2;
                    voice.rests = 0;
                    voice.pace = noise.between(0.035f, 0.060f);
                    voice.starts[0] = pitch;
                    voice.starts[1] = pitch * noise.between(1.08f, 1.30f);
                    voice.duration = noise.between(0.7f, 1.6f);
                } else {
                    // long notes that go down or up
                    notes(4, 8);
                    voice.pace = noise.between(0.15f, 0.24f);
                    const float next = noise.between(0.86f, 1.05f);
                    for (uint32_t i = 0; i < voice.parts; ++i) {
                        voice.starts[i] = pitch * 0.85f * std::pow(next, static_cast<float>(i));
                        voice.weights[i] = noise.between(-0.12f, 0.05f);
                    }
                    voice.duration = static_cast<float>(voice.parts) * voice.pace;
                }
                break;
            }
            case SoundKey::CLICK:
                voice.duration = 0.05f;
                voice.filter.tune(2700.0f * std::exp2(0.4f * character.pitch) * higher, 9.0f);
                break;
            case SoundKey::WOODPECKER:
                // knocks per s
                voice.pace = std::exp2(0.35f * character.rhythm) / 17.0f;
                voice.duration = noise.between(0.7f, 1.1f);
                voice.filter.tune(1100.0f * std::exp2(0.5f * character.pitch) * higher, 7.0f);
                break;
            case SoundKey::SPLASH:
                voice.duration = 1.3f;
                voice.filter.tune(900.0f * std::exp2(0.5f * character.pitch), 0.6f);
                voice.second.tune(330.0f * std::exp2(0.6f * character.colour), 5.0f);
                break;
            case SoundKey::CREAK:
                voice.starts[0] = 41.0f * std::exp2(0.55f * character.rhythm);
                voice.weights[0] = noise.between(-0.4f, 0.5f);
                voice.duration = noise.between(0.5f, 1.5f);
                voice.filter.tune(590.0f * std::exp2(0.6f * character.pitch) * higher, 8.0f);
                voice.second.tune(noise.between(1100.0f, 1900.0f), 9.0f);
                break;
            case SoundKey::PEBBLES: {
                // each time it bounces less high
                float at = 0, pause = noise.between(0.16f, 0.38f);
                voice.parts = static_cast<uint32_t>(voice.starts.size());
                for (uint32_t i = 0; i < voice.parts; ++i) {
                    voice.starts[i] = at;
                    voice.weights[i] = std::pow(0.72f, static_cast<float>(i)) * noise.between(0.6f, 1.0f);
                    at += pause;
                    pause *= noise.between(0.62f, 0.86f);
                }
                voice.duration = at + 0.2f;
                voice.filter.tune(2200.0f * std::exp2(0.55f * character.pitch) * higher, 9.0f);
                break;
            }
            case SoundKey::ICE:
                voice.starts[0] = 1700.0f * std::exp2(0.6f * character.pitch) * higher;

                // s until the high notes are over
                voice.weights[0] = 0.09f * std::exp2(0.8f * character.rhythm);
                voice.duration = 1.6f;
                voice.filter.tune(120.0f, 1.2f);
                break;
            default: {
                voice.throat = Throat(callOf(event.key), character, noise, event.size / higher, event.distance);
                voice.duration = voice.throat.duration();
                break;
            }
        }
        return voice;
    }

    float SoundScape::sound(Voice &voice) {
        if (voice.recording != nullptr) return recorded(voice) * voice.event.strength;
        float x = 0;
        if (voice.age < voice.duration) {
            switch (voice.event.key) {
                case SoundKey::THUNDER: x = thunder(voice); break;
                case SoundKey::STEP:
                case SoundKey::HOOF:
                case SoundKey::PAD: x = step(voice); break;
                case SoundKey::SONG: x = song(voice); break;
                case SoundKey::CLICK:
                case SoundKey::WOODPECKER:
                case SoundKey::SPLASH:
                case SoundKey::CREAK:
                case SoundKey::PEBBLES:
                case SoundKey::ICE: x = knock(voice); break;
                default: x = voice.throat.sample(voice.age, voice.noise); break;
            }
        }
        voice.age += DT;
        return x * voice.event.strength;
    }

    float SoundScape::recorded(Voice &voice) {
        const std::vector<float> &samples = voice.recording->samples;
        const auto at = static_cast<size_t>(voice.place);

        // from the place: a sum of many tiny steps would be wrong at the end of a long recording
        voice.age = static_cast<float>(voice.place / voice.stride) * DT;
        if (at >= samples.size()) {
            voice.age = voice.duration;
            return 0.0f;
        }

        // a smooth curve through the samples (Catmull and Rom)
        const auto sample = [&](const size_t i) { return i < samples.size() ? samples[i] : 0.0f; };
        const float before = at > 0 ? samples[at - 1] : 0.0f, from = samples[at], to = sample(at + 1), after = sample(at + 2);
        const auto t = static_cast<float>(voice.place - static_cast<double>(at));
        const float x = from + 0.5f * t * (to - before + t * (2.0f * before - 5.0f * from + 4.0f * to - after + t * (3.0f * (from - to) + after - before)));
        voice.place += voice.stride;

        // a file may begin and end in the middle of a wave
        voice.filter.feed(x * smooth(0.0f, 0.001f, voice.age) * smooth(voice.duration, voice.duration - 0.01f, voice.age));
        return leftOf(voice.event) * voice.filter.low;
    }

    float SoundScape::thunder(Voice &voice) {
        const float near = std::exp(-voice.event.distance / 700.0f);
        float level = 0;
        for (uint32_t i = 0; i < voice.parts; ++i) {
            const float since = voice.age - voice.starts[i];
            if (since > 0.0f) level += voice.weights[i] * (1.0f - std::exp(-since / (0.004f + 0.05f * (1.0f - near)))) * std::exp(-since / (0.5f + 0.35f * voice.weights[i]));
        }
        const float white = voice.noise.sample();

        // the roar growls: slowly changing strength on top of the claps
        voice.filter.feed(white);
        voice.second.feed(white);
        voice.phase += (voice.noise.share() - voice.phase) * 0.0006f;
        const float growl = 0.35f + 1.3f * voice.phase;
        const float fades = smooth(voice.duration, voice.duration - 2.0f, voice.age);
        const float crack = near * std::exp(-voice.age / 0.09f) * voice.second.high;
        return fades * (4.2f * level * growl * voice.filter.low * (0.45f + 0.55f * near) + 1.1f * crack) * leftOf(voice.event);
    }

    float SoundScape::step(Voice &voice) {
        const Sole &sole = voice.sole;
        const bool hoof = voice.event.key == SoundKey::HOOF;

        // the ground gives way within some ms: a sudden blow would click
        const float gives = hoof ? 0.005f : 0.012f;
        float pressed = 0, blow = 0;
        for (uint32_t i = 0; i < voice.parts; ++i) {
            const float since = voice.age - voice.starts[i];
            if (since <= 0.0f) continue;
            pressed += voice.weights[i] * smooth(0.0f, gives, since) * std::exp(-since / (0.26f * sole.seconds));
            blow += voice.weights[i] * hump(since / (hoof ? 0.012f : 0.022f));
        }

        // many weak grains run together to a rustle, a few strong ones crunch
        const float grain = voice.noise.happens(3.0f * sole.grains) ? 15.0f * voice.noise.sample() : 0.0f;
        voice.filter.feed(pressed * ((1.0f - sole.grainShare) * voice.noise.sample() + sole.grainShare * grain));
        voice.second.feed(blow * (0.7f + 0.6f * voice.noise.sample()));
        const float fades = smooth(voice.duration, voice.duration * 0.8f, voice.age);
        float x = sole.loudness * (voice.filter.band + 7.0f * sole.thump * voice.second.band);

        // only a little of it over the sound of the ground: more sounds like deep water. Less and less while the shoes dry
        constexpr float SHALLOW = 0.22f;
        const float wet = voice.event.wet;
        if (wet > 0.0f) x += SHALLOW * wet * std::sqrt(wet) * water(voice);
        return 0.7f * leftOf(voice.event) * fades * x;
    }

    float SoundScape::water(Voice &voice) {
        Noise &noise = voice.noise;

        // flat on the wet ground: over at once, and without a pitch
        float clap = 0;
        for (uint32_t i = 0; i < voice.parts; ++i) {
            const float since = voice.age - voice.starts[i];
            if (since > 0.0f) clap += voice.weights[i] * smooth(0.0f, 0.0015f, since) * std::exp(-since / 0.015f);
        }
        voice.slap.feed(clap * noise.sample());

        Squish &squish = voice.squish;
        const float part = (voice.age - squish.start) / squish.seconds;
        float sucked = 0;
        if (part > 0.0f && part < 1.3f) {
            if (squish.samples++ % 16u == 0u) voice.suck.tune(squish.from * std::pow(squish.to / squish.from, std::min(part, 1.0f)), 1.3f);
            if (noise.happens(70.0f)) squish.lumpTarget = noise.share() * noise.share() * 2.2f;
            squish.lump += (squish.lumpTarget - squish.lump) * 0.006f;
            const float swell = hump(std::sqrt(std::min(part, 1.0f)));

            // tiny films of water that tear, too short to ring
            const float tear = noise.happens(1500.0f) ? 2.6f * noise.sample() : 0.0f;
            voice.suck.feed(swell * squish.lump * (0.55f * noise.sample() + tear));
            sucked = voice.suck.band + 0.5f * voice.suck.low;
        }

        // where the water is stirred it is full of bubbles of all sizes, small ones above all
        float stirred = 0;
        for (uint32_t i = 0; i < voice.parts; ++i) {
            const float since = voice.age - voice.starts[i];
            if (since > 0.0f) stirred += voice.weights[i] * std::exp(-since / 0.045f);
        }
        if (part > 0.0f && part < 1.0f) stirred += 0.8f * squish.lump * hump(std::sqrt(part));
        if (noise.happens(900.0f * stirred)) {
            Bubble &bubble = voice.bubbles[voice.nextBubble++ % voice.bubbles.size()];

            // mm; van den Doel, Physically based models for liquid sounds. Large ones only once the foot has settled: at
            // the first touch they sound like a stone that drops into a pond
            const float largest = 1.1f + 2.3f * smooth(voice.starts[1], voice.starts[1] + 0.08f, voice.age);
            const float radius = 0.7f * std::pow(largest / 0.7f, std::pow(noise.share(), 1.6f));
            bubble = {.age = 0, .pitch = 3000.0f / radius, .damping = 130.0f / radius + 228.0f * std::pow(radius, -1.5f),
                      .strength = noise.between(0.15f, 1.0f) * noise.share() * std::sqrt(radius) * (noise.share() < 0.5f ? -1.0f : 1.0f)};
        }
        float rings = 0;
        for (Bubble &bubble: voice.bubbles) {
            if (bubble.age * bubble.damping > 7.0f) continue;
            rings += bubble.strength * smooth(0.0f, 0.0004f, bubble.age) * std::exp(-bubble.damping * bubble.age) *
                     std::sin(TWO_PI * bubble.pitch * (1.0f + 0.05f * bubble.damping * bubble.age) * bubble.age);
            bubble.age += DT;
        }
        return 0.40f * rings + 0.8f * (voice.slap.band + 0.4f * voice.slap.low) + 2.2f * sucked;
    }

    float SoundScape::song(Voice &voice) {
        const float at = voice.age / voice.pace;
        const uint32_t note = static_cast<uint32_t>(at) % (voice.parts + voice.rests);
        const float inside = at - std::floor(at);
        if (note >= voice.parts) return 0.0f;
        voice.phase += voice.starts[note] * (1.0f + voice.weights[note] * (inside - 0.5f)) * DT;
        voice.phase -= std::floor(voice.phase);
        return 0.16f * leftOf(voice.event) * hump(inside / 0.85f) * std::sin(TWO_PI * voice.phase);
    }

    float SoundScape::knock(Voice &voice) {
        const float fades = smooth(voice.duration, 0.85f * voice.duration, voice.age);
        float x = 0;
        switch (voice.event.key) {
            case SoundKey::CLICK:
                voice.filter.feed(voice.age < DT ? 45.0f : 0.0f);
                x = 0.35f * voice.filter.band;
                break;
            case SoundKey::WOODPECKER: {
                voice.phase += DT / voice.pace;
                const bool hits = voice.phase >= 1.0f || voice.age == 0.0f;
                if (hits) voice.phase -= std::floor(voice.phase);
                voice.filter.feed(hits ? 60.0f * (1.0f - 0.6f * voice.age / voice.duration) : 0.0f);
                x = 0.5f * voice.filter.band;
                break;
            }
            case SoundKey::SPLASH:
                voice.filter.feed(voice.noise.sample() * smooth(0.0f, 0.02f, voice.age) * std::exp(-voice.age / 0.22f));
                voice.second.feed(voice.noise.happens(60.0f * std::exp(-voice.age / 0.5f)) ? 40.0f * voice.noise.share() : 0.0f);
                x = 1.1f * voice.filter.band + 0.7f * voice.second.band;
                break;
            case SoundKey::CREAK: {
                // wood sticks and slips: a jolt each time
                const float along = voice.age / voice.duration;
                voice.phase += voice.starts[0] * (1.0f + voice.weights[0] * along) * (0.8f + 0.4f * voice.noise.share()) * DT;
                const bool slips = voice.phase >= 1.0f;
                if (slips) voice.phase -= 1.0f;
                const float jolt = slips ? 40.0f * voice.noise.between(0.5f, 1.0f) * hump(along) : 0.0f;
                voice.filter.feed(jolt);
                voice.second.feed(jolt);
                x = 0.30f * voice.filter.band + 0.15f * voice.second.band;
                break;
            }
            case SoundKey::PEBBLES: {
                float hit = 0;
                for (uint32_t i = 0; i < voice.parts; ++i) {
                    if (voice.age >= voice.starts[i] && voice.age < voice.starts[i] + DT) hit += 60.0f * voice.weights[i];
                }
                voice.filter.feed(hit);
                x = 0.7f * voice.filter.band;
                break;
            }
            case SoundKey::ICE: {
                // the high notes of a crack run ahead of the low ones through the sheet
                voice.phase += (90.0f + voice.starts[0] * std::exp(-voice.age / voice.weights[0])) * DT;
                voice.filter.feed(voice.noise.sample() * std::exp(-voice.age / 0.35f));
                x = 0.30f * std::exp(-voice.age / 0.28f) * smooth(0.0f, 0.002f, voice.age) * std::sin(TWO_PI * voice.phase) + 1.2f * voice.filter.low;
                break;
            }
            default: break;
        }
        return leftOf(voice.event) * fades * x;
    }
} // namespace merutilm::biome::audio
