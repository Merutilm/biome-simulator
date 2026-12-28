//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "SoundScape.hpp"

#include <algorithm>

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

        /** How a ground sounds under a boot. */
        struct Sole {
            // Hz and quality of the noise
            float frequency;
            float quality;
            float seconds;

            // breaking crystals, twigs or bubbles per s, and their share of the sound
            float grains;
            float grainShare;

            // the dull blow
            float thump;
            float loudness;
        };

        Sole soleOn(const Ground ground) {
            switch (ground) {
                case Ground::SNOW: return {1700.0f, 1.3f, 0.24f, 1500.0f, 0.75f, 0.10f, 1.2f};
                case Ground::SAND: return {850.0f, 0.7f, 0.21f, 200.0f, 0.15f, 0.12f, 0.8f};
                case Ground::GRASS: return {3000.0f, 0.7f, 0.18f, 350.0f, 0.35f, 0.16f, 0.6f};
                case Ground::LEAVES: return {2500.0f, 1.4f, 0.27f, 330.0f, 0.80f, 0.10f, 1.1f};
                case Ground::WATER: return {800.0f, 1.0f, 0.38f, 160.0f, 0.60f, 0.10f, 1.2f};
                case Ground::ROCK: break;
            }
            return {1500.0f, 2.2f, 0.09f, 500.0f, 0.30f, 0.60f, 1.0f};
        }
    } // namespace

    void SoundScape::set(const SoundState &state) {
        const std::lock_guard lock(mutex);
        wanted = state;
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
        {
            const std::lock_guard lock(mutex);
            events.swap(arrived);
            target = wanted;
        }
        for (const SoundEvent &event: events) {
            // the oldest one makes room
            if (voices.size() >= MAX_VOICES) voices.erase(voices.begin());
            voices.push_back(begin(event));
        }
        const float dt = static_cast<float>(interleaved.size() / 2) * DT;
        const auto glide = [&](float &value, const float to, const float seconds) { value = Glide{value}.toward(to, dt, seconds); };
        const auto glideSource = [&](Source &source, const Source &to) {
            glide(source.strength, to.strength, 0.6f);
            glide(source.pan, to.pan, 0.25f);
        };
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
        tune(dt);

        const size_t frames = interleaved.size() / 2;
        for (size_t i = 0; i < frames; ++i) {
            // the waves run up the beach, each one of its own height
            const double period = 8.5 + 3.5 * now.sea;
            const double beats = time / period, beat = beats - std::floor(beats);
            const auto wave = static_cast<float>(beat);
            const float height = 0.65f + 0.35f * static_cast<float>(std::sin(2.39996 * std::floor(beats)));
            const float roll = height * (wave < 0.3f ? smooth(0.0f, 0.3f, wave) * wave / 0.3f : std::exp(-(wave - 0.3f) * 4.5f));
            std::array<float, 2> mix = {}, sent = {};
            for (size_t e = 0; e < 2; ++e) mix[e] = ambience(ears[e], e == 0, roll);
            for (Voice &voice: voices) {
                const float x = sound(voice);
                const float echoes = voice.event.kind == SoundEvent::Kind::THUNDER ? 0.30f : 0.05f;
                for (size_t e = 0; e < 2; ++e) {
                    const float heard = x * side(voice.event.pan, e == 0);
                    mix[e] += heard;
                    sent[e] += heard * echoes;
                }
            }
            const float loud = volume + (now.volume - volume) * static_cast<float>(i) / static_cast<float>(frames);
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
        std::erase_if(voices, [](const Voice &voice) { return voice.age >= voice.duration; });
    }

    void SoundScape::tune(const float dt) {
        gustPause -= dt;
        if (gustPause <= 0.0f) {
            gustPause = dice.between(0.6f, 3.0f);
            gustTarget = dice.share();
        }
        gust.toward(gustTarget, dt, 0.9f);
        flutter = Glide{flutter}.toward(dice.share(), dt, 0.03f);
        for (Ear &ear: ears) {
            ear.soft.tune(900.0f, 0.5f);
            ear.wind.tune(130.0f + 420.0f * now.wind * (0.4f + gust.value), 0.6f);
            ear.whistle.tune(520.0f + 480.0f * gust.value, 7.0f);
            ear.leaves.tune(3400.0f, 0.5f);
            ear.rain.tune(3600.0f, 0.4f);
            ear.surf.tune(450.0f + 700.0f * now.surf.strength, 0.6f);
            ear.river.tune(620.0f, 0.5f);
            ear.fall.tune(480.0f + 900.0f * now.fall.strength, 0.5f);
            ear.water.tune(420.0f, 0.7f);
            ear.water2.tune(600.0f, 0.7f);
            for (size_t i = 0; i < 3; ++i) {
                ear.drops[i].tune(1900.0f * std::pow(1.7f, static_cast<float>(i)), 5.0f);

                // every block a bubble may have another size
                if (ear.noise.share() < 0.08f) ear.bubbles[i].tune(ear.noise.between(380.0f, 1500.0f), 14.0f);
            }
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
                drop.feed(ear.noise.happens(45.0f * now.rain) ? 15.0f * ear.noise.share() : 0.0f);
                sum += 0.35f * open * drop.band;
            }
        }
        if (now.surf.strength > 0.001f) {
            ear.surf.feed(white);
            const float distant = ear.surf.low, foam = -ear.surf.high * now.surf.strength;
            sum += side(now.surf.pan, left) * now.surf.strength * (0.55f + 0.6f * now.sea) * ((0.18f + 0.82f * wave) * distant + 0.16f * wave * foam);
        }
        if (now.river.strength > 0.001f) {
            ear.river.feed(white);
            float brook = 0.22f * ear.river.band;
            for (Filter &bubble: ear.bubbles) {
                bubble.feed(ear.noise.happens(28.0f) ? 30.0f * ear.noise.share() : 0.0f);
                brook += 0.50f * bubble.band;
            }
            sum += side(now.river.pan, left) * now.river.strength * brook;
        }
        if (now.fall.strength > 0.001f) {
            ear.fall.feed(0.8f * ear.soft.low + 0.2f * white);
            sum += side(now.fall.pan, left) * now.fall.strength * (1.1f * ear.fall.low - 0.35f * now.fall.strength * ear.fall.high);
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
        if (now.underwater > 0.001f) {
            // the hum of the deep
            sum *= 1.0f - 0.6f * now.underwater;
            sum += now.underwater * 0.5f * ear.wind.low;
        }
        return sum;
    }

    SoundScape::Voice SoundScape::begin(const SoundEvent &event) {
        Voice voice = {.event = event, .noise = Noise(event.dice * 2654435761u)};
        Noise &noise = voice.noise;
        noise.share();
        const auto notes = [&](const int least, const int most) { voice.parts = least + static_cast<int>(noise.share() * static_cast<float>(most - least + 1)); };
        switch (event.kind) {
            case SoundEvent::Kind::THUNDER: {
                // the sound of the far end of the channel arrives later
                const float spread = 0.8f + event.distance / 2200.0f;
                voice.parts = 10;
                for (int i = 0; i < voice.parts; ++i) {
                    voice.starts[i] = i == 0 ? 0.0f : spread * noise.share() * 1.6f;
                    voice.weights[i] = i == 0 ? 1.0f : noise.between(0.25f, 0.9f);
                }
                voice.duration = 3.0f * spread + 4.0f;

                // the air swallows the high notes
                voice.filter.tune(90.0f + 2600.0f * std::exp(-event.distance / 900.0f), 0.6f);
                voice.second.tune(160.0f + 5000.0f * std::exp(-event.distance / 1100.0f), 0.6f);
                break;
            }
            case SoundEvent::Kind::STEP: {
                const Sole sole = soleOn(event.ground);
                voice.duration = sole.seconds * 1.6f;
                voice.filter.tune(sole.frequency * noise.between(0.85f, 1.18f), sole.quality);
                voice.second.tune(noise.between(75.0f, 105.0f), 2.0f);
                break;
            }
            case SoundEvent::Kind::SONG: {
                // a few notes, sung twice
                notes(3, 6);
                const float pitch = noise.between(2900.0f, 5200.0f);
                for (int i = 0; i < voice.parts; ++i) {
                    voice.starts[i] = pitch * noise.between(0.75f, 1.3f);
                    voice.weights[i] = noise.between(-0.35f, 0.35f);
                }
                voice.duration = static_cast<float>(2 * voice.parts + 2) * 0.115f;
                break;
            }
            case SoundEvent::Kind::HONK:
                notes(1, 2);
                voice.starts[0] = noise.between(390.0f, 480.0f);
                voice.duration = 0.34f * static_cast<float>(voice.parts);
                voice.filter.tune(1150.0f, 1.5f);
                break;
            case SoundEvent::Kind::GULL:
                notes(3, 7);
                voice.starts[0] = noise.between(950.0f, 1250.0f);
                voice.duration = 0.36f * static_cast<float>(voice.parts);
                voice.filter.tune(2300.0f, 1.2f);
                break;
            case SoundEvent::Kind::EAGLE:
                notes(4, 7);
                voice.starts[0] = noise.between(2300.0f, 2700.0f);
                voice.duration = 0.24f * static_cast<float>(voice.parts);
                voice.filter.tune(2600.0f, 1.2f);
                break;
        }
        return voice;
    }

    float SoundScape::sound(Voice &voice) {
        float x = 0;
        if (voice.age < voice.duration) {
            switch (voice.event.kind) {
                case SoundEvent::Kind::THUNDER: x = thunder(voice); break;
                case SoundEvent::Kind::STEP: x = step(voice); break;
                case SoundEvent::Kind::SONG:
                case SoundEvent::Kind::HONK:
                case SoundEvent::Kind::GULL:
                case SoundEvent::Kind::EAGLE: x = call(voice); break;
            }
        }
        voice.age += DT;
        return x * voice.event.strength;
    }

    float SoundScape::thunder(Voice &voice) {
        const float near = std::exp(-voice.event.distance / 700.0f);
        float level = 0;
        for (int i = 0; i < voice.parts; ++i) {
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
        return fades * (4.2f * level * growl * voice.filter.low * (0.45f + 0.55f * near) + 1.1f * crack) / (1.0f + voice.event.distance / 5000.0f);
    }

    float SoundScape::step(Voice &voice) {
        const Sole sole = soleOn(voice.event.ground);

        // heel, then toe
        const float heel = std::exp(-voice.age / (0.28f * sole.seconds)), later = voice.age - 0.45f * sole.seconds;
        const float toe = later > 0.0f ? 0.7f * std::exp(-later / (0.25f * sole.seconds)) : 0.0f;
        const float pressed = (heel + toe) * smooth(0.0f, 0.004f, voice.age);
        const float grain = voice.noise.happens(sole.grains) ? 26.0f * voice.noise.sample() : 0.0f;
        voice.filter.feed(pressed * ((1.0f - sole.grainShare) * voice.noise.sample() + sole.grainShare * grain));
        voice.second.feed(voice.age < 0.004f ? 9.0f : 0.0f);
        const float fades = smooth(voice.duration, voice.duration * 0.8f, voice.age);
        return 0.45f * sole.loudness * fades * (voice.filter.band + sole.thump * voice.second.band);
    }

    float SoundScape::call(Voice &voice) {
        const float far = 1.0f / (1.0f + voice.event.distance / 30.0f);
        const float share = voice.age / voice.duration * static_cast<float>(voice.parts);
        const float within = share - std::floor(share);
        float frequency = 0, level = 0, x = 0;
        if (voice.event.kind == SoundEvent::Kind::SONG) {
            const float at = voice.age / 0.115f;
            const int count = static_cast<int>(at), note = count % (voice.parts + 1);
            const float inside = at - std::floor(at);
            if (note < voice.parts) {
                frequency = voice.starts[note] * (1.0f + voice.weights[note] * (inside - 0.5f));
                level = hump(inside / 0.85f);
            }
            voice.phase += frequency * DT;
            x = 0.16f * level * std::sin(TWO_PI * voice.phase);
        } else {
            const bool honk = voice.event.kind == SoundEvent::Kind::HONK, eagle = voice.event.kind == SoundEvent::Kind::EAGLE;

            // the voice of a goose breaks, a gull and an eagle glide down
            const float fall = honk ? (within < 0.35f ? 0.82f : 1.12f) : eagle ? 1.0f - 0.18f * within : 1.0f + 0.35f * hump(within) - 0.25f * within;
            frequency = voice.starts[0] * fall * (1.0f + 0.012f * std::sin(TWO_PI * 27.0f * voice.age));
            level = smooth(0.0f, 0.08f, within) * smooth(0.92f, 0.6f, within);
            voice.phase += frequency * DT;

            // rough voices: many overtones through the throat
            float tone = 0;
            const int overtones = eagle ? 3 : 7;
            for (int i = 1; i <= overtones; ++i) tone += std::sin(TWO_PI * voice.phase * static_cast<float>(i)) / static_cast<float>(i);
            voice.filter.feed(level * (tone + 0.12f * voice.noise.sample()));
            x = (honk ? 0.42f : 0.28f) * voice.filter.band;
        }
        if (voice.phase > 1024.0f) voice.phase -= 1024.0f;
        return far * x;
    }
} // namespace merutilm::biome::audio
