//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include "SharedImageIndices.hpp"
#include <cstdint>
#include <vulkan-helper/engine/configurator/BufferlessGraphicsPipelineConfigurator.hpp>
#include <vulkan-helper/engine/configurator/GeneralPostProcessGraphicsPipelineConfigurator.hpp>
#include <algorithm>
#include <array>
#include <glm/glm.hpp>

namespace merutilm::biome {

    /** Mirrors ScenePush in scene_common.glsl. Camera-relative: viewProj has no translation. */
    struct alignas(16) ScenePush {
        glm::mat4 viewProj;
        glm::ivec4 cameraChunk; // xyz: camera LOD-0 chunk (64 m units), w: world seed
        glm::vec4 cameraFrac;   // xyz: position inside that chunk (m), w: time (s)
        glm::vec4 sunDir;       // xyz: toward the sun, its length: 1 + the light of a flash of lightning (Lightning::ambient), w: intensity
        glm::vec4 params;       // x: packViewAndMist, y: camera depth below the surface (m), z: flags (below) and the moon age,
                                // w: light shaft strength (0 = off)
    };
    static_assert(sizeof(ScenePush) == 128, "maxPushConstantsSize is only guaranteed to be 128");

    /**
     * ScenePush::params.x: reach of the detailed terrain (m, in steps of 64, below 16 km) and the height of the mist in the valleys of a
     * plateau (m, in steps of 1/4, 0: none) as one whole number, which a float holds exactly up to 24 bits.
     */
    inline float packViewAndMist(const float viewDistance, const float mistLevel) {
        const auto view = static_cast<uint32_t>(std::clamp(viewDistance / 64.0f + 0.5f, 1.0f, 255.0f));
        const auto mist = static_cast<uint32_t>(std::clamp(mistLevel * 4.0f, 0.0f, 65535.0f));
        return static_cast<float>(view << 16 | mist);
    }

    // stands for the height of the mist while the camera is in water: entirely muddy (waterMud in scene_common.glsl)
    inline constexpr float MUD_LEVEL = 10000.0f;

    /** ScenePush::cameraChunk.w: the seed (bits 0-23) and how far one sees at sea level in dull weather (m, in steps of 250). */
    inline int32_t packSeedAndSight(const uint32_t seed, const float sight) {
        const auto range = static_cast<uint32_t>(std::clamp(sight / 250.0f + 0.5f, 1.0f, 255.0f));
        return static_cast<int32_t>(range << 24 | (seed & 0xFFFFFFu));
    }

    inline uint32_t seedOf(const ScenePush &scene) { return static_cast<uint32_t>(scene.cameraChunk.w) & 0xFFFFFFu; }

    /** ScenePush::params.w: strength of the light shafts (0 .. 3.9, below 0: their debug view), storm and wetness (0 .. 1). */
    inline float packWeather(const float shafts, const float storm, const float wetness) {
        const uint32_t strength = shafts < 0.0f ? 127u : static_cast<uint32_t>(std::clamp(shafts * 32.0f + 0.5f, 0.0f, 126.0f));
        const auto level = static_cast<uint32_t>(std::clamp(storm, 0.0f, 1.0f) * 1023.0f + 0.5f);
        const auto wet = static_cast<uint32_t>(std::clamp(wetness, 0.0f, 1.0f) * 127.0f + 0.5f);
        return static_cast<float>(strength << 17 | level << 7 | wet);
    }

    /** The storm in ScenePush::params.w, 0 .. 1: stormLevel in scene_common.glsl. */
    inline float stormOf(const ScenePush &scene) { return static_cast<float>(static_cast<uint32_t>(scene.params.w) >> 7 & 1023u) / 1023.0f; }

    // ScenePush::params.z flags, mirrored in scene_common.glsl
    inline constexpr uint32_t CAMERA_IN_ROCK = 1;
    inline constexpr uint32_t CAMERA_IN_WATER = 2;
    inline constexpr uint32_t RENDER_NO_SHADOWS = 4;     // graphics options, same flag word
    inline constexpr uint32_t RENDER_NO_REFLECTIONS = 8;
    inline constexpr uint32_t RENDER_NO_CLOUDS = 16;
    inline constexpr uint32_t RENDER_NO_GI = 32;
    inline constexpr uint32_t RENDER_NO_AO = 64;
    inline constexpr uint32_t RENDER_DEBUG_GI = 128;
    inline constexpr uint32_t RENDER_FRONTS = 256;
    inline constexpr uint32_t RENDER_WEATHER_FOG = 512;
    inline constexpr uint32_t RENDER_HEADLAMP = 1024;     // headlamp.glsl
    inline constexpr uint32_t MOON_AGE_SHIFT = 11;        // bits 11-22: moon age (a float holds 24 bits exactly)
    inline constexpr uint32_t MOON_AGE_STEPS = 4096;
    inline constexpr uint32_t RENDER_STORM_EVERYWHERE = 1u << 23; // the last bit of a float

    /**
     * Common part of the scene pipelines: a ScenePush push constant (vertex + fragment).
     */
    class GPCSceneBase : public vkh::BufferlessGraphicsPipelineConfigurator {
        std::unique_ptr<vkh::PushConstant> scenePush = nullptr;

    public:
        static constexpr uint32_t PUSH_SCENE = 0;

        using BufferlessGraphicsPipelineConfigurator::BufferlessGraphicsPipelineConfigurator;

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override {}

        void setScene(const ScenePush &push) const { scenePush->getHostObject().set<ScenePush>(PUSH_SCENE, push); }

        [[nodiscard]] const ScenePush &getScene() const { return scenePush->getHostObject().get<ScenePush>(PUSH_SCENE); }

    protected:
        void configurePushConstant(vkh::PipelineLayoutManager &pipelineLayoutManager) override;

        /** What a pipeline does with the flow image (MF_FLOW), the second target of the scene pass. */
        enum class FlowTarget : uint32_t {
            KEEPS,  // draws into the scene and leaves the flow as it is
            WRITES, // the shader has an output for it: what the wind moves
            NONE    // draws into another pass, which has no such target
        };

        [[nodiscard]] virtual FlowTarget getFlowTarget() const { return FlowTarget::KEEPS; }

        [[nodiscard]] std::vector<VkGraphicsPipelineCreateInfo>
        generatePipelineInfo(const vkh::PipelineManager &pipelineManager, vkh::RenderPass *rp, uint32_t subpass,
                             vkh::GraphicsPipelineConfiguration &pipelineConfiguration) override;

        /** Bindings base, base + 1: material albedo / surface arrays (materials.glsl), base + 2: GI probes. */
        void appendSurfaceInputs(vkh::DescriptorManager &manager, uint32_t base);
    };

    /** The two passes of the depth prepass, and the way around it. */
    enum class ScenePass : uint32_t {
        DEPTH,   // writes the depth only
        SHADING, // shades the pixels whose depth equals the one of the depth pass
        SINGLE   // writes the depth and shades at once: many tiny opaque triangles, dearer to process than to overdraw
    };

    /**
     * Opaque geometry drawn in both passes of the depth prepass: only the nearest surface of a pixel is shaded.
     * The passes share the vertex shader (invariant gl_Position) and must get the same push constant and the same draws,
     * otherwise the EQUAL test fails and leaves holes (RenderGraphScene sets both).
     */
    class GPCPrepassed : public GPCSceneBase {
        ScenePass pass;

    public:
        explicit GPCPrepassed(vkh::Engine &engine, vkh::WindowContext &wc, const std::string &vertName,
                              const std::string &shadingFragName, const std::string &depthFragName,
                              const ScenePass pass) :
            GPCSceneBase(engine, wc, vertName, pass == ScenePass::DEPTH ? depthFragName : shadingFragName),
            pass(pass) {}

    protected:
        [[nodiscard]] RasterOptions getRasterOptions() const override;

        [[nodiscard]] std::vector<VkGraphicsPipelineCreateInfo>
        generatePipelineInfo(const vkh::PipelineManager &pipelineManager, vkh::RenderPass *rp, uint32_t subpass,
                             vkh::GraphicsPipelineConfiguration &pipelineConfiguration) override;
    };

    /**
     * Streamed terrain chunks: vertex pulling from the shared vertex pool through uint16 indices (vertexOffset = the
     * chunk's base vertex), one multi-draw indexed indirect per frame (firstInstance = chunk table slot).
     */
    class GPCTerrain : public GPCPrepassed {
        const vkh::BufferContext *drawBuffer = nullptr;
        const vkh::BufferContext *indexBuffer = nullptr;
        VkDeviceSize drawOffset = 0;
        uint32_t drawCount = 0;

    public:
        static constexpr uint32_t SET_TERRAIN = 0;

        explicit GPCTerrain(vkh::Engine &engine, vkh::WindowContext &wc, const ScenePass pass = ScenePass::SHADING) :
            GPCPrepassed(engine, wc, "terrain.vert", "terrain.frag", "depth_only.frag", pass) {}

        /** tlas: one handle per frame in flight (rebuilt each frame), used by the fragment shader's shadow rays. */
        void bindBuffers(const vkh::BufferContext &vertexPool, const vkh::BufferContext &indexPool,
                         const vkh::BufferContext &chunkTable, const std::vector<VkAccelerationStructureKHR> &tlas);

        void setDraws(const vkh::BufferContext &buffer, const VkDeviceSize offset, const uint32_t count) {
            drawBuffer = &buffer;
            drawOffset = offset;
            drawCount = count;
        }

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };

    /** Depth pass of the terrain. */
    class GPCTerrainDepth final : public GPCTerrain {
    public:
        explicit GPCTerrainDepth(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCTerrain(engine, wc, ScenePass::DEPTH) {}
    };

    /**
     * Sea: camera-centred grid (dense near the camera) displaced by Gerstner waves, alpha blended, no depth write.
     * Reflections: one ray query against the terrain TLAS; hits are shaded like the terrain (triangle normal from the
     * vertex / index pools through the chunk table), misses show the sky.
     */
    class GPCWater final : public GPCSceneBase {
        bool swampVisible = false;

    public:
        static constexpr uint32_t SET_WATER = 0;
        static constexpr uint32_t GRID_QUADS = 192; // per side, must match water.vert

        // half the side of the belts of cells of the sea, must match water.vert. Each has a hole for the finer ones, whose middle may lie a cell beside its own
        static constexpr std::array<uint32_t, 11> SEA_BELTS = {32, 32, 32, 32, 28, 26, 24, 24, 22, 18, 16};
        static constexpr uint32_t SEA_QUADS = [] {
            uint32_t quads = 4 * SEA_BELTS[0] * SEA_BELTS[0];
            for (size_t i = 1; i < SEA_BELTS.size(); ++i) {
                const uint32_t inside = SEA_BELTS[i - 1] / 2 - 1;

                // does not compile with such belts: they would leave gaps
                if (SEA_BELTS[i - 1] % 2 != 0 || SEA_BELTS[i] <= inside + 2) throw SEA_BELTS[i];
                quads += 4 * (SEA_BELTS[i] * SEA_BELTS[i] - inside * inside);
            }
            return quads;
        }();

        explicit GPCWater(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCSceneBase(engine, wc, "water.vert", "water.frag") {}

        void setSwampVisible(const bool visible) { swampVisible = visible; }

        void bindBuffers(const vkh::BufferContext &vertexPool, const vkh::BufferContext &indexPool,
                         const vkh::BufferContext &chunkTable, const std::vector<VkAccelerationStructureKHR> &tlas);

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

        [[nodiscard]] RasterOptions getRasterOptions() const override {
            RasterOptions options;
            options.depthWrite = false;
            options.blend = true;
            return options;
        }
    };

    /** Mantle lava sea: opaque emissive plane at MANTLE_LAVA_LEVEL, centred on the camera like the water. */
    class GPCLava final : public GPCSceneBase {
    public:
        explicit GPCLava(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCSceneBase(engine, wc, "lava.vert", "lava.frag") {}

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        void configureDescriptors(std::vector<vkh::Descriptor *> &) override {}

        [[nodiscard]] RasterOptions getRasterOptions() const override {
            RasterOptions options;
            options.depthWrite = true;
            return options;
        }
    };

    /** Gradient sky on the far plane; draws only where no geometry wrote depth. */
    class GPCSky final : public GPCSceneBase {
    public:
        explicit GPCSky(vkh::Engine &engine, vkh::WindowContext &wc) : GPCSceneBase(engine, wc, "sky.vert", "sky.frag") {}

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        void configureDescriptors(std::vector<vkh::Descriptor *> &) override {}

        [[nodiscard]] RasterOptions getRasterOptions() const override {
            RasterOptions options;
            options.depthWrite = false;
            options.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL; // cleared depth is 1.0, the sky sits at 1.0
            return options;
        }
    };

    /**
     * Trees and shrubs: vertex pulling from the vegetation pool, one instanced indexed draw per mesh (instances of
     * this frame grouped by mesh; firstInstance = frame slice + group start), uint32 indices. Sun shadows through
     * the TLAS (terrain + near vegetation).
     */
    class GPCVegetation : public GPCPrepassed {
    public:
        struct Draw {
            uint32_t indexCount;
            uint32_t firstIndex;
            int32_t vertexOffset;
            uint32_t instanceCount;
            uint32_t firstInstance;
        };

    private:
        const vkh::BufferContext *indexBuffer = nullptr;
        std::vector<Draw> draws = {};

    public:
        static constexpr uint32_t SET_VEGETATION = 0;

        explicit GPCVegetation(vkh::Engine &engine, vkh::WindowContext &wc,
                               const ScenePass pass = ScenePass::SHADING, const std::string &depthFragName = "leaf_depth.frag",
                               const std::string &vertName = "vegetation.vert") :
            GPCPrepassed(engine, wc, vertName, "vegetation.frag", depthFragName, pass) {}

        void bindBuffers(const vkh::BufferContext &vertices, const vkh::BufferContext &indices,
                         const vkh::BufferContext &instances, const std::vector<VkAccelerationStructureKHR> &tlas);

        void setDraws(std::vector<Draw> frameDraws) { draws = std::move(frameDraws); }

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        [[nodiscard]] FlowTarget getFlowTarget() const override { return FlowTarget::WRITES; }

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };

    /** Far trees and shrubs without leaf cards (OPAQUE_LOD): not in the depth pass, drawn once. */
    class GPCVegetationOpaque final : public GPCVegetation {
    public:
        explicit GPCVegetationOpaque(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCVegetation(engine, wc, ScenePass::SINGLE, "leaf_depth.frag", "far_plants.vert") {}
    };

    /** Depth pass of the trees and shrubs: cuts the leaf cards out. */
    class GPCVegetationDepth final : public GPCVegetation {
    public:
        explicit GPCVegetationDepth(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCVegetation(engine, wc, ScenePass::DEPTH) {}
    };

    /** Depth pass of the cushions of snow on them: tears their rims. */
    class GPCCushionDepth final : public GPCVegetation {
    public:
        explicit GPCCushionDepth(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCVegetation(engine, wc, ScenePass::DEPTH, "cushion_depth.frag") {}
    };

    /**
     * Grass: one indirect draw of the tufts kept by grass_cull.comp (45 vertices each). Bindings: 0 tuft variants,
     * 1 tuft pool, 2 TLAS (fragment, same as the trees' shader), 3 slot chunks, 4 visible list,
     * 11 shadows of the mammals.
     */
    class GPCGrass : public GPCPrepassed {
        const vkh::BufferContext *commands = nullptr;
        VkDeviceSize commandOffset = 0;

    public:
        static constexpr uint32_t SET_GRASS = 0;

        explicit GPCGrass(vkh::Engine &engine, vkh::WindowContext &wc, const ScenePass pass = ScenePass::SHADING) :
            GPCPrepassed(engine, wc, "grass.vert", "grass.frag", "grass_depth.frag", pass) {}

        void bindBuffers(const vkh::BufferContext &variants, const vkh::BufferContext &tufts,
                         const vkh::BufferContext &slotChunks, const vkh::BufferContext &visible,
                         const vkh::BufferContext &commandBuffer, const std::vector<VkAccelerationStructureKHR> &tlas);

        void setCommandOffset(const VkDeviceSize offset) { commandOffset = offset; }

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        [[nodiscard]] FlowTarget getFlowTarget() const override { return FlowTarget::WRITES; }

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };

    /** Depth pass of the grass. */
    class GPCGrassDepth final : public GPCGrass {
    public:
        explicit GPCGrassDepth(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCGrass(engine, wc, ScenePass::DEPTH) {}
    };

    /**
     * Far tree impostors (far_trees.vert / .frag): camera-facing quads on world-anchored grids beyond the real trees,
     * BANDS bands of SIDE^2 cells in blocks of BLOCK^2, of which only those in the picture are drawn; everything from the density
     * and climate functions. Bindings: 0 TLAS (terrain shadow rays), 1-3 SurfaceCache, 4 FarTreeBuffer.
     */
    class GPCFarTrees final : public GPCSceneBase {
        bool enabled = true;

    public:
        static constexpr uint32_t SET_INPUTS = 0;
        static constexpr uint32_t BANDS = 3;   // far_trees.vert
        static constexpr uint32_t SIDE = 272;  // far_trees.vert
        static constexpr uint32_t BLOCK = 16;  // far_trees.vert

        // m, far_trees.vert
        static constexpr float BAND_INNER = 680.0f;
        static constexpr float CELL0 = 10.0f;
        static constexpr float IMPOSTORS_FROM = 520.0f;

        /** Instances of blocks that follow one another. */
        struct Run {
            uint32_t first;
            uint32_t count;
        };

        explicit GPCFarTrees(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCSceneBase(engine, wc, "far_trees.vert", "far_trees.frag") {}

        void setEnabled(const bool on) { enabled = on; }

        /** farTrees: FarTreeBuffer */
        void bindBuffers(const vkh::BufferContext &farTrees, const std::vector<VkAccelerationStructureKHR> &tlas);

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

        /** The blocks of the bands that may be in the picture. */
        static std::vector<Run> visibleRuns(const ScenePush &scene);

    protected:
        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

        [[nodiscard]] RasterOptions getRasterOptions() const override {
            RasterOptions options;
            options.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
            return options;
        }
    };

    /**
     * The land beyond the chunks up to some 200 km (far_terrain.glsl): blocks of a grid over the heights of the surface
     * cache, each level of it twice as coarse and twice as far as the one before.
     */
    class GPCFarTerrain final : public GPCSceneBase {
        bool enabled = true;

    public:
        static constexpr uint32_t SET_INPUTS = 0;

        // FAR_BLOCK, FAR_LEVEL_REACH
        static constexpr int32_t BLOCK = 32;
        static constexpr int32_t LEVEL_REACH = 176;

        // texels around the camera that a level of the cache always holds
        static constexpr int32_t LEVEL_LIMIT = 254;

        explicit GPCFarTerrain(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCSceneBase(engine, wc, "far_terrain.vert", "far_terrain.frag") {}

        void setEnabled(const bool on) { enabled = on; }

        /** Hands the textures of the surface cache to the shaders, once. */
        void bindSurface();

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

        /**
         * First instances of the blocks that may be in the picture, near to far. Bits 0-4: the strip, 5-9 and 10-14: place of
         * the block from the one of the camera (z, x; + 16), from 15: level.
         */
        static std::vector<uint32_t> visibleBlocks(const ScenePush &scene);

    protected:
        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

        [[nodiscard]] RasterOptions getRasterOptions() const override {
            RasterOptions options;
            options.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
            return options;
        }
    };

    /**
     * Light shafts: single sun scattering in a thin height fog, marched per (quarter-resolution) pixel up to the scene
     * depth with one shadow ray query per step. Output rgb = in-scattered light, a = transmittance.
     */
    class GPCVolumetric final : public GPCSceneBase {
        std::vector<VkAccelerationStructureKHR> tlasHandles = {};

    public:
        static constexpr uint32_t SET_INPUTS = 0;

        explicit GPCVolumetric(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCSceneBase(engine, wc, "volumetric.vert", "volumetric.frag") {}

        void bindTlas(const std::vector<VkAccelerationStructureKHR> &tlas);

        void renderContextRefreshed() override;

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        [[nodiscard]] FlowTarget getFlowTarget() const override { return FlowTarget::NONE; }

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

        [[nodiscard]] RasterOptions getRasterOptions() const override {
            RasterOptions options;
            options.depthTest = false;
            options.depthWrite = false;
            return options;
        }

    private:
        void writeAll();
    };

    /**
     * Cumulus layer (clouds.frag), quarter resolution, marched up to the scene depth. Output rgb in-scattering,
     * a transmittance (composited by the TAA pass), averaged over the last frames. Bindings: 0 depth, 1 - 3 surface
     * cache, 4 clouds and 5 depth of the previous frame (the other frame-in-flight images), 6 frame data.
     */
    class GPCClouds final : public GPCSceneBase {
        const vkh::BufferContext *frames = nullptr;

    public:
        static constexpr uint32_t SET_INPUTS = 0;

        explicit GPCClouds(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCSceneBase(engine, wc, "fullscreen_ray.vert", "clouds.frag") {}

        void renderContextRefreshed() override { writeAll(); }

        void bindFrames(const vkh::BufferContext &buffer) {
            frames = &buffer;
            writeAll();
        }

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        [[nodiscard]] FlowTarget getFlowTarget() const override { return FlowTarget::NONE; }

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

        [[nodiscard]] RasterOptions getRasterOptions() const override {
            RasterOptions options;
            options.depthTest = false;
            options.depthWrite = false;
            return options;
        }

    private:
        void writeAll();
    };

    /** Mirrors FrameData in frame_data.glsl (one slot per frame in flight, host-visible SSBO). */
    struct alignas(16) FrameData {
        glm::mat4 invViewProj;  // current, jittered
        glm::mat4 prevViewProj; // previous, unjittered, relative to the previous camera
        glm::vec4 cameraDelta;  // xyz: current - previous camera (m), w: history valid
        glm::vec4 jitter;       // xy: current jitter (uv units), z: s since the last frame (scene time), w: number of the frame, 0 .. 63
        glm::vec4 camera;       // x: focus distance (0 = auto), y: aperture (0 = off), z: motion blur, w: dt
        glm::vec4 look;         // x: vignette, y: grain, z: grading, w: time

        // x: strength of the dreamy glow
        glm::vec4 dream;

        // rgb: mixed into the blurred frame behind the menu, a: opacity
        glm::vec4 panelShade;

        // x: right end, y: width of the soft edge before it (uv units)
        glm::vec4 panelShape;

        // xyz: foot of the bolt relative to the camera (m), w: brightness
        glm::vec4 lightning;

        // x: random number of the bolt, y: 1 it reaches the ground, z: brightness, w: bottom of the clouds there (m)
        glm::vec4 lightningForm;

        // how much brighter than in the frame before, x: the bolt, y: its light on the land and the sky
        glm::vec4 lightningRise;

        // std430 array stride = sizeof: padded to the slot stride
        glm::vec4 reserved[14];
    };
    static constexpr uint32_t FRAME_DATA_STRIDE = 512;
    static_assert(sizeof(FrameData) == FRAME_DATA_STRIDE, "the shaders index frames[] with stride sizeof(FrameData)");

    /**
     * Composite (scene, clouds, forest air) + temporal anti-aliasing into MF_TAA. The history is the other frame-in-
     * flight image of MF_TAA (bound swapped per frame). Bindings: 0 scene, 1 shafts, 2 clouds, 3 depth, 4 history,
     * 5 frame data.
     */
    class GPCTaa final : public vkh::GeneralPostProcessGraphicsPipelineConfigurator {
        std::unique_ptr<vkh::PushConstant> push = nullptr;
        const vkh::BufferContext *frames = nullptr;

    public:
        static constexpr uint32_t SET_INPUTS = 0;
        static constexpr uint32_t PUSH_SLOT = 0;

        explicit GPCTaa(vkh::Engine &engine, vkh::WindowContext &wc) :
            GeneralPostProcessGraphicsPipelineConfigurator(engine, wc, "taa.frag") {}

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override { writeAll(); }

        void bindFrames(const vkh::BufferContext &buffer) {
            frames = &buffer;
            writeAll();
        }

        void setPush(const glm::uvec4 &value) const { push->getHostObject().set<glm::uvec4>(PUSH_SLOT, value); }

    protected:
        [[nodiscard]] bool useAlphaBlending() const override { return false; } // alpha carries sun visibility

        void configurePushConstant(vkh::PipelineLayoutManager &manager) override;

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

    private:
        void writeAll();
    };

    /** present.frag push constants. */
    struct PresentPush {
        glm::mat4 viewProj; // camera-relative, unjittered
        glm::vec4 sunDir;   // xyz, w: intensity
        glm::vec4 sunColor; // rgb: direct sun colour x intensity, w: lens flare strength
        glm::vec4 params;   // x: bloom strength, y: glare strength, z: scotopic, w: time
        glm::uvec4 slot;    // x: frame data slot
    };
    static_assert(sizeof(PresentPush) == 128);

    /**
     * Tonemaps the HDR scene onto the swapchain: forest air + shafts, bloom, sun glare and lens flare, eye adaptation
     * exposure (SSBO written by exposure.comp), scotopic shift.
     */
    class GPCPresent final : public vkh::GeneralPostProcessGraphicsPipelineConfigurator {
        std::unique_ptr<vkh::PushConstant> presentPush = nullptr;
        const vkh::BufferContext *exposure = nullptr;
        const vkh::BufferContext *frames = nullptr;

    public:
        static constexpr uint32_t SET_SCENE = 0;
        static constexpr uint32_t PUSH_PRESENT = 0;

        explicit GPCPresent(vkh::Engine &engine, vkh::WindowContext &wc) :
            GeneralPostProcessGraphicsPipelineConfigurator(engine, wc, "present.frag") {}

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override;

        void bindExposure(const vkh::BufferContext &buffer);

        void bindFrames(const vkh::BufferContext &buffer) {
            frames = &buffer;
            writeAll();
        }

        void setPush(const PresentPush &push) const { presentPush->getHostObject().set<PresentPush>(PUSH_PRESENT, push); }

    protected:
        void configurePushConstant(vkh::PipelineLayoutManager &manager) override;

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

    private:
        void writeAll();
    };

    /** Fullscreen post pass whose descriptor set is one linear sampler per input shared image (MF index). */
    class GPCPostInputs : public vkh::GeneralPostProcessGraphicsPipelineConfigurator {
        std::vector<uint32_t> inputs;

    public:
        static constexpr uint32_t SET_INPUTS = 0;

        GPCPostInputs(vkh::Engine &engine, vkh::WindowContext &wc, const std::string &frag, std::vector<uint32_t> inputs) :
            GeneralPostProcessGraphicsPipelineConfigurator(engine, wc, frag), inputs(std::move(inputs)) {}

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override;

    protected:
        void configurePushConstant(vkh::PipelineLayoutManager &) override {}

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };

    template<uint32_t SOURCE, bool FIRST>
    struct GPCBloomDown final : GPCPostInputs {
        GPCBloomDown(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCPostInputs(engine, wc, FIRST ? "bloom_down_first.frag" : "bloom_down.frag", {SOURCE}) {}
    };

    template<uint32_t COARSER, uint32_t LEVEL>
    struct GPCBloomUp final : GPCPostInputs {
        GPCBloomUp(vkh::Engine &engine, vkh::WindowContext &wc) : GPCPostInputs(engine, wc, "bloom_up.frag", {COARSER, LEVEL}) {}
    };

    /**
     * Floating dust motes around the camera (particles.vert): additive quads, depth tested, not written; the vertex
     * shader asks the TLAS whether each mote is in the sun.
     */
    class GPCParticles : public GPCSceneBase {
    public:
        static constexpr uint32_t SET_PARTICLES = 0;
        static constexpr uint32_t PARTICLES = 6144; // particles.vert
        static constexpr uint32_t PRECIP_PARTICLES = 12288; // particles.vert

        // places around the camera from which water may drip
        static constexpr uint32_t DRIPS = 32 * 32;
        bool enabled = true;

        explicit GPCParticles(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCParticles(engine, wc, "particles.vert", "particles.frag") {}

        void bindTlas(const std::vector<VkAccelerationStructureKHR> &tlas);

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

        [[nodiscard]] RasterOptions getRasterOptions() const override {
            RasterOptions options;
            options.depthWrite = false;
            options.blend = true;
            options.additive = true;
            return options;
        }

        GPCParticles(vkh::Engine &engine, vkh::WindowContext &wc, const std::string &vertName, const std::string &fragName) :
            GPCSceneBase(engine, wc, vertName, fragName) {}
    };

    /** The sheets and the mist of the waterfalls and the spray of the surf (FallingWater), over the water. */
    class GPCFallingWater final : public GPCSceneBase {
    public:
        static constexpr uint32_t SET_FALLING = 0;

        // falling_water.vert: the sheet as a grid, behind it the puffs
        static constexpr uint32_t SHEET_VERTICES = 48 * 28 * 6;
        static constexpr uint32_t PUFF_VERTICES = 480 * 6;
        static constexpr uint32_t SNOW_VERTICES = 64 * 6;

        explicit GPCFallingWater(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCSceneBase(engine, wc, "falling_water.vert", "falling_water.frag") {}

        void bindTlas(const std::vector<VkAccelerationStructureKHR> &tlas);

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

        [[nodiscard]] RasterOptions getRasterOptions() const override {
            RasterOptions options;
            options.depthWrite = false;
            options.blend = true;
            return options;
        }
    };

    /** The breath of the animals and the webs of spiders (WispBuffer), over the water. */
    class GPCWisps final : public GPCSceneBase {
    public:
        static constexpr uint32_t SET_WISPS = 0;

        explicit GPCWisps(vkh::Engine &engine, vkh::WindowContext &wc) : GPCSceneBase(engine, wc, "wisps.vert", "wisps.frag") {}

        void bindTlas(const std::vector<VkAccelerationStructureKHR> &tlas);

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

        [[nodiscard]] RasterOptions getRasterOptions() const override {
            RasterOptions options;
            options.depthWrite = false;
            options.blend = true;
            return options;
        }
    };

    /** Birds and fish (animals.vert), instances of AnimalBuffer. */
    class GPCAnimals final : public GPCSceneBase {
    public:
        static constexpr uint32_t SET_ANIMALS = 0;

        explicit GPCAnimals(vkh::Engine &engine, vkh::WindowContext &wc) : GPCSceneBase(engine, wc, "animals.vert", "animals.frag") {}

        void bindTlas(const std::vector<VkAccelerationStructureKHR> &tlas);

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

        [[nodiscard]] RasterOptions getRasterOptions() const override { return {}; }

        [[nodiscard]] FlowTarget getFlowTarget() const override { return FlowTarget::WRITES; }
    };

    /** Mammals (mammals.vert), bodies and bones of MammalBuffer. */
    class GPCMammals final : public GPCSceneBase {
    public:
        static constexpr uint32_t SET_MAMMALS = 0;

        explicit GPCMammals(vkh::Engine &engine, vkh::WindowContext &wc) : GPCSceneBase(engine, wc, "mammals.vert", "mammals.frag") {}

        void bindTlas(const std::vector<VkAccelerationStructureKHR> &tlas);

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

        [[nodiscard]] RasterOptions getRasterOptions() const override { return {}; }

        [[nodiscard]] FlowTarget getFlowTarget() const override { return FlowTarget::WRITES; }
    };

    /** The bolt of lightning of the moment (lightning.vert), additive. Binding 0: FrameData. */
    class GPCLightning final : public GPCSceneBase {
        const vkh::BufferContext *frames = nullptr;

    public:
        static constexpr uint32_t SET_FRAMES = 0;

        // lightning.vert: the channel and its branches
        static constexpr uint32_t VERTICES = (160 + 16 * 24) * 6;
        bool visible = false;

        explicit GPCLightning(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCSceneBase(engine, wc, "lightning.vert", "lightning.frag") {}

        void bindFrames(const vkh::BufferContext &buffer);

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;

        [[nodiscard]] RasterOptions getRasterOptions() const override {
            RasterOptions options;
            options.depthWrite = false;
            options.blend = true;
            options.additive = true;
            return options;
        }
    };

    /** Petals and leaves falling in the cherry groves and the autumn forests (falling_leaves.vert): opaque. */
    class GPCFallingLeaves final : public GPCParticles {
    public:
        static constexpr uint32_t LEAVES = 3072;

        // 64 rafts of at most 8
        static constexpr uint32_t FLOATING = 512;

        explicit GPCFallingLeaves(vkh::Engine &engine, vkh::WindowContext &wc) :
            GPCParticles(engine, wc, "falling_leaves.vert", "falling_leaves.frag") {}

        void cmdRender(VkCommandBuffer cbh, uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) override;

    protected:
        [[nodiscard]] RasterOptions getRasterOptions() const override { return {}; }
    };
} // namespace merutilm::biome
