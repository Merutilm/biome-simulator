//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <future>
#include <vulkan-helper/Application.hpp>
#include "BiomeRenderer.hpp"
#include "FlyCamera.hpp"
#include "Footsteps.hpp"
#include "Lightning.hpp"
#include "SimSettings.hpp"
#include "SoundDirector.hpp"
#include "WalkMotion.hpp"
#include "FloodHistory.hpp"
#include "WeatherCycle.hpp"
#include "../terrain/Puddles.hpp"
#include "../terrain/RegionSearch.hpp"
#include "../wildlife/Wildlife.hpp"
#include "../terrain/SeaWaves.hpp"
#include "ShoreWater.hpp"
#include "../ui/LoadingScreen.hpp"
#include "../ui/MapScreen.hpp"
#include "../ui/OptionsMenu.hpp"

namespace merutilm::biome {

    class BiomeSimApp final : public vkh::Application {
        BiomeRenderer *renderer = nullptr;
        std::unique_ptr<ChunkStreamer> streamer = nullptr;
        DlssUpscaler dlss;
        std::unique_ptr<VegetationLibrary> vegetation = nullptr;
        std::unique_ptr<GrassSystem> grass = nullptr;
        uint32_t exposureResetFrames = 3; // eye adaptation jumps to the scene for the first frames
        int32_t swingFrames = -1;        // capture hook BIOME_SIM_SWING: frames since the swing (-1: none)
        float swingDt = 0.3f;
        FlyCamera camera = {};
        SimSettings settings = {};
        ui::OptionsMenu optionsMenu = {};
        ui::UiContext uiContext = {};
        bool menuOpen = false;

        // 0 closed .. 1 open, follows menuOpen
        float menuOpacity = 0.0f;
        bool debugOverlay = false;
        bool mapOpen = false;
        MapView mapView = {};
        bool mapClouds = true;
        bool mapCaves = false;
        ui::MapCursor mapCursor = {};

        // the map of the caves instead of that of the land, drawn for an eye at this world y
        bool mapPassages = false;
        float mapLevel = 0;

        // s until a key that is held down moves the level again
        float mapLevelPause = 0;
        MapView passagesView = {.metresPerPixel = 0.4};

        // camera position at the place clicked on the map, see teleportFromMap
        std::future<std::optional<glm::dvec3>> mapTeleport = {};
        bool quitRequested = false;
        bool regenerateRequested = false;
        const char *teleportRequested = nullptr; // place, see teleport
        bool teleportFailed = false;             // shown in the menu
        bool renderScaleChanged = false;
        bool readyPrinted = false;

        // the loading screen is shown, see updateLoading
        bool loading = true;
        bool pipelinesReady = false;

        // 1 while loading, then the loading screen fades into the landscape
        float loadingOpacity = 1.0f;

        // 0 .. 1, never goes back while loading
        float loadingProgress = 0;

        // of findSpawn
        std::atomic<uint32_t> spawnRows = 0;

        // valid while it runs; destroyed (waited for) before spawnRows
        std::future<SpawnPoint> spawnSearch = {};
        bool resizePending = false;  // the window was resized before that
        bool giStale = false;        // the probes were filled before the terrain around the spawn was complete
        double lastTime = 0;
        double sceneTime = 0;
        // input state (Minecraft controls, Shift and Ctrl swapped)
        double lastSpaceTime = -1;   // double tap toggles flying

        // factor on the speed of a flight in debug mode, grows while keys are held
        float flyBoost = 1.0f;
        bool cursorCaptured = false;
        glm::dvec2 lastCursor = {0, 0};
        double verticalSpeed = 0;    // m/s, only while airborne
        bool airborne = false;       // jumping / falling (walk mode)
        uint64_t frameCount = 0;
        double smoothedFrameMs = 0;
        // where the camera is (CPU density at the camera, refreshed every frame)
        float surfaceHeight = 0;     // topmost surface in the camera's column

        // m, the water in the camera's column (calc::water_level), and the camera below it in the last frame
        float waterLevel = calc::NO_WATER;
        float submerged = calc::NO_WATER;
        double cameraDepth = 0;      // surfaceHeight - camera y: > 0 underground, < 0 above / in water
        uint32_t cameraFlags = 0;    // CAMERA_IN_ROCK | CAMERA_IN_WATER (ScenePipelines.hpp)
        float mistLevel = 0;         // height of the mist in the valleys of a plateau (m), 0: none

        // m over the ground that the flood of a river carries a walker
        float floating = 0;

        // 0 .. 1, how brown a flood has turned the water there
        float waterMud = 0;

        WeatherCycle weather = {};
        ShoreWater shoreWater = {};

        // m, what the breakers add to the sea in the camera's column
        float breakerHeight = 0;

        FloodHistory flood = {};
        Lightning lightning = {};
        Footsteps footsteps = {};
        Gait gait = WALK;
        WalkMotion walkMotion = {};

        // what is added to the camera while a frame is drawn
        WalkMotion::Sway sway = {};
        Wildlife wildlife = {};

        // of the land at the camera, and where that was
        BiomeSample climateThere = {};
        glm::vec2 climateAt = {1e9f, 0.0f};
        SoundDirector sounds = {};

        // m/s, how fast the camera walks or flies
        float cameraSpeed = 0;
        float mistTarget = 0;        // what mistLevel moves toward

    public:
        static constexpr uint64_t READY_AFTER_FRAMES = 4;
        static constexpr int32_t SURROUNDING_POINTS = 17;

        // time a batch of terrain chunks is meant to take, in the background while playing (ms)
        static constexpr double LOADING_BATCH_MS = 100.0;
        static constexpr double PLAYING_BATCH_MS = 25.0;

        // s until a flight with held keys is twice as fast, and the speed it ends at (m/s)
        static constexpr float FLY_DOUBLING = 0.8f;
        static constexpr float FLY_MAX_SPEED = 5000.0f;
        int32_t settledCount = 0;

        explicit BiomeSimApp(vkh::ApplicationCreateInfo info, vkh::WindowInitializerSettings wic) :
            Application(std::move(info), std::move(wic)) {}

        ~BiomeSimApp() override;

        BiomeSimApp(const BiomeSimApp &) = delete;

        BiomeSimApp &operator=(const BiomeSimApp &) = delete;

        BiomeSimApp(BiomeSimApp &&) = delete;

        BiomeSimApp &operator=(BiomeSimApp &&) = delete;

        void refreshSharedImgContexts(VkExtent2D extent) override;

        void registerRenderers() override;

        void addListeners() override;

    protected:
        void renderImGui() override;

    private:
        void update();

        /** Size and colours of the user interface, and how far the menu and the loading screen are faded in. */
        void updateUi(float dt);

        /**
         * Until the pipelines are created and the terrain and the plants around the spawn are there, draws the loading screen
         * instead of the frame and returns false. A resize while pipelines are created is done afterwards: the render passes
         * cannot be replaced while they are in use.
         */
        bool updateLoading();

        /** Terrain and plants around the camera for some 30 ms; true once nothing is missing. */
        bool loadWorld();

        /** What the loading screen shows. */
        [[nodiscard]] std::array<ui::LoadingStage, 4> loadingStages();

        /** Starts over in the world of the seed in the settings: the search for the spawn runs in the background. */
        void respawn();

        /** Moves the camera to the spawn once it is found. */
        void finishRespawn(const SpawnPoint &spawn);

        /** Captures the cursor while the menu and the map are closed and turns the camera with the mouse. */
        void updateLook();

        /** Walk <-> fly; leaving flight in the air starts a fall. Only the debug mode can take off. */
        void toggleFlying();

        void moveCamera(float dt);

        /** Walk mode: ground following, jump and fall. */
        void moveVertically(float dt);

        /** The part of a horizontal step on foot that does not lead into a wall of rock: all, one axis or none of it. */
        [[nodiscard]] glm::dvec3 stopAtWalls(const glm::dvec3 &move) const;

        /** Ground under the feet: cave floor, surface or sea surface (y); NaN without a floor within reach. */
        [[nodiscard]] double groundBelow() const;

        void updateCameraMedium();

        /** Point index (< SURROUNDING_POINTS) of two rings around the camera, 900 m and 2 km wide; the last is the camera. */
        [[nodiscard]] glm::vec2 surroundingPoint(int32_t index) const;

        /** Lets the mist of the plateaus follow the valley floors around the camera. */
        void updateMist(float dt);

        /** Lets the walker step on, with a print in the ground for each step. */
        void updateFootsteps(float dt);

        /** Rings and wakes on the water that the camera wades or swims through. sole: under the feet of the walker, step: of this frame */
        void updateRipples(const glm::dvec3 &sole, const std::optional<Footsteps::Step> &step, float dt);

        /** The animals, or none of them when the options hide them. */
        [[nodiscard]] const Wildlife &visibleWildlife() const;

        /** The print of a mammal in the ground. */
        void addPrint(const Herds::Footfall &step) const;

        /** Size of its foot, as Footprints::add wants it. */
        [[nodiscard]] static float printSize(const Herds::Footfall &step);

        /** Lets the animals around the camera live on; mammals leave prints, too. */
        void updateWildlife(float dt);

        /** What the keys ask for. */
        [[nodiscard]] Gait chooseGait() const;

        /** Moves the camera with the steps, until removeSway takes it back. */
        void applySway(float dt);

        void removeSway();

        /** What is heard at the camera. */
        void updateSounds(float dt);

        /** How dreamy the light is right now, 0 .. 1: a low sun and mist around the camera, little at noon and at night. */
        [[nodiscard]] float dreamyLight() const;

        /** Tree lineup on the nearest flat land and a camera framing it. */
        void showTreeLineup();

        /** (Re)creates trees and grass for the streamer's current seed. */
        void createVegetation();

        /** Capture hook BIOME_SIM_BIOME=<place>,<eye height>,<pitch deg>: teleport, then flying. */
        void moveToBiome(const char *spec);

        /**
         * Camera eyeHeight above the ground at the nearest spot of the place: a name of BIOME_NAMES, "ruin", "volcano", "crater-lake", "river"
         * or "lake" (with "-frozen": frozen water). false: none within reach, the camera stays.
         */
        bool teleport(const char *place, float eyeHeight);

        /** Menu request: teleport in the current movement mode; closes the menu, or leaves a message in it. */
        void teleportFromMenu(const char *place);

        /**
         * Looks for the highest ground (or the water) at the place in the background: rivers nobody has seen yet take seconds.
         * On the map of the caves for the passage there.
         */
        void teleportFromMap(glm::dvec2 place);

        /** Goes there once it is found, in the current movement mode, and closes the map. A map closed before that cancels it. */
        void finishTeleportFromMap();

        /** Opens the map around the camera, or closes it. Under the rock it is that of the caves. */
        void toggleMap();

        /** Moves the level of the map of the caves by a number of steps, but not above the ground or below the world. */
        void moveMapLevel(int32_t steps);

        /** The level keeps moving while its key is held down, as fast as the map is drawn. */
        void updateMapLevel(float dt);

        /** Changes between the map of the land and that of the caves, at the same place. */
        void switchMap();

        void applyStartupOverrides();

        [[nodiscard]] ScenePush buildScene() const;

        /** Height of the sea over the camera, with its waves. */
        [[nodiscard]] double seaLevel() const;

        [[nodiscard]] glm::vec3 sunDirection() const;
    };
} // namespace merutilm::biome
