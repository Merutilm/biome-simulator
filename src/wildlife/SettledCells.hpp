//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <future>
#include <glm/glm.hpp>
#include <optional>
#include <vector>

namespace merutilm::biome {

    /**
     * The groups of animals in the cells of a grid around the camera. Group: has a glm::ivec2 cell. The cells are settled one
     * after the other in the background: a look at new land may take 100 ms, longer than a frame.
     */
    template<typename Group>
    class SettledCells {
        // m, edge of a cell, and from the camera to its middle
        double edge;
        double reach;
        std::vector<Group> groups = {};
        std::future<Group> birth = {};

        // no cell was missing at the last look
        bool settled = false;

    public:
        SettledCells(const double edge, const double reach) : edge(edge), reach(reach) {}

        [[nodiscard]] std::vector<Group> &getGroups() { return groups; }

        [[nodiscard]] const std::vector<Group> &getGroups() const { return groups; }

        /** Whether every cell around the camera of the last settle() has its group. */
        [[nodiscard]] bool isSettled() const { return settled; }

        /** Forgets all of them, as in another world. */
        void clear() {
            if (birth.valid()) birth.wait();
            birth = {};
            groups.clear();
            settled = false;
        }

        /** Forgets the groups that are far away and settles the nearest new cell. born: Group(glm::ivec2), called on another thread */
        template<typename Born>
        void settle(const glm::dvec2 &eye, const Born &born) {
            const auto away = [&](const glm::ivec2 cell) { return glm::distance((glm::dvec2(cell) + 0.5) * edge, eye); };
            std::erase_if(groups, [&](const Group &group) { return away(group.cell) > 1.25 * reach + edge; });
            if (birth.valid() && birth.wait_for(std::chrono::seconds(0)) == std::future_status::ready) groups.push_back(birth.get());
            settled = false;
            if (birth.valid()) return;

            // the nearest cell that is not known yet
            const auto rings = static_cast<int32_t>(std::ceil(reach / edge)), side = 2 * rings + 1;
            const glm::ivec2 middle = glm::ivec2(glm::floor(eye / edge));
            std::optional<glm::ivec2> next;
            for (int32_t i = 0; i < side * side; ++i) {
                const glm::ivec2 cell = middle + glm::ivec2(i % side, i / side) - rings;
                const bool nearer = away(cell) < reach && (!next || away(cell) < away(*next));
                if (nearer && std::ranges::none_of(groups, [&](const Group &group) { return group.cell == cell; })) next = cell;
            }
            settled = !next;
            if (next) birth = std::async(std::launch::async, born, *next);
        }
    };
} // namespace merutilm::biome
