//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "ChunkKey.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace merutilm::biome {

    namespace {
        // debug switch for before/after comparisons: BIOME_SIM_NO_TRANSITIONS=1 disables transition cells
        const bool TRANSITIONS_ENABLED = std::getenv("BIOME_SIM_NO_TRANSITIONS") == nullptr;
    } // namespace

    void MissingChunks::add(const ChunkKey &chunk) {
        places.insert({chunk.coord, chunk.level, ChunkKey::NO_HOLE});
        coarsest = std::max(coarsest, chunk.level);
        for (int32_t up = 0; chunk.level + up < levels; ++up) holders.insert({chunk.coord >> up, chunk.level + up, ChunkKey::NO_HOLE});
    }

    bool MissingChunks::overlap(const ChunkKey &chunk) const {
        if (holders.contains({chunk.coord, chunk.level, ChunkKey::NO_HOLE})) return true;
        bool within = false;
        for (int32_t up = 1; chunk.level + up <= coarsest; ++up) within = within || places.contains({chunk.coord >> up, chunk.level + up, ChunkKey::NO_HOLE});
        return within;
    }

    int32_t holeRelationAxis(const uint32_t relation, const int32_t axis) {
        return static_cast<int32_t>((relation >> (3 * axis)) & 7u) - 1;
    }

    uint32_t transitionCode(const uint32_t holeRelation) {
        if (holeRelation == ChunkKey::NO_HOLE || !TRANSITIONS_ENABLED) {
            return Constants::NO_TRANSITION;
        }
        int32_t faceAxis = -1;
        for (int32_t axis = 0; axis < 3; ++axis) {
            const int32_t r = holeRelationAxis(holeRelation, axis);
            if (r < 0 || r >= Constants::HOLE_CHUNKS) {
                if (faceAxis >= 0) {
                    return Constants::NO_TRANSITION; // touches the hole along an edge or a corner only
                }
                faceAxis = axis;
            }
        }
        if (faceAxis < 0) {
            return Constants::NO_TRANSITION; // inside the hole (never generated)
        }
        // below the hole on this axis -> the transition is on the chunk's max face
        const uint32_t face = 2u * faceAxis + (holeRelationAxis(holeRelation, faceAxis) < 0 ? 1u : 0u);
        uint32_t taper = 0;
        for (int32_t axis = 0; axis < 3; ++axis) {
            if (axis == faceAxis) {
                continue;
            }
            // the side neighbour shares this transition plane only while it still faces the hole
            const int32_t r = holeRelationAxis(holeRelation, axis);
            if (r == 0) taper |= 1u << (2 * axis);
            if (r == Constants::HOLE_CHUNKS - 1) taper |= 1u << (2 * axis + 1);
        }
        return face | taper << 8;
    }
} // namespace merutilm::biome
