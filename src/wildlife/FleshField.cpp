//
// Created by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "FleshField.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace merutilm::biome {

    namespace {
        // of a strand between two nodes
        constexpr int32_t PIECES = 9;

        template<typename T>
        T curved(const T &a, const T &b, const T &c, const T &d, const float u) {
            return 0.5f * (2.0f * b + (c - a) * u + (2.0f * a - 5.0f * b + 4.0f * c - d) * u * u + (3.0f * b - a - 3.0f * c + d) * u * u * u);
        }

        constexpr size_t MOST_STRANDS = 64;
    } // namespace

    FleshField::FleshField(std::vector<Flesh> flesh) : strands(std::move(flesh)) {
        // the other side
        const size_t count = strands.size();
        for (size_t i = 0; i < count; ++i) {
            if (std::ranges::all_of(strands[i].nodes, [](const Flesh::Node &node) { return std::abs(node.at.x) < 1e-4f; })) continue;
            Flesh other = strands[i];
            for (Flesh::Node &node: other.nodes) {
                node.at.x = -node.at.x;
                node.bone = mirroredBone(node.bone);
            }
            strands.push_back(std::move(other));
        }
        for (uint32_t s = 0; s < strands.size(); ++s) {
            const std::vector<Flesh::Node> &nodes = strands[s].nodes;
            const auto last = static_cast<int32_t>(nodes.size()) - 1;
            const auto at = [&](const float along) {
                const int32_t i = std::clamp(static_cast<int32_t>(along), 0, std::max(last - 1, 0));
                const Flesh::Node &a = nodes[std::max(i - 1, 0)], &b = nodes[i], &c = nodes[std::min(i + 1, last)], &d = nodes[std::min(i + 2, last)];
                const float u = along - static_cast<float>(i);
                return Flesh::Node{.at = curved(a.at, b.at, c.at, d.at, u),
                                   .wide = std::max(curved(a.wide, b.wide, c.wide, d.wide, u), 0.3f * std::min(b.wide, c.wide)),
                                   .high = std::max(curved(a.high, b.high, c.high, d.high, u), 0.3f * std::min(b.high, c.high)),
                                   .bone = b.bone};
            };
            for (int32_t i = 0; i < last * PIECES; ++i) {
                const float from = static_cast<float>(i) / PIECES, to = static_cast<float>(i + 1) / PIECES;
                const Flesh::Node a = at(from), b = at(to);
                pieces.push_back({a.at, b.at - a.at, std::max(glm::dot(b.at - a.at, b.at - a.at), 1e-10f), a.wide, b.wide, a.high, b.high, s, from, to});
                for (const Flesh::Node &node: {a, b}) {
                    const float reach = 1.1f * std::max(node.wide, node.high);
                    low = glm::min(low, node.at - reach);
                    high = glm::max(high, node.at + reach);
                }
            }
        }
        sort();
    }

    void FleshField::sort() {
        if (strands.size() > MOST_STRANDS) throw std::length_error("FleshField: too many strands");
        const glm::vec3 whole = high - low;
        cell = std::max({whole.x, whole.y, whole.z}) / 36.0f;
        size = glm::ivec3(whole / cell) + 1;
        cells.resize(static_cast<size_t>(size.x) * size.y * size.z);

        // distances change by about as much as the way to the corners of the cell
        const float reach = 2.6f * 0.867f * cell;
        std::vector<float> away(pieces.size());
        for (size_t i = 0; i < cells.size(); ++i) {
            const auto k = static_cast<int32_t>(i);
            const glm::vec3 middle = low + (glm::vec3(k % size.x, k / size.x % size.y, k / (size.x * size.y)) + 0.5f) * cell;
            float least = 1e9f, share = 0;
            std::array<float, MOST_STRANDS> nearest;
            nearest.fill(1e9f);
            for (size_t n = 0; n < pieces.size(); ++n) {
                away[n] = distanceTo(pieces[n], middle, share);
                nearest[pieces[n].strand] = std::min(nearest[pieces[n].strand], away[n]);
                least = std::min(least, away[n]);
            }
            for (size_t n = 0; n < pieces.size(); ++n) {
                const uint32_t strand = pieces[n].strand;
                if (away[n] < nearest[strand] + reach && away[n] < least + reach + 1.5f * strands[strand].blend) cells[i].push_back(pieces[n]);
            }
        }
    }

    const std::vector<FleshField::Piece> &FleshField::near(const glm::vec3 &p) const {
        const glm::vec3 at = (p - low) / cell;
        const bool inside = glm::all(glm::greaterThanEqual(at, glm::vec3(0.0f))) && glm::all(glm::lessThan(at, glm::vec3(size)));
        if (!inside) return pieces;
        const glm::ivec3 k = glm::ivec3(at);
        return cells[(static_cast<size_t>(k.z) * size.y + k.y) * size.x + k.x];
    }

    float FleshField::distanceTo(const Piece &piece, const glm::vec3 &p, float &share) {
        const glm::vec3 to = p - piece.from;
        share = std::clamp(glm::dot(to, piece.way) / piece.square, 0.0f, 1.0f);
        const float wide = piece.wide0 + (piece.wide1 - piece.wide0) * share, thick = piece.high0 + (piece.high1 - piece.high0) * share;
        glm::vec3 off = to - share * piece.way;

        // the ellipse as a circle, and back by the steepness
        const float squeeze = thick / wide;
        const float straight = off.x * squeeze;
        const float length = std::sqrt(straight * straight + off.y * off.y + off.z * off.z);
        off.x = straight * squeeze;
        const float steep = length > 1e-6f ? glm::length(off) / length : std::max(squeeze, 1.0f);
        return (length - thick) / std::max(steep, 0.2f);
    }

    float FleshField::distance(const glm::vec3 &p) const {
        const std::vector<Piece> &list = near(p);
        float sum = 1e9f, nearest = 1e9f, share = 0;

        // the pieces of a strand follow each other
        for (size_t i = 0; i < list.size(); ++i) {
            nearest = std::min(nearest, distanceTo(list[i], p, share));
            if (i + 1 < list.size() && list[i + 1].strand == list[i].strand) continue;
            const float blend = strands[list[i].strand].blend, both = blend - std::abs(sum - nearest);
            sum = std::min(sum, nearest);
            if (both > 0.0f) sum -= both * both * both / (6.0f * blend * blend);
            nearest = 1e9f;
        }

        // the soles are flat
        return std::max(sum, -p.y);
    }

    glm::vec3 FleshField::normal(const glm::vec3 &p) const {

        // over the small folds between the pieces
        const float STEP = 0.1f * cell;

        // at the corners of a tetrahedron
        constexpr std::array<glm::vec3, 4> CORNERS = {glm::vec3(1, -1, -1), {-1, -1, 1}, {-1, 1, -1}, {1, 1, 1}};
        glm::vec3 slope = {};
        for (const glm::vec3 &corner: CORNERS) slope += corner * distance(p + 0.7f * STEP * corner);
        const float length = glm::length(slope);
        return length > 1e-9f ? slope / length : glm::vec3(0.0f, 1.0f, 0.0f);
    }

    glm::vec3 FleshField::onSkin(glm::vec3 p, const int32_t rounds) const {
        for (int32_t i = 0; i < rounds; ++i) p -= 0.9f * distance(p) * normal(p);
        return p;
    }

    FleshField::Weights FleshField::weights(const glm::vec3 &p) const {
        struct Near {
            float distance = 1e9f;
            float along = 0;
        };
        std::array<Near, MOST_STRANDS> nearest = {};
        float least = 1e9f;
        for (const Piece &piece: near(p)) {
            float share = 0;
            const float away = distanceTo(piece, p, share);
            if (away < nearest[piece.strand].distance) nearest[piece.strand] = {away, piece.along0 + (piece.along1 - piece.along0) * share};
            least = std::min(least, away);
        }
        std::array<float, BONES> sums = {};
        for (size_t s = 0; s < strands.size(); ++s) {
            const std::vector<Flesh::Node> &nodes = strands[s].nodes;
            const auto node = static_cast<int32_t>(std::lround(nearest[s].along));

            // thin flesh does not pull at the bones around it
            const float reach = std::min(1.5f * strands[s].blend, 0.8f * nodes[node].high), rest = 1.0f - (nearest[s].distance - least) / reach;
            if (rest <= 0.0f) continue;
            const float strength = rest * rest;

            // around a node one bone takes over from the other
            const float along = nearest[s].along;
            const int32_t last = static_cast<int32_t>(nodes.size()) - 1;
            const int32_t before = std::clamp(node - 1, 0, std::max(last - 1, 0)), after = std::min(node, last);
            const float length = std::max(glm::distance(nodes[before].at, nodes[std::min(before + 1, last)].at), glm::distance(nodes[after].at, nodes[std::min(after + 1, last)].at));
            const float turn = std::clamp(1.3f * nodes[node].high / std::max(length, 1e-3f), 0.12f, 0.5f);
            const float share = glm::smoothstep(-turn, turn, along - static_cast<float>(node));
            sums[static_cast<size_t>(nodes[before].bone)] += strength * (1.0f - share);
            sums[static_cast<size_t>(nodes[after].bone)] += strength * share;
        }
        return strongest(sums);
    }

    FleshField::Weights FleshField::strongest(std::array<float, BONES> sums) {
        Weights out;
        float total = 0;
        for (size_t k = 0; k < out.bones.size(); ++k) {
            const auto best = std::ranges::max_element(sums);
            out.bones[k] = static_cast<uint8_t>(best - sums.begin());
            out.shares[k] = *best;
            total += *best;
            *best = 0.0f;
        }
        for (float &share: out.shares) share /= std::max(total, 1e-9f);
        return out;
    }
} // namespace merutilm::biome
