//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "OptionsMenu.hpp"
#include "../localization/Localization.hpp"
#include "../render/DlssUpscaler.hpp"
#include "../terrain/CaveBiome.hpp"
#include "../terrain/Climate.hpp"
#include "UiWidgets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <random>

namespace merutilm::biome::ui {

    namespace {
        // width of the text and distance from the left end of the window, at 1080 lines
        constexpr float CONTENT_WIDTH = 512.0f;
        constexpr float MARGIN = 88.0f;

        /** minutes: of the day */
        std::string clockText(const uint32_t minutes) { return std::format("{:02}:{:02}", minutes / 60 % 24, minutes % 60); }

        TextKey dayPeriod(const float hour) {
            struct Period {
                float end;
                TextKey name;
            };
            constexpr std::array<Period, 7> PERIODS = {{{5.0f, TextKey::PERIOD_DEEP_NIGHT},
                                                        {7.0f, TextKey::PERIOD_DAWN},
                                                        {11.0f, TextKey::PERIOD_MORNING},
                                                        {15.0f, TextKey::PERIOD_NOON},
                                                        {17.0f, TextKey::PERIOD_AFTERNOON},
                                                        {19.0f, TextKey::PERIOD_DUSK},
                                                        {24.0f, TextKey::PERIOD_NIGHT}}};
            const auto it = std::ranges::find_if(PERIODS, [hour](const Period &p) { return hour < p.end; });
            return it == PERIODS.end() ? PERIODS.back().name : it->name;
        }

        /** Between two groups of settings. */
        void gap(const UiContext &ui) { ImGui::Dummy({0, 10.0f * ui.scale}); }
    } // namespace

    MenuActions OptionsMenu::draw(SimSettings &settings, const UiContext &ui, const MenuStatus &status, const float opacity,
                                  const bool open) {
        MenuActions actions;
        const ImGuiViewport *viewport = ImGui::GetMainViewport();
        const float margin = MARGIN * ui.scale;
        const float width = CONTENT_WIDTH * ui.scale;
        ImGui::SetNextWindowPos(viewport->Pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize({width + 2 * margin, viewport->Size.y}, ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(margin, 72.0f * ui.scale));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, opacity);
        ImGui::Begin("##options", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             (open ? ImGuiWindowFlags_None : ImGuiWindowFlags_NoInputs));

        // in the order of Tab; moving to a place is only for the debug mode and comes last
        constexpr std::array<TextKey, 5> TABS = {TextKey::TAB_TIME, TextKey::TAB_WORLD, TextKey::TAB_GRAPHICS, TextKey::TAB_CONTROLS, TextKey::TAB_TELEPORT};
        if (tab == OptionsTab::TELEPORT && !status.debug) tab = OptionsTab::TIME;
        auto selected = static_cast<uint32_t>(tab);
        if (choice(ui, std::nullopt, std::span(TABS).first(TABS.size() - (status.debug ? 0 : 1)), selected)) tab = static_cast<OptionsTab>(selected);
        ImGui::Dummy({0, 20.0f * ui.scale});

        // the scroll bar stands beside the content, which keeps its width
        const float footer = 64.0f * ui.scale;
        ImGui::SetNextWindowContentSize({width, 0});
        ImGui::BeginChild("##content", {width + 40.0f * ui.scale, ImGui::GetContentRegionAvail().y - footer});
        switch (tab) {
            case OptionsTab::TIME: drawTime(ui, settings.time); break;
            case OptionsTab::WORLD: drawWorld(ui, settings.world, status, actions); break;
            case OptionsTab::GRAPHICS: drawGraphics(ui, settings.graphics, status, actions); break;
            case OptionsTab::CONTROLS: drawControls(ui, settings.controls, settings.sound, status); break;
            case OptionsTab::TELEPORT: drawTeleport(ui, status, actions); break;
        }
        ImGui::EndChild();

        ImGui::SetCursorPosY(ImGui::GetWindowHeight() - 72.0f * ui.scale - 32.0f * ui.scale);
        if (textButton(ui, TextKey::MENU_RESUME, true)) actions.resume = true;
        ImGui::SameLine(0, 40.0f * ui.scale);
        if (textButton(ui, TextKey::MENU_QUIT)) actions.quit = true;
        ImGui::End();
        ImGui::PopStyleVar(2);
        return actions;
    }

    void OptionsMenu::drawTime(const UiContext &ui, SimSettings::Time &time) {
        ImGui::PushFont(nullptr, FontSize::CLOCK);
        ImGui::TextUnformatted(clockText(static_cast<uint32_t>(std::floor(time.hour * 60.0f + 0.5f))).c_str());
        ImGui::PopFont();
        ImGui::PushFont(nullptr, FontSize::ITEM);
        ImGui::TextColored(Palette::TEXT_DIM, "%s", Localization::get(dayPeriod(time.hour)));
        ImGui::PopFont();

        sunCurve(ui, time.hour);
        gap(ui);
        bool running = !time.paused;
        if (toggle(ui, TextKey::TIME_RUNNING, running)) time.paused = !running;
        ImGui::BeginDisabled(time.paused);
        slider(ui, TextKey::TIME_SPEED, time.speed, 1.0f, 3600.0f, "%.0f", TextKey::VALUE_TIMES, {.logarithmic = true});
        ImGui::EndDisabled();
        moonPicker(ui, time.moonAge);
        gap(ui);
        hint(TextKey::TIME_SPEED_HINT);
        hint(TextKey::MOON_HINT);
    }

    void OptionsMenu::drawWorld(const UiContext &ui, SimSettings::World &world, const MenuStatus &status, MenuActions &actions) {
        using Weather = SimSettings::World::Weather;

        // in the order of Weather
        constexpr std::array<TextKey, 4> WEATHERS = {TextKey::WEATHER_CYCLE, TextKey::WEATHER_NATURAL, TextKey::WEATHER_STORM, TextKey::WEATHER_FOG};
        auto weather = static_cast<uint32_t>(world.weather);
        if (choice(ui, TextKey::WEATHER, WEATHERS, weather)) world.weather = static_cast<Weather>(weather);
        valueRow(ui, TextKey::WEATHER_NOW,
                 Localization::format(TextKey::WEATHER_NOW_VALUE, {{"weather", Localization::get(status.weather)}, {"waves", std::format("{:.0f}", status.waveHeight)}}));
        hint(TextKey::WEATHER_HINT);
        gap(ui);

        valueRow(ui, TextKey::SEED, Localization::format(TextKey::SEED_NOW, {{"seed", std::to_string(status.seed)}}));
        ImGui::SetNextItemWidth(320.0f * ui.scale);
        constexpr uint32_t STEP = 1, FAST_STEP = 100;
        if (ImGui::InputScalar("##seed", ImGuiDataType_U32, &world.seed, &STEP, &FAST_STEP)) world.seed = std::min(world.seed, SimSettings::MAX_SEED);
        ImGui::SameLine(0, 28.0f * ui.scale);
        if (textButton(ui, TextKey::SEED_RANDOM)) {
            static std::mt19937 rng{std::random_device{}()};
            world.seed = static_cast<uint32_t>(rng()) % (SimSettings::MAX_SEED + 1);
        }
        if (textButton(ui, TextKey::SEED_REGENERATE, true)) actions.regenerate = true;
        hint(TextKey::SEED_HINT);
        gap(ui);

        valueRow(ui, TextKey::POSITION,
                 Localization::format(TextKey::POSITION_VALUE, {{"x", std::format("{:.2f}", status.positionX / 1000.0)}, {"z", std::format("{:.2f}", status.positionZ / 1000.0)}}));
        if (status.debug) {
            gap(ui);
            heading(ui, TextKey::DEVELOPMENT);
            if (textButton(ui, TextKey::TREE_LINEUP)) actions.treeLineup = true;
            hint(TextKey::TREE_LINEUP_HINT);
        }
    }

    void OptionsMenu::drawTeleport(const UiContext &ui, const MenuStatus &status, MenuActions &actions) {
        constexpr uint32_t COLUMNS = 3;
        constexpr glm::vec3 WATER = {0.36f, 0.60f, 0.70f}, STONE = {0.66f, 0.63f, 0.57f};
        const float column = ImGui::GetContentRegionAvail().x / COLUMNS;
        ImVec2 start = ImGui::GetCursorPos();
        const float line = 46.0f * ui.scale;
        uint32_t count = 0;
        const auto place = [&](const TextKey label, const char *name, const glm::vec3 &color) {
            const ImVec2 at = {start.x + column * static_cast<float>(count % COLUMNS), start.y + line * static_cast<float>(count / COLUMNS)};
            ++count;
            ImGui::SetCursorPos(at);
            const ImVec2 screen = ImGui::GetCursorScreenPos();
            const float radius = 6.0f * ui.scale;
            ImGui::GetWindowDrawList()->AddCircleFilled({screen.x + radius, screen.y + 16.0f * ui.scale}, radius,
                                                        ImGui::GetColorU32(ImVec4(color.r, color.g, color.b, 1.0f)));
            ImGui::SetCursorPos({at.x + 28.0f * ui.scale, at.y});
            if (textButton(ui, label)) actions.teleport = name;
        };
        const auto group = [&](const TextKey title) {
            if (count > 0) gap(ui);
            heading(ui, title);
            start = ImGui::GetCursorPos();
            count = 0;
        };

        // the zones first, then what follows the ground: coasts, banks, mountains
        const auto followsGround = [](const Biome b) {
            return b == Biome::OCEAN || b == Biome::ALPINE || b == Biome::SNOW || b == Biome::EXTREME || climate::is_coast(b) || climate::is_shore(b);
        };
        const auto placeBiomes = [&](const bool ground) {
            for (size_t b = 0; b < BIOME_NAMES.size(); ++b) {
                if (followsGround(static_cast<Biome>(b)) == ground) place(BIOME_TEXTS[b], BIOME_NAMES[b], BIOME_COLORS[b]);
            }
        };
        group(TextKey::TELEPORT_BIOMES);
        placeBiomes(false);
        group(TextKey::TELEPORT_GROUND);
        placeBiomes(true);
        group(TextKey::TELEPORT_CAVES);
        for (size_t b = 0; b < CAVE_BIOME_NAMES.size(); ++b) place(CAVE_BIOME_TEXTS[b], CAVE_BIOME_NAMES[b], CAVE_BIOME_COLORS[b]);
        group(TextKey::TELEPORT_PLACES);
        place(TextKey::PLACE_RIVER, "river", WATER);
        place(TextKey::PLACE_LAKE, "lake", WATER);
        place(TextKey::PLACE_VALLEY, "valley", WATER);
        place(TextKey::PLACE_WATERFALL, "waterfall", WATER);
        place(TextKey::PLACE_VOLCANO, "volcano", BIOME_COLORS[static_cast<size_t>(Biome::VOLCANIC)]);
        place(TextKey::PLACE_CRATER_LAKE, "crater-lake", WATER);
        place(TextKey::PLACE_RUIN, "ruin", STONE);
        place(TextKey::PLACE_CAVE_ENTRANCE, "cave", STONE);
        place(TextKey::PLACE_MINE_ENTRANCE, "mine-entrance", STONE);
        place(TextKey::PLACE_ROCK_WALL, "wall", STONE);
        place(TextKey::PLACE_PEAK, "peak", STONE);
        gap(ui);
        if (status.teleportFailed) {
            ImGui::TextColored(Palette::BAD, "%s", Localization::get(TextKey::TELEPORT_FAILED));
        } else {
            hint(TextKey::TELEPORT_HINT);
        }
    }

    void OptionsMenu::drawGraphics(const UiContext &ui, SimSettings::Graphics &graphics, const MenuStatus &status, MenuActions &actions) {
        heading(ui, TextKey::GRAPHICS_PICTURE);
        drawPicture(ui, graphics);
        gap(ui);
        heading(ui, TextKey::GRAPHICS_LIGHT);
        drawLight(ui, graphics);
        gap(ui);
        heading(ui, TextKey::GRAPHICS_LENS);
        drawLens(ui, graphics);
        gap(ui);
        heading(ui, TextKey::GRAPHICS_PERFORMANCE);
        drawPerformance(ui, graphics, status, actions);
    }

    void OptionsMenu::drawPicture(const UiContext &ui, SimSettings::Graphics &graphics) {
        toggle(ui, TextKey::AUTO_EXPOSURE, graphics.autoExposure);
        hint(TextKey::AUTO_EXPOSURE_HINT);
        slider(ui, TextKey::EXPOSURE_COMPENSATION, graphics.exposureCompensation, -3.0f, 3.0f, "%+.1f", TextKey::VALUE_EV);
        toggle(ui, TextKey::COLOR_GRADING, graphics.colorGrading);
        toggle(ui, TextKey::BLOOM, graphics.bloom);
        ImGui::BeginDisabled(!graphics.bloom);
        slider(ui, TextKey::BLOOM_STRENGTH, graphics.bloomStrength, 0.25f, 3.0f, "%.2f", TextKey::VALUE_PLAIN);
        ImGui::EndDisabled();
        slider(ui, TextKey::DREAM_STRENGTH, graphics.dreamStrength, 0.0f, 2.0f, "%.2f", TextKey::VALUE_PLAIN, {.zeroText = TextKey::VALUE_OFF});
        hint(TextKey::DREAM_HINT);
        slider(ui, TextKey::GLARE_STRENGTH, graphics.glareStrength, 0.0f, 2.0f, "%.2f", TextKey::VALUE_PLAIN, {.zeroText = TextKey::VALUE_OFF});
        toggle(ui, TextKey::LENS_FLARE, graphics.lensFlare);
    }

    void OptionsMenu::drawLight(const UiContext &ui, SimSettings::Graphics &graphics) {
        // in the order of IndirectLighting
        constexpr std::array<TextKey, 2> INDIRECT = {TextKey::INDIRECT_PROBE_GI, TextKey::INDIRECT_SKY};
        toggle(ui, TextKey::HEADLAMP, graphics.headlamp);
        toggle(ui, TextKey::SUN_SHADOWS, graphics.shadows);
        auto indirect = static_cast<uint32_t>(graphics.indirect);
        if (choice(ui, TextKey::INDIRECT_LIGHT, INDIRECT, indirect)) graphics.indirect = static_cast<SimSettings::Graphics::IndirectLighting>(indirect);
        toggle(ui, TextKey::CONTACT_SHADOWS, graphics.rtAo);
        toggle(ui, TextKey::WATER_REFLECTIONS, graphics.waterReflections);
        toggle(ui, TextKey::LIGHT_SHAFTS, graphics.lightShafts);
        ImGui::BeginDisabled(!graphics.lightShafts);
        slider(ui, TextKey::LIGHT_SHAFT_STRENGTH, graphics.lightShaftStrength, 0.25f, 4.0f, "%.2f", TextKey::VALUE_PLAIN);
        ImGui::EndDisabled();
        toggle(ui, TextKey::CLOUDS, graphics.clouds);
    }

    void OptionsMenu::drawLens(const UiContext &ui, SimSettings::Graphics &graphics) {
        slider(ui, TextKey::DEPTH_OF_FIELD, graphics.depthOfField, 0.0f, 2.0f, "%.2f", TextKey::VALUE_APERTURE, {.zeroText = TextKey::VALUE_OFF});
        slider(ui, TextKey::MOTION_BLUR, graphics.motionBlur, 0.0f, 1.0f, "%.2f", TextKey::VALUE_SHUTTER, {.zeroText = TextKey::VALUE_OFF});
        slider(ui, TextKey::VIGNETTE, graphics.vignette, 0.0f, 1.0f, "%.2f", TextKey::VALUE_PLAIN, {.zeroText = TextKey::VALUE_OFF});
        slider(ui, TextKey::FILM_GRAIN, graphics.filmGrain, 0.0f, 1.0f, "%.2f", TextKey::VALUE_PLAIN, {.zeroText = TextKey::VALUE_OFF});
    }

    void OptionsMenu::drawPerformance(const UiContext &ui, SimSettings::Graphics &graphics, const MenuStatus &status,
                                      MenuActions &actions) {
        using Upscaler = SimSettings::Graphics::Upscaler;

        // in the order of Upscaler and DlssUpscaler::Quality
        constexpr std::array<TextKey, 2> UPSCALERS = {TextKey::UPSCALER_TAAU, TextKey::UPSCALER_DLSS};
        constexpr std::array<TextKey, 3> MODES = {TextKey::DLSS_QUALITY, TextKey::DLSS_BALANCED, TextKey::DLSS_PERFORMANCE};
        const auto applyDlssScale = [&graphics] {
            graphics.renderScale = DlssUpscaler::renderScaleOf(static_cast<DlssUpscaler::Quality>(graphics.dlssQuality));
        };
        auto upscaler = static_cast<uint32_t>(graphics.upscaler);
        const std::span<const TextKey> available(UPSCALERS.data(), status.dlssAvailable ? 2 : 1);
        if (choice(ui, TextKey::UPSCALER, available, upscaler)) {
            graphics.upscaler = static_cast<Upscaler>(upscaler);
            if (graphics.upscaler == Upscaler::DLSS) applyDlssScale();
            actions.renderScaleChanged = true;
        }
        if (!status.dlssAvailable) hint(status.dlssStatus);
        if (graphics.upscaler == Upscaler::DLSS) {
            if (choice(ui, TextKey::DLSS_MODE, MODES, graphics.dlssQuality)) {
                applyDlssScale();
                actions.renderScaleChanged = true;
            }
        } else {
            float percent = std::round(graphics.renderScale * 100.0f);
            if (slider(ui, TextKey::RENDER_SCALE, percent, 50.0f, 100.0f, "%.0f", TextKey::VALUE_PERCENT)) graphics.renderScale = std::round(percent) / 100.0f;

            // the images are created anew only on release
            if (ImGui::IsItemDeactivatedAfterEdit()) actions.renderScaleChanged = true;
        }
        valueRow(ui, TextKey::INTERNAL_RESOLUTION,
                 std::format("{} × {}  →  {} × {}", status.internalExtent.width, status.internalExtent.height, status.outputExtent.width,
                             status.outputExtent.height));
        toggle(ui, TextKey::ANTI_ALIASING, graphics.taa);
        slider(ui, TextKey::VIEW_DISTANCE, graphics.viewDistance, 3000.0f, 60000.0f, "%.0f", TextKey::VALUE_METRES, {.logarithmic = true});
        slider(ui, TextKey::DETAIL_DISTANCE, graphics.detailDistance, 500.0f, 15000.0f, "%.0f", TextKey::VALUE_METRES, {.logarithmic = true});
        toggle(ui, TextKey::FAR_TREES, graphics.farTrees);
        toggle(ui, TextKey::PARTICLES, graphics.particles);
        toggle(ui, TextKey::ANIMALS, graphics.animals);
        toggle(ui, TextKey::LIGHTNING, graphics.lightning);
    }

    void OptionsMenu::drawControls(const UiContext &ui, SimSettings::Controls &controls, SimSettings::Sound &sound, const MenuStatus &status) {
        slider(ui, TextKey::SOUND_VOLUME, sound.volume, 0.0f, 1.0f, "%.2f", TextKey::VALUE_PLAIN, {.zeroText = TextKey::VALUE_OFF});
        gap(ui);
        slider(ui, TextKey::MOUSE_SENSITIVITY, controls.mouseSensitivity, 0.2f, 3.0f, "%.2f", TextKey::VALUE_PLAIN);
        slider(ui, TextKey::MOVE_SPEED, controls.moveSpeed, 5.0f, 2000.0f, "%.0f", TextKey::VALUE_METRES_PER_SECOND, {.logarithmic = true});
        if (status.debug) toggle(ui, TextKey::WALK, controls.walk);
        slider(ui, TextKey::CAMERA_SWAY, controls.cameraSway, 0.0f, 2.0f, "%.2f", TextKey::VALUE_PLAIN, {.zeroText = TextKey::VALUE_OFF});
        gap(ui);
        heading(ui, TextKey::BINDINGS);
        struct Binding {
            TextKey action;
            TextKey keys;
        };
        constexpr std::array<Binding, 11> BINDINGS = {{{TextKey::ACTION_MOVE, TextKey::KEYS_MOVE},
                                                       {TextKey::ACTION_LOOK, TextKey::KEYS_LOOK},
                                                       {TextKey::ACTION_JUMP, TextKey::KEYS_JUMP},
                                                       {TextKey::ACTION_FLY, TextKey::KEYS_FLY},
                                                       {TextKey::ACTION_SNEAK, TextKey::KEYS_SNEAK},
                                                       {TextKey::ACTION_RUN, TextKey::KEYS_RUN},
                                                       {TextKey::ACTION_HEADLAMP, TextKey::KEYS_HEADLAMP},
                                                       {TextKey::ACTION_MAP, TextKey::KEYS_MAP},
                                                       {TextKey::ACTION_SETTINGS, TextKey::KEYS_SETTINGS},
                                                       {TextKey::ACTION_DEBUG, TextKey::KEYS_DEBUG},
                                                       {TextKey::ACTION_TYPE_NUMBER, TextKey::KEYS_TYPE_NUMBER}}};
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 2.0f * ui.scale));
        for (const auto &[action, keys]: BINDINGS) valueRow(ui, action, Localization::get(keys));
        ImGui::PopStyleVar();
    }

    void drawDebugOverlay(const UiContext &ui, const DebugOverlayData &d) {
        const float margin = 20.0f * ui.scale;
        const ImVec4 &shade = ui.theme.shade;
        ImGui::SetNextWindowPos({ImGui::GetIO().DisplaySize.x - margin, margin}, ImGuiCond_Always, {1, 0});
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(shade.x * 0.5f, shade.y * 0.5f, shade.z * 0.5f, 0.65f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * ui.scale, 12.0f * ui.scale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * ui.scale, 3.0f * ui.scale));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 3.0f * ui.scale);
        ImGui::Begin("##debug", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoNav);
        ImGui::PushFont(nullptr, FontSize::SMALL);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TEXT_DIM);
        ImGui::Text("%s", d.deviceName.c_str());
        ImGui::PopStyleColor();
        const auto line = [](const TextKey key, const std::initializer_list<Localization::Argument> arguments) {
            ImGui::TextUnformatted(Localization::format(key, arguments).c_str());
        };
        line(TextKey::DEBUG_GPU, {{"time", std::format("{:.2f}", d.gpuTotalMs)}, {"rate", std::format("{:.0f}", d.gpuTotalMs > 0 ? 1000.0 / d.gpuTotalMs : 0.0)}});
        for (const auto &[name, ms]: d.stages) {
            line(TextKey::DEBUG_STAGE, {{"name", std::format("     {:<22}", Localization::get(name))}, {"time", std::format("{:6.2f}", ms)}});
        }
        line(TextKey::DEBUG_CPU, {{"time", std::format("{:.1f}", d.cpuFrameMs)}});
        line(TextKey::DEBUG_CHUNKS, {{"levels", std::to_string(d.levels)},
                                     {"resident", std::to_string(d.resident)},
                                     {"meshed", std::to_string(d.meshed)},
                                     {"visible", std::to_string(d.visible)},
                                     {"queued", std::to_string(d.queued)}});
        line(TextKey::DEBUG_TERRAIN, {{"triangles", std::to_string(d.triangles)},
                                      {"pool", std::format("{:.0f}", d.poolUsedPercent)},
                                      {"chunks", std::to_string(d.lastBatchChunks)},
                                      {"time", std::format("{:.0f}", d.lastBatchMs)}});
        line(TextKey::DEBUG_VALIDATION, {});
        ImGui::SameLine();
        ImGui::TextColored(d.validationPassed ? Palette::OK : Palette::BAD, "%s",
                           Localization::get(d.validationPassed ? TextKey::DEBUG_VALIDATION_PASSED : TextKey::DEBUG_VALIDATION_FAILED));
        ImGui::SameLine();
        line(TextKey::DEBUG_VALIDATION_DIFFERENCE, {{"difference", std::format("{:.1e}", d.maxAbsDiff)}});
        line(TextKey::DEBUG_VRAM, {{"used", std::format("{:.0f}", d.vramUsedMiB)}, {"budget", std::format("{:.0f}", d.vramBudgetMiB)}});
        line(TextKey::DEBUG_POSITION, {{"x", std::format("{:.0f}", d.cameraX)},
                                       {"y", std::format("{:.0f}", d.cameraY)},
                                       {"z", std::format("{:.0f}", d.cameraZ)},
                                       {"speed", std::format("{:.0f}", d.cameraSpeed)},
                                       {"clock", clockText(static_cast<uint32_t>(d.hour * 60.0f))}});
        ImGui::PopFont();
        ImGui::End();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor();
    }
} // namespace merutilm::biome::ui
