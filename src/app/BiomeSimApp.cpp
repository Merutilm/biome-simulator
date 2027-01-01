//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#include "BiomeSimApp.hpp"

#include <cinttypes>
#include <cstdint>
#include <string>
#include <vulkan-helper/util/BufferImageContextUtils.hpp>
#include <vulkan-helper/util/ExecutableUtils.hpp>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <imgui.h>
#include <vulkan-helper/engine/window/PlatformWindow.hpp>
#include "../terrain/Passages.hpp"
#include "../terrain/Puddles.hpp"
#include "../terrain/RegionSearch.hpp"
#include "../localization/Localization.hpp"
#include "../ui/LoadingScreen.hpp"
#include "../vegetation/RuinPlacement.hpp"

namespace merutilm::biome {

    namespace {
        constexpr double DOUBLE_TAP_SECONDS = 0.35; // 7 game ticks, as in Minecraft

        // seconds until the menu is there / the loading screen is gone
        constexpr float MENU_FADE = 0.2f;
        constexpr float LOADING_FADE = 0.6f;

        // what is left of the volume while the menu or the map is open
        constexpr float VOLUME_BEHIND_MENU = 0.2f;
    }

    BiomeSimApp::~BiomeSimApp() {
        // closed while loading: only the pipelines being created now are waited for, without the window
        glfwHideWindow(rootWindowContext->getWindow()->getWindow());
        engine->getCore().getPipelineCompiler().cancelPending();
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
        shared.appendMultiframeImageContext(
                SharedImageIndices::MF_FLOW,
                info(VK_FORMAT_R16G16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT));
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
                int32_t fd = -1;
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
        Localization::load(vkh::ExecutableUtils::getExecutableDirectory() / ".." / "res" / "locale" / "ko.ftl");
        sounds.load(vkh::ExecutableUtils::getExecutableDirectory() / ".." / "res" / "sounds");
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
        // the focused menu would swallow every key: Esc could not close it, released movement keys would stay pressed
        ImGui::GetIO().ConfigNavCaptureKeyboard = false;
        uiContext.fonts = ui::loadFonts();

        streamer = std::make_unique<ChunkStreamer>(*engine, *rootWindowContext, renderer->getWaterNet());
        renderer->bindStreamer(*streamer);
        respawn();
    }

    void BiomeSimApp::applyStartupOverrides() {
        // capture / testing hooks: BIOME_SIM_UI=menu|debug, BIOME_SIM_HOUR=<0..24>, BIOME_SIM_VIEW=<m>
        if (const char *ui = std::getenv("BIOME_SIM_UI")) {
            menuOpen = std::strncmp(ui, "menu", 4) == 0; // menu[:time|world|teleport|graphics|controls]
            if (const char *tabName = std::strchr(ui, ':')) optionsMenu.selectTab(tabName + 1);

            // the tab for moving to a place is only in the debug mode
            debugOverlay = std::strcmp(ui, "debug") == 0 || std::strcmp(ui, "menu:teleport") == 0;
        }
        if (const char *hour = std::getenv("BIOME_SIM_HOUR")) {
            settings.time.hour = std::clamp(static_cast<float>(std::atof(hour)), 0.0f, 23.99f);
        }
        if (const char *moon = std::getenv("BIOME_SIM_MOON")) { // moon age 0..1 (0 new, 0.5 full)
            settings.time.moonAge = std::clamp(static_cast<float>(std::atof(moon)), 0.0f, 1.0f);
        }
        if (std::getenv("BIOME_SIM_HEADLAMP")) settings.graphics.headlamp = true;
        if (const char *shafts = std::getenv("BIOME_SIM_SHAFTS")) { // light shaft strength (0 = off)
            settings.graphics.lightShaftStrength = static_cast<float>(std::atof(shafts));
            settings.graphics.lightShafts = settings.graphics.lightShaftStrength != 0.0f;
        }
        if (const char *scale = std::getenv("BIOME_SIM_SCALE")) { // internal / output resolution (TAAU)
            settings.graphics.renderScale = std::clamp(static_cast<float>(std::atof(scale)), 0.5f, 1.0f);
            renderScaleChanged = true;
        }
        if (const char *weather = std::getenv("BIOME_SIM_WEATHER")) { // cycle | storm | fog
            using Weather = SimSettings::World::Weather;
            settings.world.weather = std::strcmp(weather, "storm") == 0 ? Weather::STORM
                                   : std::strcmp(weather, "fog") == 0   ? Weather::FOG
                                   : std::strcmp(weather, "cycle") == 0 ? Weather::CYCLE
                                                                        : Weather::NATURAL;
        }
        if (const char *view = std::getenv("BIOME_SIM_VIEW")) {
            settings.graphics.detailDistance = std::clamp(static_cast<float>(std::atof(view)), 500.0f, 15000.0f);
        }
    }

    void BiomeSimApp::createVegetation() {
        grass.reset();
        vegetation.reset();
        vegetation = std::make_unique<VegetationLibrary>(*engine, streamer->getSeed());
        renderer->bindVegetation(*vegetation);
        grass = std::make_unique<GrassSystem>(*engine, *rootWindowContext, *streamer, streamer->getSeed());
        renderer->bindGrass(*grass);
    }

    void BiomeSimApp::moveToBiome(const char *spec) {
        char name[32] = {};
        float eyeHeight = 1.8f, pitch = 1.0f;
        std::sscanf(spec, "%31[^,],%f,%f", name, &eyeHeight, &pitch);
        if (!teleport(name, eyeHeight)) return;
        camera.pitch = glm::radians(pitch);
        settings.controls.walk = false;
        // capture hook: BIOME_SIM_AIM_SUN=<deg>: face the sun, pitch = sun elevation + deg (sun in view: flare / glare)
        if (const char *aim = std::getenv("BIOME_SIM_AIM_SUN")) {
            const glm::vec3 sun = sunDirection();
            camera.lookAt(camera.position + glm::dvec3(sun.x, 0.0, sun.z) * 100.0);
            camera.pitch = std::asin(std::clamp(sun.y, -1.0f, 1.0f)) + glm::radians(static_cast<float>(std::atof(aim)));
        }
    }

    bool BiomeSimApp::teleport(const char *place, const float eyeHeight) {
        const uint32_t seed = streamer->getSeed();
        const glm::vec2 near = {camera.position.x, camera.position.z};
        std::optional<SpawnPoint> spot;
        if (std::strncmp(place, "river", 5) == 0 || std::strncmp(place, "lake", 4) == 0) {
            // -frozen: one where the water is frozen, air below -8 degC
            const auto kind = place[0] == 'r' ? calc::InlandWater::RIVER : calc::InlandWater::LAKE;
            spot = findWaterSpot(seed, near, kind, eyeHeight, std::strstr(place, "frozen") ? -8.0f : 100.0f);
        } else if (std::strcmp(place, "ruin") == 0) {
            if (const auto site = findRuin(seed, near)) { // in front of it, a little off its axis
                const glm::dvec2 at = site->centre + glm::dvec2(std::cos(site->yaw + 0.4), -std::sin(site->yaw + 0.4)) * (site->radius + 9.0);
                const double y = calc::surface_height(static_cast<float>(at.x), static_cast<float>(at.y), seed);
                spot = SpawnPoint{.eye = {at.x, y + eyeHeight, at.y}, .lookAt = {site->centre.x, site->top - 2.0, site->centre.y}};
            }
        } else if (std::strcmp(place, "peak") == 0) {
            spot = findHighestPeak(seed, near, eyeHeight);
        } else if (std::strcmp(place, "cave") == 0) {
            spot = findCaveMouth(seed, near, eyeHeight);
        } else if (std::strcmp(place, "mine-entrance") == 0) {
            spot = findMineEntrance(seed, near, eyeHeight);
        } else if (std::strcmp(place, "wall") == 0) {
            spot = findRockWall(seed, near, eyeHeight);
        } else if (const auto cave = std::ranges::find_if(CAVE_BIOME_NAMES, [&](const char *n) { return std::strcmp(n, place) == 0; });
                   cave != CAVE_BIOME_NAMES.end()) {
            spot = findCaveBiomeSpot(seed, near, static_cast<CaveBiome>(cave - CAVE_BIOME_NAMES.begin()), eyeHeight);
        } else if (std::strcmp(place, "valley") == 0) {
            spot = findValley(seed, near, eyeHeight);
        } else if (std::strcmp(place, "volcano") == 0 || std::strcmp(place, "crater-lake") == 0) {
            spot = findCrater(seed, near, place[0] == 'v', eyeHeight);
        } else if (std::strcmp(place, "waterfall") == 0) {
            spot = findWaterfall(seed, near, eyeHeight);
        } else {
            const auto name = std::ranges::find_if(BIOME_NAMES, [&](const char *n) { return std::strcmp(n, place) == 0; });
            if (name == BIOME_NAMES.end()) {
                std::printf("[biome] unknown biome '%s'\n", place);
                return false;
            }
            const auto target = static_cast<Biome>(name - BIOME_NAMES.begin());
            if (target == Biome::OCEAN) { // no ground to stand on: at the sea surface, above a deep enough seabed
                if (const auto xz = findSea(seed, near, 20.0f)) {
                    const glm::dvec3 eye = {xz->x, Constants::SEA_LEVEL + eyeHeight, xz->y};
                    spot = SpawnPoint{.eye = eye, .lookAt = eye + glm::dvec3(std::sin(camera.yaw), 0, std::cos(camera.yaw))};
                }
            } else {
                spot = findBiomeSpot(seed, near, target, eyeHeight);
            }
        }
        if (!spot || insideWorld(spot->eye) != spot->eye) {
            std::printf("[biome] %s not found\n", place);
            std::fflush(stdout);
            return false;
        }
        camera.position = spot->eye;
        camera.lookAt(spot->lookAt);
        if (renderer) { renderer->resetHistory(); renderer->resetGi(); }
        std::printf("[biome] %s at (%.1f, %.1f, %.1f)\n", place, spot->eye.x, spot->eye.y, spot->eye.z);
        std::fflush(stdout);
        return true;
    }

    void BiomeSimApp::teleportFromMenu(const char *place) {
        teleportFailed = !teleport(place, settings.controls.eyeHeight);
        if (teleportFailed) return;
        verticalSpeed = 0;
        airborne = false;
        menuOpen = false;
    }

    void BiomeSimApp::teleportFromMap(const glm::dvec2 place) {
        const std::optional<float> level = mapPassages ? std::optional(mapLevel) : std::nullopt;
        mapTeleport = std::async(std::launch::async, [place, level, seed = streamer->getSeed(), eyeHeight = settings.controls.eyeHeight]() -> std::optional<glm::dvec3> {
            const auto xz = glm::vec2(place);
            if (level) {
                const Passage passage = calc::passage_at(calc::terrain_column(xz, seed), *level, seed);
                if (passage.kind == Passage::Kind::NONE) return std::nullopt;
                if (passage.kind == Passage::Kind::OPEN) return glm::dvec3(place.x, passage.ground + eyeHeight, place.y);
            }
            float mountain;
            calc::InlandWater water;
            calc::base_height_water(xz, seed, &mountain, water);
            float ground = std::max(calc::surface_height(xz.x, xz.y, seed), Constants::SEA_LEVEL);
            if (water.kind != calc::InlandWater::NONE && water.weight > 0.0f) ground = std::max(ground, water.level);
            return glm::dvec3(place.x, ground + eyeHeight, place.y);
        });
    }

    void BiomeSimApp::finishTeleportFromMap() {
        if (!mapTeleport.valid() || mapTeleport.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        const std::optional<glm::dvec3> eye = mapTeleport.get();
        if (!eye || !mapOpen || !debugOverlay) return;
        camera.position = *eye;
        renderer->resetHistory();
        renderer->resetGi();
        verticalSpeed = 0;
        airborne = false;
        mapOpen = false;
        std::printf("[map] teleport to (%.1f, %.1f, %.1f)\n", camera.position.x, camera.position.y, camera.position.z);
        std::fflush(stdout);
    }

    void BiomeSimApp::toggleMap() {
        mapOpen = !mapOpen;
        mapView.centre = {camera.position.x, camera.position.z};
        passagesView.centre = mapView.centre;

        // m of rock above
        constexpr double UNDERGROUND = 4.0;
        mapPassages = cameraDepth > UNDERGROUND;
        mapLevel = static_cast<float>(camera.position.y);
    }

    void BiomeSimApp::moveMapLevel(const int32_t steps) {
        // m, about as high as a passage; and above the ground, where nothing is left to see
        constexpr float FLOOR = 5.0f, OVER = 10.0f;
        float mountain;
        const float ground = calc::base_height_dry(glm::vec2(passagesView.centre), streamer->getSeed(), &mountain);
        const float wanted = mapLevel + FLOOR * static_cast<float>(steps);
        mapLevel = steps > 0 ? std::min(wanted, std::max(ground + OVER, mapLevel)) : std::max(wanted, Constants::MANTLE_LAVA_LEVEL);
    }

    void BiomeSimApp::updateMapLevel(const float dt) {
        const vkh::PlatformWindow &window = *rootWindowContext->getWindow();
        const int32_t up = window.isKeyPressed(GLFW_KEY_UP) ? 1 : 0, down = window.isKeyPressed(GLFW_KEY_DOWN) ? 1 : 0;
        mapLevelPause -= dt;
        if (!mapOpen || !mapPassages || up == down || mapLevelPause > 0.0f || !renderer->getWorldMap().isComplete()) return;

        // s
        constexpr float STEP = 0.06f;
        mapLevelPause = STEP;
        moveMapLevel(up - down);
    }

    void BiomeSimApp::switchMap() {
        mapPassages = !mapPassages;
        (mapPassages ? passagesView : mapView).centre = (mapPassages ? mapView : passagesView).centre;

        // m below the ground: from the open air one looks for the caves under it
        constexpr float BELOW = 40.0f;
        const bool above = camera.position.y > surfaceHeight;
        if (mapPassages && above) mapLevel = surfaceHeight - BELOW;
    }

    void BiomeSimApp::respawn() {
        const uint32_t seed = settings.world.seed;
        flood.reset();
        streamer->reset(seed);
        createVegetation(); // new seed: new placement, meshes and grass
        spawnRows = 0;
        spawnSearch = std::async(std::launch::async, [this, seed, eyeHeight = settings.controls.eyeHeight] {
            return findSpawn(seed, eyeHeight, &spawnRows);
        });
        loading = true;
        loadingProgress = 0;
        renderer->setLoading(true);
    }

    void BiomeSimApp::finishRespawn(const SpawnPoint &spawn) {
        const uint32_t seed = streamer->getSeed();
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
        // capture hook: BIOME_SIM_FEATURE=cenote | hall:<y> | fissure:<y> | tube:<y>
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
            } else if (std::sscanf(feature, "hall:%f", &y) == 1) {
                spot = findCaveSpot(seed, y, near, 20.0f, 60.0f); // 20 m free to both sides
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
        giStale = true;
        std::printf("[spawn] seed %u at (%.1f, %.1f, %.1f)\n", seed, spawn.eye.x, spawn.eye.y, spawn.eye.z);
        std::fflush(stdout);

        // capture hooks for the first world
        if (frameCount == 0) {
            if (std::getenv("BIOME_SIM_TREE_LINEUP")) showTreeLineup();
            if (const char *biome = std::getenv("BIOME_SIM_BIOME")) moveToBiome(biome);
        }
    }

    void BiomeSimApp::addListeners() {
        vkh::PlatformWindow &window = *rootWindowContext->getWindow();
        auto &events = window.eventSystem;
        events.applicationLifecycle.onUpdate.add([this] { update(); });
        events.resize.onResize.add([this](const int32_t w, const int32_t h) {
            if (pipelinesReady) {
                recreateContexts({static_cast<uint32_t>(w), static_cast<uint32_t>(h)});
            } else {
                resizePending = true;
            }
        });
        events.keyboard.onKeyDown.add([this](const int32_t key) {
            if (key == GLFW_KEY_ESCAPE) {
                if (mapOpen) toggleMap();
                else menuOpen = !menuOpen;
            }
            if (key == GLFW_KEY_F3) {
                debugOverlay = !debugOverlay;
                if (!debugOverlay && !settings.controls.walk) toggleFlying();
            }
            if (key == GLFW_KEY_M && !menuOpen && !loading) toggleMap();
            if (key == GLFW_KEY_C && mapOpen) mapClouds = !mapClouds;
            if (key == GLFW_KEY_V && mapOpen) mapCaves = !mapCaves;
            if (key == GLFW_KEY_B && mapOpen) switchMap();
            if ((key == GLFW_KEY_UP || key == GLFW_KEY_DOWN) && mapOpen && mapPassages) {
                // s until holding it down counts
                constexpr float HOLD = 0.35f;
                mapLevelPause = HOLD;
                moveMapLevel(key == GLFW_KEY_UP ? 1 : -1);
            }
            if (menuOpen || mapOpen) return;
            const double now = rootWindowContext->getWindow()->getTime();
            // events are timed per frame: allow for one more at low frame rates
            const double doubleTapSeconds = DOUBLE_TAP_SECONDS + smoothedFrameMs * 1e-3;
            if (key == GLFW_KEY_F) toggleFlying();
            if (key == GLFW_KEY_L) settings.graphics.headlamp = !settings.graphics.headlamp;

            // up and down in turn while flying is no double tap: it would end the flight
            if (key == GLFW_KEY_LEFT_CONTROL) lastSpaceTime = -1;
            if (key == GLFW_KEY_SPACE) {
                const bool doubleTap = now - lastSpaceTime < doubleTapSeconds;
                if (doubleTap) toggleFlying();
                lastSpaceTime = doubleTap ? -1 : now; // a third tap starts over
            }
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

        // m, beyond the last block of the far terrain
        constexpr float FAR_PLANE = 400000.0f;
        FlyCamera view = camera;
        view.farPlane = FAR_PLANE;

        // between the walls of a squeeze. Not in the open: the depth of far mountains needs the larger one
        constexpr float CLOSE_PLANE = 0.1f;
        if (cameraDepth > 6.0) view.nearPlane = CLOSE_PLANE;
        const glm::vec3 sun = sunDirection();
        const float intensity = 2.3f * glm::smoothstep(-0.05f, 0.20f, sun.y);
        const uint32_t moonAge = static_cast<uint32_t>(settings.time.moonAge * MOON_AGE_STEPS) % MOON_AGE_STEPS;
        // integer chunk + fraction: the shaders subtract chunk coordinates in integers
        const glm::dvec3 chunk = glm::floor(camera.position / Constants::CHUNK_SIZE0);
        const glm::dvec3 frac = camera.position - chunk * Constants::CHUNK_SIZE0;
        return ScenePush{.viewProj = view.viewProjRelative(aspect),
                         .cameraChunk = glm::ivec4(glm::ivec3(chunk), packSeedAndSight(streamer->getSeed(), settings.graphics.viewDistance)),
                         .cameraFrac = glm::vec4(glm::vec3(frac), static_cast<float>(sceneTime)),
                         .sunDir = glm::vec4(sun * (1.0f + lightning.ambient(sceneTime, camera.position)), intensity),
                         .params = glm::vec4(packViewAndMist(settings.graphics.detailDistance, cameraFlags & CAMERA_IN_WATER ? MUD_LEVEL * waterMud : mistLevel), static_cast<float>(cameraDepth),
                                             static_cast<float>(cameraFlags |
                                                                (moonAge << MOON_AGE_SHIFT) |
                                                                (settings.graphics.headlamp ? RENDER_HEADLAMP : 0u) |
                                                                (settings.graphics.shadows ? 0u : RENDER_NO_SHADOWS) |
                                                                (settings.graphics.waterReflections ? 0u : RENDER_NO_REFLECTIONS) |
                                                                (settings.world.weather == SimSettings::World::Weather::FOG ? RENDER_WEATHER_FOG : 0u) |
                                                                (settings.world.weather == SimSettings::World::Weather::CYCLE ? RENDER_FRONTS : 0u) |
                                                                (settings.world.weather == SimSettings::World::Weather::STORM ? RENDER_STORM_EVERYWHERE : 0u)),
                                             packWeather(settings.graphics.lightShafts ? settings.graphics.lightShaftStrength : 0.0f,
                                                         weather.getLevel() * lightning.belowClouds(camera.position.y), weather.getWetness()))};
    }

    double BiomeSimApp::seaLevel() const {
        const float depth = Constants::SEA_LEVEL - surfaceHeight;
        if (depth <= 0.0f) return Constants::SEA_LEVEL + breakerHeight;
        const glm::vec2 xz = {camera.position.x, camera.position.z};
        return Constants::SEA_LEVEL + calc::sea_height(xz, static_cast<float>(sceneTime), depth, weather.getSea()) + breakerHeight;
    }

    void BiomeSimApp::updateCameraMedium() {
        const uint32_t seed = streamer->getSeed();
        const auto p = glm::vec3(camera.position);
        const calc::TerrainColumn column = calc::terrain_column({p.x, p.z}, seed);
        surfaceHeight = calc::surface_height(column, seed);
        const float share = flood.getField().at(column.xz).x;
        const calc::FloodGround ground = share > 0.0f ? calc::flood_ground(column, seed) : calc::FloodGround{};
        calc::TerrainColumn flooded = column;
        flooded.water = calc::flooded_water(column, ground, share);
        waterMud = calc::flood_mud(ground, share);
        waterLevel = calc::water_level(flooded, surfaceHeight, seed);

        // a flood does not go over one's head: where it rises one swims, as much lower in the water as without it
        constexpr float SWIMS = 1.35f;
        const float risen = flooded.water.level - std::max(column.water.level, surfaceHeight);
        floating = waterLevel == calc::NO_WATER ? 0.0f : std::clamp(waterLevel - surfaceHeight - SWIMS, 0.0f, std::max(risen, 0.0f));

        // a wave that runs up the beach
        breakerHeight = shoreWater.heightAt(column, surfaceHeight - static_cast<float>(Constants::SEA_LEVEL), seed);
        if (waterLevel == calc::NO_WATER && Constants::SEA_LEVEL + breakerHeight > surfaceHeight) waterLevel = Constants::SEA_LEVEL + breakerHeight;

        // deep in a pit it is as dark as in a cave, although nothing but air is above
        const float dark = column.cliff.rise > 0.0f ? surfaceHeight : column.height - calc::SURFACE_SEARCH;
        cameraDepth = static_cast<double>(std::max(surfaceHeight, dark)) - camera.position.y;

        // below an overhanging cliff the open ground lies beside the camera, as in surfaceDepth of surface_cache.glsl
        if (cameraDepth > 4.0 && cameraDepth < 900.0) {
            constexpr float OVERHANG = 24.0f;
            constexpr std::array SIDES = {glm::vec2(1, 0), glm::vec2(-1, 0), glm::vec2(0, 1), glm::vec2(0, -1)};
            for (const glm::vec2 side: SIDES) {
                float mountain;
                const float beside = calc::base_height(glm::vec2(p.x, p.z) + side * OVERHANG, seed, &mountain);
                cameraDepth = std::min(cameraDepth, static_cast<double>(beside) - camera.position.y);
            }
        }
        cameraFlags = 0;

        // rivers are clear: the camera counts as in the open until a flood clouds the view in them
        constexpr float CLEAR = 0.01f;
        if (calc::terrain_density(p, seed) > 0.0f) {
            cameraFlags |= CAMERA_IN_ROCK; // LOD-0 density: what is drawn around the camera
        } else if (camera.position.y < seaLevel() && cameraDepth < 0.0) {
            cameraFlags |= CAMERA_IN_WATER;
        } else if (waterMud > CLEAR && waterLevel > calc::NO_WATER && camera.position.y < waterLevel && cameraDepth < 0.0) {
            cameraFlags |= CAMERA_IN_WATER;
        }
    }

    glm::vec2 BiomeSimApp::surroundingPoint(const int32_t index) const {
        const float angle = 6.2831853f * static_cast<float>(index % 8) / 8.0f;
        const float distance = index == 16 ? 0.0f : index < 8 ? 900.0f : 2000.0f;
        return glm::vec2(camera.position.x, camera.position.z) + glm::vec2(std::cos(angle), std::sin(angle)) * distance;
    }

    void BiomeSimApp::updateMist(const float dt) {
        const bool jumped = exposureResetFrames > 0; // first frames, teleports
        if (jumped || frameCount % 30 == 0) {
            const uint32_t seed = streamer->getSeed();
            const float plateau = calc::continent(surroundingPoint(SURROUNDING_POINTS - 1), seed).plateau;
            const float amount = glm::smoothstep(500.0f, 2000.0f, plateau);
            mistTarget = 0;
            if (amount > 0.0f) {
                std::array<float, SURROUNDING_POINTS> heights{};
                for (int32_t k = 0; k < SURROUNDING_POINTS; ++k) {
                    float mountain;
                    heights[k] = calc::base_height(surroundingPoint(k), seed, &mountain);
                }
                // the valley floors around; toward the edge of the plateau the mist sinks into the ground
                std::ranges::nth_element(heights, heights.begin() + 3);
                mistTarget = std::max(heights[3] - 10.0f - 250.0f * (1.0f - amount), 0.0f);
            }
        }
        if (jumped || mistTarget == 0.0f || mistLevel == 0.0f) {
            mistLevel = mistTarget;
        } else {
            mistLevel += (mistTarget - mistLevel) * (1.0f - std::exp(-dt / 4.0f));
        }
    }

    void BiomeSimApp::updateFootsteps(const float dt) {
        glm::dvec3 sole = camera.position;
        sole.y -= settings.controls.eyeHeight;
        const bool walking = settings.controls.walk && !airborne;
        const std::optional<Footsteps::Step> step = footsteps.update(sole, camera.yaw, walking, gait.interval, dt);

        updateRipples(sole, step, dt);

        if (!step || (cameraFlags & CAMERA_IN_WATER)) return;
        const bool underground = cameraDepth > 3.0;

        // the last wave still stands around the feet
        const bool washed = !underground && static_cast<double>(waterLevel) > step->at.y + 0.01;
        if (step->heard && washed) sounds.step(*step, Footsteps::groundAt(glm::vec3(step->at), streamer->getSeed(), false), 1.0f);
        if (step->heard && !washed) {
            const glm::vec3 at = step->at;
            const uint32_t seed = streamer->getSeed();
            const float rained = underground ? 0.0f : weather.groundWetnessAt({at.x, at.z}, sceneTime, seed, settings.world.weather);
            sounds.step(*step, Footsteps::groundAt(at, seed, underground), calc::water_underfoot(at, static_cast<float>(cameraDepth), rained, seed, flood.getField()));
        }
        renderer->getFootprints().add(step->at.x, step->at.z, step->yaw, step->left ? Footprints::Kind::LEFT : Footprints::Kind::RIGHT,
                                      0.6f + 0.4f * step->strength, static_cast<float>(sceneTime));

        // above a cave grows the grass of the hill
        if (!underground) grass->getTrodden().walk({step->at.x, step->at.z}, step->yaw, step->strength, sceneTime);

    }

    void BiomeSimApp::updateRipples(const glm::dvec3 &sole, const std::optional<Footsteps::Step> &step, const float dt) {
        const auto below = [this](const double height) { return static_cast<float>(waterLevel - height); };
        const float head = below(camera.position.y), feet = settings.controls.walk ? below(sole.y) : head, before = submerged;
        submerged = head;

        // on dry ground, high above the water or deep below it
        if (feet < -0.05f || head > 1.5f || waterLevel == calc::NO_WATER || cameraDepth > 3.0) return;
        const glm::dvec2 at = {camera.position.x, camera.position.z};
        const float speed = std::min(cameraSpeed, 6.0f);
        const bool crossed = before > -100.0f && (before < 0.0f) != (head < 0.0f);
        if (!step && !crossed && speed < 0.2f) return;
        if (calc::freezes(waterLevel, climate::sample({camera.position.x, camera.position.z}, waterLevel, 1.0f, streamer->getSeed()).temperature)) return;
        NearWater &water = renderer->getNearWater();

        // legs that push the water in front of them
        if (step) water.touch({step->at.x, step->at.z}, 0.14f, 0.2f + 0.45f * step->strength);
        if (settings.controls.walk && !airborne && head < 0.0f && feet > 0.15f) water.push(at, 0.17f, 4.2f * std::sqrt(speed) * dt);

        // a swimmer: the body itself, and the moment in which the head comes up or goes under
        if (head > 0.0f && head < 1.0f) water.push(at, 0.40f, 4.0f * (1.0f - head) * std::sqrt(speed) * dt);
        if (crossed) water.touch(at, 0.5f, 1.2f * std::min(std::abs(head - before) / std::max(dt, 1e-3f), 8.0f) / 8.0f);
    }

    void BiomeSimApp::applySway(const float dt) {
        const bool onGround = settings.controls.walk && !airborne && (cameraFlags & CAMERA_IN_WATER) == 0;
        sway = walkMotion.sway(footsteps.getGait(), cameraSpeed, onGround, settings.controls.cameraSway, camera.yaw, dt);
        camera.position += sway.offset;
        camera.yaw += sway.yaw;
        camera.pitch += sway.pitch;
    }

    void BiomeSimApp::removeSway() {
        camera.position -= sway.offset;
        camera.yaw -= sway.yaw;
        camera.pitch -= sway.pitch;
        sway = {};
    }

    const Wildlife &BiomeSimApp::visibleWildlife() const {
        static const Wildlife NOBODY;
        return settings.graphics.animals ? wildlife : NOBODY;
    }

    void BiomeSimApp::updateWildlife(const float dt) {
        if (settings.graphics.animals) {
            wildlife.update(dt, sceneTime, streamer->getSeed(),
                            {.camera = camera.position, .speed = cameraSpeed, .sun = sunDirection().y, .storm = weather.getLevel(),
                             .frightens = !debugOverlay, .flood = flood.getField()});
            const glm::dvec2 eye = {camera.position.x, camera.position.z};
            const auto inWater = [seed = streamer->getSeed(), &field = flood.getField()](const glm::dvec2 at) {
                calc::TerrainColumn column = calc::terrain_column(glm::vec2(at), seed);
                const float ground = calc::surface_height(column, seed);
                column.water = calc::flooded_water(column, field, seed);
                return calc::water_level(column, ground, seed) != calc::NO_WATER;
            };
            for (const Herds::Footfall &step: wildlife.getHerds().getFootfalls()) {
                const double away = glm::distance(step.at, eye);

                // as far as footprints are drawn
                if (away < 45.0) addPrint(step);

                // the grass lies as far as it is seen to, and a little beyond for whoever comes nearer
                if (away < 60.0) grass->getTrodden().press(Tread::ofAnimal(step.at, step.yaw, printSize(step), step.force, sceneTime));

                if (!mapOpen && away < 15.0 && inWater(step.at)) renderer->getNearWater().touch(step.at, 0.13f * std::sqrt(step.scale), 0.12f + 0.25f * step.force);
            }

            // muzzles that drink
            for (const Herds::Ripple &ripple: wildlife.getHerds().getRipples()) {
                if (!mapOpen && glm::distance(ripple.at, eye) < 15.0) renderer->getNearWater().touch(ripple.at, 0.06f, ripple.strength);
            }
        }
        renderer->setAnimals(visibleWildlife(), camera.position, camera.forward(), sceneTime);
    }

    void BiomeSimApp::addPrint(const Herds::Footfall &step) const {
        const MammalPlan &plan = planOf(step.mammal);
        const bool round = plan.toes == 0 || step.mammal == Mammal::CAMEL, hoof = plan.toes == 2 && !round;
        renderer->getFootprints().add(step.at.x, step.at.y, step.yaw, round ? Footprints::Kind::ROUND : hoof ? Footprints::Kind::HOOF : Footprints::Kind::PAW,
                                      0.6f + 0.4f * step.force, static_cast<float>(sceneTime), printSize(step));
    }

    float BiomeSimApp::printSize(const Herds::Footfall &step) {
        const MammalPlan &plan = planOf(step.mammal);
        const glm::vec2 sole = (step.hind ? plan.hind : plan.fore).sole * step.scale;
        const bool round = plan.toes == 0 || step.mammal == Mammal::CAMEL, hoof = plan.toes == 2 && !round;
        return round ? sole.x / 0.075f : hoof ? sole.y / 0.072f : sole.y / 0.080f;
    }

    void BiomeSimApp::updateSounds(const float dt) {
        const float share = menuOpen || mapOpen ? VOLUME_BEHIND_MENU : 1.0f;
        const float above = static_cast<float>(camera.position.y) - std::max(surfaceHeight, static_cast<float>(Constants::SEA_LEVEL));
        sounds.update(dt, sceneTime, streamer->getSeed(),
                      {.at = camera.position,
                       .yaw = camera.yaw,
                       .speed = cameraSpeed,
                       .depth = static_cast<float>(cameraDepth),
                       .height = std::max(above, 0.0f),
                       .sun = sunDirection().y,
                       .underwater = (cameraFlags & CAMERA_IN_WATER) != 0,
                       .volume = settings.sound.volume * share},
                      {.level = weather.getLevel(),
                       .sea = weather.getSea(),
                       .waves = shoreWater.getBreakers().getClock(),
                       .flood = flood.getField().at({camera.position.x, camera.position.z}).x}, lightning, visibleWildlife());
    }

    float BiomeSimApp::dreamyLight() const {
        const float sun = sunDirection().y;

        // 0.65 at noon
        const float low = 1.0f - 0.35f * glm::smoothstep(0.12f, 0.5f, sun);
        const float day = glm::mix(0.35f, low, glm::smoothstep(-0.2f, -0.05f, sun));
        const auto top = static_cast<float>(mistLevel - camera.position.y);
        const float mist = mistLevel > 0.0f ? 0.8f * glm::smoothstep(-40.0f, 10.0f, top) : 0.0f;
        return std::max(day, mist);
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
            uint32_t c = 0;
            float distance = 28.0f, eyeH = 3.0f, targetH = 7.0f;
            std::sscanf(focus, "%u,%f,%f,%f", &c, &distance, &eyeH, &targetH);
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

    void BiomeSimApp::updateLook() {
        GLFWwindow *handle = rootWindowContext->getWindow()->getWindow();
        const bool capture = !menuOpen && !mapOpen;
        glm::dvec2 cursor;
        if (capture != cursorCaptured) {
            cursorCaptured = capture;
            glfwSetInputMode(handle, GLFW_CURSOR, capture ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
            glfwGetCursorPos(handle, &lastCursor.x, &lastCursor.y); // no jump by the distance moved in the menu
        }
        glfwGetCursorPos(handle, &cursor.x, &cursor.y);
        const glm::vec2 delta = cursor - lastCursor;
        lastCursor = cursor;
        if (!capture) return;
        constexpr float RADIANS_PER_PIXEL = 0.0025f;
        const float k = RADIANS_PER_PIXEL * settings.controls.mouseSensitivity;
        camera.yaw -= delta.x * k;
        camera.pitch = std::clamp(camera.pitch - delta.y * k, -1.5f, 1.5f);
    }

    void BiomeSimApp::toggleFlying() {
        // to land is always possible
        if (settings.controls.walk && !debugOverlay) return;
        settings.controls.walk = !settings.controls.walk;
        airborne = settings.controls.walk;
        verticalSpeed = 0;
    }

    Gait BiomeSimApp::chooseGait() const {
        const vkh::PlatformWindow &window = *rootWindowContext->getWindow();
        if (settings.controls.walk && window.isKeyPressed(GLFW_KEY_LEFT_CONTROL)) return STROLL;
        return window.isKeyPressed(GLFW_KEY_W) && window.isKeyPressed(GLFW_KEY_LEFT_SHIFT) ? RUN : WALK;
    }

    void BiomeSimApp::moveCamera(const float dt) {
        vkh::PlatformWindow &window = *rootWindowContext->getWindow();
        const bool forward = window.isKeyPressed(GLFW_KEY_W);
        const bool descend = window.isKeyPressed(GLFW_KEY_LEFT_CONTROL); // stroll (walking) / descend (flying)
        gait = chooseGait();
        const float pace = (debugOverlay ? settings.controls.moveSpeed : WALK_SPEED) * gait.pace;
        // horizontal in both modes: looking up or down does not change the height
        const glm::dvec3 f = {std::sin(camera.yaw), 0.0, std::cos(camera.yaw)};
        const glm::dvec3 r = glm::cross(f, glm::dvec3(0, 1, 0));
        glm::dvec3 delta = {0, 0, 0};
        if (forward) delta += f;
        if (window.isKeyPressed(GLFW_KEY_S)) delta -= f;
        if (window.isKeyPressed(GLFW_KEY_D)) delta += r;
        if (window.isKeyPressed(GLFW_KEY_A)) delta -= r;

        // on a circle, x^2 + z^2 = 1: aslant as fast as straight on
        if (glm::length(delta) > 1.0) delta = glm::normalize(delta);
        if (!settings.controls.walk) {
            if (window.isKeyPressed(GLFW_KEY_SPACE)) delta.y += 1.0;
            if (descend) delta.y -= 1.0;
        }

        // looking around while debugging: the longer the keys are held, the faster
        const bool accelerates = debugOverlay && !settings.controls.walk && delta != glm::dvec3(0.0);
        flyBoost = accelerates ? std::min(flyBoost * std::exp2(dt / FLY_DOUBLING), std::max(FLY_MAX_SPEED / pace, 1.0f)) : 1.0f;
        const glm::dvec3 before = camera.position;
        const bool wasInRock = (cameraFlags & CAMERA_IN_ROCK) != 0u;
        delta *= static_cast<double>(pace * flyBoost * dt);
        const double seconds = std::max(static_cast<double>(dt), 1e-4);
        const glm::dvec2 wanted = glm::dvec2(delta.x, delta.z) / seconds;
        if (settings.controls.walk) {
            const glm::dvec2 way = walkMotion.slide(wanted, gait.starting, airborne, dt);
            delta = stopAtWalls({way.x, 0.0, way.y});

            // a wall takes the speed away
            if (delta.x != way.x || delta.z != way.y) walkMotion.carry(glm::dvec2(delta.x, delta.z) / seconds);
        } else {
            walkMotion.carry(glm::length(wanted) > 50.0 ? glm::dvec2(0.0) : wanted);
        }
        camera.position += delta;
        camera.position = insideWorld(camera.position);

        updateCameraMedium();
        if (settings.controls.walk) {
            moveVertically(dt);

            // under a low ceiling: from inside of the rock the way would lead up to the surface
            const auto inRock = [this] { return calc::terrain_density(glm::vec3(camera.position), streamer->getSeed()) > 0.0f; };
            if (!wasInRock && inRock()) {
                camera.position.y = before.y;
                verticalSpeed = 0;
                if (inRock()) camera.position = before;
            }
        }

        const float turn = dt * settings.controls.mouseSensitivity;
        if (window.isKeyPressed(GLFW_KEY_LEFT)) camera.yaw += turn;
        if (window.isKeyPressed(GLFW_KEY_RIGHT)) camera.yaw -= turn;
        if (window.isKeyPressed(GLFW_KEY_UP)) camera.pitch = std::min(camera.pitch + turn, 1.5f);
        if (window.isKeyPressed(GLFW_KEY_DOWN)) camera.pitch = std::max(camera.pitch - turn, -1.5f);
    }

    glm::dvec3 BiomeSimApp::stopAtWalls(const glm::dvec3 &move) const {
        // steps up to this height are walked over, more at high speed: a slope is no wall
        constexpr double STEP_UP = 1.0;
        if (cameraFlags & CAMERA_IN_ROCK) return move;
        double feet = camera.position.y - settings.controls.eyeHeight;
        const double ground = groundBelow();
        if (!airborne && !std::isnan(ground)) feet = std::max(feet, ground);
        const double chest = feet + STEP_UP + 1.5 * glm::length(move);

        // the camera itself follows the ground a little later
        const double head = std::max({chest, feet + settings.controls.eyeHeight, camera.position.y}) + 0.25;
        const auto open = [&](const glm::dvec3 &step, const double low, const double high) {
            const auto x = static_cast<float>(camera.position.x + step.x), z = static_cast<float>(camera.position.z + step.z);
            const uint32_t seed = streamer->getSeed();
            const calc::TerrainColumn column = calc::terrain_column({x, z}, seed);
            return !calc::is_solid(column, static_cast<float>(low), seed) && !calc::is_solid(column, static_cast<float>(high), seed);
        };

        // no room to stand here already: one can still crawl out
        const bool cramped = !open({0.0, 0.0, 0.0}, chest, head);
        const auto free = [&](const glm::dvec3 &step) {
            return cramped ? open(step, camera.position.y, camera.position.y) : open(step, chest, head);
        };
        if (free(move)) return move;

        // along the wall
        for (const glm::dvec3 &step: {glm::dvec3(move.x, move.y, 0.0), glm::dvec3(0.0, move.y, move.z)}) {
            if (free(step)) return step;
        }
        return {0.0, move.y, 0.0};
    }

    double BiomeSimApp::groundBelow() const {
        if (static_cast<double>(surfaceHeight) - camera.position.y > 3.0 && !(cameraFlags & CAMERA_IN_ROCK)) {
            return calc::floor_below(static_cast<float>(camera.position.x),
                                     static_cast<float>(camera.position.y - settings.controls.eyeHeight + 1.0),
                                     static_cast<float>(camera.position.z), streamer->getSeed(), 300.0f);
        }

        // m, as deep one wades on the beach before the water carries
        constexpr float WADES = 1.0f;
        return std::max(static_cast<double>(surfaceHeight + floating), seaLevel() - WADES * glm::smoothstep(-1.0f, 0.0f, surfaceHeight - static_cast<float>(Constants::SEA_LEVEL)));
    }

    void BiomeSimApp::moveVertically(const float dt) {
        constexpr double GRAVITY = 32.0;    // m/s^2, Minecraft
        constexpr double JUMP_SPEED = 9.0;  // m/s: ~1.27 m high
        constexpr double MAX_FALL_SPEED = 78.0;
        constexpr double SNEAK_DROP = 0.35; // m, eye height while sneaking

        // m: one falls from higher ledges and is lowered on lower ones
        constexpr double LEDGE = 2.5;
        const vkh::PlatformWindow &window = *rootWindowContext->getWindow();
        const double eye = settings.controls.eyeHeight - (window.isKeyPressed(GLFW_KEY_LEFT_CONTROL) ? SNEAK_DROP : 0.0);
        // walking follows the ground, stopAtWalls keeps it out of the rock
        const double target = groundBelow() + eye;
        if (!airborne && (std::isnan(target) || camera.position.y - target > LEDGE)) {
            airborne = true;
            verticalSpeed = 0;
        }
        if (!airborne && window.isKeyPressed(GLFW_KEY_SPACE)) {
            airborne = true;
            verticalSpeed = JUMP_SPEED;
        }
        if (!airborne) {
            camera.position.y += (target - camera.position.y) * std::min(1.0, dt * 12.0);
            return;
        }
        camera.position.y += verticalSpeed * dt - 0.5 * GRAVITY * dt * dt;
        verticalSpeed = std::max(verticalSpeed - GRAVITY * dt, -MAX_FALL_SPEED);
        if (verticalSpeed <= 0 && camera.position.y <= target) { // false without a floor (NaN)
            camera.position.y = target;
            airborne = false;
            walkMotion.land(static_cast<float>(-verticalSpeed));
        }
    }

    std::array<ui::LoadingStage, 4> BiomeSimApp::loadingStages() {
        const auto [finished, submitted] = engine->getCore().getPipelineCompiler().getProgress();
        const StreamerStats &terrain = streamer->getStats();
        const VegetationLibrary::Stats &plants = vegetation->getStats();
        const bool world = pipelinesReady && !spawnSearch.valid();
        const uint32_t planted = plants.treeCells + plants.shrubCells + plants.caveCells + plants.meshes;
        return {{{.name = TextKey::LOADING_SHADERS, .finished = finished, .total = submitted, .share = 0.3f},
                 {.name = TextKey::LOADING_SPAWN, .finished = spawnRows, .total = SPAWN_SEARCH_ROWS, .share = 0.1f},
                 {.name = TextKey::LOADING_TERRAIN,
                  .finished = terrain.resident,
                  .total = world ? terrain.resident + terrain.queued : 0,
                  .share = 0.3f},
                 {.name = TextKey::LOADING_PLANTS,
                  .finished = planted,
                  .total = world ? planted + plants.pendingJobs + plants.pendingMeshes : 0,
                  .share = 0.3f}}};
    }

    bool BiomeSimApp::loadWorld() {

        // then the progress is drawn; not the time of the window, which stands still within a frame
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(30);
        updateCameraMedium();
        streamer->setLevels(ChunkStreamer::levelsForViewDistance(settings.graphics.detailDistance));
        const auto xz = glm::vec2(camera.position.x, camera.position.z);
        renderer->getWaterNet().follow(xz, streamer->getSeed(), false);
        if (!renderer->getWaterNet().covers(xz, streamer->getSeed())) return false;
        do {
            streamer->update(camera.position, LOADING_BATCH_MS, true);
        } while (!streamer->idle() && std::chrono::steady_clock::now() < end);
        vegetation->update(camera.position, cameraDepth);
        return streamer->idle() && vegetation->settled();
    }

    bool BiomeSimApp::updateLoading() {
        if (!loading) return true;
        const double now = rootWindowContext->getWindow()->getTime();
        if (!pipelinesReady) {
            const auto [finished, submitted] = engine->getCore().getPipelineCompiler().getProgress();
            pipelinesReady = finished == submitted;
            if (pipelinesReady) std::printf("[loading] %u pipelines ready after %.1f s\n", submitted, now);
        }
        if (pipelinesReady && resizePending) {
            resizePending = false;
            recreateContexts(rootWindowContext->getWindow()->calcCurrentExtent());
        }
        if (spawnSearch.valid() && spawnSearch.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            finishRespawn(spawnSearch.get());
        }
        if (pipelinesReady && !spawnSearch.valid() && loadWorld()) {
            std::printf("[loading] world ready after %.1f s\n", now);
            loading = false;
        }
        std::fflush(stdout);
        renderer->setLoading(loading);

        // the old swapchain cannot be presented after a resize
        if (loading && !resizePending) renderer->render();
        return !loading;
    }

    void BiomeSimApp::updateUi(const float dt) {
        const VkExtent2D window = rootWindowContext->getSwapchain().getSwapchainExtent();

        // by the height, unless the window is so narrow that the menu would not fit
        uiContext.scale = std::max(std::min(static_cast<float>(window.height) / 1080.0f, static_cast<float>(window.width) / 1280.0f), 0.25f);
        uiContext.theme = ui::themeAt(sunDirection().y, settings.time.hour < 12.0f);
        menuOpacity = std::clamp(menuOpacity + (menuOpen ? dt : -dt) / MENU_FADE, 0.0f, 1.0f);
        loadingOpacity = loading ? 1.0f : std::max(loadingOpacity - dt / LOADING_FADE, 0.0f);
        ui::applyStyle(uiContext);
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
        removeSway();
        updateUi(dt);
        if (!updateLoading()) {
            sounds.silence();
            return;
        }
        if (regenerateRequested) {
            regenerateRequested = false;
            teleportFailed = false;
            respawn();

            // to the loading screen
            return;
        }
        if (teleportRequested != nullptr) {
            teleportFromMenu(teleportRequested);
            teleportRequested = nullptr;
        }
        finishTeleportFromMap();
        if (renderScaleChanged) {
            renderScaleChanged = false;
            recreateContexts(rootWindowContext->getSwapchain().getSwapchainExtent());
        }
        if (!settings.time.paused) {
            constexpr float SYNODIC_MONTH = 29.53f * 24.0f; // hours, new moon to new moon
            const float hours = dt * settings.time.speed / 3600.0f;
            settings.time.hour = std::fmod(settings.time.hour + hours, 24.0f);
            settings.time.moonAge = std::fmod(settings.time.moonAge + hours / SYNODIC_MONTH, 1.0f);
        }
        updateLook();
        const glm::dvec3 before = camera.position;
        if (!menuOpen && !mapOpen) {
            moveCamera(dt);
        }
        cameraSpeed = static_cast<float>(glm::distance(before, camera.position)) / std::max(dt, 1e-3f);
        weather.update(dt, sceneTime, streamer->getSeed(), settings.world.weather, glm::vec2(camera.position.x, camera.position.z));
        shoreWater.update(sceneTime, weather.getSea(), sunDirection().y > 0.0f, glm::vec2(camera.position.x, camera.position.z), streamer->getSeed());
        flood.update(sceneTime, streamer->getSeed(), settings.world.weather, glm::vec2(camera.position.x, camera.position.z));

        // capture hook: BIOME_SIM_LIGHTNING=<x>,<z>: a bolt that stays
        static const std::optional<glm::vec2> boltPlace = [] {
            glm::vec2 xz;
            const char *spec = std::getenv("BIOME_SIM_LIGHTNING");
            return spec != nullptr && std::sscanf(spec, "%f,%f", &xz.x, &xz.y) == 2 ? std::optional(xz) : std::nullopt;
        }();
        const auto stormAt = [this](const glm::vec2 xz) {
            return settings.graphics.lightning ? WeatherCycle::levelAt(xz, sceneTime, streamer->getSeed(), settings.world.weather) : 0.0f;
        };
        lightning.update(dt, sceneTime, streamer->getSeed(), stormAt, camera.position, boltPlace);
        updateCameraMedium();
        updateMist(dt);

        // what the insects need to know
        const glm::vec2 eyeXz = {camera.position.x, camera.position.z};
        const float raining = weather.getLevel() > 0.0f ? WeatherCycle::rainAt(eyeXz, calc::climate_humidity(eyeXz, streamer->getSeed()), static_cast<float>(sceneTime), streamer->getSeed(), weather.getLevel()) : 0.0f;
        wildlife.notice({.forward = camera.forward(), .rain = raining, .lamp = settings.graphics.headlamp && cameraDepth < 3.0});

        // the climate for the webs and the dew on them, from time to time
        if (glm::distance(eyeXz, climateAt) > 20.0f) {
            climateAt = eyeXz;
            climateThere = climate::sample(eyeXz, static_cast<float>(camera.position.y), 1.0f, streamer->getSeed());
        }
        renderer->setWisps(visibleWildlife(), camera.position, climateThere.temperature, climateThere.humidity, sunDirection(), weather.getLevel());

        updateFootsteps(dt);
        updateWildlife(dt);
        updateSounds(dt);
        applySway(dt);

        // capture hook: BIOME_SIM_FAST_LOAD skips rendering while terrain chunks stream (software rasterizers)
        static const bool fastLoad = std::getenv("BIOME_SIM_FAST_LOAD") != nullptr;
        streamer->setLevels(ChunkStreamer::levelsForViewDistance(settings.graphics.detailDistance));
        renderer->getWaterNet().follow(glm::vec2(camera.position.x, camera.position.z), streamer->getSeed(), true);
        streamer->update(camera.position, fastLoad ? LOADING_BATCH_MS : PLAYING_BATCH_MS, fastLoad);
        vegetation->update(camera.position, cameraDepth);
        if (giStale && streamer->idle() && vegetation->settled()) {
            renderer->resetGi();
            giStale = false;
        }
        if (frameCount % 30 == 0) {
            // inland water grid (swamps, rivers, lakes) only when some is near: 17 samples out to 2.4 km
            // (rivers are narrow: the ring samples test the valley weight, which reaches ~100 m beyond the banks)
            bool inlandNear = false;
            for (int32_t k = 0; k < SURROUNDING_POINTS && !inlandNear; ++k) {
                const glm::vec2 xz = surroundingPoint(k);
                float mountain;
                calc::InlandWater water;
                calc::Cliff cliff;
                calc::ZoneGround ground;
                const float base = calc::base_height_water(xz, streamer->getSeed(), &mountain, water, cliff, ground);
                inlandNear = calc::swamp_weight(base, ground.swamp) > 0.3f || water.kind != calc::InlandWater::NONE ||
                             !calc::water_nearby(xz, streamer->getSeed()).empty();
            }
            renderer->setSwampVisible(inlandNear);
        }
        grass->update(*streamer, camera.position);

        renderer->setScene(buildScene(), camera.position);
        renderer->setSea(weather.getSea(), shoreWater.getBreakers());
        renderer->setFlood(flood.getField());
        if (const auto &strike = lightning.getStrike()) {
            renderer->setLightning(glm::vec3(strike->foot - camera.position), lightning.brightness(sceneTime), strike->dice, strike->bolt, strike->clouds);
        }
        updateMapLevel(dt);
        renderer->setMapOpen(mapOpen);
        if (mapOpen) {
            const VkExtent2D extent = rootWindowContext->getSwapchain().getSwapchainExtent();
            renderer->getWorldMap().setView(mapPassages ? passagesView : mapView, {extent.width, extent.height}, streamer->getSeed(),
                                            {.passages = mapPassages, .level = mapPassages ? mapLevel : mapCaves ? ui::MAP_CAVE_DEPTH : 0.0f});
            const auto choice = settings.world.weather;
            renderer->getWorldMap().setClouds(mapClouds && !mapPassages, static_cast<float>(sceneTime),
                                              choice == WeatherCycle::Choice::STORM ? weather.getLevel() : choice == WeatherCycle::Choice::CYCLE ? -1.0f : -2.0f);
        }
        {
            PostSettings post;
            post.bloom = settings.graphics.bloom ? 0.08f * settings.graphics.bloomStrength : 0.0f;
            post.glare = settings.graphics.glareStrength;
            post.lensFlare = settings.graphics.lensFlare ? 1.0f : 0.0f;
            post.autoExposure = settings.graphics.autoExposure;
            post.compensation = settings.graphics.exposureCompensation;

            // a lamp in a cave: the eye opens a little further than outside, or nothing could be seen between black rock
            if (settings.graphics.headlamp) {
                post.exposureFloor = glm::mix(post.exposureFloor, 0.045f, glm::smoothstep(5.0f, 20.0f, static_cast<float>(cameraDepth)));
            }
            post.particles = settings.graphics.particles;
            post.taa = settings.graphics.taa;
            post.dlss = settings.graphics.upscaler == SimSettings::Graphics::Upscaler::DLSS && dlss.available();
            post.dlssQuality = static_cast<DlssUpscaler::Quality>(settings.graphics.dlssQuality);
            post.clouds = settings.graphics.clouds;
            post.farTrees = settings.graphics.farTrees;
            post.gi = settings.graphics.indirect == SimSettings::Graphics::IndirectLighting::PROBE_GI;
            post.ao = settings.graphics.rtAo;
            post.dof = settings.graphics.depthOfField;
            post.motionBlur = settings.graphics.motionBlur;
            post.vignette = settings.graphics.vignette;
            post.grain = settings.graphics.filmGrain;
            post.grading = settings.graphics.colorGrading ? 1.0f : 0.0f;
            post.dream = settings.graphics.dreamStrength * dreamyLight();
            {
                const float width = static_cast<float>(rootWindowContext->getSwapchain().getSwapchainExtent().width) / uiContext.scale;
                const ImVec4 &shade = uiContext.theme.shade;
                post.panel = {.shade = {shade.x, shade.y, shade.z},
                              .opacity = menuOpacity,
                              .width = ui::OptionsMenu::PANEL_WIDTH / width,
                              .fade = ui::OptionsMenu::PANEL_FADE / width};
            }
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
                        if (key == "dream") post.dream = v;
                        else if (key == "mb") post.motionBlur = v;
                        else if (key == "taa") post.taa = v != 0.0f;
                        else if (key == "grain") post.grain = v;
                        else if (key == "vig") post.vignette = v;
                        else if (key == "gi") post.gi = v != 0.0f;
                        else if (key == "ao") post.ao = v != 0.0f;
                        else if (key == "clouds") post.clouds = v != 0.0f;
                        else if (key == "farterrain") post.farTerrain = v != 0.0f;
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
                std::printf("[progress] frame %" PRIu64 " (%.0f ms), streamer idle %d queued %u, vegetation pending %u settled %d, "
                            "grass pending %u slots %u\n",
                            static_cast<uint64_t>(frameCount), frameMs, streamer->idle() ? 1 : 0,
                            streamer->getStats().queued, vegetation->getStats().pendingJobs, vegetation->settled() ? 1 : 0,
                            grass->getStats().pending, grass->getStats().slotsUsed);
                std::fflush(stdout);
            }
        }
        // capture hook: BIOME_SIM_SETTLE_FRAMES = frames rendered after everything settled (TAA / GI convergence)
        static const int32_t settleFrames = std::getenv("BIOME_SIM_SETTLE_FRAMES") ? std::atoi(std::getenv("BIOME_SIM_SETTLE_FRAMES")) : 0;
        const bool settledNow = frameCount >= READY_AFTER_FRAMES && streamer->idle() && vegetation->settled() && grass->settled();
        settledCount = settledNow ? settledCount + 1 : 0;
        if (!readyPrinted && settledNow && settledCount > settleFrames) {
            const StreamerStats &st = streamer->getStats();
            std::printf("[streamer] levels %u, resident %u, meshed %u, triangles %" PRIu64 ", pool %.1f%%, validation %s "
                        "(%" PRIu64 " samples, max|d| %.2g, flips near 0 %" PRIu64 ", far %" PRIu64 ")\n",
                        st.levels, st.resident, st.meshed, static_cast<uint64_t>(st.triangles),
                        100.0 * st.poolUsed / st.poolCapacity, st.validation.passed() ? "PASS" : "FAIL",
                        static_cast<uint64_t>(st.validation.samples), st.validation.maxAbsDiff,
                        static_cast<uint64_t>(st.validation.signFlipsNearZero),
                        static_cast<uint64_t>(st.validation.signFlipsFar));
            for (uint32_t l = 0; l < st.levels; ++l) {
                std::printf("  level %u: %u chunks, %" PRIu64 " triangles (%.0f per chunk)\n", l, st.meshedPerLevel[l],
                            static_cast<uint64_t>(st.trianglesPerLevel[l]),
                            st.meshedPerLevel[l] ? double(st.trianglesPerLevel[l]) / st.meshedPerLevel[l] : 0.0);
            }
            std::printf("  mesh %.1f MiB (%" PRIu64 " vertices, %.2f per triangle), vertex pool %.1f%%, index pool %.1f%%, "
                        "pools allocated %.1f MiB\n",
                        st.meshMiB(), static_cast<uint64_t>(st.vertices),
                        st.triangles ? double(st.vertices) / double(st.triangles) : 0.0,
                        100.0 * st.vertexPoolUsed / std::max(1u, st.vertexPoolCapacity),
                        100.0 * st.poolUsed / std::max(1u, st.poolCapacity),
                        (double(st.vertexPoolCapacity) * 16.0 + double(st.poolCapacity) * 6.0) / (1024.0 * 1024.0));
            std::printf("  ray tracing: BLAS %.1f MiB (compacted, %.0f B per triangle), TLAS + scratch + instances %.1f MiB\n",
                        double(st.blasBytes) / (1024.0 * 1024.0),
                        st.triangles ? double(st.blasBytes) / double(st.triangles) : 0.0,
                        double(st.tlasBytes) / (1024.0 * 1024.0));
            std::printf("  transition chunks %u, face validation %s (%" PRIu64 " samples, max|d| %.2g, flips near 0 %" PRIu64 ", far %" PRIu64 ")\n",
                        st.transitionChunks, st.faceValidation.passed() ? "PASS" : (st.faceValidation.samples ? "FAIL" : "n/a"),
                        static_cast<uint64_t>(st.faceValidation.samples), st.faceValidation.maxAbsDiff,
                        static_cast<uint64_t>(st.faceValidation.signFlipsNearZero),
                        static_cast<uint64_t>(st.faceValidation.signFlipsFar));
            if (std::getenv("BIOME_SIM_CRACK_CHECK")) {
                const auto begin = std::chrono::steady_clock::now();
                const ChunkStreamer::CrackReport r = streamer->checkCracks(camera.position);
                std::printf("[cracks] triangles %" PRIu64 ", degenerate %" PRIu64 ", open edges on LOD boundaries %" PRIu64 ", elsewhere %" PRIu64 ", "
                            "bad indices %" PRIu64 " (%.1f s)\n",
                            static_cast<uint64_t>(r.triangles), static_cast<uint64_t>(r.degenerate),
                            static_cast<uint64_t>(r.openOnLodBoundary),
                            static_cast<uint64_t>(r.openElsewhere),
                            static_cast<uint64_t>(r.badIndices),
                            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
            }
            const VegetationLibrary::Stats &vs = vegetation->getStats();
            const GrassSystem::Stats &gs = grass->getStats();
            std::printf("[vegetation] cells %u + %u + %u, instances %" PRIu64 ", drawn %u in %u draws (%.2f M tris), shadow casters %u, "
                        "meshes %u (%.1f MiB, BLAS %.1f MiB)\n",
                        vs.treeCells, vs.shrubCells, vs.caveCells, static_cast<uint64_t>(vs.instances), vs.drawn, vs.draws,
                        static_cast<double>(vs.drawnTriangles) / 1e6, vs.shadowCasters, vs.meshes,
                        static_cast<double>(vs.meshBytes) / (1024.0 * 1024.0),
                        static_cast<double>(vs.blasBytes) / (1024.0 * 1024.0));
            std::printf("[grass] slots %u / %u, tufts %" PRIu64 "\n", gs.slotsUsed, GrassSystem::SLOTS,
                        static_cast<uint64_t>(gs.generatedTufts));
            const float *ex = renderer->getExposureState();
            std::printf("[exposure] adapted %.3f, exposure %.3f, measured %.3f\n", ex[0], ex[1], ex[2]);
            {
                const FrameTimings &t = renderer->getLastTimings();
                std::printf("[gpu] total %.2f ms:", t.totalMs);
                for (uint32_t i = 0; i < FrameTimings::STAGES; ++i) std::printf(" %s %.2f", Localization::get(FrameTimings::NAMES[i]), t.stageMs[i]);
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
        if (loadingOpacity > 0.0f) {
            const std::array<ui::LoadingStage, 4> stages = loadingStages();

            // more plants turn up while they are placed: never show less than before
            loadingProgress = std::max(loadingProgress, ui::loadingFraction(stages));
            ui::drawLoadingScreen(uiContext, loading ? loadingProgress : 1.0f, stages, loadingOpacity);
            if (loading) return;
        }
        if (mapOpen) {
            WorldMap &map = renderer->getWorldMap();
            const ui::MapActions actions = ui::drawMapScreen(uiContext, mapPassages ? passagesView : mapView,
                                                             {.picture = map.getTexture(),
                                                              .summits = map.getSummits(),
                                                              .quads = map.getQuads(),
                                                              .clouds = map.getClouds(),
                                                              .caves = mapCaves,
                                                              .level = mapPassages ? std::optional(mapLevel) : std::nullopt,
                                                              .weatherAt = [this](const glm::vec2 xz) {
                                                                  return WeatherCycle::describe(xz, sceneTime, streamer->getSeed(), settings.world.weather);
                                                              },
                                                              .position = {camera.position.x, camera.position.z},
                                                              .yaw = camera.yaw,
                                                              .seed = streamer->getSeed(),
                                                              .clickTeleports = debugOverlay,
                                                              .travelling = mapTeleport.valid()},
                                                             mapCursor);
            (mapPassages ? passagesView : mapView) = actions.view;
            if (actions.teleport) teleportFromMap(*actions.teleport);
        }
        if (debugOverlay) {
            const auto &props = engine->getCore().getPhysicalDeviceLoader().getPhysicalDeviceProperties();
            const FrameTimings &t = renderer->getLastTimings();
            const StreamerStats &st = streamer->getStats();
            double used = 0, budget = 0;
            for (const auto &heap: engine->getCore().getMemoryAllocator().queryBudget()) {
                used += static_cast<double>(heap.usage);
                budget += static_cast<double>(heap.budget);
            }
            ui::drawDebugOverlay(uiContext,
                                 {.deviceName = props.deviceName,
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
                                      std::vector<std::pair<TextKey, double>> v;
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
                                  .cameraSpeed = st.speed,
                                  .hour = settings.time.hour});
        }
        if (menuOpacity > 0.0f) {
            const VkExtent2D output = rootWindowContext->getSwapchain().getSwapchainExtent();
            const VkExtent2D internal = rootWindowContext->getSharedImageContext()
                                                .getImageContextMF(SharedImageIndices::MF_SCENE_COLOR)[0]
                                                .extent;
            const ui::MenuActions actions = optionsMenu.draw(settings, uiContext,
                                                             {.seed = streamer->getSeed(),
                                                              .positionX = camera.position.x,
                                                              .positionZ = camera.position.z,
                                                              .teleportFailed = teleportFailed,
                                                              .weather = weather.name(),
                                                              .waveHeight = 1.0f + 14.0f * weather.getSea(),
                                                              .debug = debugOverlay,
                                                              .outputExtent = output,
                                                              .internalExtent = internal,
                                                              .dlssAvailable = dlss.available(),
                                                              .dlssStatus = dlss.status()},
                                                             menuOpacity, menuOpen);
            if (actions.resume) menuOpen = false;
            if (actions.quit) quitRequested = true;
            if (actions.regenerate) regenerateRequested = true;
            if (actions.teleport != nullptr) teleportRequested = actions.teleport;
            if (actions.treeLineup) {
                showTreeLineup();
                menuOpen = false;
            }
            if (actions.renderScaleChanged) renderScaleChanged = true;
        }
    }
} // namespace merutilm::biome
