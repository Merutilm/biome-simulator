//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "OptionsMenu.hpp"
#include "../render/DlssUpscaler.hpp"
#include "../terrain/CaveBiome.hpp"
#include "../terrain/Climate.hpp"
#include "UiWidgets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <random>

namespace merutilm::biome::ui {

    namespace {
        // width of the text and distance from the left end of the window, at 1080 lines
        constexpr float CONTENT_WIDTH = 512.0f;
        constexpr float MARGIN = 88.0f;

        void formatClock(const float hour, char *buffer, const size_t size) {
            const int totalMinutes = static_cast<int>(std::floor(hour * 60.0f + 0.5f)) % (24 * 60);
            std::snprintf(buffer, size, "%02d:%02d", totalMinutes / 60, totalMinutes % 60);
        }

        const char *dayPeriod(const float hour) {
            struct Period {
                float end;
                const char *name;
            };
            constexpr std::array<Period, 7> PERIODS = {{{5.0f, "깊은 밤"},
                                                        {7.0f, "해뜰녘"},
                                                        {11.0f, "아침"},
                                                        {15.0f, "한낮"},
                                                        {17.0f, "늦은 오후"},
                                                        {19.0f, "해질녘"},
                                                        {24.0f, "밤"}}};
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
        constexpr std::array<const char *, 5> TABS = {"시간", "월드", "그래픽", "조작·소리", "이동"};
        if (tab == Tab::TELEPORT && !status.debug) tab = Tab::TIME;
        int selected = static_cast<int>(tab);
        if (choice(ui, nullptr, std::span(TABS).first(TABS.size() - (status.debug ? 0 : 1)), selected)) tab = static_cast<Tab>(selected);
        ImGui::Dummy({0, 20.0f * ui.scale});

        // the scroll bar stands beside the content, which keeps its width
        const float footer = 64.0f * ui.scale;
        ImGui::SetNextWindowContentSize({width, 0});
        ImGui::BeginChild("##content", {width + 40.0f * ui.scale, ImGui::GetContentRegionAvail().y - footer});
        switch (tab) {
            case Tab::TIME: drawTime(ui, settings.time); break;
            case Tab::WORLD: drawWorld(ui, settings.world, status, actions); break;
            case Tab::GRAPHICS: drawGraphics(ui, settings.graphics, status, actions); break;
            case Tab::CONTROLS: drawControls(ui, settings.controls, settings.sound, status); break;
            case Tab::TELEPORT: drawTeleport(ui, status, actions); break;
        }
        ImGui::EndChild();

        ImGui::SetCursorPosY(ImGui::GetWindowHeight() - 72.0f * ui.scale - 32.0f * ui.scale);
        if (textButton(ui, "이어서 하기", true)) actions.resume = true;
        ImGui::SameLine(0, 40.0f * ui.scale);
        if (textButton(ui, "종료")) actions.quit = true;
        ImGui::End();
        ImGui::PopStyleVar(2);
        return actions;
    }

    void OptionsMenu::drawTime(const UiContext &ui, SimSettings::Time &time) {
        char clock[16];
        formatClock(time.hour, clock, sizeof(clock));
        ImGui::PushFont(nullptr, FontSize::CLOCK);
        ImGui::TextUnformatted(clock);
        ImGui::PopFont();
        ImGui::PushFont(nullptr, FontSize::ITEM);
        ImGui::TextColored(Palette::TEXT_DIM, "%s", dayPeriod(time.hour));
        ImGui::PopFont();

        sunCurve(ui, time.hour);
        gap(ui);
        bool running = !time.paused;
        if (toggle(ui, "시간 흐름", running)) time.paused = !running;
        ImGui::BeginDisabled(time.paused);
        slider(ui, "배속", time.speed, 1.0f, 3600.0f, "× %.0f", {.logarithmic = true});
        ImGui::EndDisabled();
        moonPicker(ui, time.moonAge);
        gap(ui);
        hint("배속은 현실 1초당 흐르는 시뮬레이션 시간입니다. × 3600이면 1초에 1시간이 지납니다.");
        hint("삭에는 달이 보이지 않고 달빛도 없습니다. 상현달은 자정 무렵에 지고 하현달은 자정 무렵에 뜹니다.");
    }

    void OptionsMenu::drawWorld(const UiContext &ui, SimSettings::World &world, const MenuStatus &status, MenuActions &actions) {
        using Weather = SimSettings::World::Weather;

        // in the order of Weather
        constexpr std::array<const char *, 4> WEATHERS = {"지역마다 변함", "소나기만", "폭풍", "계곡 안개"};
        int weather = static_cast<int>(world.weather);
        if (choice(ui, "날씨", WEATHERS, weather)) world.weather = static_cast<Weather>(weather);
        char text[96];
        std::snprintf(text, sizeof text, "%s, 파고 %.0f m", status.weather, status.waveHeight);
        valueRow(ui, "지금", text);
        hint("계속 변함: 10분마다 흐림, 비, 폭풍 가운데 하나가 찾아왔다가 갭니다. 추운 곳에서는 눈이 옵니다.");
        gap(ui);

        std::snprintf(text, sizeof text, "지금 %u", status.seed);
        valueRow(ui, "시드", text);
        ImGui::SetNextItemWidth(320.0f * ui.scale);
        if (ImGui::InputInt("##seed", &world.seed, 1, 100)) world.seed = std::clamp(world.seed, 0, SimSettings::MAX_SEED);
        ImGui::SameLine(0, 28.0f * ui.scale);
        if (textButton(ui, "무작위")) {
            static std::mt19937 rng{std::random_device{}()};
            world.seed = static_cast<int>(rng() % (SimSettings::MAX_SEED + 1u));
        }
        if (textButton(ui, "이 시드로 새 월드 만들기", true)) actions.regenerate = true;
        hint("해안과 산이 보이는 곳에서 다시 시작합니다. 만드는 동안 로딩 화면이 나옵니다.");
        gap(ui);

        std::snprintf(text, sizeof text, "x %.2f km, z %.2f km", status.positionX / 1000.0, status.positionZ / 1000.0);
        valueRow(ui, "현재 위치", text);
        if (status.debug) {
            gap(ui);
            heading(ui, "개발");
            if (textButton(ui, "나무 라인업")) actions.treeLineup = true;
            hint("근처 평지에 수종 6종 × 변형 4개를 한 줄씩 세우고 카메라를 앞으로 옮깁니다.");
        }
    }

    void OptionsMenu::drawTeleport(const UiContext &ui, const MenuStatus &status, MenuActions &actions) {
        constexpr int COLUMNS = 3;
        constexpr glm::vec3 WATER = {0.36f, 0.60f, 0.70f}, STONE = {0.66f, 0.63f, 0.57f};
        const float column = ImGui::GetContentRegionAvail().x / COLUMNS;
        ImVec2 start = ImGui::GetCursorPos();
        const float line = 46.0f * ui.scale;
        int count = 0;
        const auto place = [&](const char *label, const char *name, const glm::vec3 &color) {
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
        const auto group = [&](const char *title) {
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
                if (followsGround(static_cast<Biome>(b)) == ground) place(BIOME_NAMES_KO[b], BIOME_NAMES[b], BIOME_COLORS[b]);
            }
        };
        group("바이옴");
        placeBiomes(false);
        group("바다, 물가, 산");
        placeBiomes(true);
        group("동굴");
        for (size_t b = 0; b < CAVE_BIOME_NAMES.size(); ++b) place(CAVE_BIOME_NAMES_KO[b], CAVE_BIOME_NAMES[b], CAVE_BIOME_COLORS[b]);
        group("장소");
        place("강", "river", WATER);
        place("호수", "lake", WATER);
        place("계곡", "valley", WATER);
        place("폭포", "waterfall", WATER);
        place("활화산", "volcano", BIOME_COLORS[static_cast<size_t>(Biome::VOLCANIC)]);
        place("분화구 호수", "crater-lake", WATER);
        place("유적", "ruin", STONE);
        place("동굴 입구", "cave", STONE);
        place("암벽", "wall", STONE);
        place("최고봉", "peak", STONE);
        gap(ui);
        if (status.teleportFailed) {
            ImGui::TextColored(Palette::BAD, "%s", "이 시드에서는 가까운 곳에 없습니다.");
        } else {
            hint("현재 위치에서 가장 가까운 곳으로 이동합니다. 극한 고도(8 km 이상)와 최고봉은 1,000 km 넘게 떨어져 있을 수 있습니다.");
        }
    }

    void OptionsMenu::drawGraphics(const UiContext &ui, SimSettings::Graphics &graphics, const MenuStatus &status, MenuActions &actions) {
        heading(ui, "화면");
        drawPicture(ui, graphics);
        gap(ui);
        heading(ui, "빛");
        drawLight(ui, graphics);
        gap(ui);
        heading(ui, "카메라");
        drawLens(ui, graphics);
        gap(ui);
        heading(ui, "성능");
        drawPerformance(ui, graphics, status, actions);
    }

    void OptionsMenu::drawPicture(const UiContext &ui, SimSettings::Graphics &graphics) {
        toggle(ui, "자동 노출", graphics.autoExposure);
        hint("눈의 동공처럼 밝은 곳에는 빠르게, 어두운 곳에는 천천히 적응합니다.");
        slider(ui, "노출 보정", graphics.exposureCompensation, -3.0f, 3.0f, "%+.1f EV");
        toggle(ui, "시네마틱 색 보정", graphics.colorGrading);
        toggle(ui, "블룸 (번짐)", graphics.bloom);
        ImGui::BeginDisabled(!graphics.bloom);
        slider(ui, "블룸 세기", graphics.bloomStrength, 0.25f, 3.0f, "%.2f");
        ImGui::EndDisabled();
        slider(ui, "몽환적인 빛", graphics.dreamStrength, 0.0f, 2.0f, "%.2f", {.zeroText = "끔"});
        hint("해가 낮을 때와 안개 속에서 강해지고 한낮에는 약해집니다.");
        slider(ui, "태양 눈부심", graphics.glareStrength, 0.0f, 2.0f, "%.2f", {.zeroText = "끔"});
        toggle(ui, "렌즈 플레어", graphics.lensFlare);
    }

    void OptionsMenu::drawLight(const UiContext &ui, SimSettings::Graphics &graphics) {
        // in the order of IndirectLighting
        constexpr std::array<const char *, 2> INDIRECT = {"프로브 GI (레이 트레이싱)", "하늘빛만"};
        toggle(ui, "머리등 (L)", graphics.headlamp);
        toggle(ui, "태양 그림자 (레이 트레이싱)", graphics.shadows);
        int indirect = static_cast<int>(graphics.indirect);
        if (choice(ui, "간접광", INDIRECT, indirect)) graphics.indirect = static_cast<IndirectLighting>(indirect);
        toggle(ui, "접촉 그림자 (AO)", graphics.rtAo);
        toggle(ui, "수면 반사 (레이 트레이싱)", graphics.waterReflections);
        toggle(ui, "빛줄기", graphics.lightShafts);
        ImGui::BeginDisabled(!graphics.lightShafts);
        slider(ui, "빛줄기 세기", graphics.lightShaftStrength, 0.25f, 4.0f, "%.2f");
        ImGui::EndDisabled();
        toggle(ui, "구름과 구름 그림자", graphics.clouds);
    }

    void OptionsMenu::drawLens(const UiContext &ui, SimSettings::Graphics &graphics) {
        slider(ui, "피사계 심도", graphics.depthOfField, 0.0f, 2.0f, "조리개 %.2f", {.zeroText = "끔"});
        slider(ui, "모션 블러", graphics.motionBlur, 0.0f, 1.0f, "셔터 %.2f", {.zeroText = "끔"});
        slider(ui, "비네팅", graphics.vignette, 0.0f, 1.0f, "%.2f", {.zeroText = "끔"});
        slider(ui, "필름 그레인", graphics.filmGrain, 0.0f, 1.0f, "%.2f", {.zeroText = "끔"});
    }

    void OptionsMenu::drawPerformance(const UiContext &ui, SimSettings::Graphics &graphics, const MenuStatus &status,
                                      MenuActions &actions) {
        using Upscaler = SimSettings::Graphics::Upscaler;

        // in the order of Upscaler and DlssUpscaler::Quality
        constexpr std::array<const char *, 2> UPSCALERS = {"TAAU (내장)", "DLSS"};
        constexpr std::array<const char *, 3> MODES = {"품질", "균형", "성능"};
        const auto applyDlssScale = [&graphics] {
            graphics.renderScale = DlssUpscaler::renderScaleOf(static_cast<DlssUpscaler::Quality>(graphics.dlssQuality));
        };
        int upscaler = static_cast<int>(graphics.upscaler);
        const std::span<const char *const> available(UPSCALERS.data(), status.dlssAvailable ? 2 : 1);
        if (choice(ui, "업스케일러", available, upscaler)) {
            graphics.upscaler = static_cast<Upscaler>(upscaler);
            if (graphics.upscaler == Upscaler::DLSS) applyDlssScale();
            actions.renderScaleChanged = true;
        }
        if (!status.dlssAvailable) hint(status.dlssStatus);
        if (graphics.upscaler == Upscaler::DLSS) {
            if (choice(ui, "DLSS 모드", MODES, graphics.dlssQuality)) {
                applyDlssScale();
                actions.renderScaleChanged = true;
            }
        } else {
            float percent = std::round(graphics.renderScale * 100.0f);
            if (slider(ui, "해상도 배율", percent, 50.0f, 100.0f, "%.0f %%")) graphics.renderScale = std::round(percent) / 100.0f;

            // the images are created anew only on release
            if (ImGui::IsItemDeactivatedAfterEdit()) actions.renderScaleChanged = true;
        }
        char text[64];
        std::snprintf(text, sizeof text, "%u × %u  →  %u × %u", status.internalExtent.width, status.internalExtent.height,
                      status.outputExtent.width, status.outputExtent.height);
        valueRow(ui, "내부 해상도", text);
        toggle(ui, "안티앨리어싱 (TAA)", graphics.taa);
        slider(ui, "시야 거리 (맑으면 1.5배)", graphics.viewDistance, 3000.0f, 60000.0f, "%.0f m", {.logarithmic = true});
        slider(ui, "정밀 지형 거리", graphics.detailDistance, 500.0f, 15000.0f, "%.0f m", {.logarithmic = true});
        toggle(ui, "먼 나무 (5.4 km까지)", graphics.farTrees);
        toggle(ui, "떠다니는 먼지, 꽃가루, 낙엽", graphics.particles);
        toggle(ui, "동물 (포유류, 새, 물고기)", graphics.animals);
        toggle(ui, "폭풍의 번개", graphics.lightning);
    }

    void OptionsMenu::drawControls(const UiContext &ui, SimSettings::Controls &controls, SimSettings::Sound &sound, const MenuStatus &status) {
        slider(ui, "소리 크기", sound.volume, 0.0f, 1.0f, "%.2f", {.zeroText = "끔"});
        gap(ui);
        slider(ui, "마우스 감도", controls.mouseSensitivity, 0.2f, 3.0f, "%.2f");
        slider(ui, "이동 속도 (디버그)", controls.moveSpeed, 5.0f, 2000.0f, "%.0f m/s", {.logarithmic = true});
        if (status.debug) toggle(ui, "지면 걷기", controls.walk);
        slider(ui, "걸을 때 카메라 흔들림", controls.cameraSway, 0.0f, 2.0f, "%.2f", {.zeroText = "끔"});
        gap(ui);
        heading(ui, "키 안내");
        struct Binding {
            const char *action;
            const char *keys;
        };
        constexpr std::array<Binding, 11> BINDINGS = {{{"이동", "W  A  S  D"},
                                                       {"시점 회전", "마우스, 방향키"},
                                                       {"점프, 상승 (비행)", "Space"},
                                                       {"비행 전환 (디버그)", "Space 두 번, F"},
                                                       {"천천히 걷기, 하강 (비행)", "Ctrl"},
                                                       {"달리기 (1.5배)", "Shift"},
                                                       {"머리등", "L"},
                                                       {"지도 (구름 표시: C)", "M"},
                                                       {"설정", "Esc"},
                                                       {"디버그 정보, 비행, 순간이동", "F3"},
                                                       {"슬라이더에 숫자 입력", "Ctrl + 클릭"}}};
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 2.0f * ui.scale));
        for (const auto &[action, keys]: BINDINGS) valueRow(ui, action, keys);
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
        ImGui::Text("GPU  합계 %.2f ms (%.0f fps 한도)", d.gpuTotalMs, d.gpuTotalMs > 0 ? 1000.0 / d.gpuTotalMs : 0.0);
        for (const auto &[name, ms]: d.stages) {
            ImGui::Text("     %-22s %6.2f ms", name, ms);
        }
        ImGui::Text("CPU  frame %.1f ms", d.cpuFrameMs);
        ImGui::Text("청크  LOD %u단계 · 상주 %u (메시 %u) · 표시 %u · 대기 %u", d.levels, d.resident, d.meshed, d.visible,
                    d.queued);
        ImGui::Text("지형  삼각형 %llu · 풀 %.0f%% · 마지막 배치 %u개 %.0f ms",
                    static_cast<unsigned long long>(d.triangles), d.poolUsedPercent, d.lastBatchChunks, d.lastBatchMs);
        ImGui::Text("검증  ");
        ImGui::SameLine(0, 0);
        ImGui::TextColored(d.validationPassed ? Palette::OK : Palette::BAD, "%s",
                           d.validationPassed ? "통과" : "실패");
        ImGui::SameLine(0, 0);
        ImGui::Text("  ·  max |Δd| %.1e", d.maxAbsDiff);
        ImGui::Text("VRAM  %.0f / %.0f MiB", d.vramUsedMiB, d.vramBudgetMiB);
        ImGui::Text("위치  %.0f, %.0f, %.0f  ·  %.0f m/s  ·  %02d:%02d", d.cameraX, d.cameraY, d.cameraZ, d.cameraSpeed,
                    static_cast<int>(d.hour) % 24, static_cast<int>(std::fmod(d.hour, 1.0f) * 60.0f));
        ImGui::PopFont();
        ImGui::End();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor();
    }
} // namespace merutilm::biome::ui
