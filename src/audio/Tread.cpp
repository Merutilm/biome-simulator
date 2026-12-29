//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#include "Tread.hpp"

#include <algorithm>
#include <cmath>

namespace merutilm::biome::audio {

    Tread::Floor Tread::floorOf(const Ground ground) {
        switch (ground) {
            case Ground::SNOW: return {.frequency = 1500, .quality = 0.9f, .rub = 0.50f, .pieces = 5200, .lowest = 700, .highest = 2900, .crackle = 0.75f, .jerks = 70, .hardness = 0.10f};
            case Ground::SAND: return {.frequency = 1000, .quality = 0.6f, .rub = 0.45f, .pieces = 4600, .lowest = 900, .highest = 3200, .crackle = 0.34f, .jerks = 55, .hardness = 0.12f};
            case Ground::GRASS: return {.frequency = 1300, .quality = 0.6f, .rub = 0.36f, .pieces = 3000, .lowest = 500, .highest = 3400, .crackle = 0.50f, .jerks = 60, .hardness = 0.25f};
            case Ground::LEAVES: return {.frequency = 1900, .quality = 0.7f, .rub = 0.30f, .pieces = 2400, .lowest = 700, .highest = 4600, .crackle = 0.65f, .jerks = 80, .hardness = 0.20f};
            case Ground::WATER: return {.frequency = 1100, .quality = 0.5f, .rub = 0.60f, .pieces = 1200, .lowest = 450, .highest = 2400, .crackle = 0.65f, .jerks = 45, .hardness = 0.05f};
            case Ground::ROCK: break;
        }
        return {.frequency = 1700, .quality = 0.7f, .rub = 0.45f, .pieces = 2200, .lowest = 700, .highest = 4200, .crackle = 0.70f, .jerks = 90, .hardness = 1.0f};
    }

    Tread::Tread(const Foot foot, const Ground ground, const Character &character, Noise &form, const float size, const float distance) : floor(floorOf(ground)) {
        const float heavy = std::pow(size, 0.4f), slow = std::exp2(0.25f * character.rhythm) * form.between(0.88f, 1.14f);
        floor.frequency *= std::exp2(0.35f * character.colour) * form.between(0.9f, 1.1f);
        const auto add = [&](const float start, const float seconds, const float force) {
            contacts[count++] = {.start = start * slow, .length = seconds * slow, .force = force * form.between(0.8f, 1.2f)};
        };

        // soft ground lets the foot sink in, which takes longer
        const float soft = 1.0f - floor.hardness;
        switch (foot) {
            case Foot::BOOT:
                add(0.0f, 0.09f + 0.07f * soft, 1.0f);
                add(form.between(0.10f, 0.14f), 0.12f + 0.08f * soft, 0.8f);

                // now and then the toes drag
                if (form.share() < 0.4f) add(form.between(0.21f, 0.26f), 0.07f, 0.3f);
                blow = 0.10f + 0.55f * floor.hardness;
                fade = 0.016f;
                loudness = 0.42f;
                thud.tune(110.0f, 0.6f);
                break;
            case Foot::HOOF: {
                // the claws spread: the second one follows at once
                const float claws = form.between(0.008f, 0.024f) * heavy;
                add(0.0f, 0.05f + 0.08f * soft, 1.0f);
                add(claws, 0.06f + 0.09f * soft, form.between(0.5f, 0.9f));
                if (form.share() < 0.3f) add(claws + form.between(0.05f, 0.08f), 0.05f, 0.3f);
                blow = 0.18f + 0.60f * floor.hardness;
                fade = 0.010f;
                loudness = 0.34f;
                thud.tune(190.0f / heavy, 0.6f);
                floor.frequency *= 0.85f / heavy;
                break;
            }
            case Foot::PAD:
                add(0.0f, (0.10f + 0.05f * soft) * heavy, 1.0f);
                add(form.between(0.05f, 0.08f) * heavy, (0.12f + 0.05f * soft) * heavy, 0.7f);
                blow = 0.10f + 0.25f * size;
                fade = 0.028f * heavy;
                loudness = 0.13f + 0.10f * size;
                thud.tune(75.0f / heavy, 0.6f);
                floor.frequency *= 0.6f / heavy;
                floor.highest *= 0.7f;
                break;
        }
        rubbing.tune(floor.frequency, floor.quality);
        for (int i = 0; i < count; ++i) length = std::max(length, contacts[i].start + contacts[i].length);
        length += 0.03f + 3.0f * fade;

        // the high notes do not get far
        const float dull = std::exp(-distance / 60.0f);
        floor.rub *= dull;
        floor.crackle *= dull;
        loudness /= 1.0f + distance / 9.0f;
    }

    void Tread::crack(const float pressure, Noise &noise) {
        Filter &piece = pieces[next];
        next = (next + 1) % pieces.size();

        // it snaps and does not ring: low ones are big and seldom
        const float high = std::sqrt(noise.share());
        piece.tune(floor.lowest * std::pow(floor.highest / floor.lowest, high), 1.1f);

        // most are faint, a few are loud
        const float size = noise.share();
        piece.feed((noise.share() < 0.5f ? -1.0f : 1.0f) * 13.0f * floor.crackle * pressure * (0.35f + size * size) * (1.4f - 0.7f * high));
    }

    float Tread::sample(const float age, Noise &noise) {
        constexpr float DT = 1.0f / SAMPLE_RATE;

        // hard ground stops the foot at once, soft ground lets it sink in
        const float onset = 0.002f + 0.012f * (1.0f - floor.hardness);
        float pressure = 0, impact = 0;
        for (int i = 0; i < count; ++i) {
            const Contact &contact = contacts[i];
            const float since = age - contact.start;
            if (since < 0.0f) continue;
            const float share = since / contact.length;
            if (share < 1.0f) pressure += contact.force * (1.0f - std::exp(-since / onset)) * (1.0f - share) * std::sqrt(1.0f - share);
            impact += contact.force * (1.0f - std::exp(-since / 0.0015f)) * std::exp(-since / fade);
        }

        // the ground gives way in jerks, not evenly: that is the crunch
        if (noise.happens(floor.jerks * std::sqrt(pressure))) giving += noise.between(0.4f, 1.3f);
        giving *= 1.0f - DT / 0.007f;
        const float crushed = pressure * (0.18f + giving);
        if (noise.happens(floor.pieces * crushed)) crack(std::sqrt(pressure), noise);
        float broken = 0;
        for (Filter &piece: pieces) {
            broken += piece.band;
            piece.feed(0.0f);
        }
        rubbing.feed(2.6f * crushed * noise.sample());

        // a dull blow without a note
        thud.feed(9.0f * impact * noise.sample());
        const float end = std::clamp((length - age) / 0.02f, 0.0f, 1.0f);
        return end * loudness * (floor.rub * rubbing.band + broken + blow * thud.low);
    }
} // namespace merutilm::biome::audio
