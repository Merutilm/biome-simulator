//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
//

#include "OptionsMenu.hpp"
#include "../render/DlssUpscaler.hpp"
#include "../terrain/Climate.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

namespace merutilm::biome::ui {

    namespace {
        constexpr float LABEL_COLUMN = 230.0f;

        /** Left label + right-aligned full-width widget on the same row. */
        void rowLabel(const char *label, const float uiScale) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(label);
            ImGui::SameLine(LABEL_COLUMN * uiScale);
            ImGui::SetNextItemWidth(-FLT_MIN);
        }

        void sectionTitle(const char *title, const UiFonts *fonts = nullptr) {
            (void) fonts;
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::TEXT_DIM);
            ImGui::PushFont(nullptr, FontSize::SECTION);
            ImGui::TextUnformatted(title);
            ImGui::PopFont();
            ImGui::PopStyleColor();
        }

        void hint(const char *text) {
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::TEXT_DIM);
            ImGui::PushFont(nullptr, FontSize::SMALL);
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(text);
            ImGui::PopTextWrapPos();
            ImGui::PopFont();
            ImGui::PopStyleColor();
        }

        bool accentButton(const char *label, const ImVec2 size) {
            ImGui::PushStyleColor(ImGuiCol_Button, Palette::ACCENT);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.46f, 0.66f, 1.0f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.30f, 0.50f, 0.92f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
            const bool clicked = ImGui::Button(label, size);
            ImGui::PopStyleColor(4);
            return clicked;
        }

        bool navItem(const char *label, const bool selected, const float uiScale) {
            ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.0f, 0.5f));
            if (selected) ImGui::PushStyleColor(ImGuiCol_Text, Palette::ACCENT);
            const bool clicked = ImGui::Selectable(label, selected, 0, ImVec2(0, 44.0f * uiScale));
            if (selected) ImGui::PopStyleColor();
            ImGui::PopStyleVar();
            return clicked;
        }

        void formatClock(const float hour, char *buffer, const size_t size) {
            const int totalMinutes = static_cast<int>(std::floor(hour * 60.0f + 0.5f)) % (24 * 60);
            std::snprintf(buffer, size, "%02d:%02d", totalMinutes / 60, totalMinutes % 60);
        }
    } // namespace

    MenuActions OptionsMenu::draw(SimSettings &settings, const UiFonts &fonts, const MenuStatus &status,
                                  const float uiScale) {
        MenuActions actions;
        const ImGuiViewport *viewport = ImGui::GetMainViewport();
        ImGui::GetBackgroundDrawList()->AddRectFilled(viewport->Pos,
                                                      ImVec2(viewport->Pos.x + viewport->Size.x,
                                                             viewport->Pos.y + viewport->Size.y),
                                                      IM_COL32(4, 6, 10, 150));

        const ImVec2 size = {1000.0f * uiScale, 660.0f * uiScale};
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
        ImGui::Begin("##options", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoSavedSettings);

        // header
        ImGui::PushFont(fonts.semiBold, FontSize::TITLE);
        ImGui::TextUnformatted("설정");
        ImGui::PopFont();
        ImGui::SameLine();
        {
            const char *close = "Esc 로 닫기";
            ImGui::PushFont(nullptr, FontSize::SMALL);
            const float w = ImGui::CalcTextSize(close).x;
            ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - w);
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::TEXT_DIM);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(close);
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        const float footerHeight = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y * 3;
        const float bodyHeight = ImGui::GetContentRegionAvail().y - footerHeight;

        // navigation
        ImGui::BeginChild("##nav", ImVec2(200.0f * uiScale, bodyHeight));
        ImGui::PushFont(fonts.semiBold, 0.0f);
        if (navItem("시간", tab == Tab::TIME, uiScale)) tab = Tab::TIME;
        if (navItem("월드", tab == Tab::WORLD, uiScale)) tab = Tab::WORLD;
        if (navItem("이동", tab == Tab::TELEPORT, uiScale)) tab = Tab::TELEPORT;
        if (navItem("그래픽", tab == Tab::GRAPHICS, uiScale)) tab = Tab::GRAPHICS;
        if (navItem("조작", tab == Tab::CONTROLS, uiScale)) tab = Tab::CONTROLS;
        ImGui::PopFont();
        ImGui::EndChild();

        ImGui::SameLine(0, 28.0f * uiScale);
        ImGui::BeginChild("##content", ImVec2(0, bodyHeight));
        switch (tab) {
            case Tab::TIME: drawTime(settings.time, uiScale); break;
            case Tab::WORLD: drawWorld(settings.world, status, actions, uiScale); break;
            case Tab::TELEPORT: drawTeleport(status, actions, uiScale); break;
            case Tab::GRAPHICS: drawGraphics(settings.graphics, status, actions, uiScale); break;
            case Tab::CONTROLS: drawControls(settings.controls, uiScale); break;
        }
        ImGui::EndChild();

        // footer
        ImGui::Separator();
        ImGui::Spacing();
        const ImVec2 buttonSize = {150.0f * uiScale, 0};
        ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - buttonSize.x * 2 - ImGui::GetStyle().ItemSpacing.x);
        if (ImGui::Button("종료", buttonSize)) actions.quit = true;
        ImGui::SameLine();
        if (accentButton("재개", buttonSize)) actions.resume = true;

        ImGui::End();
        return actions;
    }

    void OptionsMenu::drawTime(SimSettings::Time &time, const float uiScale) const {
        char clock[16];
        formatClock(time.hour, clock, sizeof(clock));
        rowLabel("시각", uiScale);
        ImGui::SliderFloat("##hour", &time.hour, 0.0f, 24.0f, clock, ImGuiSliderFlags_AlwaysClamp);
        if (time.hour >= 24.0f) time.hour = 0.0f;

        rowLabel("시간 흐름", uiScale);
        bool running = !time.paused;
        if (ImGui::Checkbox("##running", &running)) time.paused = !running;

        rowLabel("배속", uiScale);
        ImGui::BeginDisabled(time.paused);
        ImGui::SliderFloat("##speed", &time.speed, 1.0f, 3600.0f, "x %.0f",
                           ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();

        ImGui::Spacing();
        rowLabel("빠른 설정", uiScale);
        const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 3) / 4.0f;
        struct Preset { const char *label; float hour; };
        constexpr Preset PRESETS[] = {{"일출", 6.0f}, {"정오", 12.0f}, {"일몰", 18.4f}, {"밤", 23.0f}};
        for (int i = 0; i < 4; ++i) {
            if (i > 0) ImGui::SameLine();
            if (ImGui::Button(PRESETS[i].label, ImVec2(w, 0))) time.hour = PRESETS[i].hour;
        }
        ImGui::Spacing();
        rowLabel("달의 위상", uiScale);
        ImGui::SliderFloat("##moonAge", &time.moonAge, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        rowLabel("", uiScale);
        struct Phase { const char *label; float age; };
        constexpr Phase PHASES[] = {{"삭", 0.0f}, {"상현", 0.25f}, {"보름", 0.5f}, {"하현", 0.75f}};
        for (int i = 0; i < 4; ++i) {
            if (i > 0) ImGui::SameLine();
            if (ImGui::Button(PHASES[i].label, ImVec2(w, 0))) time.moonAge = PHASES[i].age;
        }
        ImGui::Spacing();
        hint("삭에는 달이 보이지 않고 달빛도 없습니다. 상현달은 자정 무렵에 지고 하현달은 자정 무렵에 뜹니다.");
        hint("배속은 현실 1초당 흐르는 시뮬레이션 시간입니다. x 3600이면 1초에 1시간이 지납니다.");
    }

    void OptionsMenu::drawWorld(SimSettings::World &world, const MenuStatus &status, MenuActions &actions,
                                const float uiScale) const {
        rowLabel("날씨", uiScale);
        {
            using Weather = SimSettings::World::Weather;
            int w = static_cast<int>(world.weather);
            ImGui::RadioButton("자연 (기후 따라)", &w, static_cast<int>(Weather::NATURAL));
            ImGui::SameLine();
            ImGui::RadioButton("폭풍 (비·눈)", &w, static_cast<int>(Weather::STORM));
            ImGui::SameLine();
            ImGui::RadioButton("계곡 안개", &w, static_cast<int>(Weather::FOG));
            world.weather = static_cast<Weather>(w);
        }
        rowLabel("시드", uiScale);
        const float randomWidth = 120.0f * uiScale;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - randomWidth - ImGui::GetStyle().ItemSpacing.x);
        if (ImGui::InputInt("##seed", &world.seed, 1, 100)) {
            world.seed = std::clamp(world.seed, 0, SimSettings::MAX_SEED);
        }
        ImGui::SameLine();
        if (ImGui::Button("무작위", ImVec2(randomWidth, 0))) {
            static std::mt19937 rng{std::random_device{}()};
            world.seed = static_cast<int>(rng() % (SimSettings::MAX_SEED + 1u));
        }

        rowLabel("현재 위치", uiScale);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TEXT_DIM);
        ImGui::Text("시드 %u  ·  x %.2f km, z %.2f km", status.seed, status.positionX / 1000.0, status.positionZ / 1000.0);
        ImGui::PopStyleColor();

        rowLabel("지형", uiScale);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TEXT_DIM);
        ImGui::Text("삼각형 %llu개  ·  CPU/GPU 검증 ", static_cast<unsigned long long>(status.triangles));
        ImGui::PopStyleColor();
        ImGui::SameLine(0, 0);
        ImGui::TextColored(status.validationPassed ? Palette::OK : Palette::BAD, "%s",
                           status.validationPassed ? "통과" : "실패");

        ImGui::Spacing();
        ImGui::SetCursorPosX(LABEL_COLUMN * uiScale);
        if (accentButton("재생성", ImVec2(180.0f * uiScale, 0))) actions.regenerate = true;
        ImGui::Spacing();
        hint("새 시드로 세계를 다시 만들고, 해안과 산이 보이는 지면 위치로 이동합니다. 주변 청크가 다시 생성되는 동안 "
             "잠시 끊길 수 있습니다.");

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        rowLabel("수종 미리보기", uiScale);
        if (ImGui::Button("나무 라인업", ImVec2(180.0f * uiScale, 0))) actions.treeLineup = true;
        ImGui::SetCursorPosX(LABEL_COLUMN * uiScale);
        ImGui::BeginGroup();
        hint("근처 평지에 수종 6종 × 변형 4개를 한 줄씩 세우고 카메라를 앞으로 옮깁니다. 바이옴에 따른 배치는 다음 단계입니다.");
        ImGui::EndGroup();
    }

    void OptionsMenu::drawTeleport(const MenuStatus &status, MenuActions &actions, const float uiScale) {
        constexpr int COLUMNS = 4;
        sectionTitle("바이옴");
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const ImVec2 size = {(ImGui::GetContentRegionAvail().x - spacing * (COLUMNS - 1)) / COLUMNS, 52.0f * uiScale};
        int count = 0;
        const auto place = [&](const char *label, const char *name) {
            if (count++ % COLUMNS != 0) ImGui::SameLine();
            if (ImGui::Button(label, size)) actions.teleport = name;
        };
        for (size_t b = 0; b < BIOME_NAMES.size(); ++b) place(BIOME_NAMES_KO[b], BIOME_NAMES[b]);
        place("강", "river");
        place("호수", "lake");
        place("유적", "ruin");
        ImGui::Spacing();
        if (status.teleportFailed) {
            ImGui::TextColored(Palette::BAD, "%s", "이 시드에서는 가까운 곳에 없습니다.");
        } else {
            hint("현재 위치에서 가장 가까운 곳으로 이동합니다. 극한 고도(8 km 이상)는 시드에 따라 없을 수 있습니다.");
        }
    }

    void OptionsMenu::drawGraphics(SimSettings::Graphics &graphics, const MenuStatus &status, MenuActions &actions,
                                   const float uiScale) {
        using Upscaler = SimSettings::Graphics::Upscaler;
        rowLabel("업스케일러", uiScale);
        ImGui::BeginGroup();
        int upscaler = static_cast<int>(graphics.upscaler);
        ImGui::RadioButton("TAAU (내장)", &upscaler, static_cast<int>(Upscaler::TAAU));
        ImGui::SameLine();
        ImGui::BeginDisabled(!status.dlssAvailable);
        ImGui::RadioButton("DLSS", &upscaler, static_cast<int>(Upscaler::DLSS));
        ImGui::EndDisabled();
        if (!status.dlssAvailable) hint(status.dlssStatus);
        ImGui::EndGroup();
        if (upscaler != static_cast<int>(graphics.upscaler)) {
            graphics.upscaler = static_cast<Upscaler>(upscaler);
            if (graphics.upscaler == Upscaler::DLSS) {
                graphics.renderScale = DlssUpscaler::renderScaleOf(static_cast<DlssUpscaler::Quality>(graphics.dlssQuality));
            }
            actions.renderScaleChanged = true;
        }
        if (graphics.upscaler == Upscaler::DLSS) {
            rowLabel("DLSS 모드", uiScale);
            const char *modes[] = {"품질", "균형", "성능"};
            int q = graphics.dlssQuality;
            ImGui::SetNextItemWidth(220.0f * uiScale);
            ImGui::Combo("##dlssq", &q, modes, 3);
            if (q != graphics.dlssQuality) {
                graphics.dlssQuality = q;
                graphics.renderScale = DlssUpscaler::renderScaleOf(static_cast<DlssUpscaler::Quality>(q));
                actions.renderScaleChanged = true;
            }
        } else {
            renderScalePercent = static_cast<int>(std::lround(graphics.renderScale * 100.0f));
            rowLabel("해상도 배율", uiScale);
            ImGui::SliderInt("##scale", &renderScalePercent, 50, 100, "%d %%", ImGuiSliderFlags_AlwaysClamp);
            graphics.renderScale = static_cast<float>(renderScalePercent) / 100.0f;
            if (ImGui::IsItemDeactivatedAfterEdit()) actions.renderScaleChanged = true; // recreate only on release
        }

        rowLabel("내부 해상도", uiScale);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TEXT_DIM);
        ImGui::Text("%u × %u  →  %u × %u", status.internalExtent.width, status.internalExtent.height,
                    status.outputExtent.width, status.outputExtent.height);
        ImGui::PopStyleColor();

        rowLabel("시야 거리", uiScale);
        ImGui::SliderFloat("##view", &graphics.viewDistance, 500.0f, 15000.0f, "%.0f m",
                           ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);

        ImGui::Spacing();
        rowLabel("머리등", uiScale);
        ImGui::Checkbox("켜기 (L)##headlamp", &graphics.headlamp);
        rowLabel("그림자", uiScale);
        ImGui::Checkbox("레이 트레이싱 태양 그림자##shadows", &graphics.shadows);
        rowLabel("빛줄기", uiScale);
        ImGui::Checkbox("##shafts", &graphics.lightShafts);
        ImGui::SameLine();
        ImGui::BeginDisabled(!graphics.lightShafts);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::SliderFloat("##shaftStrength", &graphics.lightShaftStrength, 0.25f, 4.0f, "세기 %.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        rowLabel("수면 반사", uiScale);
        ImGui::Checkbox("레이 트레이싱 반사 (끄면 하늘만)##reflections", &graphics.waterReflections);
        rowLabel("블룸 (번짐)", uiScale);
        ImGui::Checkbox("##bloom", &graphics.bloom);
        ImGui::SameLine();
        ImGui::BeginDisabled(!graphics.bloom);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::SliderFloat("##bloomStrength", &graphics.bloomStrength, 0.25f, 3.0f, "세기 %.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        rowLabel("몽환적인 빛", uiScale);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::SliderFloat("##dream", &graphics.dreamStrength, 0.0f, 2.0f, graphics.dreamStrength <= 0.0f ? "끔" : "세기 %.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        hint("해가 낮을 때와 안개 속에서 강해지고 한낮에는 약해집니다.");
        rowLabel("태양 눈부심", uiScale);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::SliderFloat("##glare", &graphics.glareStrength, 0.0f, 2.0f, graphics.glareStrength <= 0.0f ? "끔" : "세기 %.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        rowLabel("렌즈 플레어", uiScale);
        ImGui::Checkbox("태양이 보일 때 렌즈 반사광##flare", &graphics.lensFlare);
        rowLabel("자동 노출", uiScale);
        ImGui::Checkbox("##autoExposure", &graphics.autoExposure);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::SliderFloat("##ev", &graphics.exposureCompensation, -3.0f, 3.0f, "노출 보정 %+.1f EV", ImGuiSliderFlags_AlwaysClamp);
        hint("자동 노출은 눈의 동공처럼 밝은 곳으로 나가면 빠르게, 어두운 곳에 들어가면 천천히 적응합니다.");
        rowLabel("떠다니는 입자", uiScale);
        ImGui::Checkbox("먼지·꽃가루·낙엽##particles", &graphics.particles);

        rowLabel("구름", uiScale);
        ImGui::Checkbox("볼류메트릭 구름 · 구름 그림자##clouds", &graphics.clouds);

        ImGui::Spacing();
        rowLabel("간접광", uiScale);
        ImGui::BeginGroup();
        int indirect = static_cast<int>(graphics.indirect);
        ImGui::RadioButton("프로브 GI (레이 트레이싱)", &indirect, static_cast<int>(IndirectLighting::PROBE_GI));
        ImGui::RadioButton("하늘 ambient", &indirect, static_cast<int>(IndirectLighting::SKY_AMBIENT_RTAO));
        graphics.indirect = static_cast<IndirectLighting>(indirect);
        ImGui::EndGroup();
        rowLabel("접촉 그림자 (AO)", uiScale);
        ImGui::Checkbox("레이 트레이싱 AO##rtao", &graphics.rtAo);
        rowLabel("안티앨리어싱", uiScale);
        ImGui::Checkbox("TAA (시간축 누적)##taa", &graphics.taa);
        ImGui::Checkbox("원거리 나무 (임포스터, 5.4 km)##fartrees", &graphics.farTrees);

        ImGui::Spacing();
        rowLabel("피사계 심도", uiScale);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::SliderFloat("##dof", &graphics.depthOfField, 0.0f, 2.0f, graphics.depthOfField <= 0.0f ? "끔" : "조리개 %.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        rowLabel("모션 블러", uiScale);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::SliderFloat("##motionBlur", &graphics.motionBlur, 0.0f, 1.0f, graphics.motionBlur <= 0.0f ? "끔" : "셔터 %.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        rowLabel("비네팅", uiScale);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::SliderFloat("##vignette", &graphics.vignette, 0.0f, 1.0f, graphics.vignette <= 0.0f ? "끔" : "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        rowLabel("필름 그레인", uiScale);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::SliderFloat("##grain", &graphics.filmGrain, 0.0f, 1.0f, graphics.filmGrain <= 0.0f ? "끔" : "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        rowLabel("색 보정", uiScale);
        ImGui::Checkbox("시네마틱 그레이딩##grading", &graphics.colorGrading);
        ImGui::SetCursorPosX(LABEL_COLUMN * uiScale);
        ImGui::BeginGroup();
        hint("내부 해상도에서 렌더링한 뒤 TAAU(또는 DLSS)가 출력 해상도로 복원합니다. 67 %가 1440p 기준 권장값입니다.");
        ImGui::EndGroup();
    }

    void OptionsMenu::drawControls(SimSettings::Controls &controls, const float uiScale) {
        rowLabel("마우스 감도", uiScale);
        ImGui::SliderFloat("##sens", &controls.mouseSensitivity, 0.2f, 3.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        rowLabel("지면 걷기", uiScale);
        ImGui::Checkbox("##walk", &controls.walk);
        rowLabel("이동 속도", uiScale);
        ImGui::SliderFloat("##move", &controls.moveSpeed, 5.0f, 2000.0f, "%.0f m/s",
                           ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);

        ImGui::Spacing();
        sectionTitle("키 안내");
        struct Binding { const char *keys; const char *action; };
        constexpr Binding BINDINGS[] = {{"W  A  S  D", "이동"},
                                        {"마우스", "시점 회전"},
                                        {"Space", "점프 / 상승 (비행)"},
                                        {"Space 두 번", "비행 전환 (F도 가능)"},
                                        {"Ctrl", "웅크리기 / 하강 (비행)"},
                                        {"Shift  /  W 두 번", "달리기 (4배)"},
                                        {"방향키", "시점 회전"},
                                        {"L", "머리등 켜기 / 끄기"},
                                        {"M", "지도 열기 / 닫기"},
                                        {"Esc", "설정 열기 / 닫기"},
                                        {"F3", "디버그 정보"}};
        if (ImGui::BeginTable("##keys", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("key", ImGuiTableColumnFlags_WidthFixed, LABEL_COLUMN * uiScale - 8.0f);
            ImGui::TableSetupColumn("action", ImGuiTableColumnFlags_WidthStretch);
            for (const auto &[keys, action]: BINDINGS) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(Palette::ACCENT, "%s", keys);
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(action);
            }
            ImGui::EndTable();
        }
    }

    void drawDebugOverlay(const DebugOverlayData &d, const UiFonts &fonts, const float uiScale) {
        (void) fonts;
        ImGui::SetNextWindowPos(ImVec2(20.0f * uiScale, 20.0f * uiScale), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.55f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * uiScale, 12.0f * uiScale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * uiScale, 3.0f * uiScale));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * uiScale);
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
        ImGui::Text("위치  %.0f, %.0f, %.0f  ·  %02d:%02d", d.cameraX, d.cameraY, d.cameraZ,
                    static_cast<int>(d.hour) % 24, static_cast<int>(std::fmod(d.hour, 1.0f) * 60.0f));
        ImGui::PopFont();
        ImGui::End();
        ImGui::PopStyleVar(3);
    }
} // namespace merutilm::biome::ui
