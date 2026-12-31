//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cstddef>
#include <cstdint>
#include "app/Footsteps.hpp"

/**
 * Every sound that happens once, and where its recordings lie: res/sounds/<path>.ogg or .wav, and with a number behind it if
 * there are several (wolf_howl_1.ogg, wolf_howl_2.ogg). A new sound: one line here and its file. The calls of the animals stand
 * from SONG to WOODPECKER and from DEER_ROAR to CAMEL, see isCall.
 */
#define BIOME_SIM_SOUND_KEYS(X)                                                                                              \
    X(THUNDER, "weather/thunder")                                                                                            \
    X(STEP, "step/boot")                                                                                                     \
    X(SONG, "animal/songbird")                                                                                               \
    X(HONK, "animal/goose")                                                                                                  \
    X(GULL, "animal/gull")                                                                                                   \
    X(EAGLE, "animal/eagle")                                                                                                 \
    X(OWL, "animal/owl")                                                                                                     \
    X(CUCKOO, "animal/cuckoo")                                                                                               \
    X(CROW, "animal/crow")                                                                                                   \
    X(DOVE, "animal/dove")                                                                                                   \
    X(FROG, "animal/frog")                                                                                                   \
    X(WOLF, "animal/wolf_howl")                                                                                              \
    X(DEER, "animal/deer_alarm")                                                                                             \
    X(BAT, "animal/bat")                                                                                                     \
    X(WOODPECKER, "animal/woodpecker")                                                                                       \
    X(SPLASH, "nature/splash")                                                                                               \
    X(CREAK, "nature/tree_creak")                                                                                            \
    X(PEBBLES, "nature/pebbles")                                                                                             \
    X(ICE, "nature/ice_crack")                                                                                               \
    /* mammals: when startled, and to each other */                                                                          \
    X(DEER_ROAR, "animal/deer_roar")                                                                                         \
    X(REINDEER, "animal/reindeer")                                                                                           \
    X(ANTELOPE, "animal/antelope_alarm")                                                                                     \
    X(ANTELOPE_ROAR, "animal/antelope_roar")                                                                                 \
    X(BOAR, "animal/boar")                                                                                                   \
    X(BOAR_WOOF, "animal/boar_alarm")                                                                                        \
    X(GROWL, "animal/wolf_growl")                                                                                            \
    X(BEAR, "animal/bear")                                                                                                   \
    X(IBEX, "animal/ibex")                                                                                                   \
    X(TRUMPET, "animal/elephant_trumpet")                                                                                    \
    X(RUMBLE, "animal/elephant_rumble")                                                                                      \
    X(GIRAFFE, "animal/giraffe")                                                                                             \
    X(CAMEL, "animal/camel")                                                                                                 \
    /* hard and soft feet, and the sinews of a reindeer */                                                                   \
    X(HOOF, "step/hoof")                                                                                                     \
    X(PAD, "step/paw")                                                                                                       \
    X(CLICK, "step/reindeer_click")

namespace merutilm::biome::audio {

#define BIOME_SIM_SOUND_KEY(name, path) name,
    enum class SoundKey : uint32_t { BIOME_SIM_SOUND_KEYS(BIOME_SIM_SOUND_KEY) COUNT };
#undef BIOME_SIM_SOUND_KEY

    /** Whether an animal makes this sound with its voice (or its beak), and not with its feet. */
    constexpr bool isCall(const SoundKey key) {
        using enum SoundKey;
        return (key >= SONG && key <= WOODPECKER) || (key >= DEER_ROAR && key <= CAMEL);
    }

    /** Whether it is the sound of a foot, of the player or of an animal. */
    constexpr bool isFootstep(const SoundKey key) {
        using enum SoundKey;
        return key == STEP || key == HOOF || key == PAD || key == CLICK;
    }

    inline constexpr size_t GROUNDS = static_cast<size_t>(Ground::WATER) + 1;

    // steps of boots, hooves and paws on each ground are types of their own
    inline constexpr size_t SOUND_TYPES = static_cast<size_t>(SoundKey::COUNT) + 3 * GROUNDS;

    /** Number of what sounds alike, below SOUND_TYPES. The ground matters only to feet. */
    constexpr uint32_t soundTypeOf(const SoundKey key, const Ground ground) {
        const auto count = static_cast<uint32_t>(SoundKey::COUNT), grounds = static_cast<uint32_t>(GROUNDS), on = static_cast<uint32_t>(ground);
        switch (key) {
            case SoundKey::STEP: return count + on;
            case SoundKey::HOOF: return count + grounds + on;
            case SoundKey::PAD: return count + 2u * grounds + on;
            default: return static_cast<uint32_t>(key);
        }
    }
} // namespace merutilm::biome::audio
