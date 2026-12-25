//
// Created by Claude Opus 5.5 on 2026-12-22.
//

#include "BiomeSimApp.hpp"

#include <string>
#include <vulkan-helper/util/BufferImageContextUtils.hpp>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <imgui.h>
#include <vulkan-helper/engine/window/PlatformWindow.hpp>
#include "../terrain/RegionSearch.hpp"

namespace merutilm::biome {

    BiomeSimApp::~BiomeSimApp() {
        engine->getCore().getLogicalDevice().waitDeviceIdle();
        grass.reset();
        vegetation.reset();
        streamer.reset();
    }

    void BiomeSimApp::refreshSharedImgContexts(const VkExtent2D extent) {
        auto &shared = rootWindowContext->getSharedImageContext();
        shared.cleanupContexts();
        if (renderer) renderer->resetHistory(true); // the TAA history images are recreated
        // internal resolution = output x render scale; TAAU (or DLSS) resolves to the output resolution
        const VkExtent2D internal = {
                std::max(1u, static_cast<uint32_t>(std::lround(extent.width * settings.graphics.renderScale))),
                std::max(1u, static_cast<uint32_t>(std::lround(extent.height * settings.graphics.renderScale)))};
        auto info = [internal](const VkFormat format, const VkImageUsageFlags usage) {
            return vkh::ImageInitInfo{.imageType = VK_IMAGE_TYPE_2D,
                                      .imageViewType = VK_IMAGE_VIEW_TYPE_2D,
                                      .imageFormat = format,
                                      .extent = {.width = internal.width, .height = internal.height, .depth = 1},
                                      .useMipmap = false,
                                      .arrayLayers = 1,
                                      .samples = VK_SAMPLE_COUNT_1_BIT,
                                      .imageTiling = VK_IMAGE_TILING_OPTIMAL,
                                      .usage = usage,
                                      .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT};
        };
        shared.appendMultiframeImageContext(
                SharedImageIndices::MF_SCENE_COLOR,
                info(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT));
        shared.appendMultiframeImageContext(
                SharedImageIndices::MF_SCENE_DEPTH,
                info(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT));
        vkh::ImageInitInfo half =
                info(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        half.extent = {.width = (internal.width + 3) / 4, .height = (internal.height + 3) / 4, .depth = 1}; // quarter
        shared.appendMultiframeImageContext(SharedImageIndices::MF_VOLUMETRIC, std::move(half));
        // bloom pyramid (RGBA16F): level k = output / 2^k (it filters the upscaled TAA image)
        for (const uint32_t base: {SharedImageIndices::MF_BLOOM_DOWN_1, SharedImageIndices::MF_BLOOM_UP_1}) {
            const uint32_t levels = base == SharedImageIndices::MF_BLOOM_DOWN_1 ? SharedImageIndices::BLOOM_LEVELS
                                                                                 : SharedImageIndices::BLOOM_LEVELS - 1;
            for (uint32_t k = 1; k <= levels; ++k) {
                vkh::ImageInitInfo level =
                        info(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
                level.extent = {.width = std::max(1u, extent.width >> k), .height = std::max(1u, extent.height >> k),
                                .depth = 1};
                shared.appendMultiframeImageContext(base + k - 1, std::move(level));
            }
        }
        // TAAU / DLSS output: full output resolution (storage: DLSS writes it)
        vkh::ImageInitInfo taaInfo = info(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                                                                 VK_IMAGE_USAGE_SAMPLED_BIT |
                                                                                 VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                                                                 VK_IMAGE_USAGE_STORAGE_BIT);
        taaInfo.extent = {.width = extent.width, .height = extent.height, .depth = 1};
        shared.appendMultiframeImageContext(SharedImageIndices::MF_TAA, std::move(taaInfo));
        vkh::ImageInitInfo cloudInfo =
                info(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        cloudInfo.extent = {.width = (internal.width + 3) / 4, .height = (internal.height + 3) / 4, .depth = 1};
        shared.appendMultiframeImageContext(SharedImageIndices::MF_CLOUDS, std::move(cloudInfo));
        if (dlss.available()) {
            shared.appendMultiframeImageContext(
                    SharedImageIndices::MF_DLSS_COLOR,
                    info(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT));
            shared.appendMultiframeImageContext(
                    SharedImageIndices::MF_DLSS_MOTION,
                    info(VK_FORMAT_R16G16_SFLOAT, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT));
        }
    }

    namespace {
        /**
         * BIOME_SIM_TEST_EXPORT: self-test of vulkan-helper's exportable buffers (dedicated allocation outside VMA):
         * create, map / write / flush / invalidate / read, export an fd, localize + expose round trip, destroy.
         */
        void testExportableBuffers(vkh::Engine &engine, vkh::WindowContext &wc) {
            vkh::Core &core = engine.getCore();
            const auto &enabled = core.getPhysicalDeviceLoader().getEnabledDeviceExtensions();
            const bool fdExt = std::ranges::any_of(enabled, [](const char *e) {
                return std::strcmp(e, VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME) == 0;
            });
            std::printf("[export-test] %s %s\n", VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME, fdExt ? "enabled" : "missing");
            if (!fdExt) return;
            constexpr uint32_t N = 1024;
            vkh::BufferContext buf = vkh::BufferContext::createContext(
                    core, {.size = N * sizeof(uint32_t),
                           .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                                    VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                           .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                           .localization = vkh::BufferLocalization::BIDIRECTIONAL,
                           .exportHandleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT});
            bool ok = buf.allocation == VK_NULL_HANDLE && buf.bufferMemory != VK_NULL_HANDLE;
            vkh::BufferContext::mapMemory(core, buf);
            for (uint32_t i = 0; i < N; ++i) vkh::BufferContext::set<uint32_t>(buf, i, i * 2654435761u);
            vkh::BufferContext::flush(core, buf);
            vkh::BufferContext::invalidate(core, buf);
            const auto readFd = [&] {
                const auto getFd = reinterpret_cast<PFN_vkGetMemoryFdKHR>(
                        vkGetDeviceProcAddr(core.getLogicalDevice().getLogicalDeviceHandle(), "vkGetMemoryFdKHR"));
                const VkMemoryGetFdInfoKHR info = {.sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR,
                                                   .pNext = nullptr,
                                                   .memory = buf.bufferMemory,
                                                   .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT};
                int fd = -1;
                const VkResult r = getFd != nullptr ? getFd(core.getLogicalDevice().getLogicalDeviceHandle(), &info, &fd)
                                                    : VK_ERROR_EXTENSION_NOT_PRESENT;
                if (fd >= 0) close(fd);
                return r == VK_SUCCESS && fd >= 0;
            };
            const bool fd1 = readFd();
            // device-local and back (upstream localize / expose): data and exportability must survive
            vkh::BufferImageContextUtils::localize(wc.getCommandPool(), buf);
            const bool localizedOk = buf.localized && buf.allocation == VK_NULL_HANDLE &&
                                     buf.exportHandleTypes == VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
            vkh::BufferImageContextUtils::expose(wc.getCommandPool(), buf);
            vkh::BufferContext::invalidate(core, buf);
            uint32_t mismatches = 0;
            for (uint32_t i = 0; i < N; ++i) mismatches += vkh::BufferContext::get<uint32_t>(buf, i) != i * 2654435761u;
            const bool fd2 = readFd();
            ok = ok && fd1 && localizedOk && fd2 && mismatches == 0;
            std::printf("[export-test] dedicated %d fd %d localize %d data-after-roundtrip %u mismatches, fd again %d -> %s\n",
                        buf.allocation == VK_NULL_HANDLE ? 1 : 0, fd1 ? 1 : 0, localizedOk ? 1 : 0, mismatches,
                        fd2 ? 1 : 0, ok ? "PASS" : "FAIL");
            vkh::BufferContext::destroyContext(core, buf);
            // the ordinary path is still VMA
            vkh::BufferContext plain = vkh::BufferContext::createContext(
                    core, {.size = 256, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                           .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
            std::printf("[export-test] plain buffer via VMA %s\n", plain.allocation != VK_NULL_HANDLE ? "PASS" : "FAIL");
            vkh::BufferContext::destroyContext(core, plain);
            std::fflush(stdout);
        }
    } // namespace

    void BiomeSimApp::registerRenderers() {
        if (std::getenv("BIOME_SIM_TEST_EXPORT")) testExportableBuffers(*engine, *rootWindowContext);
        applyStartupOverrides();
        renderer = registerRenderer<BiomeRenderer>(*engine, *rootWindowContext, [this] { renderImGui(); });
        {
            vkh::Core &core = engine->getCore();
            if (dlss.init(core.getInstance().getInstanceHandle(), core.getPhysicalDeviceLoader().getPhysicalDeviceHandle(),
                          core.getLogicalDevice().getLogicalDeviceHandle(),
                          core.getPhysicalDeviceLoader().getEnabledDeviceExtensions())) {
                // the DLSS input images exist only when DLSS is available: recreate the shared images with them
                recreateContexts(rootWindowContext->getSwapchain().getSwapchainExtent());
                renderer->attachDlss(dlss);
            }
            std::printf("[dlss] %s\n", dlss.status().c_str());
        }
        createImGuiContext(renderer->imguiRenderContext);
        uiScale = static_cast<float>(rootWindowContext->getSwapchain().getSwapchainExtent().height) / 1080.0f;
        fonts = ui::setupUi(uiScale);

        streamer = std::make_unique<ChunkStreamer>(*engine, *rootWindowContext);
        renderer->bindStreamer(*streamer);
        respawn();
        if (std::getenv("BIOME_SIM_TREE_LINEUP")) showTreeLineup();
        if (const char *biome = std::getenv("BIOME_SIM_BIOME")) moveToBiome(biome);
    }

    void BiomeSimApp::applyStartupOverrides() {
        // capture / testing hooks: BIOME_SIM_UI=menu|debug, BIOME_SIM_HOUR=<0..24>, BIOME_SIM_VIEW=<m>
        if (const char *ui = std::getenv("BIOME_SIM_UI")) {
            menuOpen = std::strncmp(ui, "menu", 4) == 0; // menu[:time|world|graphics|controls]
            if (const char *tabName = std::strchr(ui, ':')) optionsMenu.selectTab(tabName + 1);
            debugOverlay = std::strcmp(ui, "debug") == 0;
        }
        if (const char *hour = std::getenv("BIOME_SIM_HOUR")) {
            settings.time.hour = std::clamp(static_cast<float>(std::atof(hour)), 0.0f, 23.99f);
        }
        if (const char *shafts = std::getenv("BIOME_SIM_SHAFTS")) { // light shaft strength (0 = off)
            settings.graphics.lightShaftStrength = static_cast<float>(std::atof(shafts));
            settings.graphics.lightShafts = settings.graphics.lightShaftStrength != 0.0f;
        }
        if (const char *scale = std::getenv("BIOME_SIM_SCALE")) { // internal / output resolution (TAAU)
            settings.graphics.renderScale = std::clamp(static_cast<float>(std::atof(scale)), 0.5f, 1.0f);
            renderScaleChanged = true;
        }
        if (const char *weather = std::getenv("BIOME_SIM_WEATHER")) { // storm | fog
            using Weather = SimSettings::World::Weather;
            settings.world.weather = std::strcmp(weather, "storm") == 0 ? Weather::STORM
                                   : std::strcmp(weather, "fog") == 0   ? Weather::FOG
                                                                        : Weather::NATURAL;
        }
        if (const char *view = std::getenv("BIOME_SIM_VIEW")) {
            settings.graphics.viewDistance = std::clamp(static_cast<float>(std::atof(view)), 500.0f, 15000.0f);
        }
    }

    void BiomeSimApp::createVegetation() {
        grass.reset();
        vegetation.reset();
        vegetation = std::make_unique<VegetationLibrary>(*engine, streamer->getAccel(), streamer->getSeed());
        renderer->bindVegetation(*vegetation);
        grass = std::make_unique<GrassSystem>(*engine, *rootWindowContext, *streamer, streamer->getSeed());
        renderer->bindGrass(*grass);
    }

    void BiomeSimApp::moveToBiome(const char *spec) {
        char name[32] = {};
        float eyeHeight = 1.8f, pitch = 1.0f;
        std::sscanf(spec, "%31[^,],%f,%f", name, &eyeHeight, &pitch);
        // capture hook: BIOME_SIM_BIOME=river|lake,<eye>,<pitch>: nearest river / lake seen from its shore
        // (lake-frozen / river-frozen: one where the water is frozen, air below -5 degC)
        if (std::strncmp(name, "river", 5) == 0 || std::strncmp(name, "lake", 4) == 0) {
            const auto kind = name[0] == 'r' ? calc::InlandWater::RIVER : calc::InlandWater::LAKE;
            const float maxT = std::strstr(name, "frozen") ? -5.0f : 100.0f;
            const auto spot = findWaterSpot(streamer->getSeed(), glm::vec2(camera.position.x, camera.position.z), kind,
                                            eyeHeight, maxT);
            if (!spot) {
                std::printf("[biome] %s not found\n", name);
                return;
            }
            camera.position = spot->eye;
            if (renderer) { renderer->resetHistory(); renderer->resetGi(); }
            camera.lookAt(spot->lookAt);
            camera.pitch = glm::radians(pitch);
            settings.controls.walk = false;
            std::printf("[biome] %s at (%.1f, %.1f, %.1f)\n", name, spot->eye.x, spot->eye.y, spot->eye.z);
            std::fflush(stdout);
            return;
        }
        Biome target = Biome::COUNT;
        for (size_t b = 0; b < BIOME_NAMES.size(); ++b) {
            if (std::strcmp(BIOME_NAMES[b], name) == 0) target = static_cast<Biome>(b);
        }
        if (target == Biome::COUNT) {
            std::printf("[biome] unknown biome '%s'\n", name);
            return;
        }
        const uint32_t seed = streamer->getSeed();
        const auto spot = findBiomeSpot(seed, glm::vec2(camera.position.x, camera.position.z), target, eyeHeight);
        if (!spot) {
            std::printf("[biome] %s not found\n", name);
            return;
        }
        camera.position = spot->eye;
        if (renderer) { renderer->resetHistory(); renderer->resetGi(); }
        camera.lookAt(spot->lookAt);
        camera.pitch = glm::radians(pitch);
        settings.controls.walk = false;
        // capture hook: BIOME_SIM_AIM_SUN=<deg>: face the sun, pitch = sun elevation + deg (sun in view: flare / glare)
        if (const char *aim = std::getenv("BIOME_SIM_AIM_SUN")) {
            const glm::vec3 sun = sunDirection();
            camera.lookAt(camera.position + glm::dvec3(sun.x, 0.0, sun.z) * 100.0);
            camera.pitch = std::asin(std::clamp(sun.y, -1.0f, 1.0f)) + glm::radians(static_cast<float>(std::atof(aim)));
        }
        std::printf("[biome] %s at (%.1f, %.1f, %.1f)\n", name, spot->eye.x, spot->eye.y, spot->eye.z);
        std::fflush(stdout);
    }

    void BiomeSimApp::respawn() {
        const auto seed = static_cast<uint32_t>(settings.world.seed);
        streamer->reset(seed);
        createVegetation(); // new seed: new placement, meshes and grass
        const SpawnPoint spawn = findSpawn(seed, settings.controls.eyeHeight);
        camera.position = spawn.eye;
        if (renderer) { renderer->resetHistory(); renderer->resetGi(); }
        camera.lookAt(spawn.lookAt);
        // capture hook: BIOME_SIM_CAMERA="dx,dy,dz,yawDeg,pitchDeg" relative to the spawn, switches to flying
        if (const char *override = std::getenv("BIOME_SIM_CAMERA")) {
            double dx = 0, dy = 0, dz = 0, yaw = 0, pitch = 0;
            if (std::sscanf(override, "%lf,%lf,%lf,%lf,%lf", &dx, &dy, &dz, &yaw, &pitch) == 5) {
                camera.position += glm::dvec3(dx, dy, dz);
                camera.yaw = glm::radians(static_cast<float>(yaw));
                camera.pitch = glm::radians(static_cast<float>(pitch));
                settings.controls.walk = false;
            }
        }
        // capture hook: BIOME_SIM_SEA="cameraY,minSeabedDepth,pitchDeg": camera in open sea above a deep enough seabed
        if (const char *sea = std::getenv("BIOME_SIM_SEA")) {
            float y = 0, floorDepth = 0, pitch = 0;
            if (std::sscanf(sea, "%f,%f,%f", &y, &floorDepth, &pitch) == 3) {
                if (const auto xz = findSea(seed, glm::vec2(spawn.eye.x, spawn.eye.z), floorDepth)) {
                    camera.position = glm::dvec3(xz->x, y, xz->y);
                    if (renderer) { renderer->resetHistory(); renderer->resetGi(); }
                    camera.pitch = glm::radians(pitch);
                    settings.controls.walk = false;
                    std::printf("[sea] at (%.1f, %.1f, %.1f)\n", xz->x, y, xz->y);
                }
            }
        }
        // capture hook: BIOME_SIM_FEATURE=cenote | fissure:<y> | tube:<y>
        if (const char *feature = std::getenv("BIOME_SIM_FEATURE")) {
            std::optional<SpawnPoint> spot;
            const glm::vec2 near = {spawn.eye.x, spawn.eye.z};
            float y = 0;
            if (std::strcmp(feature, "cenote") == 0) {
                spot = findCenote(seed, near);
            } else if (std::strcmp(feature, "cenote-in") == 0) {
                // inside the pit, ~25 m below the bowl floor (orientation: BIOME_SIM_LOOK_SUN)
                if (auto rim = findCenote(seed, near)) {
                    spot = SpawnPoint{rim->lookAt + glm::dvec3(0, 35, 0), rim->lookAt + glm::dvec3(10, 35, 0)};
                }
            } else if (std::sscanf(feature, "fissure:%f", &y) == 1) {
                spot = findCaveSpot(seed, y, near, 1.2f, 40.0f,
                                    [seed](glm::vec3 p) { return calc::fissure_density(p, seed) < -0.4f; });
            } else if (std::sscanf(feature, "tube:%f", &y) == 1) {
                spot = findCaveSpot(seed, y, near, 3.0f, 50.0f,
                                    [seed](glm::vec3 p) { return calc::lava_tube_density(p, seed) < -0.4f; });
            }
            if (spot) {
                camera.position = spot->eye;
                if (renderer) { renderer->resetHistory(); renderer->resetGi(); }
                camera.lookAt(spot->lookAt);
                settings.controls.walk = false;
                std::printf("[feature] %s at (%.1f, %.1f, %.1f)\n", feature, spot->eye.x, spot->eye.y, spot->eye.z);
            } else {
                std::printf("[feature] %s not found\n", feature);
            }
        }
        // capture hook: BIOME_SIM_CAVE_Y=<height> moves to an open cave at that height near the spawn (flying)
        if (const char *caveY = std::getenv("BIOME_SIM_CAVE_Y")) {
            if (const auto spot = findCaveSpot(seed, static_cast<float>(std::atof(caveY)),
                                               glm::vec2(spawn.eye.x, spawn.eye.z))) {
                camera.position = spot->eye;
                if (renderer) { renderer->resetHistory(); renderer->resetGi(); }
                camera.lookAt(spot->lookAt);
                settings.controls.walk = false;
                std::printf("[cave] at (%.1f, %.1f, %.1f)\n", spot->eye.x, spot->eye.y, spot->eye.z);
            } else {
                std::printf("[cave] no open cave found at y %s\n", caveY);
            }
        }
        // capture hook: BIOME_SIM_LOOK_SUN=<pitch offset deg> turns the camera toward the sun's azimuth
        if (const char *lookSun = std::getenv("BIOME_SIM_LOOK_SUN")) {
            const glm::vec3 sun = sunDirection();
            // BIOME_SIM_LOOK_AWAY=1: the opposite azimuth (sun behind the camera)
            const double away = std::getenv("BIOME_SIM_LOOK_AWAY") ? -1.0 : 1.0;
            const glm::dvec3 flat = glm::normalize(glm::dvec3(sun.x, 0.0, sun.z)) * away;
            camera.lookAt(camera.position + flat * 100.0 +
                          glm::dvec3(0, 100.0 * std::tan(glm::radians(std::atof(lookSun))), 0));
        }
        readyPrinted = false;
        std::printf("[spawn] seed %u at (%.1f, %.1f, %.1f)\n", seed, spawn.eye.x, spawn.eye.y, spawn.eye.z);
        std::fflush(stdout);
    }

    void BiomeSimApp::addListeners() {
        vkh::PlatformWindow &window = *rootWindowContext->getWindow();
        auto &events = window.eventSystem;
        events.applicationLifecycle.onUpdate.add([this] { update(); });
        events.resize.onResize.add([this](const int w, const int h) {
            recreateContexts({static_cast<uint32_t>(w), static_cast<uint32_t>(h)});
        });
        events.keyboard.onKeyDown.add([this](const int key) {
            if (key == GLFW_KEY_ESCAPE) menuOpen = !menuOpen;
            if (key == GLFW_KEY_F3) debugOverlay = !debugOverlay;
            if (key == GLFW_KEY_F && !menuOpen) settings.controls.walk = !settings.controls.walk;
        });
        events.mouseDrag.onMouseDrag.add([this](const int button, int, int, const int dx, const int dy) {
            if (menuOpen || button != GLFW_MOUSE_BUTTON_LEFT || ImGui::GetIO().WantCaptureMouse) {
                return;
            }
            constexpr float RADIANS_PER_PIXEL = 0.0025f;
            const float k = RADIANS_PER_PIXEL * settings.controls.mouseSensitivity;
            camera.yaw -= static_cast<float>(dx) * k;
            camera.pitch = std::clamp(camera.pitch - static_cast<float>(dy) * k, -1.5f, 1.5f);
        });
        lastTime = window.getTime();
    }

    glm::vec3 BiomeSimApp::sunDirection() const {
        // 06:00 rises in the east (+x), 12:00 near the zenith, 18:00 sets in the west; tilted toward +z
        const float angle = (settings.time.hour - 6.0f) / 12.0f * glm::pi<float>();
        return glm::normalize(glm::vec3(std::cos(angle), std::sin(angle) * 0.85f, 0.45f));
    }

    ScenePush BiomeSimApp::buildScene() const {
        const VkExtent2D extent = rootWindowContext->getSwapchain().getSwapchainExtent();
        const float aspect = static_cast<float>(extent.width) / static_cast<float>(std::max(1u, extent.height));
        FlyCamera view = camera;
        view.farPlane = settings.graphics.viewDistance * 1.5f;
        const glm::vec3 sun = sunDirection();
        const float intensity = 2.3f * glm::smoothstep(-0.05f, 0.20f, sun.y);
        // integer chunk + fraction: the shaders subtract chunk coordinates in integers
        const glm::dvec3 chunk = glm::floor(camera.position / Constants::CHUNK_SIZE0);
        const glm::dvec3 frac = camera.position - chunk * Constants::CHUNK_SIZE0;
        return ScenePush{.viewProj = view.viewProjRelative(aspect),
                         .cameraChunk = glm::ivec4(glm::ivec3(chunk), static_cast<int>(streamer->getSeed())),
                         .cameraFrac = glm::vec4(glm::vec3(frac), static_cast<float>(sceneTime)),
                         .sunDir = glm::vec4(sun, intensity),
                         .params = glm::vec4(settings.graphics.viewDistance, static_cast<float>(cameraDepth),
                                             static_cast<float>(cameraFlags |
                                                                (settings.graphics.shadows ? 0u : RENDER_NO_SHADOWS) |
                                                                (settings.graphics.waterReflections ? 0u : RENDER_NO_REFLECTIONS) |
                                                                (settings.world.weather == SimSettings::World::Weather::STORM ? RENDER_WEATHER_STORM : 0u) |
                                                                (settings.world.weather == SimSettings::World::Weather::FOG ? RENDER_WEATHER_FOG : 0u)),
                                             settings.graphics.lightShafts ? settings.graphics.lightShaftStrength : 0.0f)};
    }

    void BiomeSimApp::updateCameraMedium() {
        const uint32_t seed = streamer->getSeed();
        const auto p = glm::vec3(camera.position);
        surfaceHeight = calc::surface_height(p.x, p.z, seed);
        cameraDepth = static_cast<double>(surfaceHeight) - camera.position.y;
        cameraFlags = 0;
        if (calc::terrain_density(p, seed) > 0.0f) {
            cameraFlags |= CAMERA_IN_ROCK; // LOD-0 density: what is drawn around the camera
        } else if (camera.position.y < Constants::SEA_LEVEL && cameraDepth < 0.0) {
            cameraFlags |= CAMERA_IN_WATER;
        }
    }

    void BiomeSimApp::showTreeLineup() {
        const uint32_t seed = streamer->getSeed();
        const glm::dvec3 centre = findLineupSite(seed, glm::vec2(camera.position.x, camera.position.z));
        constexpr uint32_t VARIANTS = 4;
        vegetation->placeLineup(centre, VARIANTS);
        const size_t columns = vegetation->getExplicitInstances().size() / VARIANTS;
        // BIOME_SIM_LINEUP_FOCUS=column[,distance,eyeHeight,targetHeight]: close-up of variant 0 of one column
        const char *focus = std::getenv("BIOME_SIM_LINEUP_FOCUS");
        glm::dvec3 eye, target;
        double eyeHeight = 9.0;
        if (focus) {
            int c = 0;
            float distance = 28.0f, eyeH = 3.0f, targetH = 7.0f;
            std::sscanf(focus, "%d,%f,%f,%f", &c, &distance, &eyeH, &targetH);
            const double x = centre.x + (c - (static_cast<double>(columns) - 1) * 0.5) * 24.0;
            const float treeGround = calc::surface_height(static_cast<float>(x), static_cast<float>(centre.z), seed);
            eye = {x - distance * 0.5, 0, centre.z - distance * 0.866};
            target = {x, treeGround + targetH, centre.z};
            eyeHeight = eyeH;
        } else {
            eye = {centre.x, 0, centre.z - 52.0};
            target = {centre.x, centre.y + 6.0, centre.z + 26.0};
        }
        const float ground = calc::surface_height(static_cast<float>(eye.x), static_cast<float>(eye.z), seed);
        eye.y = std::max(ground, 0.0f) + eyeHeight;
        camera.position = eye;
        if (renderer) { renderer->resetHistory(); renderer->resetGi(); }
        camera.lookAt(target);
        settings.controls.walk = false;
        std::printf("[lineup] at (%.1f, %.1f, %.1f)\n", centre.x, centre.y, centre.z);
        std::fflush(stdout);
    }

    void BiomeSimApp::moveCamera(const float dt) {
        vkh::PlatformWindow &window = *rootWindowContext->getWindow();
        const float speed = settings.controls.moveSpeed * (window.isKeyPressed(GLFW_KEY_LEFT_SHIFT) ? 4.0f : 1.0f) * dt;
        glm::vec3 f = camera.forward();
        if (settings.controls.walk) {
            f = glm::normalize(glm::vec3(f.x, 0.0f, f.z) + glm::vec3(0, 0, 1e-6f));
        }
        const glm::vec3 r = glm::normalize(glm::cross(f, glm::vec3(0, 1, 0)));
        glm::dvec3 delta = {0, 0, 0};
        if (window.isKeyPressed(GLFW_KEY_W)) delta += glm::dvec3(f);
        if (window.isKeyPressed(GLFW_KEY_S)) delta -= glm::dvec3(f);
        if (window.isKeyPressed(GLFW_KEY_D)) delta += glm::dvec3(r);
        if (window.isKeyPressed(GLFW_KEY_A)) delta -= glm::dvec3(r);
        if (!settings.controls.walk) {
            if (window.isKeyPressed(GLFW_KEY_E)) delta.y += 1.0;
            if (window.isKeyPressed(GLFW_KEY_Q)) delta.y -= 1.0;
        }
        camera.position += delta * static_cast<double>(speed);

        updateCameraMedium();
        if (settings.controls.walk) {
            // no collision: walking only follows the ground. Underground: the cave floor below the feet (falling
            // when there is none within reach); elsewhere the surface or the sea surface.
            const double eye = settings.controls.eyeHeight;
            if (cameraDepth > 3.0 && !(cameraFlags & CAMERA_IN_ROCK)) {
                const float floor = calc::floor_below(static_cast<float>(camera.position.x),
                                                      static_cast<float>(camera.position.y - eye + 1.0),
                                                      static_cast<float>(camera.position.z), streamer->getSeed(), 300.0f);
                if (std::isnan(floor)) {
                    camera.position.y -= 40.0 * dt;
                } else {
                    camera.position.y += (floor + eye - camera.position.y) * std::min(1.0, dt * 12.0);
                }
            } else {
                const double target = std::max(static_cast<double>(surfaceHeight), static_cast<double>(Constants::SEA_LEVEL)) + eye;
                camera.position.y += (target - camera.position.y) * std::min(1.0, dt * 12.0);
            }
        }

        const float turn = dt * settings.controls.mouseSensitivity;
        if (window.isKeyPressed(GLFW_KEY_LEFT)) camera.yaw += turn;
        if (window.isKeyPressed(GLFW_KEY_RIGHT)) camera.yaw -= turn;
        if (window.isKeyPressed(GLFW_KEY_UP)) camera.pitch = std::min(camera.pitch + turn, 1.5f);
        if (window.isKeyPressed(GLFW_KEY_DOWN)) camera.pitch = std::max(camera.pitch - turn, -1.5f);
    }

    void BiomeSimApp::update() {
        vkh::PlatformWindow &window = *rootWindowContext->getWindow();
        const double now = window.getTime();
        const auto dt = static_cast<float>(std::min(now - lastTime, 0.1));
        lastTime = now;
        // capture hook: BIOME_SIM_STEP_TIME=<s>: animation time advances by a fixed step per frame (slow software
        // renderers would otherwise jump seconds between frames: wind, clouds, water move too far for TAA)
        static const char *stepTime = std::getenv("BIOME_SIM_STEP_TIME");
        sceneTime = stepTime ? sceneTime + std::atof(stepTime) : now;
        smoothedFrameMs = smoothedFrameMs == 0 ? dt * 1000.0 : smoothedFrameMs * 0.9 + dt * 100.0;

        if (quitRequested) {
            glfwSetWindowShouldClose(window.getWindow(), GLFW_TRUE);
            return;
        }
        if (regenerateRequested) {
            regenerateRequested = false;
            respawn();
        }
        if (renderScaleChanged) {
            renderScaleChanged = false;
            recreateContexts(rootWindowContext->getSwapchain().getSwapchainExtent());
        }
        if (!settings.time.paused) {
            settings.time.hour = std::fmod(settings.time.hour + dt * settings.time.speed / 3600.0f, 24.0f);
        }
        if (!menuOpen) {
            moveCamera(dt);
        }
        updateCameraMedium();

        streamer->setLevels(ChunkStreamer::levelsForViewDistance(settings.graphics.viewDistance));
        streamer->update(camera.position);
        vegetation->update(camera.position);
        if (frameCount % 30 == 0) {
            // inland water grid (swamps, rivers, lakes) only when some is near: 17 samples out to 2.4 km
            // (rivers are narrow: the ring samples test the valley weight, which reaches ~100 m beyond the banks)
            bool inlandNear = false;
            for (int k = 0; k < 17 && !inlandNear; ++k) {
                const float a = 6.2831853f * static_cast<float>(k % 8) / 8.0f;
                const float d = k == 16 ? 0.0f : k < 8 ? 900.0f : 2000.0f;
                const glm::vec2 xz = glm::vec2(camera.position.x, camera.position.z) + glm::vec2(std::cos(a), std::sin(a)) * d;
                float mountain;
                calc::InlandWater water;
                const float base = calc::base_height_water(xz, streamer->getSeed(), &mountain, water);
                inlandNear = calc::swamp_weight(xz, base, streamer->getSeed()) > 0.3f || water.kind != calc::InlandWater::NONE ||
                             calc::river_distance(xz, streamer->getSeed()) < 1200.0f;
            }
            renderer->setSwampVisible(inlandNear);
        }
        grass->update(*streamer, camera.position);

        renderer->setScene(buildScene(), camera.position);
        {
            PostSettings post;
            post.bloom = settings.graphics.bloom ? 0.05f * settings.graphics.bloomStrength : 0.0f;
            post.glare = settings.graphics.glareStrength;
            post.lensFlare = settings.graphics.lensFlare ? 1.0f : 0.0f;
            post.autoExposure = settings.graphics.autoExposure;
            post.compensation = settings.graphics.exposureCompensation;
            post.particles = settings.graphics.particles;
            post.taa = settings.graphics.taa;
            post.dlss = settings.graphics.upscaler == SimSettings::Graphics::Upscaler::DLSS && dlss.available();
            post.dlssQuality = static_cast<DlssUpscaler::Quality>(settings.graphics.dlssQuality);
            post.clouds = settings.graphics.clouds;
            post.farTrees = settings.graphics.farTrees;
            post.gi = settings.graphics.indirect == IndirectLighting::PROBE_GI;
            post.ao = settings.graphics.rtAo;
            post.dof = settings.graphics.depthOfField;
            post.motionBlur = settings.graphics.motionBlur;
            post.vignette = settings.graphics.vignette;
            post.grain = settings.graphics.filmGrain;
            post.grading = settings.graphics.colorGrading ? 1.0f : 0.0f;
            // capture hook: BIOME_SIM_POST="dof=0.2,mb=0,taa=1,grain=0,vig=0.6,gi=1,ao=1,clouds=1"
            if (const char *spec = std::getenv("BIOME_SIM_POST")) {
                std::string list(spec);
                size_t pos = 0;
                while (pos < list.size()) {
                    const size_t end = std::min(list.find(',', pos), list.size());
                    const std::string item = list.substr(pos, end - pos);
                    const size_t eq = item.find('=');
                    if (eq != std::string::npos) {
                        const std::string key = item.substr(0, eq);
                        const float v = static_cast<float>(std::atof(item.c_str() + eq + 1));
                        if (key == "dof") post.dof = v;
                        else if (key == "mb") post.motionBlur = v;
                        else if (key == "taa") post.taa = v != 0.0f;
                        else if (key == "grain") post.grain = v;
                        else if (key == "vig") post.vignette = v;
                        else if (key == "gi") post.gi = v != 0.0f;
                        else if (key == "ao") post.ao = v != 0.0f;
                        else if (key == "clouds") post.clouds = v != 0.0f;
                        else if (key == "fartrees") post.farTrees = v != 0.0f;
                        else if (key == "grading") post.grading = v;
                        else if (key == "gidebug") post.debugGi = v != 0.0f;
                    }
                    pos = end + 1;
                }
            }
            // capture hook: BIOME_SIM_FIXED_DT=<s> steps the adaptation by a fixed time per rendered frame
            static const char *fixedDt = std::getenv("BIOME_SIM_FIXED_DT");
            post.dt = swingFrames >= 0 ? swingDt : (fixedDt ? static_cast<float>(std::atof(fixedDt)) : std::min(dt, 0.25f));
            post.resetExposure = exposureResetFrames > 0;
            if (exposureResetFrames > 0) --exposureResetFrames;
            renderer->setPostSettings(post);
        }
        // capture hook: BIOME_SIM_FAST_LOAD skips rendering while terrain chunks stream (software rasterizers)
        static const bool fastLoad = std::getenv("BIOME_SIM_FAST_LOAD") != nullptr;
        if (!fastLoad || streamer->idle()) renderer->render();

        ++frameCount;
        if (swingFrames >= 0) {
            const float *ex = renderer->getExposureState();
            std::printf("[swing] exposure %.3f adapted %.3f\n[swing] frame %d\n", ex[1], ex[0], swingFrames++);
            std::fflush(stdout);
        }
        if (!readyPrinted) {
            // progress while loading (captures): every 10 s
            static auto lastProgress = std::chrono::steady_clock::now();
            static auto lastFrame = std::chrono::steady_clock::now();
            const auto now = std::chrono::steady_clock::now();
            const double frameMs = std::chrono::duration<double, std::milli>(now - lastFrame).count();
            lastFrame = now;
            if (std::chrono::duration<double>(now - lastProgress).count() > 10.0) {
                lastProgress = now;
                std::printf("[progress] frame %llu (%.0f ms), streamer idle %d queued %u, vegetation pending %u settled %d, "
                            "grass pending %u slots %u\n",
                            static_cast<unsigned long long>(frameCount), frameMs, streamer->idle() ? 1 : 0,
                            streamer->getStats().queued, vegetation->getStats().pendingJobs, vegetation->settled() ? 1 : 0,
                            grass->getStats().pending, grass->getStats().slotsUsed);
                std::fflush(stdout);
            }
        }
        // capture hook: BIOME_SIM_SETTLE_FRAMES = frames rendered after everything settled (TAA / GI convergence)
        static const int settleFrames = std::getenv("BIOME_SIM_SETTLE_FRAMES") ? std::atoi(std::getenv("BIOME_SIM_SETTLE_FRAMES")) : 0;
        const bool settledNow = frameCount >= READY_AFTER_FRAMES && streamer->idle() && vegetation->settled() && grass->settled();
        settledCount = settledNow ? settledCount + 1 : 0;
        if (!readyPrinted && settledNow && settledCount > settleFrames) {
            const StreamerStats &st = streamer->getStats();
            std::printf("[streamer] levels %u, resident %u, meshed %u, triangles %llu, pool %.1f%%, validation %s "
                        "(%llu samples, max|d| %.2g, flips near 0 %llu, far %llu)\n",
                        st.levels, st.resident, st.meshed, static_cast<unsigned long long>(st.triangles),
                        100.0 * st.poolUsed / st.poolCapacity, st.validation.passed() ? "PASS" : "FAIL",
                        static_cast<unsigned long long>(st.validation.samples), st.validation.maxAbsDiff,
                        static_cast<unsigned long long>(st.validation.signFlipsNearZero),
                        static_cast<unsigned long long>(st.validation.signFlipsFar));
            for (uint32_t l = 0; l < st.levels; ++l) {
                std::printf("  level %u: %u chunks, %llu triangles (%.0f per chunk)\n", l, st.meshedPerLevel[l],
                            static_cast<unsigned long long>(st.trianglesPerLevel[l]),
                            st.meshedPerLevel[l] ? double(st.trianglesPerLevel[l]) / st.meshedPerLevel[l] : 0.0);
            }
            std::printf("  mesh %.1f MiB (%llu vertices, %.2f per triangle), vertex pool %.1f%%, index pool %.1f%%, "
                        "pools allocated %.1f MiB\n",
                        st.meshMiB(), static_cast<unsigned long long>(st.vertices),
                        st.triangles ? double(st.vertices) / double(st.triangles) : 0.0,
                        100.0 * st.vertexPoolUsed / std::max(1u, st.vertexPoolCapacity),
                        100.0 * st.poolUsed / std::max(1u, st.poolCapacity),
                        (double(st.vertexPoolCapacity) * 16.0 + double(st.poolCapacity) * 6.0) / (1024.0 * 1024.0));
            std::printf("  ray tracing: BLAS %.1f MiB (compacted, %.0f B per triangle), TLAS + scratch + instances %.1f MiB\n",
                        double(st.blasBytes) / (1024.0 * 1024.0),
                        st.triangles ? double(st.blasBytes) / double(st.triangles) : 0.0,
                        double(st.tlasBytes) / (1024.0 * 1024.0));
            std::printf("  transition chunks %u, face validation %s (%llu samples, max|d| %.2g, flips near 0 %llu, far %llu)\n",
                        st.transitionChunks, st.faceValidation.passed() ? "PASS" : (st.faceValidation.samples ? "FAIL" : "n/a"),
                        static_cast<unsigned long long>(st.faceValidation.samples), st.faceValidation.maxAbsDiff,
                        static_cast<unsigned long long>(st.faceValidation.signFlipsNearZero),
                        static_cast<unsigned long long>(st.faceValidation.signFlipsFar));
            if (std::getenv("BIOME_SIM_CRACK_CHECK")) {
                const auto begin = std::chrono::steady_clock::now();
                const ChunkStreamer::CrackReport r = streamer->checkCracks(camera.position);
                std::printf("[cracks] triangles %llu, degenerate %llu, open edges on LOD boundaries %llu, elsewhere %llu, "
                            "bad indices %llu (%.1f s)\n",
                            static_cast<unsigned long long>(r.triangles), static_cast<unsigned long long>(r.degenerate),
                            static_cast<unsigned long long>(r.openOnLodBoundary),
                            static_cast<unsigned long long>(r.openElsewhere),
                            static_cast<unsigned long long>(r.badIndices),
                            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
            }
            const VegetationLibrary::Stats &vs = vegetation->getStats();
            const GrassSystem::Stats &gs = grass->getStats();
            std::printf("[vegetation] cells %u + %u, instances %llu, drawn %u in %u draws (%.2f M tris), shadow casters %u, "
                        "meshes %u (%.1f MiB, BLAS %.1f MiB)\n",
                        vs.treeCells, vs.shrubCells, static_cast<unsigned long long>(vs.instances), vs.drawn, vs.draws,
                        static_cast<double>(vs.drawnTriangles) / 1e6, vs.shadowCasters, vs.meshes,
                        static_cast<double>(vs.meshBytes) / (1024.0 * 1024.0),
                        static_cast<double>(vs.blasBytes) / (1024.0 * 1024.0));
            std::printf("[grass] slots %u / %u, tufts %llu\n", gs.slotsUsed, GrassSystem::SLOTS,
                        static_cast<unsigned long long>(gs.generatedTufts));
            const float *ex = renderer->getExposureState();
            std::printf("[exposure] adapted %.3f, exposure %.3f, measured %.3f\n", ex[0], ex[1], ex[2]);
            {
                const FrameTimings &t = renderer->getLastTimings();
                std::printf("[gpu] total %.2f ms:", t.totalMs);
                for (uint32_t i = 0; i < FrameTimings::STAGES; ++i) std::printf(" %s %.2f", FrameTimings::NAMES[i], t.stageMs[i]);
                std::printf("\n");
            }
            std::printf("BIOME_SIM_READY\n");
            // capture hook: BIOME_SIM_SWING="toPitchDeg,dt": after READY the camera pitches to toPitch and the eye
            // adaptation advances dt per frame; "[swing] frame N" marks each rendered frame (adaptation sequences)
            if (const char *swing = std::getenv("BIOME_SIM_SWING")) {
                float to = 0, step = 0.3f;
                std::sscanf(swing, "%f,%f", &to, &step);
                camera.pitch = glm::radians(to);
                swingFrames = 0;
                swingDt = step;
            }
            std::fflush(stdout);
            readyPrinted = true;
        }
    }

    void BiomeSimApp::renderImGui() {
        if (debugOverlay) {
            const auto &props = engine->getCore().getPhysicalDeviceLoader().getPhysicalDeviceProperties();
            const FrameTimings &t = renderer->getLastTimings();
            const StreamerStats &st = streamer->getStats();
            double used = 0, budget = 0;
            for (const auto &heap: engine->getCore().getMemoryAllocator().queryBudget()) {
                used += static_cast<double>(heap.usage);
                budget += static_cast<double>(heap.budget);
            }
            ui::drawDebugOverlay({.deviceName = props.deviceName,
                                  .levels = st.levels,
                                  .resident = st.resident,
                                  .meshed = st.meshed,
                                  .visible = st.visible,
                                  .queued = st.queued,
                                  .triangles = st.triangles,
                                  .poolUsedPercent = 100.0 * st.poolUsed / std::max(1u, st.poolCapacity),
                                  .lastBatchMs = st.lastBatchMs,
                                  .lastBatchChunks = st.lastBatchChunks,
                                  .validationPassed = st.validation.passed(),
                                  .maxAbsDiff = st.validation.maxAbsDiff,
                                  .sceneMs = t.sceneMs,
                                  .presentMs = t.presentMs,
                                  .uiMs = t.imguiMs,
                                  .stages = [&t] {
                                      std::vector<std::pair<const char *, double>> v;
                                      for (uint32_t i = 0; i < FrameTimings::STAGES; ++i) v.emplace_back(FrameTimings::NAMES[i], t.stageMs[i]);
                                      return v;
                                  }(),
                                  .gpuTotalMs = t.totalMs,
                                  .cpuFrameMs = smoothedFrameMs,
                                  .vramUsedMiB = used / (1024.0 * 1024.0),
                                  .vramBudgetMiB = budget / (1024.0 * 1024.0),
                                  .cameraX = static_cast<float>(camera.position.x),
                                  .cameraY = static_cast<float>(camera.position.y),
                                  .cameraZ = static_cast<float>(camera.position.z),
                                  .hour = settings.time.hour},
                                 fonts, uiScale);
        }
        if (menuOpen) {
            const VkExtent2D output = rootWindowContext->getSwapchain().getSwapchainExtent();
            const VkExtent2D internal = rootWindowContext->getSharedImageContext()
                                                .getImageContextMF(SharedImageIndices::MF_SCENE_COLOR)[0]
                                                .extent;
            const ui::MenuActions actions = optionsMenu.draw(settings, fonts,
                                                             {.seed = streamer->getSeed(),
                                                              .positionX = camera.position.x,
                                                              .positionZ = camera.position.z,
                                                              .triangles = streamer->getStats().triangles,
                                                              .validationPassed = streamer->getStats().validation.passed(),
                                                              .outputExtent = output,
                                                              .internalExtent = internal,
                                                              .dlssAvailable = dlss.available(),
                                                              .dlssStatus = dlss.status().c_str()},
                                                             uiScale);
            if (actions.resume) menuOpen = false;
            if (actions.quit) quitRequested = true;
            if (actions.regenerate) regenerateRequested = true;
            if (actions.treeLineup) {
                showTreeLineup();
                menuOpen = false;
            }
            if (actions.renderScaleChanged) renderScaleChanged = true;
        }
    }
} // namespace merutilm::biome
