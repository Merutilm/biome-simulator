//
// Created by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace merutilm::biome {

    /** Calls work(i) for i = 0 .. count - 1 on several threads, each of which takes the next free one, and waits for all. */
    template<typename Work>
    void inParallel(const int32_t count, const uint32_t workers, Work &&work) {
        std::atomic<int32_t> next = 0;
        std::vector<std::jthread> threads;
        for (uint32_t i = 0; i < std::min(workers, static_cast<uint32_t>(std::max(count, 0))); ++i) {
            threads.emplace_back([&] {
                for (int32_t k = next++; k < count; k = next++) work(k);
            });
        }
    }

    /** All the threads of the computer, but at most so many: for work somebody waits for. */
    inline uint32_t allWorkers(const uint32_t most = 8) { return std::clamp(std::thread::hardware_concurrency(), 1u, most); }

    /** At most half of the threads: the frames go on meanwhile. */
    inline uint32_t halfWorkers(const uint32_t most = 6) { return std::clamp(std::thread::hardware_concurrency() / 2, 1u, most); }
} // namespace merutilm::biome
