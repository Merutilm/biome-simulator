//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "../render/MaterialLayers.hpp"
#include "../terrain/BiomeTable.hpp"
#include "LeafTwig.hpp"
#include "TrunkForm.hpp"
#include <glm/glm.hpp>

namespace merutilm::biome {

    /** 16-byte vegetation vertex (same layout as the terrain PackedVertex, so BLAS inputs look alike). */
    struct VegetationVertex {
        glm::vec3 position;
        // bits 0-15: normal (octahedral, snorm8 x2), 16-29: sqrt(albedo) R5 G5 B4, 30-31: material
        // (LEAF: the B4 bits hold the card corner (0-1) and texture variant (2-3, 3 = none); blue = 0.62 green)
        uint32_t packed;
    };
    static_assert(sizeof(VegetationVertex) == 16);

    enum class VegetationMaterial : uint32_t { BARK = 0, LEAF = 1, GLOW = 2, FLESH = 3 };

    struct VegetationMesh {
        std::vector<VegetationVertex> vertices;
        std::vector<uint32_t> indices;
        float height = 0;        // bounding extents (m), for placement / impostors
        float radius = 0;

        // how far the wind bends it: 1 for a trunk 45 times as high as thick (trunkFlexibility), 0 for what lies still
        float flexibility = 1;

        // false: not in the TLAS, no BLAS
        bool castsShadow = true;
        TrunkForm form = {};

        // xyz: where a bough can let its snow fall, w: m wide; generateSnow of the conifers only
        std::vector<glm::vec4> boughs = {};

        [[nodiscard]] uint32_t triangles() const { return static_cast<uint32_t>(indices.size() / 3); }
    };

    enum class TreeArchetype : uint32_t {
        SPACE_COLONIZATION, CONIFER, PALM, MUSHROOM, CACTUS, ROCK, LOG, DRIPSTONE, HEWN_STONE, BAMBOO, PRISMS, MINE_WORK,

        // ground
        MOUND, MUD_PLATES,

        // trees
        TWIG, TRUNK_PART,

        // life
        BURROW, NEST
    };
    enum class TrunkPart : uint8_t { STUB, KNOT, BRACKETS, CLIMBER, LIANA, COUNT };
    enum class MineWork : uint8_t { FRAME, BROKEN_FRAME, RAILS, CLIMBING_RAILS, WAGON };
    enum class DripstoneKind : uint8_t { STALACTITE, STALAGMITE, COLUMN };

    /** How an instance is shaded: VegetationInstance.params.z (vegetation_common.glsl). From WET_ROCK to TIMBER it stands in a cave. */
    enum class InstanceKind : uint8_t { PLANT, ROCK, WET_ROCK, ICE, CRYSTAL, MUSHROOM, DRY_ROCK, TIMBER, GROUND, ROOT, PART, TWIG };

    /** What placeCaveObjects places; the ones of ice in the order of the dripstones. */
    enum class CaveSpecies : uint8_t {
        STALACTITE, STALAGMITE, COLUMN, ICICLE, ICE_STALAGMITE, ICE_COLUMN,
        CRYSTAL, HANGING_CRYSTAL, BASALT_COLUMNS, MUSHROOM, BOULDER, WALL_CRYSTAL,

        // of the mines, all lie along +x: a frame of timber (whole, and with a broken cap), 4 m of rails (the second climbs by MINE_GRADE), a wagon
        TIMBER_FRAME, BROKEN_FRAME, RAILS, CLIMBING_RAILS, WAGON, COUNT
    };

    /** TIERS: flat pads of foliage at different heights around a trunk that goes on to the top (old pines). */
    enum class CrownShape : uint32_t { ELLIPSOID, UMBRELLA, COLUMN, DOME, TIERS };

    /** Parameters of one species (the global species pool of design §3.4 is a list of these). */
    struct TreeSpecies {
        std::string name;
        TreeArchetype archetype = TreeArchetype::SPACE_COLONIZATION;
        // size
        glm::vec2 height = {14, 20};          // total height range (m), sampled per variant
        float crownBase = 0.35f;              // crown starts at this fraction of the height
        float crownRadius = 0.35f;            // crown radius as a fraction of the height
        CrownShape crownShape = CrownShape::ELLIPSOID;
        // space colonization
        uint32_t attractors = 900;
        uint32_t stems = 1;                        // > 1: shrub, several stems fan out from the root (no trunk)
        float segment = 0.45f;                // growth step (m)
        float influence = 6.0f;               // in segments
        float kill = 2.2f;                    // in segments
        glm::vec3 tropism = {0, 0.25f, 0};    // added to every growth direction (up = phototropism)
        // wood
        float tipRadius = 0.012f;             // m
        float pipeExponent = 2.4f;            // da Vinci / pipe model: r^n = sum child r^n
        float slenderness = 45;               // most height / trunk diameter (single-stem trees, no palms)
        glm::vec3 barkColor = {0.30f, 0.24f, 0.18f};
        bool birchBark = false;               // white trunk and branches, dark red-brown twigs
        uint32_t material = MaterialLayer::BARK; // MaterialLayer of the bark, or of the rock
        // leaves
        glm::vec3 leafColor = {0.20f, 0.36f, 0.10f};
        float leafSize = 0.16f;               // m (half length)
        uint32_t leavesPerTip = 6;
        float leafRadiusLimit = 0.03f;        // nodes thinner than this carry leaves too
        int32_t targetTriangles = 30000;          // budget: leaves are thinned to stay under it
        bool needleLeaves = false;            // space-colonization tree with needle sprays (pines)
        bool leafless = false;                // dead trees
        // palm archetype (palms, tree ferns, yuccas)
        uint32_t fronds = 0;                       // 0: 18-24
        float frondLength = 0;                // 0: 3.5-5 m
        bool stiffFronds = false;             // yucca: straight sword leaves, no leaflets
        float trunkRadius = 0.24f;            // palm-type trunk base radius (m)
        // climate fitness (design §3.4): triangular in temperature (deg C) and humidity, (min, optimum, max)
        glm::vec3 temperature = {-60, 10, 60};
        glm::vec3 humidity = {0, 0.5f, 1};
        bool understory = false;              // placed by the shrub layer (dense, near the camera only)
        bool beachOnly = false;               // only on the beach (0.8 .. 3 m above the sea): driftwood
        bool mountainOnly = false;            // only on mountain flanks (scree), steeper ground allowed
        bool cave = false;                    // cave biomes only (never on the surface)

        // grows on the bottom of shallow water / drifts in deep water: only where a flora names it
        bool seaFloor = false;
        bool afloat = false;
        float abundance = 1.0f;               // placement weight multiplier (on top of the climate fitness)
        bool rock = false;                    // boulders: rock material (triplanar rock texture), any climate
        bool structure = false;               // part of a ruin, placed by placeRuins only
        // HEWN_STONE archetype
        glm::vec2 footprint = {1, 1};         // width (x) and depth (z), m
        bool drums = false;                   // round column of drums with a square capital, else a box
        bool broken = false;                  // no capital, a slanted fracture on top
        DripstoneKind dripstone = DripstoneKind::STALACTITE; // DRIPSTONE archetype only
        MineWork mineWork = MineWork::FRAME;                 // MINE_WORK archetype only
        InstanceKind kind = InstanceKind::PLANT;

        // grows down from a ceiling
        bool hanging = false;

        // grows out of a wall, toward +x
        bool sideways = false;

        // MOUND: MoundKind and which of the three sizes. MUD_PLATES: footprint = radius and size of a plate (m)
        uint32_t moundKind = 0;
        uint32_t moundSize = 0;

        // of the leaves on its cards; TWIG: of the twig
        LeafShape leafShape = LeafShape::OVATE;

        // TRUNK_PART archetype only
        TrunkPart trunkPart = TrunkPart::STUB;

    };

    /** Distance between the axes of the basalt columns (m); 19 of them make a patch (BASALT_COLUMNS). */
    static constexpr float BASALT_PITCH = 0.8f;

    /** Length of a piece of rails (m). */
    static constexpr float RAIL_LENGTH = 4.0f;

    /** Index of the opened twig of a leaf shape (not NEEDLES), or of a part of a trunk, in defaultSpecies(). */
    uint32_t twigSpecies(LeafShape shape);

    uint32_t partSpecies(TrunkPart part);

    /** Whether the leaf cards of a species open into twigs near the eye. */
    bool opensTwigs(const TreeSpecies &species);

    /** Index of a species of the caves in defaultSpecies(). */
    uint32_t caveSpecies(CaveSpecies species);

    /** A species of a biome that has its own list instead of what the climate brings. */
    struct FloraEntry {
        // index in defaultSpecies()
        uint32_t species;
        float weight;
    };

    /** The species of a biome; empty: those that fit the climate grow there. */
    const std::vector<FloraEntry> &floraOf(Biome biome);

    /** Climate fitness in [0, 1]: product of the triangular temperature and humidity responses. */
    float speciesFitness(const TreeSpecies &species, float temperature, float humidity);

    // 0: full, 1: ~1/7, 2: ~1/14, 3: ~1/45, 4: ~1/130 of the triangles (trees only)
    static constexpr uint32_t TREE_LODS = 5;

    // of the buffers for the meshes of all species at once: 96 and 72 MiB
    static constexpr uint32_t POOL_VERTICES = 6u << 20;
    static constexpr uint32_t POOL_INDICES = 18u << 20;

    // from this LOD on the leaves are opaque diamonds instead of alpha-tested cards
    static constexpr uint32_t OPAQUE_LOD = 3;

    /** The archetypes shown in the lineup (the full ~40-species pool is data for M8). */
    const std::vector<TreeSpecies> &defaultSpecies();

    /**
     * Roots at the foot of the tree that generateTree makes of the same species and variant, y = 0: the ground. Empty for what
     * has no thick trunk. lod: 0 or 1
     */
    VegetationMesh generateRoots(const TreeSpecies &species, uint32_t worldSeed, uint32_t speciesIndex, uint32_t variant, uint32_t lod);

    /**
     * Deterministic: same (worldSeed, species index, variant) -> same skeleton for every LOD. LOD 1 .. 4 drop thin
     * branches, use fewer tube sides and fewer, larger leaves (coverage kept), or decimate (rule-based archetypes).
     */
    VegetationMesh generateTree(const TreeSpecies &species, uint32_t worldSeed, uint32_t speciesIndex, uint32_t variant,
                                uint32_t lod = 0);

    /** The shape of a fallen trunk (TreeArchetype::LOG) along x, its foot at y = 0: m, without the scale of the plant. */
    struct FallenTrunk {
        // of its radius: how high the axis lies above the foot
        static constexpr float RISE = 0.8f;
        float length = 0;
        float radius = 0;
        float bend = 0;

        /** x, z of the axis, u: 0 .. 1 along it. */
        [[nodiscard]] glm::vec2 axis(const float u) const { return {(u - 0.5f) * length, bend * 4.0f * u * (1.0f - u)}; }

        [[nodiscard]] float radiusAt(const float u) const { return radius * (1.0f - 0.35f * u); }
    };

    /** The one that generateTree makes of the same species and variant. */
    FallenTrunk fallenTrunk(const TreeSpecies &species, uint32_t worldSeed, uint32_t speciesIndex, uint32_t variant);

    /**
     * The cushions of snow on the LOD 0 of generateTree; empty for a species that never stands in snow. The colour of a vertex: red
     * the bough it lies on (0 .. 15, 31: none), green its thickness (31: 0.16 m).
     */
    VegetationMesh generateSnow(const TreeSpecies &species, uint32_t worldSeed, uint32_t speciesIndex, uint32_t variant);

    // 0-3 meadow, 4 savanna, 5 tundra, 6 reed, 7 fern, 8-10 flowering, 11 seagrass, 12 lavender, 13 heather, 14 cotton grass
    static constexpr uint32_t GRASS_SPECIAL = 15;

    // from GRASS_SPECIAL on 4 meshes of each of 16 kinds: pieces on the ground, the last one water weed (tuftMesh in grass_tuft.glsl)
    static constexpr uint32_t GRASS_VARIANTS = GRASS_SPECIAL + 4 * 16;

    /** Grass tuft: 5 blades x 3 triangles (bent quad + tip), unit height (scaled per instance). */
    VegetationMesh generateGrassTuft(uint32_t worldSeed, uint32_t variant);
    static constexpr uint32_t GRASS_TUFT_TRIANGLES = 15;
} // namespace merutilm::biome
