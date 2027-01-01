//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <vulkan-helper/engine/internal/RendererImGui.hpp>
#include <vulkan-helper/engine/sync/TimestampQueryPool.hpp>
#include "SnowFalls.hpp"
#include "../terrain/Breakers.hpp"
#include "../terrain/ChunkStreamer.hpp"
#include "../vegetation/VegetationLibrary.hpp"
#include "../vegetation/GrassSystem.hpp"
#include "../vulkan/RenderGraphs.hpp"
#include "../vulkan/PostComputePipelines.hpp"
#include "../vulkan/SurfaceComputePipelines.hpp"
#include "../render/GiVolume.hpp"
#include "../render/MaterialTextures.hpp"
#include "../render/DrainageBuffer.hpp"
#include "../render/FarTreeBuffer.hpp"
#include "../render/FallingWater.hpp"
#include "../render/AnimalBuffer.hpp"
#include "../render/WispBuffer.hpp"
#include "../render/MammalBuffer.hpp"
#include "../render/Footprints.hpp"
#include "../render/VolcanicSmoke.hpp"
#include "../render/SurfaceCache.hpp"
#include "../render/NearWater.hpp"
#include "../render/WorldMap.hpp"
#include "../render/DlssUpscaler.hpp"

namespace merutilm::biome {

    /** The left part of the frame, blurred and darkened for the text of the menu. */
    struct PanelSettings {
        // mixed into the blurred frame
        glm::vec3 shade = {0, 0, 0};

        // 0: no panel
        float opacity = 0.0f;

        // right end and the width of the soft edge before it, relative to the width of the frame
        float width = 0.0f;
        float fade = 0.0f;
    };

    /** Post-processing / atmosphere options the app passes every frame. */
    struct PostSettings {
        float bloom = 0.05f;        // bloom strength (0 = off)
        float glare = 1.0f;         // sun glare (veiling glare, corona, starburst)
        float lensFlare = 1.0f;     // lens flare ghosts (0 = off)
        bool autoExposure = true;   // eye adaptation ("pupil")
        float compensation = 0.0f;  // EV
        bool scotopic = true;       // rod vision at night
        bool particles = true;      // floating dust motes
        float dt = 1.0f / 60.0f;    // adaptation time step (s)

        // least luminance the eye adapts to: it stays partly closed in the dark
        float exposureFloor = 0.065f;
        bool resetExposure = false; // jump to the measured luminance (first frame, teleports)
        // realism options
        bool taa = true;             // temporal anti-aliasing / TAAU (sub-pixel jitter + history)
        bool dlss = false;           // DLSS instead of TAAU (only when available)
        DlssUpscaler::Quality dlssQuality = DlssUpscaler::Quality::QUALITY;
        bool clouds = true;          // volumetric clouds + cloud shadows
        bool farTerrain = true;      // the land beyond the chunks
        bool farTrees = true;        // tree impostors beyond the real trees (720 m .. 5.4 km)
        bool gi = true;              // probe GI (else analytic sky ambient)
        bool ao = true;              // ray-traced contact AO
        float dof = 0.2f;           // depth of field aperture (0 = off), auto-focus on the screen centre
        float motionBlur = 0.5f;     // camera motion blur shutter fraction (0 = off)
        float vignette = 0.6f;
        float grain = 0.2f;
        float grading = 1.0f;        // colour grading strength

        // dreamy glow of this moment (0 = off), see BiomeSimApp::dreamyLight
        float dream = 0.0f;

        // behind the menu
        PanelSettings panel = {};
        bool debugGi = false;        // surfaces show indirect light only
    };

    /** GPU time per stage of the frame (timestamp queries), ms. */
    struct FrameTimings {
        static constexpr uint32_t STAGES = 8;
        static constexpr TextKey NAMES[STAGES] = {TextKey::STAGE_CULLING, TextKey::STAGE_GI,    TextKey::STAGE_SCENE,     TextKey::STAGE_SHAFTS,
                                                  TextKey::STAGE_TAA,     TextKey::STAGE_BLOOM, TextKey::STAGE_COMPOSITE, TextKey::STAGE_UI};
        double stageMs[STAGES] = {};
        double sceneMs = 0;   // scene raster + shading
        double presentMs = 0; // everything after the scene up to the swapchain pass
        double imguiMs = 0;
        double totalMs = 0;
    };

    /**
     * Frame = TLAS build -> scene pass (internal resolution, HDR) -> light shafts (quarter resolution) -> tonemap pass
     * (swapchain) -> ImGui pass (swapchain, load).
     */
    class BiomeRenderer final : public vkh::RendererImGui {
        RenderGraphScene *sceneGraph = nullptr;
        RenderGraphPresent *presentGraph = nullptr;
        RenderGraphVolumetric *volumetricGraph = nullptr;
        RenderGraphClouds *cloudsGraph = nullptr;
        RenderGraphPost<SharedImageIndices::MF_TAA, GPCTaa> *taaGraph = nullptr;
        vkh::RenderContext *cloudsContext = nullptr;
        vkh::RenderContext *taaContext = nullptr;
        vkh::BufferContext framesBuffer = {}; // FrameData per frame in flight (host visible)
        glm::mat4 prevViewProj = glm::mat4(1.0f);
        glm::dvec3 prevCameraPosition = {};

        // s, ScenePush::cameraFrac.w of the last frame
        float prevSceneTime = 0;
        uint64_t temporalFrame = 0;
        bool historyReset = true;
        bool taaImagesUndefined = true; // first frame / resize: both TAA images get cleared into SHADER_READ_ONLY
        vkh::RenderContext *sceneContext = nullptr;
        vkh::RenderContext *volumetricContext = nullptr;
        vkh::RenderContext *presentContext = nullptr;
        std::vector<vkh::RenderContext *> bloomContexts = {}; // down 1..5, up 4..1
        std::vector<std::unique_ptr<vkh::PipelineConfigurator>> computeConfigurators = {};
        CPCExposure *exposurePass = nullptr;
        CPCDlssPrep *dlssPrep = nullptr;       // only when DLSS is available
        DlssUpscaler *dlss = nullptr;
        bool dlssReset = true;
        CPCGiUpdate *giPass = nullptr;
        std::unique_ptr<MaterialTextures> materials = nullptr; // before the pipelines (their descriptors sample it)
        std::unique_ptr<GiVolume> giVolume = nullptr;
        std::unique_ptr<SurfaceCache> surfaceCache = nullptr;
        std::unique_ptr<NearWater> nearWater = nullptr;
        std::unique_ptr<FallingWater> fallingWater = nullptr;
        SnowFalls snowFalls = {};

        // of the animals that drink, for the water
        std::vector<FallingWater::Place> rings = {};
        std::unique_ptr<VolcanicSmoke> volcanicSmoke = nullptr;
        std::unique_ptr<Footprints> footprints = nullptr;
        std::unique_ptr<AnimalBuffer> animalBuffer = nullptr;
        std::unique_ptr<WispBuffer> wispBuffer = nullptr;
        std::unique_ptr<MammalBuffer> mammalBuffer = nullptr;
        std::unique_ptr<DrainageBuffer> waterNet = nullptr;
        std::unique_ptr<FarTreeBuffer> farTreeBuffer = nullptr;
        float sea = 0;
        Breakers breakers = {};
        calc::FloodField flood = {};

        // FrameData::lightning, ::lightningForm
        glm::vec4 lightning = {};
        glm::vec4 lightningForm = {};

        // of the frame before, x: lightning.w, y: the light of the flash on the land (ScenePush::sunDir)
        glm::vec2 lightningBefore = {};
        CPCSurfaceFill *surfaceFill = nullptr;
        CPCFlood *floodPass = nullptr;
        CPCCloudShadow *cloudShadow = nullptr;
        CPCNearWater *nearWaterPass = nullptr;
        std::unique_ptr<WorldMap> worldMap = nullptr;
        CPCWorldMap *worldMapPass = nullptr;
        CPCCaveMap *caveMapPass = nullptr;
        CPCMapClouds *mapCloudsPass = nullptr;
        bool mapOpen = false; // the map covers the window: the scene is not drawn
        vkh::BufferContext exposureBuffer = {};
        PostSettings post = {};
        VkExtent2D lastBloomExtent = {};
        std::unique_ptr<vkh::TimestampQueryPool> timestamps = nullptr;
        ScenePush scene = {};
        glm::dvec3 cameraPosition = {};
        ChunkStreamer *streamer = nullptr;
        VegetationLibrary *vegetation = nullptr;
        GrassSystem *grass = nullptr;
        FrameTimings lastTimings = {};
        bool loading = false; // the pipelines are not ready: only the UI is drawn

    public:
        template<typename F>
            requires std::is_invocable_v<F>
        explicit BiomeRenderer(vkh::Engine &engine, vkh::WindowContext &wc, F &&imguiFunc) :
            RendererImGui(engine, wc, std::forward<F>(imguiFunc)) {
            BiomeRenderer::init();
        }

        ~BiomeRenderer() override { BiomeRenderer::cleanup(); }

        void bindStreamer(ChunkStreamer &chunkStreamer);

        /** DLSS path (the DLSS input images must exist in the shared image context, see refreshSharedImgContexts). */
        void attachDlss(DlssUpscaler &upscaler);

    private:
        /** The nearest mouths that drink, for the water of the next frame. */
        void setRings(const Wildlife &wildlife, const glm::dvec3 &camera);

        void cmdDlss(VkCommandBuffer cbh, uint32_t frameIndex, VkExtent2D internal, glm::vec2 jitterNdc,
                     const PostSettings &post);

    public:

        void bindVegetation(VegetationLibrary &library);

        void bindGrass(GrassSystem &system);

        void setSwampVisible(bool visible);

        [[nodiscard]] Footprints &getFootprints() const { return *footprints; }

        /** The animals of the next frame. forward: where the camera looks; time: scene time (s) */
        void setAnimals(const Wildlife &wildlife, const glm::dvec3 &camera, const glm::vec3 &forward, const double time) {
            setRings(wildlife, camera);
            animalBuffer->write(wildlife.getAnimals());
            mammalBuffer->write(wildlife.getHerds().getBeasts(), camera, forward, time);
        }

        /** The breath of the animals and the webs of the next frame. temperature: C, humidity: of the land at the camera, storm: WeatherCycle::getLevel */
        void setWisps(const Wildlife &wildlife, const glm::dvec3 &camera, float temperature, float humidity, glm::vec3 sun, float storm) const;

        /** state: of the sea, WeatherCycle::getSea, waves: of the same frame */
        void setSea(const float state, const Breakers &waves) {
            sea = state;
            breakers = waves;
            footprints->setShore(waves.getTrace());
        }

        /** How high the rivers stand: FloodHistory::getField */
        void setFlood(const calc::FloodField &field) { flood = field; }

        [[nodiscard]] NearWater &getNearWater() const { return *nearWater; }

        /** The bolt of the moment. foot: relative to the camera (m); light: Lightning::brightness; dice, bolt, clouds: of Lightning::Strike. */
        void setLightning(const glm::vec3 foot, const float light, const uint32_t dice, const bool bolt, const float clouds) {
            lightning = glm::vec4(foot, light);
            lightningForm = {static_cast<float>(dice), bolt ? 1.0f : 0.0f, light, clouds};
        }

        /** Full GI probe updates for a few frames (after a teleport). */
        void resetGi() const { if (giVolume) giVolume->requestWarmup(8); }

        /** Drops the TAA history (teleports, camera cuts); imagesRecreated: the TAA images are new (undefined layout). */
        void resetHistory(const bool imagesRecreated = false) {
            historyReset = true;
            dlssReset = true;
            if (imagesRecreated) taaImagesUndefined = true;
        }

        /** While loading, a frame is only the UI on the swapchain image: it needs none of the pipelines of the scene. */
        void setLoading(const bool value) { loading = value; }

        void setMapOpen(const bool value) { mapOpen = value; }

        [[nodiscard]] WorldMap &getWorldMap() const { return *worldMap; }

        /** The streams around the camera; it has to cover the camera before the terrain is made there. */
        [[nodiscard]] DrainageBuffer &getWaterNet() const { return *waterNet; }

        void setPostSettings(const PostSettings &settings) { post = settings; }

        /** Exposure state (adapted luminance, exposure, measured luminance), host visible. */
        [[nodiscard]] const float *getExposureState() const {
            return reinterpret_cast<const float *>(exposureBuffer.mappedMemory);
        }

        void setScene(const ScenePush &push, const glm::dvec3 &camera) {
            scene = push;
            cameraPosition = camera;
        }

        [[nodiscard]] const FrameTimings &getLastTimings() const { return lastTimings; }

    protected:
        void init() override;

        void cleanup() override;

        /** Everything up to the picture before the present pass. */
        void cmdRenderOffscreen() override;

        /** The present pass and the user interface; only the latter while loading and in the map. */
        void cmdRender(uint32_t swapchainImageIndex) override;
    };
} // namespace merutilm::biome
