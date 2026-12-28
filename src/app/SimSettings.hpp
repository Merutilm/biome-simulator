//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <cstdint>

namespace merutilm::biome {

    enum class IndirectLighting { PROBE_GI, SKY_AMBIENT_RTAO };

    /** Everything the options menu edits. The app reads it every frame. */
    struct SimSettings {
        struct Time {
            float hour = 15.5f;       // 0..24
            float speed = 60.0f;      // simulated seconds per real second
            bool paused = true;
            float moonAge = 0.45f;    // 0 new, 0.25 first quarter, 0.5 full, 0.75 last quarter
        } time;

        struct World {
            int seed = 1337;          // < 2^24: passed to shaders as an exact float

            // CYCLE: calm, rain and storms in turn (WeatherCycle); NATURAL: showers only, where the climate brings them
            enum class Weather { CYCLE, NATURAL, STORM, FOG } weather = Weather::CYCLE;
        } world;

        struct Graphics {
            float renderScale = 0.67f; // internal resolution / output resolution (TAAU; DLSS sets it from its mode)
            enum class Upscaler { TAAU, DLSS } upscaler = Upscaler::TAAU;
            int dlssQuality = 0;              // 0 quality, 1 balanced, 2 performance (DlssUpscaler::Quality)

            // m, how far one sees at sea level in dull weather; half as far again in clear weather, up to 200 km from mountains
            float viewDistance = 15000.0f;

            // m, terrain of chunks with all its details; beyond it the far terrain
            float detailDistance = 2500.0f;
            bool headlamp = false;            // L
            bool shadows = true;              // RT sun shadows
            bool lightShafts = true;          // RT volumetric sun scattering
            float lightShaftStrength = 1.0f;
            bool waterReflections = true;     // RT reflections on the sea
        bool bloom = true;                // glare around bright light
        float bloomStrength = 1.0f;

        // Orton effect and halation, mostly at low sun and in mist (0 = off)
        float dreamStrength = 1.0f;
        bool lensFlare = true;            // soft reddish ghosts / haze when the sun is in view
        float glareStrength = 1.0f;       // sun glare: corona, starburst, veiling glare
        bool autoExposure = true;         // eye adaptation ("pupil")
        float exposureCompensation = 0.0f; // EV
        bool particles = true;            // floating dust motes
        bool animals = true;              // deer, birds and fish
        bool lightning = true;            // flashes and bolts in a storm
            IndirectLighting indirect = IndirectLighting::PROBE_GI;
            bool rtAo = true;                 // ray-traced contact AO
            bool clouds = true;               // volumetric clouds + cloud shadows
            bool farTrees = true;             // tree impostors out to 5.4 km
            bool taa = true;                  // temporal anti-aliasing
            float depthOfField = 0.2f;       // aperture (0 = off)
            float motionBlur = 0.5f;          // shutter fraction (0 = off)
            float vignette = 0.35f;
            float filmGrain = 0.2f;
            bool colorGrading = true;
        } graphics;

        struct Sound {
            // 0 off .. 1
            float volume = 0.7f;
        } sound;

        struct Controls {
            float mouseSensitivity = 1.0f;
            float moveSpeed = 12.0f;  // m/s, x4 sprinting (Shift), x0.3 sneaking (Ctrl)
            bool walk = true;         // follow the ground (no collision otherwise)
            float eyeHeight = 1.7f;

            // 0 none .. 2, how much the head moves with the steps
            float cameraSway = 1.0f;
        } controls;

        static constexpr int MAX_SEED = (1 << 24) - 1;
    };
} // namespace merutilm::biome
