//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#include "Tread.hpp"

#include <algorithm>
#include <cmath>

namespace merutilm::biome::audio {

    Tread::Floor Tread::floorOf(const Ground ground) {
        switch (ground) {
            case Ground::SNOW: return {.frequency = 2100, .quality = 0.8f, .rub = 0.40f, .pieces = 900, .lowest = 900, .highest = 4200, .ring = 0.0025f, .crackle = 1.1f, .hardness = 0.10f};
            case Ground::SAND: return {.frequency = 1100, .quality = 0.6f, .rub = 0.42f, .pieces = 260, .lowest = 1800, .highest = 6000, .ring = 0.0012f, .crackle = 0.35f, .hardness = 0.12f};
            case Ground::GRASS: return {.frequency = 2600, .quality = 0.6f, .rub = 0.27f, .pieces = 110, .lowest = 1200, .highest = 5200, .ring = 0.0020f, .crackle = 0.6f, .hardness = 0.25f};
            case Ground::LEAVES: return {.frequency = 3100, .quality = 0.7f, .rub = 0.30f, .pieces = 240, .lowest = 1100, .highest = 6500, .ring = 0.0040f, .crackle = 1.5f, .hardness = 0.20f};
            case Ground::WATER: return {.frequency = 1500, .quality = 0.5f, .rub = 0.38f, .pieces = 70, .lowest = 380, .highest = 1500, .ring = 0.0180f, .crackle = 1.6f, .hardness = 0.05f, .wet = true};
            case Ground::ROCK: break;
        }
        return {.frequency = 1900, .quality = 0.9f, .rub = 0.35f, .pieces = 90, .lowest = 1500, .highest = 5500, .ring = 0.0030f, .crackle = 0.7f, .hardness = 1.0f};
    }

    Tread::Tread(const Foot foot, const Ground ground, const Character &character, Noise &form, const float size, const float distance) : floor(floorOf(ground)) {
        const float heavy = std::pow(size, 0.4f), slow = std::exp2(0.25f * character.rhythm) * form.between(0.88f, 1.14f);
        floor.frequency *= std::exp2(0.35f * character.colour) * form.between(0.9f, 1.1f);
        const auto add = [&](const float start, const float seconds, const float force, const float pitch) {
            contacts[count++] = {.start = start * slow, .length = seconds * slow, .force = force * form.between(0.8f, 1.2f), .pitch = pitch * std::exp2(0.25f * character.pitch) * form.between(0.92f, 1.08f)};
        };

        // soft ground lets the foot sink in, which takes longer
        const float soft = 1.0f - floor.hardness;
        switch (foot) {
            case Foot::BOOT:
                add(0.0f, 0.045f + 0.05f * soft, 1.0f, 95.0f);
                add(form.between(0.085f, 0.125f), 0.07f + 0.08f * soft, 0.65f, 125.0f);

                // now and then the toes drag
                if (form.share() < 0.4f) add(form.between(0.19f, 0.24f), 0.05f, 0.25f, 140.0f);
                blow = 0.15f + 0.95f * floor.hardness;
                fade = 0.022f + 0.018f * soft;
                loudness = 0.42f;
                break;
            case Foot::HOOF: {
                // the claws spread: the second one follows at once
                const float claws = form.between(0.006f, 0.020f) * heavy;
                add(0.0f, 0.018f + 0.05f * soft, 1.0f, 210.0f / heavy);
                add(claws, 0.022f + 0.06f * soft, form.between(0.5f, 0.9f), 260.0f / heavy);
                if (form.share() < 0.3f) add(claws + form.between(0.04f, 0.07f), 0.03f, 0.3f, 300.0f / heavy);
                blow = 0.40f + 1.60f * floor.hardness;
                fade = 0.010f + 0.016f * soft;
                loudness = 0.40f;
                floor.rub *= 0.7f;
                break;
            }
            case Foot::PAD:
                add(0.0f, (0.09f + 0.05f * soft) * heavy, 1.0f, 62.0f / heavy);
                add(form.between(0.05f, 0.08f) * heavy, (0.10f + 0.05f * soft) * heavy, 0.7f, 55.0f / heavy);
                blow = (0.05f + 0.13f * size) * (1.0f + 1.5f * floor.hardness);
                fade = 0.035f * heavy;
                loudness = 0.16f + 0.10f * size;
                floor.frequency *= 0.55f / heavy;
                floor.crackle *= 0.6f;
                break;
        }
        rubbing.tune(floor.frequency, floor.quality);
        for (int i = 0; i < count; ++i) length = std::max(length, contacts[i].start + contacts[i].length);
        length += 0.10f + 3.0f * fade + 4.0f * floor.ring;

        // the high notes do not get far
        const float dull = std::exp(-distance / 60.0f);
        floor.rub *= dull;
        floor.crackle *= dull;
        loudness /= 1.0f + distance / 9.0f;
    }

    void Tread::crack(const float pressure, Noise &noise) {
        Piece &piece = pieces[next];
        next = (next + 1) % pieces.size();

        // low ones are big and seldom
        const float high = std::sqrt(noise.share());
        piece.frequency = floor.lowest * std::pow(floor.highest / floor.lowest, high);
        piece.age = 0;
        piece.filter.tune(piece.frequency, std::max(3.14159265f * piece.frequency * floor.ring, 0.7f));

        // most are faint, a few are loud
        const float size = noise.share();
        piece.filter.feed((noise.share() < 0.5f ? -1.0f : 1.0f) * 75.0f * floor.crackle * pressure * (0.08f + size * size * size) * (1.4f - 0.7f * high));
    }

    float Tread::sample(const float age, Noise &noise) {
        constexpr float DT = 1.0f / SAMPLE_RATE;
        float pressure = 0, thump = 0;
        for (int i = 0; i < count; ++i) {
            const Contact &contact = contacts[i];
            const float since = age - contact.start;
            if (since < 0.0f) continue;

            // pressed down at once, then the weight moves on
            const float share = since / contact.length;
            if (share < 1.0f) pressure += contact.force * (1.0f - std::exp(-since / 0.0025f)) * (1.0f - share) * (1.0f - share);
            thump = std::max(thump, contact.force * (1.0f - std::exp(-since / 0.0012f)) * std::exp(-since / fade));

            // the ground is pressed together: the blow gets lower
            if (i + 1 == count || age < contacts[i + 1].start) phase += contact.pitch * (1.0f + 1.4f * std::exp(-since / 0.008f)) * DT;
        }
        phase -= std::floor(phase);
        if (noise.happens(floor.pieces * pressure)) crack(pressure, noise);
        float broken = 0;
        for (Piece &piece: pieces) {
            // a bubble shrinks on its way up
            if (floor.wet && piece.age < 0.12f) piece.filter.tune(piece.frequency * (1.0f + 9.0f * piece.age), 3.14159265f * piece.frequency * floor.ring);
            broken += piece.filter.band;
            piece.filter.feed(0.0f);
            piece.age += DT;
        }

        // rubbing is no even hiss
        uneven += 0.0035f * (noise.share() - uneven);
        rubbing.feed(4.5f * pressure * noise.sample() * std::max(0.5f + 22.0f * (uneven - 0.5f), 0.05f));
        const float end = std::clamp((length - age) / 0.02f, 0.0f, 1.0f);
        return end * loudness * (floor.rub * rubbing.band + broken + blow * thump * std::sin(TWO_PI * phase));
    }
} // namespace merutilm::biome::audio
