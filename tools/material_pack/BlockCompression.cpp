//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "BlockCompression.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>

namespace merutilm::biome {

    namespace {
        constexpr int32_t TEXELS = 16;
        constexpr std::array<int32_t, 16> WEIGHTS16 = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
        constexpr std::array<int32_t, 4> WEIGHTS4 = {0, 21, 43, 64};

        /** 16 texels, channel after channel. */
        using Texels = std::array<std::array<float, TEXELS>, 4>;

        struct BitWriter {
            std::array<uint64_t, 2> words = {};
            int32_t at = 0;

            void put(const uint32_t value, const int32_t bits) {
                const int32_t word = at >> 6, shift = at & 63;
                words[word] |= static_cast<uint64_t>(value) << shift;
                if (shift + bits > 64) words[word + 1] |= static_cast<uint64_t>(value) >> (64 - shift);
                at += bits;
            }
        };

        /** The two ends of a line through the texels of the channels first .. last. */
        struct Line {
            std::array<float, 4> from = {}, to = {};
        };

        /** Line along the direction in which the texels differ most. */
        Line principalLine(const Texels &t, const int32_t channels) {
            std::array<float, 4> mean = {};
            for (int32_t c = 0; c < channels; ++c) {
                for (int32_t i = 0; i < TEXELS; ++i) mean[c] += t[c][i];
                mean[c] /= TEXELS;
            }
            std::array<std::array<float, 4>, 4> cov = {};
            for (int32_t a = 0; a < channels; ++a) {
                for (int32_t b = a; b < channels; ++b) {
                    float sum = 0;
                    for (int32_t i = 0; i < TEXELS; ++i) sum += (t[a][i] - mean[a]) * (t[b][i] - mean[b]);
                    cov[a][b] = cov[b][a] = sum;
                }
            }

            // power iteration, from the channel that varies most
            int32_t widest = 0;
            for (int32_t c = 1; c < channels; ++c) if (cov[c][c] > cov[widest][widest]) widest = c;
            std::array<float, 4> axis = cov[widest];
            for (int32_t round = 0; round < 4; ++round) {
                std::array<float, 4> next = {};
                float largest = 1e-6f;
                for (int32_t a = 0; a < channels; ++a) {
                    for (int32_t b = 0; b < channels; ++b) next[a] += cov[a][b] * axis[b];
                    largest = std::max(largest, std::abs(next[a]));
                }
                for (int32_t c = 0; c < channels; ++c) axis[c] = next[c] / largest;
            }
            float length2 = 0;
            for (int32_t c = 0; c < channels; ++c) length2 += axis[c] * axis[c];
            Line line{mean, mean};
            if (length2 < 1e-6f) return line;
            float low = 0, high = 0;
            for (int32_t i = 0; i < TEXELS; ++i) {
                float along = 0;
                for (int32_t c = 0; c < channels; ++c) along += (t[c][i] - mean[c]) * axis[c];
                low = std::min(low, along);
                high = std::max(high, along);
            }
            for (int32_t c = 0; c < channels; ++c) {
                line.from[c] = std::clamp(mean[c] + axis[c] * low / length2, 0.0f, 255.0f);
                line.to[c] = std::clamp(mean[c] + axis[c] * high / length2, 0.0f, 255.0f);
            }
            return line;
        }

        /** Ends that fit the chosen steps best (least squares). weights: 0 .. 64 of the steps. */
        template<size_t STEPS>
        Line fittedLine(const Texels &t, const int32_t channels, const std::array<int32_t, STEPS> &weights,
                        const std::array<uint8_t, TEXELS> &steps, const Line &before) {
            float aa = 0, ab = 0, bb = 0;
            std::array<float, 4> at = {}, bt = {};
            for (int32_t i = 0; i < TEXELS; ++i) {
                const float b = static_cast<float>(weights[steps[i]]) / 64.0f, a = 1.0f - b;
                aa += a * a;
                ab += a * b;
                bb += b * b;
                for (int32_t c = 0; c < channels; ++c) {
                    at[c] += a * t[c][i];
                    bt[c] += b * t[c][i];
                }
            }
            const float det = aa * bb - ab * ab;
            if (std::abs(det) < 1e-4f) return before;
            Line line;
            for (int32_t c = 0; c < channels; ++c) {
                line.from[c] = std::clamp((at[c] * bb - bt[c] * ab) / det, 0.0f, 255.0f);
                line.to[c] = std::clamp((bt[c] * aa - at[c] * ab) / det, 0.0f, 255.0f);
            }
            return line;
        }

        /** Nearest step of every texel between two decoded ends; returns the squared error. */
        template<size_t STEPS>
        float chooseSteps(const Texels &t, const int32_t channels, const std::array<int32_t, STEPS> &weights,
                          const std::array<int32_t, 4> &from, const std::array<int32_t, 4> &to, std::array<uint8_t, TEXELS> &steps) {
            std::array<float, TEXELS> best;
            best.fill(std::numeric_limits<float>::max());
            for (size_t s = 0; s < STEPS; ++s) {
                std::array<float, TEXELS> error = {};
                for (int32_t c = 0; c < channels; ++c) {
                    const auto value = static_cast<float>((from[c] * (64 - weights[s]) + to[c] * weights[s] + 32) >> 6);
                    for (int32_t i = 0; i < TEXELS; ++i) error[i] += (t[c][i] - value) * (t[c][i] - value);
                }
                for (int32_t i = 0; i < TEXELS; ++i) {
                    if (error[i] < best[i]) {
                        best[i] = error[i];
                        steps[i] = static_cast<uint8_t>(s);
                    }
                }
            }
            float sum = 0;
            for (const float e: best) sum += e;
            return sum;
        }

        /** The first step has no highest bit: swaps the ends where it would be set. */
        void normalizeSteps(std::array<uint8_t, TEXELS> &steps, const int32_t count, std::array<int32_t, 4> &from, std::array<int32_t, 4> &to) {
            if (steps[0] < count / 2) return;
            std::swap(from, to);
            for (uint8_t &s: steps) s = static_cast<uint8_t>(count - 1 - s);
        }

        /** Mode 6: ends of 7 bits and one more shared by the channels of an end. */
        float encodeMode6(const Texels &t, BitWriter &out) {
            float bestError = std::numeric_limits<float>::max();
            std::array<int32_t, 4> bestFrom = {}, bestTo = {};
            std::array<uint8_t, TEXELS> bestSteps = {}, steps = {};

            /** Nearest value of 8 bits whose lowest one is the same in all channels. */
            const auto quantized = [](const std::array<float, 4> &end) {
                std::array<int32_t, 4> best = {};
                float least = std::numeric_limits<float>::max();
                for (int32_t p = 0; p < 2; ++p) {
                    std::array<int32_t, 4> q = {};
                    float error = 0;
                    for (int32_t c = 0; c < 4; ++c) {
                        q[c] = std::clamp(static_cast<int32_t>(std::lround((end[c] - static_cast<float>(p)) / 2.0f)), 0, 127) * 2 + p;
                        error += (end[c] - static_cast<float>(q[c])) * (end[c] - static_cast<float>(q[c]));
                    }
                    if (error < least) {
                        least = error;
                        best = q;
                    }
                }
                return best;
            };
            Line line = principalLine(t, 4);
            for (int32_t round = 0; round < 2; ++round) {
                const std::array<int32_t, 4> from = quantized(line.from), to = quantized(line.to);
                const float error = chooseSteps(t, 4, WEIGHTS16, from, to, steps);
                if (error < bestError) {
                    bestError = error;
                    bestFrom = from;
                    bestTo = to;
                    bestSteps = steps;
                }
                line = fittedLine(t, 4, WEIGHTS16, steps, line);
            }
            normalizeSteps(bestSteps, 16, bestFrom, bestTo);
            out.put(1u << 6, 7);
            for (int32_t c = 0; c < 4; ++c) {
                out.put(static_cast<uint32_t>(bestFrom[c] >> 1), 7);
                out.put(static_cast<uint32_t>(bestTo[c] >> 1), 7);
            }
            out.put(static_cast<uint32_t>(bestFrom[0] & 1), 1);
            out.put(static_cast<uint32_t>(bestTo[0] & 1), 1);
            for (int32_t i = 0; i < TEXELS; ++i) out.put(bestSteps[i], i == 0 ? 3 : 4);
            return bestError;
        }

        /** Mode 5: the lone channel (last one of t) with ends of 8 bits, the others with ends of 7. */
        float encodeMode5(const Texels &t, const LoneChannel lone, BitWriter &out) {
            std::array<uint8_t, TEXELS> steps = {}, bestSteps = {}, loneSteps = {};
            std::array<int32_t, 4> bestFrom = {}, bestTo = {};
            float bestError = std::numeric_limits<float>::max();
            const auto quantized = [](const std::array<float, 4> &end) {
                std::array<int32_t, 4> q = {};
                for (int32_t c = 0; c < 3; ++c) {
                    const int32_t seven = static_cast<int32_t>(std::lround(end[c] * 127.0f / 255.0f));
                    q[c] = seven << 1 | seven >> 6;
                }
                return q;
            };
            Line line = principalLine(t, 3);
            for (int32_t round = 0; round < 2; ++round) {
                const std::array<int32_t, 4> from = quantized(line.from), to = quantized(line.to);
                const float error = chooseSteps(t, 3, WEIGHTS4, from, to, steps);
                if (error < bestError) {
                    bestError = error;
                    bestFrom = from;
                    bestTo = to;
                    bestSteps = steps;
                }
                line = fittedLine(t, 3, WEIGHTS4, steps, line);
            }
            normalizeSteps(bestSteps, 4, bestFrom, bestTo);

            const auto [low, high] = std::ranges::minmax(t[3]);
            Texels single = {};
            single[0] = t[3];
            std::array<int32_t, 4> loneFrom = {static_cast<int32_t>(low)}, loneTo = {static_cast<int32_t>(high)};
            bestError += chooseSteps(single, 1, WEIGHTS4, loneFrom, loneTo, loneSteps);
            normalizeSteps(loneSteps, 4, loneFrom, loneTo);

            out.put(1u << 5, 6);
            out.put(static_cast<uint32_t>(lone), 2);
            for (int32_t c = 0; c < 3; ++c) {
                out.put(static_cast<uint32_t>(bestFrom[c] >> 1), 7);
                out.put(static_cast<uint32_t>(bestTo[c] >> 1), 7);
            }
            out.put(static_cast<uint32_t>(loneFrom[0]), 8);
            out.put(static_cast<uint32_t>(loneTo[0]), 8);
            for (int32_t i = 0; i < TEXELS; ++i) out.put(bestSteps[i], i == 0 ? 1 : 2);
            for (int32_t i = 0; i < TEXELS; ++i) out.put(loneSteps[i], i == 0 ? 1 : 2);
            return bestError;
        }
    } // namespace

    void compressBc7(const std::byte *rgba, const uint32_t width, const uint32_t height, const LoneChannel lone,
                     std::byte *blocks) {
        for (uint32_t by = 0; by < height; by += 4) {
            for (uint32_t bx = 0; bx < width; bx += 4) {
                Texels t;
                for (uint32_t i = 0; i < TEXELS; ++i) {
                    const uint32_t x = std::min(bx + i % 4, width - 1), y = std::min(by + i / 4, height - 1);
                    const std::byte *texel = rgba + (static_cast<size_t>(y) * width + x) * 4;
                    for (int32_t c = 0; c < 4; ++c) t[c][i] = static_cast<float>(std::to_integer<int32_t>(texel[c]));
                }
                BitWriter one, two;
                const float together = encodeMode6(t, one);

                // the decoder swaps the lone channel back
                if (lone != LoneChannel::ALPHA) std::swap(t[3], t[static_cast<size_t>(lone) - 1]);
                const float apart = encodeMode5(t, lone, two);
                std::memcpy(blocks, (together <= apart ? one : two).words.data(), 16);
                blocks += 16;
            }
        }
    }
} // namespace merutilm::biome
