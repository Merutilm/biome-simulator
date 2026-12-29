//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

namespace merutilm::biome {

    /** Calls work(i) for i = 0 .. count - 1 on several threads, each of which takes the next free one, and waits for all. */
    template<typename Work>
    void inParallel(const int count, const unsigned workers, Work &&work) {
        std::atomic<int> next = 0;
        std::vector<std::jthread> threads;
        for (unsigned i = 0; i < std::min(workers, static_cast<unsigned>(std::max(count, 0))); ++i) {
            threads.emplace_back([&] {
                for (int k = next++; k < count; k = next++) work(k);
            });
        }
    }

    /** All the threads of the computer, but at most so many: for work somebody waits for. */
    inline unsigned allWorkers(const unsigned most = 8) { return std::clamp(std::thread::hardware_concurrency(), 1u, most); }

    /** At most half of the threads: the frames go on meanwhile. */
    inline unsigned halfWorkers(const unsigned most = 6) { return std::clamp(std::thread::hardware_concurrency() / 2, 1u, most); }
} // namespace merutilm::biome
