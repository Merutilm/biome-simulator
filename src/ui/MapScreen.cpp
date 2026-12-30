//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "MapScreen.hpp"
#include "../localization/Localization.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>
#include <vector>

namespace merutilm::biome::ui {

    namespace {
        constexpr double MIN_METRES_PER_PIXEL = 0.5;
        constexpr double MAX_METRES_PER_PIXEL = 1000.0;

        // of the caves: closer to see squeezes, not so far that the passages become lines
        constexpr double MIN_PASSAGES_PER_PIXEL = 0.1;
        constexpr double MAX_PASSAGES_PER_PIXEL = 4.0;

        // pixels: farther is a drag
        constexpr float CLICK_DISTANCE = 5.0f;

        // of the texts from the edges of the window, at 1080 lines
        constexpr float MARGIN = 48.0f;

        /** Text of the given height (at 1080 lines); anchor: which point of it lies at `at` (0 .. 1). */
        void label(ImDrawList &draw, const UiContext &ui, const ImVec2 at, const ImVec2 anchor, const float height, const ImVec4 &color,
                   const char *text) {
            const float pixels = height * ui.scale;
            const ImVec2 size = ui.fonts.regular->CalcTextSizeA(pixels, FLT_MAX, 0.0f, text);
            draw.AddText(ui.fonts.regular, pixels, {at.x - anchor.x * size.x, at.y - anchor.y * size.y}, ImGui::GetColorU32(color), text);
        }

        /** Bar of a round length (1, 2 or 5 times a power of ten) in the lower left corner. */
        void scaleBar(ImDrawList &draw, const ImVec2 size, const double metresPerPixel, const UiContext &ui) {
            const double longest = 240.0 * ui.scale * metresPerPixel;
            const double power = std::pow(10.0, std::floor(std::log10(longest)));
            const double length = power * (longest >= 5 * power ? 5.0 : longest >= 2 * power ? 2.0 : 1.0);
            const float margin = MARGIN * ui.scale, y = size.y - margin;
            const auto width = static_cast<float>(length / metresPerPixel);
            draw.AddRectFilled({margin, y - 2 * ui.scale}, {margin + width, y}, ImGui::GetColorU32(ui.theme.accent));
            const bool far = length >= 1000;
            const std::string text = Localization::format(far ? TextKey::VALUE_KILOMETRES : TextKey::VALUE_METRES,
                                                          {{"value", std::format("{:.0f}", far ? length / 1000 : length)}});
            label(draw, ui, {margin, y - 10 * ui.scale}, {0, 1}, FontSize::SMALL, Palette::TEXT, text.c_str());
        }

        struct LegendLine {
            glm::vec3 color;
            std::string text;
        };

        /** What the colours mean, in the upper left corner. */
        void legend(ImDrawList &draw, const UiContext &ui, const std::string &title, const std::vector<LegendLine> &entries) {
            constexpr float WIDTH = 250.0f, LINE = 30.0f, SPOT = 7.0f;
            const float s = ui.scale, margin = MARGIN * s, lines = static_cast<float>(entries.size()) + 1.4f;
            const ImVec4 &shade = ui.theme.shade;
            draw.AddRectFilled({margin, margin}, {margin + WIDTH * s, margin + (lines * LINE + 20.0f) * s},
                               ImGui::GetColorU32(ImVec4(shade.x * 0.5f, shade.y * 0.5f, shade.z * 0.5f, 0.82f)), 10.0f * s);
            label(draw, ui, {margin + 18.0f * s, margin + 25.0f * s}, {0, 0.5f}, FontSize::SMALL, Palette::TEXT, title.c_str());
            for (size_t i = 0; i < entries.size(); ++i) {
                const glm::vec3 &c = entries[i].color;
                const float y = margin + (25.0f + (static_cast<float>(i) + 1.3f) * LINE) * s;
                draw.AddCircleFilled({margin + 26.0f * s, y}, SPOT * s, ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, 1.0f)));
                label(draw, ui, {margin + 46.0f * s, y}, {0, 0.5f}, FontSize::SMALL, Palette::TEXT_DIM, entries[i].text.c_str());
            }
        }

        /** The kinds of the caves. */
        void caveLegend(ImDrawList &draw, const UiContext &ui) {
            std::vector<LegendLine> entries;
            for (size_t i = 0; i < CAVE_BIOME_TEXTS.size(); ++i) entries.push_back({CAVE_BIOME_COLORS[i], Localization::get(CAVE_BIOME_TEXTS[i])});
            legend(draw, ui, Localization::format(TextKey::MAP_CAVES_AT_DEPTH, {{"depth", std::format("{:.0f}", MAP_CAVE_DEPTH)}}), entries);
        }

        /** The heights of the passages. */
        void passageLegend(ImDrawList &draw, const UiContext &ui, const float level) {
            std::vector<LegendLine> entries;
            for (const PassageTint &tint: PASSAGE_TINTS | std::views::reverse) {
                const TextKey key = tint.height > 0.0f ? TextKey::PASSAGES_ABOVE : tint.height < 0.0f ? TextKey::PASSAGES_BELOW : TextKey::PASSAGES_SAME;
                entries.push_back({tint.color, Localization::format(key, {{"height", std::format("{:.0f}", std::abs(tint.height))}})});
            }
            entries.push_back({DAYLIGHT_COLOR, Localization::get(TextKey::PASSAGES_DAYLIGHT)});
            entries.push_back({OUTSIDE_COLOR, Localization::get(TextKey::PASSAGES_OUTSIDE)});
            legend(draw, ui, Localization::format(TextKey::PASSAGES_TITLE, {{"height", std::format("{:.0f}", level)}}), entries);
        }

        /** Title and text of what lies under the cursor on the map of the caves. */
        std::pair<std::string, std::string> describePassage(const MapPlace &place, const glm::dvec2 at) {
            const Passage &passage = place.passage;
            if (passage.kind == Passage::Kind::NONE) return {Localization::get(TextKey::PASSAGES_ROCK), ""};
            const bool outside = passage.kind == Passage::Kind::OUTSIDE;
            return {Localization::get(outside ? TextKey::PASSAGES_OUTSIDE : CAVE_BIOME_TEXTS[static_cast<size_t>(place.cave)]),
                    Localization::format(TextKey::PASSAGES_PLACE, {{"height", std::format("{:.0f}", passage.ground)},
                                                                   {"above", std::format("{:+.0f}", passage.ground - place.level.value_or(0.0f) + 1.7f)},
                                                                   {"x", std::format("{:.0f}", at.x)},
                                                                   {"z", std::format("{:.0f}", at.y)}})};
        }

        void cameraArrow(ImDrawList &draw, const ImVec2 at, const float yaw, const UiContext &ui) {
            const ImVec2 f = {std::sin(yaw), std::cos(yaw)}, r = {-f.y, f.x};
            const auto point = [&](const float forward, const float right) {
                return ImVec2(at.x + (f.x * forward + r.x * right) * ui.scale, at.y + (f.y * forward + r.y * right) * ui.scale);
            };
            const ImVec2 tip = point(17, 0), left = point(-11, -10), back = point(-5, 0), rightEnd = point(-11, 10);
            for (const bool rim: {true, false}) {
                const ImU32 color = rim ? IM_COL32(0, 0, 0, 200) : ImGui::GetColorU32(ui.theme.accent);
                if (rim) {
                    draw.AddQuad(tip, left, back, rightEnd, color, 4.0f * ui.scale);
                } else {
                    draw.AddTriangleFilled(tip, left, back, color);
                    draw.AddTriangleFilled(tip, back, rightEnd, color);
                }
            }
        }
    } // namespace

    MapActions drawMapScreen(const UiContext &ui, const MapView &view, const MapStatus &status, MapCursor &cursor) {
        const ImGuiIO &io = ImGui::GetIO();
        const ImVec2 size = io.DisplaySize;
        ImDrawList &draw = *ImGui::GetBackgroundDrawList();
        const auto drawLand = [&](const VkDescriptorSet picture) {
            for (const MapQuad &quad: status.quads) {
                draw.AddImage(reinterpret_cast<ImTextureID>(picture), {quad.from.x, quad.from.y}, {quad.to.x, quad.to.y},
                              {quad.uvFrom.x, quad.uvFrom.y}, {quad.uvTo.x, quad.uvTo.y});
            }
        };
        drawLand(status.picture);

        if (status.clouds.visible) {
            draw.AddImage(reinterpret_cast<ImTextureID>(status.clouds.picture), {0, 0}, size, {0, 0}, {status.clouds.uv.x, status.clouds.uv.y});

            // the clouds end at the mountains
            drawLand(status.summits);
        }

        const glm::dvec2 middle = glm::dvec2(size.x, size.y) * 0.5;
        const auto toWorld = [&](const ImVec2 p) { return view.centre + (glm::dvec2(p.x, p.y) - middle) * view.metresPerPixel; };
        const auto toScreen = [&](const double world, const double centre, const double half) {
            return static_cast<float>(std::clamp((world - centre) / view.metresPerPixel + half, 0.0, 2.0 * half));
        };
        const glm::dvec2 camera = (status.position - view.centre) / view.metresPerPixel + middle;
        cameraArrow(draw, {static_cast<float>(camera.x), static_cast<float>(camera.y)}, status.yaw, ui);

        // nothing lies beyond the limit of the world
        constexpr double LIMIT = Constants::WORLD_LIMIT;
        const ImVec2 first = {toScreen(-LIMIT, view.centre.x, middle.x), toScreen(-LIMIT, view.centre.y, middle.y)};
        const ImVec2 last = {toScreen(LIMIT, view.centre.x, middle.x), toScreen(LIMIT, view.centre.y, middle.y)};
        const ImU32 outside = ImGui::GetColorU32(ImVec4(ui.theme.shade.x * 0.3f, ui.theme.shade.y * 0.3f, ui.theme.shade.z * 0.3f, 1.0f));
        draw.AddRectFilled({0, 0}, {first.x, size.y}, outside);
        draw.AddRectFilled({last.x, 0}, size, outside);
        draw.AddRectFilled({0, 0}, {size.x, first.y}, outside);
        draw.AddRectFilled({0, last.y}, size, outside);

        // the lower end of the map grows dark for the text
        const auto dark = [&ui](const float alpha) {
            const ImVec4 &shade = ui.theme.shade;
            return ImGui::GetColorU32(ImVec4(shade.x * 0.5f, shade.y * 0.5f, shade.z * 0.5f, alpha));
        };
        const float middleOfFade = size.y - 130.0f * ui.scale;
        draw.AddRectFilledMultiColor({0, size.y - 260.0f * ui.scale}, {size.x, middleOfFade}, dark(0), dark(0), dark(0.72f), dark(0.72f));
        draw.AddRectFilledMultiColor({0, middleOfFade}, size, dark(0.72f), dark(0.72f), dark(0.90f), dark(0.90f));
        scaleBar(draw, size, view.metresPerPixel, ui);
        const bool passages = status.level.has_value();
        if (passages) passageLegend(draw, ui, *status.level);
        else if (status.caves) caveLegend(draw, ui);
        const float margin = MARGIN * ui.scale;
        label(draw, ui, {size.x * 0.5f, size.y - margin}, {0.5f, 1}, FontSize::SMALL, Palette::TEXT_DIM,
              Localization::get(status.travelling       ? TextKey::MAP_TRAVELLING
                                : passages              ? (status.clickTeleports ? TextKey::PASSAGES_HELP_DEBUG : TextKey::PASSAGES_HELP)
                                : status.clickTeleports ? TextKey::MAP_HELP_DEBUG
                                                        : TextKey::MAP_HELP));

        MapActions actions = {.view = view, .teleport = std::nullopt};
        if (io.WantCaptureMouse || !ImGui::IsMousePosValid()) return actions;

        const glm::dvec2 place = toWorld(io.MousePos);
        const bool inside = std::max(std::abs(place.x), std::abs(place.y)) <= LIMIT;
        const auto &read = cursor.follow(glm::vec2(place), status.seed, view.metresPerPixel <= DrainageBuffer::MAP_DETAIL, status.level);
        if (inside && read && passages && read->level) {
            const auto [title, text] = describePassage(*read, place);
            label(draw, ui, {size.x - margin, size.y - margin}, {1, 1}, FontSize::SMALL, Palette::TEXT_DIM, text.c_str());
            label(draw, ui, {size.x - margin, size.y - margin - 30.0f * ui.scale}, {1, 1}, FontSize::TITLE, Palette::TEXT, title.c_str());
        } else if (inside && read && !passages && !read->level) {
            std::string text = Localization::format(read->height < 0 ? TextKey::MAP_PLACE_IN_WATER : TextKey::MAP_PLACE_ON_LAND,
                                                    {{"weather", Localization::get(status.weatherAt(glm::vec2(place)))},
                                                     {"height", std::format("{:.0f}", std::abs(read->height))},
                                                     {"x", std::format("{:.0f}", place.x)},
                                                     {"z", std::format("{:.0f}", place.y)}});
            label(draw, ui, {size.x - margin, size.y - margin}, {1, 1}, FontSize::SMALL, Palette::TEXT_DIM, text.c_str());
            label(draw, ui, {size.x - margin, size.y - margin - 30.0f * ui.scale}, {1, 1}, FontSize::TITLE, Palette::TEXT,
                  Localization::get(BIOME_TEXTS[static_cast<size_t>(read->biome)]));
            if (status.caves && read->height > 0.0f) {
                text = Localization::format(TextKey::MAP_CAVE_HERE, {{"depth", std::format("{:.0f}", MAP_CAVE_DEPTH)},
                                                                     {"cave", Localization::get(CAVE_BIOME_TEXTS[static_cast<size_t>(read->cave)])}});
                label(draw, ui, {size.x - margin, size.y - margin - 72.0f * ui.scale}, {1, 1}, FontSize::SMALL, Palette::TEXT_DIM, text.c_str());
            }
        }

        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, CLICK_DISTANCE)) {
            actions.view.centre -= glm::dvec2(io.MouseDelta.x, io.MouseDelta.y) * view.metresPerPixel;
        }
        if (io.MouseWheel != 0.0f) { // the place under the cursor stays there
            actions.view.metresPerPixel = std::clamp(view.metresPerPixel * std::pow(0.8, static_cast<double>(io.MouseWheel)),
                                                     passages ? MIN_PASSAGES_PER_PIXEL : MIN_METRES_PER_PIXEL,
                                                     passages ? MAX_PASSAGES_PER_PIXEL : MAX_METRES_PER_PIXEL);
            actions.view.centre = place + (view.centre - place) * (actions.view.metresPerPixel / view.metresPerPixel);
        }
        actions.view.centre = glm::clamp(actions.view.centre, -LIMIT, LIMIT);
        const bool clicked = ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
                             io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < CLICK_DISTANCE * CLICK_DISTANCE;
        if (clicked && inside && status.clickTeleports && !status.travelling) actions.teleport = place;
        return actions;
    }
} // namespace merutilm::biome::ui
