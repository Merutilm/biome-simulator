//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "WaterNet.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <thread>
#include "Drainage.hpp"

namespace merutilm::biome {

    WaterNet WaterNet::assemble(const glm::ivec2 centre, const uint32_t seed, const int side) {
        std::vector<const calc::WaterTile *> tiles(static_cast<size_t>(side * side));
        const glm::ivec2 first = centre - side / 2;
        {
            std::atomic<int> next = 0;
            std::vector<std::jthread> threads;

            // the frames go on meanwhile
            for (unsigned i = 0; i < std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u); ++i) {
                threads.emplace_back([&] {
                    for (int k = next++; k < side * side; k = next++) tiles[k] = &calc::water_tile(first + glm::ivec2(k % side, k / side), seed);
                });
            }
        }

        // the places of the first bin, list entry, segment and lake; the tiles lie one behind the other in the lists
        const int binSide = side * calc::TILE_BINS;
        size_t listed = 0, segments = 0, lakes = 0;
        for (const calc::WaterTile *tile: tiles) {
            listed += tile->channelList.size() + tile->lakeList.size();
            segments += tile->segments.size();
            lakes += tile->lakes.size();
        }
        const size_t bins = 2, list = bins + static_cast<size_t>(binSide) * binSide, segment = list + (listed + 3) / 4, lake = segment + 4 * segments;
        WaterNet net = {.centre = centre, .seed = seed};
        net.words.resize(lake + lakes);
        net.words[0] = {static_cast<uint32_t>(first.x), static_cast<uint32_t>(first.y), static_cast<uint32_t>(side), 0};
        net.words[1] = {bins, list, segment, lake};
        auto *entries = reinterpret_cast<uint32_t *>(net.words.data() + list);
        uint32_t entry = 0, firstSegment = 0, firstLake = 0;
        for (int k = 0; k < side * side; ++k) {
            const calc::WaterTile &tile = *tiles[k];
            const uint32_t channelStart = entry, lakeStart = entry + static_cast<uint32_t>(tile.channelList.size());
            for (const uint32_t number: tile.channelList) entries[entry++] = firstSegment + number;
            for (const uint32_t number: tile.lakeList) entries[entry++] = firstLake + number;
            for (int i = 0; i < calc::TILE_BINS * calc::TILE_BINS; ++i) {
                const calc::WaterTile::Bin &bin = tile.bins[i];
                const int x = k % side * calc::TILE_BINS + i % calc::TILE_BINS, z = k / side * calc::TILE_BINS + i / calc::TILE_BINS;
                net.words[bins + static_cast<size_t>(z) * binSide + x] = {channelStart + bin.firstChannel, bin.channels, lakeStart + bin.firstLake, bin.lakes};
            }
            std::memcpy(net.words.data() + segment + 4 * firstSegment, tile.segments.data(), tile.segments.size() * sizeof(calc::ChannelSegment));
            std::memcpy(net.words.data() + lake + firstLake, tile.lakes.data(), tile.lakes.size() * sizeof(calc::Lake));
            firstSegment += static_cast<uint32_t>(tile.segments.size());
            firstLake += static_cast<uint32_t>(tile.lakes.size());
        }
        return net;
    }
} // namespace merutilm::biome
