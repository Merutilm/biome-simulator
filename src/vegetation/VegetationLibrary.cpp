//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#include "VegetationLibrary.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vulkan-helper/engine/executor/ScopedNewCommandBufferExecutor.hpp>
#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>
#include <vulkan-helper/util/BufferImageContextUtils.hpp>
#include <vulkan-helper/util/Constants.hpp>
#include "../terrain/Density.hpp"
#include "../terrain/Wind.hpp"
#include "CavePlacement.hpp"
#include "PlantPlacement.hpp"
#include "RuinPlacement.hpp"

namespace merutilm::biome {

    static_assert(VegetationLibrary::CELL_SIZE == PLANT_CELL && VegetationLibrary::CELL_SIZE == CAVE_CELL);

    namespace {
        /** Frustum planes (normalized) from a camera-relative view-projection (Vulkan clip space, z in [0, w]). */
        std::array<glm::vec4, 6> frustumPlanes(const glm::mat4 &m) {
            const glm::mat4 t = glm::transpose(m); // rows of m
            const glm::vec4 r0 = t[0], r1 = t[1], r2 = t[2], r3 = t[3];
            std::array<glm::vec4, 6> p = {r3 + r0, r3 - r0, r3 + r1, r3 - r1, r2, r3 - r2};
            for (glm::vec4 &plane: p) plane /= glm::length(glm::vec3(plane));
            return p;
        }

        bool sphereVisible(const std::array<glm::vec4, 6> &planes, const glm::vec3 c, const float r) {
            for (const glm::vec4 &p: planes) {
                if (glm::dot(glm::vec3(p), c) + p.w < -r) return false;
            }
            return true;
        }

        constexpr VkMemoryPropertyFlags HOST = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

        /** Rhombus with the area, the centre and the spread of the leaves on a card, in its uv. */
        struct LeafOutline {
            glm::vec2 centre;
            glm::vec2 extent;
        };

        // measured on bakeLeafCard: the leaves cover 29, 17 and 14 % of the card
        constexpr std::array<LeafOutline, 3> LEAF_OUTLINES = {{{{0.525f, 0.488f}, {0.323f, 0.455f}},
                                                               {{0.508f, 0.454f}, {0.234f, 0.358f}},
                                                               {{0.535f, 0.492f}, {0.139f, 0.516f}}}};

        /**
         * Positions of a mesh as shadow rays see it: they do not look at the texture, so that a leaf card shrinks to
         * the area of its leaves. The order of the vertices stays, the triangles are the ones of the drawn mesh.
         */
        std::vector<glm::vec3> shadowPositions(const VegetationMesh &mesh) {
            std::vector<glm::vec3> positions(mesh.vertices.size());
            std::ranges::transform(mesh.vertices, positions.begin(), &VegetationVertex::position);
            for (size_t i = 0; i + 3 < positions.size(); ++i) {
                const uint32_t packed = mesh.vertices[i].packed;
                const uint32_t corner = packed >> 26 & 3u, card = packed >> 28 & 3u;
                if (packed >> 30 != static_cast<uint32_t>(VegetationMaterial::LEAF) || card == 3u || corner != 0u) continue;

                // corners (0, 0), (1, 0), (1, 1), (0, 1): lower, right, upper and left point of the rhombus
                const glm::vec3 origin = positions[i], u = positions[i + 1] - origin, v = positions[i + 3] - origin;
                const auto &[centre, extent] = LEAF_OUTLINES[card];
                const glm::vec3 middle = origin + u * centre.x + v * centre.y;
                positions[i] = middle - v * extent.y;
                positions[i + 1] = middle + u * extent.x;
                positions[i + 2] = middle + v * extent.y;
                positions[i + 3] = middle - u * extent.x;
            }
            return positions;
        }
    } // namespace

    VegetationLibrary::VegetationLibrary(vkh::Engine &engine, const uint32_t worldSeed) :
        engine(engine), seed(worldSeed), commandPool(engine.getCore(), vkh::QueueType::BACKGROUND_COMPUTE),
        blasBuilder(engine.getCore(), commandPool) {
        vkh::Core &core = engine.getCore();
        vertexBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(VegetationVertex) * VERTEX_CAPACITY,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                vkh::AccelerationStructureUtils::GEOMETRY_INPUT_USAGE,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                       .sharedByQueues = true});
        indexBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(uint32_t) * INDEX_CAPACITY,
                       .usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                vkh::AccelerationStructureUtils::GEOMETRY_INPUT_USAGE,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                       .sharedByQueues = true});
        instanceBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(VegetationInstanceGpu) * Constants::MAX_VEGETATION_DRAWS *
                               vkh::Constants::MAX_FRAMES_IN_FLIGHT,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       .properties = HOST});
        vkh::BufferContext::mapMemory(core, instanceBuffer);
        meshes.resize(meshIndex(static_cast<uint32_t>(defaultSpecies().size()), 0, 0));
        if (const char *clear = std::getenv("BIOME_SIM_CLEAR_RADIUS")) clearRadius = static_cast<float>(std::atof(clear));
        worker = std::thread([this] { workerLoop(); });
        meshWorker = std::thread([this] { meshWorkerLoop(); });
    }

    VegetationLibrary::~VegetationLibrary() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        wake.notify_all();
        meshWake.notify_all();
        worker.join();
        meshWorker.join();
        vkh::Core &core = engine.getCore();
        core.getLogicalDevice().waitDeviceIdle();
        for (const auto &[index, created]: finishedMeshes) {
            meshes[index] = created;
        }
        for (Mesh &m: meshes) {
            if (m.blas.valid()) vkh::AccelerationStructureContext::destroyContext(core, m.blas);
        }
        for (auto *b: {&vertexBuffer, &indexBuffer, &instanceBuffer}) vkh::BufferContext::destroyContext(core, *b);
    }

    // ---------------- placement ----------------

    std::vector<VegetationLibrary::Instance> VegetationLibrary::placeCell(const uint32_t seed, const CellKey &key,
                                                                          const Layer layer) {
        std::vector<Instance> out;
        if (layer == Layer::CAVES) {
            for (const CaveObject &d: placeCaveObjects(seed, {key.x, key.y, key.z})) {
                out.push_back({.position = d.position,
                               .yaw = d.yaw,
                               .scale = d.radius,
                               .tint = d.tint,
                               .species = static_cast<uint16_t>(caveSpecies(d.kind)),
                               .variant = d.variant,
                               .layer = layer,
                               .stretch = d.length / d.radius});
            }
            return out;
        }
        std::vector<Plant> plants = placePlants(seed, {key.x, key.z}, layer == Layer::SHRUBS);
        if (layer == Layer::TREES) {
            const std::vector<Plant> ruins = placeRuins(seed, {key.x, key.z});
            plants.insert(plants.end(), ruins.begin(), ruins.end());
        }

        // [water] stones in the water: SHRUBS

        // [life] burrows: SHRUBS

        for (const Plant &p: plants) {
            out.push_back({.position = p.position,
                           .yaw = p.yaw,
                           .scale = p.scale,
                           .tint = p.tint,
                           .species = p.species,
                           .variant = p.variant,
                           .layer = layer,

                           // [trees] damp, temperature

                           .slope = p.slope,
                           .ground = p.ground,
                           .soil = p.soil,

                           .snow = p.snow,
                           .frozen = p.frozen,

                          });
        }
        return out;
    }

    void VegetationLibrary::workerLoop() {
        while (true) {
            Job job{};
            {
                std::unique_lock lock(mutex);
                wake.wait(lock, [this] { return stopping || !jobs.empty(); });
                if (stopping) return;
                job = jobs.front();
                jobs.pop_front();
                ++busy;
            }
            Finished result = {.job = job};
            if (job.layer == Layer::GROUND) result.things = placeGroundThings(seed, {job.key.x, job.key.z});
            else result.instances = placeCell(seed, job.key, job.layer);
            {
                std::lock_guard lock(mutex);
                finished.push_back(std::move(result));
                --busy;
            }
        }
    }

    void VegetationLibrary::meshWorkerLoop() {
        while (true) {
            uint32_t index = 0;
            {
                std::unique_lock lock(mutex);
                meshWake.wait(lock, [this] { return stopping || !meshJobs.empty(); });
                if (stopping) return;
                index = meshJobs.front();
                meshJobs.pop_front();
            }
            const Mesh created = createMesh(index);
            std::lock_guard lock(mutex);
            finishedMeshes.emplace_back(index, created);
        }
    }

    void VegetationLibrary::updateMeshes() {
        std::deque<std::pair<uint32_t, Mesh>> created;
        {
            std::lock_guard lock(mutex);
            for (const uint32_t index: wantedMeshes) {
                if (requestedMeshes.insert(index).second) meshJobs.push_back(index);
            }
            created.swap(finishedMeshes);
        }
        meshWake.notify_one();
        for (const auto &[index, mesh]: created) {
            installMesh(index, mesh);
            wantedMeshes.erase(index);
            requestedMeshes.erase(index);
        }
    }

    void VegetationLibrary::update(const glm::dvec3 &camera, const double cameraDepth) {
        // merge finished cells
        {
            std::lock_guard lock(mutex);
            for (auto &[job, instances, things]: finished) {
                const auto layer = static_cast<size_t>(job.layer);
                if (!requested[layer].contains(job.key)) continue;
                // prefetch: every LOD of the (species, variant) pairs of the cell (generated before they are drawn)
                for (const Instance &in: instances) {
                    for (uint32_t lod = 0; lod < TREE_LODS; ++lod) {
                        const uint32_t index = meshIndex(in.species, in.variant, lod);
                        if (!meshes[index].generated) wantedMeshes.insert(index);
                    }
                }
                Cell &cell = cells[layer][job.key];
                cell.instances = std::move(instances);
                cell.things = std::move(things);
            }
            finished.clear();
        }
        if (placementEnabled && explicitInstances.empty()) {
            const auto cx = static_cast<int32_t>(std::floor(camera.x / CELL_SIZE));
            const auto cy = static_cast<int32_t>(std::floor(camera.y / CELL_SIZE));
            const auto cz = static_cast<int32_t>(std::floor(camera.z / CELL_SIZE));
            std::vector<std::pair<double, Job>> wanted;
            std::unordered_set<CellKey, CellHash> keep[LAYERS];
            const auto visit = [&](const CellKey key, const Layer layer, const double d, const double radius) {
                if (d > radius + CELL_SIZE) return; // hysteresis: keep one extra cell
                keep[static_cast<size_t>(layer)].insert(key);
                if (d <= radius && !requested[static_cast<size_t>(layer)].contains(key)) wanted.push_back({d, {key, layer}});
            };
            for (const Layer layer: {Layer::TREES, Layer::SHRUBS, Layer::GROUND}) {
                const double radius = layer == Layer::GROUND ? GROUND_RADIUS : layer == Layer::SHRUBS ? SHRUB_RADIUS : TREE_RADIUS;

                // out of sight from the caves and from high above
                if (layer == Layer::GROUND && std::abs(cameraDepth) > GROUND_MAX_DEPTH) continue;
                const int32_t r = static_cast<int32_t>(std::ceil(radius / CELL_SIZE)) + 1;
                for (int32_t dz = -r; dz <= r; ++dz) {
                    for (int32_t dx = -r; dx <= r; ++dx) {
                        const double ox = (cx + dx + 0.5) * CELL_SIZE - camera.x, oz = (cz + dz + 0.5) * CELL_SIZE - camera.z;
                        const double d = std::sqrt(ox * ox + oz * oz) - CELL_SIZE * 0.71;
                        visit({cx + dx, 0, cz + dz}, layer, d, radius);
                    }
                }
            }
            if (cameraDepth > -CAVE_MAX_ALTITUDE) {
                constexpr int32_t R = 3; // CAVE_RADIUS plus the extra cell
                for (int32_t dy = -R; dy <= R; ++dy) {
                    for (int32_t dz = -R; dz <= R; ++dz) {
                        for (int32_t dx = -R; dx <= R; ++dx) {
                            const CellKey key = {cx + dx, cy + dy, cz + dz};
                            const glm::dvec3 centre = (glm::dvec3(key.x, key.y, key.z) + 0.5) * CELL_SIZE;
                            visit(key, Layer::CAVES, glm::length(centre - camera) - CELL_SIZE * 0.71, CAVE_RADIUS);
                        }
                    }
                }
            }
            for (size_t layer = 0; layer < LAYERS; ++layer) {
                std::erase_if(cells[layer], [&](const auto &kv) { return !keep[layer].contains(kv.first); });
                std::erase_if(requested[layer], [&](const CellKey &k) { return !keep[layer].contains(k); });
            }
            std::sort(wanted.begin(), wanted.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
            if (!wanted.empty()) {
                std::lock_guard lock(mutex);
                // re-prioritise: drop queued jobs that are no longer wanted
                std::erase_if(jobs, [&](const Job &j) { return !keep[static_cast<size_t>(j.layer)].contains(j.key); });
                for (const auto &[d, job]: wanted) {
                    requested[static_cast<size_t>(job.layer)].insert(job.key);
                    jobs.push_back(job);
                }
                // first what is in sight: the caves for a camera in them, otherwise the plants
                const bool inCaves = cameraDepth > IN_CAVES_DEPTH;
                std::ranges::stable_partition(jobs, [inCaves](const Job &j) { return (j.layer == Layer::CAVES) == inCaves; });
            }
            wake.notify_one();
        }

        updateMeshes();
        {
            std::lock_guard lock(mutex);
            stats.pendingJobs = static_cast<uint32_t>(jobs.size()) + busy + static_cast<uint32_t>(finished.size());
        }
        stats.pendingMeshes = static_cast<uint32_t>(wantedMeshes.size());
        stats.instances = 0;
        stats.treeCells = static_cast<uint32_t>(cells[0].size());
        stats.shrubCells = static_cast<uint32_t>(cells[1].size());
        stats.caveCells = static_cast<uint32_t>(cells[2].size());
        for (const auto &layer: cells) for (const auto &[key, cell]: layer) stats.instances += cell.instances.size();
    }

    bool VegetationLibrary::settled() {
        std::lock_guard lock(mutex);
        return jobs.empty() && busy == 0 && finished.empty() && wantedMeshes.empty();
    }

    void VegetationLibrary::clearCells() {
        std::lock_guard lock(mutex);
        jobs.clear();
        finished.clear();
        for (auto &c: cells) c.clear();
        for (auto &r: requested) r.clear();
    }

    // ---------------- meshes ----------------

    VegetationMesh VegetationLibrary::generateMesh(const uint32_t index) const {
        const uint32_t lod = index % MESH_SLOTS;
        const uint32_t variant = index / MESH_SLOTS % 4;
        const uint32_t species = index / MESH_SLOTS / 4;

        if (lod == SNOW_SLOT) return generateSnow(defaultSpecies()[species], seed, species, variant);

        if (lod == ROOT_SLOT || lod == ROOT_SLOT + 1) return generateRoots(defaultSpecies()[species], seed, species, variant, lod - ROOT_SLOT);

        // nothing on it
        if (lod >= TREE_LODS) return {};
        return generateTree(defaultSpecies()[species], seed, species, variant, lod);
    }

    VegetationLibrary::Mesh VegetationLibrary::createMesh(const uint32_t index) {
        const VegetationMesh generated = generateMesh(index);
        const std::lock_guard lock(uploadMutex);

        // without triangles: never asked again
        Mesh m = {};
        m.generated = true;
        if (verticesUsed + generated.vertices.size() > VERTEX_CAPACITY ||
            indicesUsed + generated.indices.size() > INDEX_CAPACITY) {
            std::fprintf(stderr, "[vegetation] pools full, %s k%u L%u skipped\n",
                         defaultSpecies()[index / MESH_SLOTS / 4].name.c_str(), index / MESH_SLOTS % 4, index % MESH_SLOTS);
            return m;
        }
        m.vertexOffset = verticesUsed;
        m.firstIndex = indicesUsed;
        m.indexCount = static_cast<uint32_t>(generated.indices.size());
        m.height = generated.height;
        m.radius = generated.radius;
        m.flexibility = generated.flexibility;
        m.form = generated.form;

        // [trees] cards near the eye

        m.boughs = generated.boughs;

        if (generated.triangles() > 0) uploadMesh(generated);
        verticesUsed += static_cast<uint32_t>(generated.vertices.size());
        indicesUsed += static_cast<uint32_t>(generated.indices.size());
        if (generated.triangles() > 0 && generated.castsShadow) {
            vkh::Core &core = engine.getCore();
            const std::vector<glm::vec3> positions = shadowPositions(generated);
            vkh::BufferContext outline = vkh::BufferContext::createContext(
                    core, {.size = sizeof(glm::vec3) * positions.size(),
                           .usage = vkh::AccelerationStructureUtils::GEOMETRY_INPUT_USAGE,
                           .properties = HOST});
            vkh::BufferContext::mapMemory(core, outline);
            vkh::BufferContext::fill(outline, positions);
            const vkh::TriangleGeometry geometry = {
                    .vertexAddress = vkh::BufferContext::getDeviceAddress(core, outline),
                    .vertexStride = sizeof(glm::vec3),
                    .maxVertex = static_cast<uint32_t>(generated.vertices.size() - 1),
                    .vertexFormat = VK_FORMAT_R32G32B32_SFLOAT,
                    .indexAddress = vkh::BufferContext::getDeviceAddress(core, indexBuffer) +
                                    static_cast<VkDeviceAddress>(m.firstIndex) * sizeof(uint32_t),
                    .indexType = VK_INDEX_TYPE_UINT32,
                    .primitiveCount = generated.triangles(),
                    .flags = VK_GEOMETRY_OPAQUE_BIT_KHR};
            m.blas = blasBuilder.build(std::span(&geometry, 1))[0];

            // the build has completed
            vkh::BufferContext::destroyContext(core, outline);
        }
        return m;
    }

    void VegetationLibrary::installMesh(const uint32_t index, const Mesh &created) {
        Mesh &m = meshes[index];
        if (m.generated) {
            // the lineup was faster than the worker
            vkh::AccelerationStructureContext unused = created.blas;
            vkh::AccelerationStructureContext::destroyContext(engine.getCore(), unused);
            return;
        }
        m = created;
        ++stats.meshes;
        stats.blasBytes += m.blas.size();
        stats.meshBytes = static_cast<uint64_t>(m.vertexOffset) * sizeof(VegetationVertex) + (static_cast<uint64_t>(m.firstIndex) + m.indexCount) * sizeof(uint32_t);
    }

    void VegetationLibrary::uploadMesh(const VegetationMesh &generated) {
        vkh::Core &core = engine.getCore();
        const auto staged = [&core]<typename T>(const std::vector<T> &data) {
            vkh::BufferContext staging = vkh::BufferContext::createContext(
                    core, {.size = sizeof(T) * data.size(), .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .properties = HOST});
            vkh::BufferContext::mapMemory(core, staging);
            vkh::BufferContext::fill(staging, data);
            return staging;
        };
        const vkh::BufferContext vertices = staged(generated.vertices);
        const vkh::BufferContext indices = staged(generated.indices);
        {
            const vkh::ScopedNewCommandBufferExecutor executor(core, commandPool);
            const vkh::CommandBuffer &commandBuffer = executor.getCommandBuffer();
            vkh::BufferImageContextUtils::cmdCopyBuffer(commandBuffer, vertices, vertexBuffer, sizeof(VegetationVertex) * verticesUsed);
            vkh::BufferImageContextUtils::cmdCopyBuffer(commandBuffer, indices, indexBuffer, sizeof(uint32_t) * indicesUsed);
            vkh::ScopedPipelineBarrierRecorder barrier(commandBuffer.getCommandBufferHandle());
            barrier.cmdMemoryBarrier(VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                                     VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR);
        }

        // the copy has completed
        vkh::BufferContext::destroyContext(core, vertices);
        vkh::BufferContext::destroyContext(core, indices);
    }

    VegetationLibrary::Mesh &VegetationLibrary::mesh(const uint32_t species, const uint32_t variant, const uint32_t lod) {
        const uint32_t index = meshIndex(species, variant, lod);
        if (!meshes[index].generated) installMesh(index, createMesh(index));
        return meshes[index];
    }

    void VegetationLibrary::placeLineup(const glm::dvec3 &centre, const uint32_t variants) {
        explicitInstances.clear();
        const auto &species = defaultSpecies();
        std::vector<uint32_t> order;
        for (uint32_t s = 0; s < species.size(); ++s) if (!species[s].understory && !species[s].cave) order.push_back(s);
        for (uint32_t s = 0; s < species.size(); ++s) if (species[s].understory || species[s].cave) order.push_back(s);
        constexpr double COLUMN = 24.0, ROW = 26.0;
        for (uint32_t c = 0; c < order.size(); ++c) {
            for (uint32_t k = 0; k < variants; ++k) {
                const double x = centre.x + (static_cast<double>(c) - (static_cast<double>(order.size()) - 1) * 0.5) * COLUMN;
                const double z = centre.z + static_cast<double>(k) * ROW;
                const float ground = calc::surface_height(static_cast<float>(x), static_cast<float>(z), seed);
                explicitInstances.push_back({.position = {x, ground - 0.3, z},
                                             .yaw = static_cast<float>(k) * 1.7f + static_cast<float>(c) * 0.6f,
                                             .scale = 1.0f,
                                             .tint = 1.0f,
                                             .species = static_cast<uint16_t>(order[c]),
                                             .variant = static_cast<uint8_t>(k % 4)});
            }
        }
    }

    // ---------------- per frame ----------------

    uint32_t VegetationLibrary::writeFrame(const uint32_t frameIndex, const glm::dvec3 &camera,
                                           const glm::ivec3 &cameraChunk0, const glm::mat4 &viewProjRelative,
                                           const float time, const float gale, VkAccelerationStructureInstanceKHR *tlasInstances, const uint32_t tlasCapacity) {
        const auto planes = frustumPlanes(viewProjRelative);
        const glm::dvec3 chunkOrigin = glm::dvec3(cameraChunk0) * Constants::CHUNK_SIZE0;
        struct Visible {
            float distance;
            uint32_t mesh;
            VegetationInstanceGpu gpu;

            // [trees] parent

        };
        static thread_local std::vector<Visible> visible;
        visible.clear();
        snowHosts.clear();
        uint32_t tlasCount = 0;
        stats.shadowCasters = 0;

        const auto process = [&](const Instance &in) {
            const glm::vec3 rel = glm::vec3(in.position - camera);
            const float distance = glm::length(rel);
            if (clearRadius > 0 && glm::length(glm::vec2(rel.x, rel.z)) < clearRadius) return;
            struct Range {
                float lod0, lod1, lod2, lod3, shadow, draw;
            };
            static constexpr Range RANGES[LAYERS] = {
                    {LOD0_DISTANCE, LOD1_DISTANCE, LOD2_DISTANCE, LOD3_DISTANCE, 1e9f, 1e9f},
                    {SHRUB_LOD0_DISTANCE, SHRUB_LOD1_DISTANCE, SHRUB_LOD1_DISTANCE, 1e9f, SHRUB_SHADOW_DISTANCE, static_cast<float>(SHRUB_RADIUS)},
                    {CAVE_LOD0_DISTANCE, CAVE_LOD1_DISTANCE, CAVE_LOD1_DISTANCE, 1e9f, CAVE_SHADOW_DISTANCE, 1e9f},

                    // GROUND: processGround
                    {}};
            const auto &[lod0, lod1, lod2, lod3, shadowDistance, drawDistance] = RANGES[static_cast<size_t>(in.layer)];
            if (distance > drawDistance) return;
            if (in.layer == Layer::TREES && explicitInstances.empty()) {
                // the direction the tree is turned to is random: it draws the lot
                const float turn = in.yaw / 6.2831853f;
                if (turn < glm::smoothstep(IMPOSTORS_FROM, IMPOSTORS_ONLY, glm::length(glm::vec2(rel.x, rel.z)))) return;
            }
            const TreeSpecies &species = defaultSpecies()[in.species];

            // the small mushrooms are the large ones scaled down: coarser meshes will do sooner
            const float seen = species.kind == InstanceKind::MUSHROOM ? distance / std::min(2.5f * in.scale, 1.0f) : distance;
            const uint32_t wantLod = seen < lod0 ? 0 : (seen < lod1 ? 1 : (seen < lod2 ? 2 : (seen < lod3 ? 3 : 4)));
            // pick the wanted LOD if ready, else the nearest ready one; request the wanted one
            uint32_t lod = wantLod;
            uint32_t index = meshIndex(in.species, in.variant, lod);
            if (!meshes[index].generated) {
                wantedMeshes.insert(index);
                bool found = false;
                for (const uint32_t alt: {wantLod == 4 ? 3u : 1u, 2u, 3u, 4u, 0u}) {
                    const uint32_t ai = meshIndex(in.species, in.variant, alt);
                    if (meshes[ai].generated && meshes[ai].indexCount > 0) {
                        lod = alt;
                        index = ai;
                        found = true;
                        break;
                    }
                }
                if (!found) return;
            }
            const Mesh &m = meshes[index];
            if (m.indexCount == 0) return;
            const float vertical = in.scale * in.stretch;
            const float height = m.height * vertical;
            const float radius = std::max(height * 0.5f, m.radius * in.scale);
            const glm::vec3 relChunk = glm::vec3(in.position - chunkOrigin);

            // below 0.5: the shader still reads the kind of a plant
            const InstanceKind kind = species.cave || species.kind >= InstanceKind::GROUND ? species.kind : species.rock ? InstanceKind::ROCK : InstanceKind::PLANT;
            const float flexible = kind == InstanceKind::PLANT ? std::min(m.flexibility * in.stretch * in.stretch, 2.0f) : 0.0f;

            // the shadows of the trees move with the wind
            const calc::TreeSway sway = calc::tree_sway({static_cast<float>(in.position.x), static_cast<float>(in.position.z)}, height, flexible, time, gale, distance);

            // shadow casters: near instances regardless of the frustum (off-screen trees shade the view)
            if (distance < shadowDistance && tlasCount < tlasCapacity) {
                const uint32_t shadowIndex = meshIndex(in.species, in.variant, lod1 < lod2 ? wantLod : std::min(wantLod, 1u));
                const Mesh &shadow = meshes[shadowIndex].blas.valid() ? meshes[shadowIndex] : meshes[index];
                if (shadow.blas.valid()) {
                    const bool glowing = species.kind == InstanceKind::CRYSTAL || species.kind == InstanceKind::MUSHROOM;
                    const float c = std::cos(in.yaw + sway.twist) * in.scale, s = std::sin(in.yaw + sway.twist) * in.scale;
                    const VkTransformMatrixKHR transform = {{{c, sway.lean.x * vertical, s, relChunk.x},
                                                             {0, vertical, 0, relChunk.y},
                                                             {-s, sway.lean.y * vertical, c, relChunk.z}}};
                    tlasInstances[tlasCount++] = vkh::AccelerationStructureUtils::makeInstance(
                            shadow.blas, transform,
                            Constants::VEGETATION_INSTANCE_BIT | (species.rock ? Constants::ROCK_INSTANCE_BIT : 0u) |
                                    (glowing ? Constants::GLOW_INSTANCE_BIT : 0u) | tlasCount,
                            Constants::VEGETATION_RAY_MASK);
                }
            }

            // [trees] rigid parts in the TLAS

            // sideways ones reach as far as they are high, in the direction they are turned to
            const float reach = 0.5f * height;
            const glm::vec3 middle = species.sideways ? reach * glm::vec3(std::cos(in.yaw), 0, -std::sin(in.yaw)) : glm::vec3(0, species.hanging ? -reach : reach, 0);
            if (!sphereVisible(planes, rel + middle, radius)) return;
            VegetationInstanceGpu gpu = {
                    .positionYaw = glm::vec4(relChunk, in.yaw),
                    .params = glm::vec4(in.scale, 4.0f * static_cast<float>(species.material) + in.tint, static_cast<float>(kind) + flexible / 5.0f, in.stretch)};

            // [trees] gpu.params: leaf shape, moss, reach of the twigs

            if (in.soil != UINT32_MAX) gpu.foot = glm::vec4(in.slope, in.ground, static_cast<float>(in.soil));

            gpu.lean = sway.lean;
            gpu.twist = sway.twist;
            gpu.snow = in.snow | (in.frozen ? 128u : 0u);

            visible.push_back({distance, index, gpu});

            // [trees] twigs and parts

            if (in.snow >= CUSHION_LOAD && distance < SNOW_HOSTS) {
                const uint32_t cushions = meshIndex(in.species, in.variant, SNOW_SLOT);
                if (!meshes[cushions].generated) {
                    wantedMeshes.insert(cushions);
                } else if (meshes[cushions].indexCount > 0) {
                    const std::vector<glm::vec4> &boughs = meshes[cushions].boughs;
                    if (!boughs.empty()) snowHosts.push_back({.position = in.position, .yaw = in.yaw, .scale = in.scale, .boughs = boughs});
                }
                if (meshes[cushions].indexCount > 0 && distance < CUSHIONS_GONE) {
                    if (const auto bare = bareBoughs.find(SnowHost::keyOf(in.position)); bare != bareBoughs.end()) gpu.snow |= bare->second << 8;

                    // the host bends them with it
                    const float stands = static_cast<float>(in.snow) * (1.0f - glm::smoothstep(CUSHIONS_FROM, CUSHIONS_GONE, distance));
                    gpu.params.y = 1.0f;
                    gpu.snow |= 1u << 24 | static_cast<uint32_t>(stands) << 25;
                    visible.push_back({distance, cushions, gpu});
                }
            }

            // [life] nests

        };

        // m, the foot of a plant without its scale, 0: not known yet
        const auto footOf = [this](const uint32_t species, const uint32_t variant) {
            for (const uint32_t lod: {0u, 1u, 2u, 3u, 4u}) {
                const Mesh &host = meshes[meshIndex(species, variant, lod)];
                if (host.generated && host.form.foot > 0.0f) return host.form.foot;
            }
            return 0.0f;
        };
        const auto processGround = [&](const GroundThing &thing) {
            const glm::vec3 rel = glm::vec3(thing.position - camera);
            const float distance = glm::length(rel);
            if (distance > thing.seen + GROUND_SINKS_OVER || (clearRadius > 0 && glm::length(glm::vec2(rel.x, rel.z)) < clearRadius)) return;
            uint32_t species = thing.host, variant = thing.variant, first = 0;
            float scale = thing.scale, stretch = 1.0f;

            // m, how far it goes down until nothing of it is left
            float depth = 0.07f;
            if (thing.part == GroundPart::MOUND) {
                if (thing.host != UINT16_MAX) scale *= footOf(thing.host, thing.hostVariant);
                if (scale <= 0.0f) return;
                const float height = thing.height * std::clamp(scale / 0.35f, 0.65f, 1.5f);
                species = moundSpecies(thing.mound, scale);
                stretch = height / scale;
                depth = 1.7f * height;
            } else if (thing.part == GroundPart::ROOTS) {
                variant = thing.hostVariant;
                first = ROOT_SLOT;
                depth = 0.25f;
            } else {
                species = mudPlatesSpecies();
            }
            const uint32_t lod = distance < GROUND_LOD0_DISTANCE ? 0 : 1;
            uint32_t index = meshIndex(species, variant, first + lod);
            if (!meshes[index].generated) {
                wantedMeshes.insert(index);
                index = meshIndex(species, variant, first + 1 - lod);
            }
            const Mesh &m = meshes[index];
            if (m.indexCount == 0 || !sphereVisible(planes, rel, m.radius * scale + 0.5f)) return;
            const InstanceKind kind = thing.part == GroundPart::ROOTS ? InstanceKind::ROOT : InstanceKind::GROUND;
            const float tint = 0.92f + 0.16f * std::abs(std::sin(40.0f * thing.yaw));
            const glm::vec3 relChunk = glm::vec3(thing.position - chunkOrigin);
            visible.push_back({distance, index,
                               {.positionYaw = glm::vec4(relChunk, thing.yaw),
                                .params = glm::vec4(scale, 4.0f * static_cast<float>(thing.material) + tint, static_cast<float>(kind), stretch),
                                .foot = glm::vec4(thing.ground.slope, thing.seen + 64.0f * std::round(100.0f * depth), static_cast<float>(thing.soil)),
                                .lean = glm::vec2(thing.ground.bend),
                                .twist = thing.ground.bend.z}});
        };

        if (!explicitInstances.empty()) {
            for (const Instance &in: explicitInstances) process(in);
        } else {
            for (const auto &layer: cells) for (const auto &[key, cell]: layer) {
                const std::vector<Instance> &instances = cell.instances;

                // cell-level frustum / distance skip for far cells
                const glm::vec3 centre = glm::vec3((key.x + 0.5) * CELL_SIZE - camera.x, 0.0, (key.z + 0.5) * CELL_SIZE - camera.z);
                const float d = glm::length(glm::vec2(centre.x, centre.z));
                if (d > ALL_CASTERS_DISTANCE + CELL_SIZE && !instances.empty()) {
                    const glm::vec3 c = glm::vec3(centre.x, static_cast<float>(instances.front().position.y - camera.y), centre.z);
                    if (!sphereVisible(planes, c, static_cast<float>(CELL_SIZE) * 0.71f + CASTER_MARGIN)) continue;
                }
                for (const Instance &in: instances) process(in);
                for (const GroundThing &thing: cell.things) processGround(thing);
            }
        }
        stats.shadowCasters = tlasCount;

        // near to far: the depth pass then rejects most of the hidden leaves before it cuts out their shapes
        std::ranges::sort(visible, {}, &Visible::distance);

        // group by mesh (counting sort, keeps the order within a mesh) and write this frame's slice
        auto *gpu = reinterpret_cast<VegetationInstanceGpu *>(instanceBuffer.mappedMemory) +
                    static_cast<size_t>(frameIndex) * Constants::MAX_VEGETATION_DRAWS;
        static thread_local std::vector<uint32_t> counts;
        counts.assign(meshes.size() + 1, 0);
        const size_t n = std::min<size_t>(visible.size(), Constants::MAX_VEGETATION_DRAWS);
        static thread_local std::vector<uint32_t> meshOrder; // by the nearest instance
        meshOrder.clear();
        for (size_t i = 0; i < n; ++i) {
            if (counts[visible[i].mesh + 1]++ == 0) meshOrder.push_back(visible[i].mesh);
        }
        for (size_t i = 1; i < counts.size(); ++i) counts[i] += counts[i - 1];
        frameDraws.clear();
        stats.drawnTriangles = 0;
        for (const uint32_t mIndex: meshOrder) {
            const uint32_t slot = mIndex % MESH_SLOTS;
            const uint32_t count = counts[mIndex + 1] - counts[mIndex];
            const Mesh &m = meshes[mIndex];
            frameDraws.push_back({m.indexCount, m.firstIndex, static_cast<int32_t>(m.vertexOffset), count,
                                  frameIndex * Constants::MAX_VEGETATION_DRAWS + counts[mIndex],
                                  slot >= OPAQUE_LOD && slot < TREE_LODS, slot == SNOW_SLOT});
            stats.drawnTriangles += static_cast<uint64_t>(m.indexCount / 3) * count;
        }
        static thread_local std::vector<uint32_t> cursor;
        cursor.assign(counts.begin(), counts.end() - 1);
        for (size_t i = 0; i < n; ++i) gpu[cursor[visible[i].mesh]++] = visible[i].gpu;
        stats.drawn = static_cast<uint32_t>(n);
        stats.draws = static_cast<uint32_t>(frameDraws.size());
        return tlasCount;
    }
} // namespace merutilm::biome
