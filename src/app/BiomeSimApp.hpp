//
// Created by Claude Opus 5.5 on 2026-12-22.
//

#pragma once
#include <vulkan-helper/Application.hpp>
#include "BiomeRenderer.hpp"
#include "FlyCamera.hpp"
#include "SimSettings.hpp"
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
        bool quitRequested = false;
        bool regenerateRequested = false;
        bool renderScaleChanged = false;
        bool readyPrinted = false;
        double lastTime = 0;
        double sceneTime = 0;
        uint64_t frameCount = 0;
        double smoothedFrameMs = 0;
        // where the camera is (CPU density at the camera, refreshed every frame)
        float surfaceHeight = 0;     // topmost surface in the camera's column
        double cameraDepth = 0;      // surfaceHeight - camera y: > 0 underground, < 0 above / in water
        uint32_t cameraFlags = 0;    // CAMERA_IN_ROCK | CAMERA_IN_WATER (ScenePipelines.hpp)

    public:
        static constexpr uint64_t READY_AFTER_FRAMES = 4;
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

        void respawn();

        void moveCamera(float dt);

        void updateCameraMedium();

        /** Tree lineup on the nearest flat land and a camera framing it. */
        void showTreeLineup();

        /** (Re)creates trees and grass for the streamer's current seed. */
        void createVegetation();

        /** Capture hook: camera at eye height inside the nearest region of the named biome. */
        void moveToBiome(const char *spec);

        void applyStartupOverrides();

        [[nodiscard]] ScenePush buildScene() const;

        [[nodiscard]] glm::vec3 sunDirection() const;
    };
} // namespace merutilm::biome
