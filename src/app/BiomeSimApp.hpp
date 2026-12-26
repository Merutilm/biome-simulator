//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
//

#pragma once
#include <vulkan-helper/Application.hpp>
#include "BiomeRenderer.hpp"
#include "FlyCamera.hpp"
#include "SimSettings.hpp"
#include "../ui/MapScreen.hpp"
#include "../ui/OptionsMenu.hpp"

namespace merutilm::biome {

    class BiomeSimApp final : public vkh::Application {
        BiomeRenderer *renderer = nullptr;
        std::unique_ptr<ChunkStreamer> streamer = nullptr;
        DlssUpscaler dlss;
        std::unique_ptr<VegetationLibrary> vegetation = nullptr; // destroyed before the streamer (BLAS via its accel)
        std::unique_ptr<GrassSystem> grass = nullptr;
        int exposureResetFrames = 3; // eye adaptation jumps to the scene for the first frames
        int swingFrames = -1;        // capture hook BIOME_SIM_SWING: frames since the swing (-1: none)
        float swingDt = 0.3f;
        FlyCamera camera = {};
        SimSettings settings = {};
        ui::UiFonts fonts = {};
        ui::OptionsMenu optionsMenu = {};
        float uiScale = 1.0f;
        bool menuOpen = false;
        bool debugOverlay = false;
        bool mapOpen = false;
        MapView mapView = {};
        std::optional<glm::dvec2> mapTeleport = std::nullopt; // requested place (x, z), see teleportFromMap
        bool quitRequested = false;
        bool regenerateRequested = false;
        const char *teleportRequested = nullptr; // place, see teleport
        bool teleportFailed = false;             // shown in the menu
        bool renderScaleChanged = false;
        bool readyPrinted = false;
        bool pipelinesReady = false; // see updateLoading
        bool resizePending = false;  // the window was resized before that
        bool giStale = false;        // the probes were filled before the terrain around the spawn was complete
        double lastTime = 0;
        double sceneTime = 0;
        // input state (Minecraft controls, Shift and Ctrl swapped)
        double lastSpaceTime = -1;   // double tap toggles flying
        double lastForwardTime = -1; // double tap sprints until W is released
        bool sprintLatched = false;
        bool cursorCaptured = false;
        glm::dvec2 lastCursor = {0, 0};
        double verticalSpeed = 0;    // m/s, only while airborne
        bool airborne = false;       // jumping / falling (walk mode)
        uint64_t frameCount = 0;
        double smoothedFrameMs = 0;
        // where the camera is (CPU density at the camera, refreshed every frame)
        float surfaceHeight = 0;     // topmost surface in the camera's column
        double cameraDepth = 0;      // surfaceHeight - camera y: > 0 underground, < 0 above / in water
        uint32_t cameraFlags = 0;    // CAMERA_IN_ROCK | CAMERA_IN_WATER (ScenePipelines.hpp)
        float mistLevel = 0;         // height of the mist in the valleys of a plateau (m), 0: none
        float mistTarget = 0;        // what mistLevel moves toward

    public:
        static constexpr uint64_t READY_AFTER_FRAMES = 4;
        static constexpr int SURROUNDING_POINTS = 17;
        int settledCount = 0;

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

        /**
         * Until the pipelines are created, draws the loading screen instead of the frame and returns false. A resize in
         * that time is done at the end: the render passes cannot be replaced while pipelines are created with them.
         */
        bool updateLoading();

        void respawn();

        /** Captures the cursor while the menu and the map are closed and turns the camera with the mouse. */
        void updateLook();

        /** Walk <-> fly; leaving flight in the air starts a fall. */
        void toggleFlying();

        void moveCamera(float dt);

        /** Walk mode: ground following, jump and fall. */
        void moveVertically(float dt);

        /** Ground under the feet: cave floor, surface or sea surface (y); NaN without a floor within reach. */
        [[nodiscard]] double groundBelow() const;

        void updateCameraMedium();

        /** Point index (< SURROUNDING_POINTS) of two rings around the camera, 900 m and 2 km wide; the last is the camera. */
        [[nodiscard]] glm::vec2 surroundingPoint(int index) const;

        /** Lets the mist of the plateaus follow the valley floors around the camera. */
        void updateMist(float dt);

        /** Tree lineup on the nearest flat land and a camera framing it. */
        void showTreeLineup();

        /** (Re)creates trees and grass for the streamer's current seed. */
        void createVegetation();

        /** Capture hook BIOME_SIM_BIOME=<place>,<eye height>,<pitch deg>: teleport, then flying. */
        void moveToBiome(const char *spec);

        /**
         * Camera eyeHeight above the ground at the nearest spot of the place: a name of BIOME_NAMES, "ruin", "river"
         * or "lake" (with "-frozen": frozen water). false: none within reach, the camera stays.
         */
        bool teleport(const char *place, float eyeHeight);

        /** Menu request: teleport in the current movement mode; closes the menu, or leaves a message in it. */
        void teleportFromMenu(const char *place);

        /** Onto the highest ground (or the water) at the place, in the current movement mode; closes the map. */
        void teleportFromMap(glm::dvec2 place);

        /** Opens the map around the camera, or closes it. */
        void toggleMap();

        void applyStartupOverrides();

        [[nodiscard]] ScenePush buildScene() const;

        [[nodiscard]] glm::vec3 sunDirection() const;
    };
} // namespace merutilm::biome
