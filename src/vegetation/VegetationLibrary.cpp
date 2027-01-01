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
#include <glm/gtc/matrix_transform.hpp>
#include "../terrain/Density.hpp"
#include "../terrain/Wind.hpp"
#include "CavePlacement.hpp"
#include "PlantPlacement.hpp"
#include "BurrowPlacement.hpp"
#include "NestPlacement.hpp"
#include "RuinPlacement.hpp"
#include "WaterStonePlacement.hpp"
#include "../wildlife/WildlifeMath.hpp"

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

        /** LOD of a part of a tree at a distance (m). */
        uint32_t partLod(const TrunkPart part, const float away) {
            const bool small = part == TrunkPart::KNOT || part == TrunkPart::STUB;
            return away < 9.0f ? 0 : away < 22.0f || small ? 1 : 2;
        }

        /** A number of its own for every tree. */
        uint64_t numberOf(const VegetationLibrary::Instance &tree) {
            const auto x = static_cast<uint64_t>(static_cast<int64_t>(std::floor(tree.position.x * 16.0))), z = static_cast<uint64_t>(static_cast<int64_t>(std::floor(tree.position.z * 16.0)));
            uint64_t h = x * 0x9E3779B97F4A7C15ull ^ (z * 0xC2B2AE3D27D4EB4Full + tree.species);
            h ^= h >> 31;
            h *= 0xBF58476D1CE4E5B9ull;
            return h ^ h >> 29;
        }

        /** The moss on the bark of a tree and of its roots, 0 .. 15. */
        float mossOf(const VegetationLibrary::Instance &tree) {
            const float lot = static_cast<float>(numberOf(tree) & 255u) / 255.0f;
            const float least = defaultSpecies()[tree.species].name == "이끼 낀 참나무" ? 0.7f * std::min(4.0f * tree.damp, 1.0f) : 0.0f;
            return std::round(15.0f * std::clamp(std::max(tree.damp * (0.35f + 0.65f * lot), least), 0.0f, 1.0f));
        }

        constexpr VkMemoryPropertyFlags HOST = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

        /**
         * Positions of a mesh as shadow rays see it: they do not look at the texture, so that a leaf card shrinks to
         * the area of its leaves. The order of the vertices stays, the triangles are the ones of the drawn mesh.
         */
        std::vector<glm::vec3> shadowPositions(const VegetationMesh &mesh, const LeafShape shape) {
            std::vector<glm::vec3> positions(mesh.vertices.size());
            std::ranges::transform(mesh.vertices, positions.begin(), &VegetationVertex::position);
            for (size_t i = 0; i + 3 < positions.size(); ++i) {
                const uint32_t packed = mesh.vertices[i].packed;
                const uint32_t corner = packed >> 26 & 3u, card = packed >> 28 & 3u;
                if (packed >> 30 != static_cast<uint32_t>(VegetationMaterial::LEAF) || card == 3u || corner != 0u) continue;

                // corners (0, 0), (1, 0), (1, 1), (0, 1): lower, right, upper and left point of the rhombus
                const glm::vec3 origin = positions[i], u = positions[i + 1] - origin, v = positions[i + 3] - origin;
                const auto &[centre, extent] = LEAF_OUTLINES[static_cast<size_t>(shape)];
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

        if (layer == Layer::SHRUBS) {
            for (const WaterStone &stone: placeWaterStones(seed, {key.x, key.z})) plants.push_back(stone.plant);
        }

        if (layer == Layer::SHRUBS) {
            const std::vector<Plant> burrows = placeBurrows(seed, {key.x, key.z});
            std::erase_if(plants, [&burrows](const Plant &p) {
                return std::ranges::any_of(burrows, [&p](const Plant &b) { return glm::distance(p.position, b.position) < BURROW_CLEARING; });
            });
            plants.insert(plants.end(), burrows.begin(), burrows.end());
        }

        for (const Plant &p: plants) {
            out.push_back({.position = p.position,
                           .yaw = p.yaw,
                           .scale = p.scale,
                           .tint = p.tint,
                           .species = p.species,
                           .variant = p.variant,
                           .layer = layer,
                           .tilt = p.tilt,

                           .damp = p.damp,
                           .temperature = p.temperature,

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
        shrubWebs.clear();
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

        if (index % MESH_SLOTS == 0 && opensTwigs(defaultSpecies()[index / MESH_SLOTS / 4])) m.cards = std::make_shared<const NearCards>(generated);

        m.boughs = generated.boughs;

        if (generated.triangles() > 0) uploadMesh(generated);
        verticesUsed += static_cast<uint32_t>(generated.vertices.size());
        indicesUsed += static_cast<uint32_t>(generated.indices.size());
        if (generated.triangles() > 0 && generated.castsShadow) {
            vkh::Core &core = engine.getCore();
            const std::vector<glm::vec3> positions = shadowPositions(generated, defaultSpecies()[index / MESH_SLOTS / 4].leafShape);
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

        // not what only stands on a tree
        const auto alone = [&species](const uint32_t s) { return species[s].kind < InstanceKind::PART; };
        for (uint32_t s = 0; s < species.size(); ++s) if (alone(s) && !species[s].understory && !species[s].cave) order.push_back(s);
        for (uint32_t s = 0; s < species.size(); ++s) if (alone(s) && (species[s].understory || species[s].cave)) order.push_back(s);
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

    // ---------------- twigs and parts ----------------

    const std::vector<TreePart> &VegetationLibrary::partsOn(const Instance &tree) {
        // the trees that were near long ago
        constexpr size_t MOST = 4096;
        if (treeParts.size() > MOST) treeParts.clear();
        const uint64_t number = numberOf(tree);
        const auto found = treeParts.find(number);
        if (found != treeParts.end()) return found->second;
        const Mesh &mesh = meshes[meshIndex(tree.species, tree.variant, 0)];
        return treeParts[number] = partsOf(defaultSpecies()[tree.species], mesh.form, static_cast<uint32_t>(number ^ number >> 32), tree.damp, tree.temperature);
    }

    bool VegetationLibrary::twigReady(const LeafShape shape) {
        bool ready = true;
        for (uint32_t k = 0; k < 8; ++k) {
            const uint32_t index = meshIndex(twigSpecies(shape), k % 4, k / 4);
            if (!meshes[index].generated) {
                wantedMeshes.insert(index);
                ready = false;
            }
        }
        return ready;
    }

    void VegetationLibrary::moveTwigReach(const glm::dvec3 &camera, const float time, std::vector<NearCard> &near) {
        // per s: a leaf that rises by itself must not be noticed. After a jump of the camera at once
        constexpr float SPEED = 0.6f;
        constexpr double JUMP = 5.0;
        float most = TWIG_REACH;
        if (near.size() > TWIG_BUDGET) {
            std::ranges::nth_element(near, near.begin() + TWIG_BUDGET, {}, &NearCard::lengths);
            most = near[TWIG_BUDGET].lengths / 1.02f;
        }
        const float passed = std::clamp(time - twigTime, 0.0f, 0.1f);
        twigReach = glm::distance(camera, twigEye) > JUMP ? most : std::min(most, twigReach + SPEED * passed);
        twigTime = time;
        twigEye = camera;
    }

    // ---------------- per frame ----------------

    namespace {
        uint32_t nestSpecies() {
            static const auto SPECIES = static_cast<uint32_t>(std::ranges::find(defaultSpecies(), TreeArchetype::NEST, &TreeSpecies::archetype) - defaultSpecies().begin());
            return SPECIES;
        }
    } // namespace

    std::vector<Web> VegetationLibrary::websNear(const glm::dvec3 &camera, const double reach) {
        // m, from the middle of a stone or a shrub to its web
        constexpr double LONG = 3.0;
        const auto &species = defaultSpecies();
        std::vector<Web> webs;
        const auto near = [&](const Layer layer, const auto &use) {
            const double wide = reach + LONG;
            const glm::ivec3 low = glm::floor((camera - wide) / CELL_SIZE), high = glm::floor((camera + wide) / CELL_SIZE);
            const auto &placed = cells[static_cast<size_t>(layer)];
            const bool deep = layer == Layer::CAVES;
            for (int32_t z = low.z; z <= high.z; ++z) {
                for (int32_t y = deep ? low.y : 0; y <= (deep ? high.y : 0); ++y) {
                    for (int32_t x = low.x; x <= high.x; ++x) {
                        const auto cell = placed.find({x, y, z});
                        if (cell == placed.end()) continue;
                        for (const Instance &in: cell->second.instances) {
                            const glm::dvec3 way = glm::abs(in.position - camera);
                            if (std::max({way.x, way.y, way.z}) < wide) use(in, cell->second.instances);
                        }
                    }
                }
            }
        };

        // a number that stays with the thing, wherever the camera is
        const auto diceOf = [](const Instance &in) { return calc::hash_lattice(glm::ivec3(glm::floor(in.position * 16.0)), 940u + 109u); };
        const auto add = [&](const std::optional<Web> &web) {
            if (web && glm::distance(web->at, camera) < reach) webs.push_back(*web);
        };
        near(Layer::SHRUBS, [&](const Instance &in, const std::vector<Instance> &) {
            const TreeSpecies &kind = species[in.species];
            const Mesh &m = meshes[meshIndex(in.species, in.variant, 0)];
            if (kind.seaFloor || kind.archetype != TreeArchetype::SPACE_COLONIZATION || kind.rock || !m.generated) return;
            const WebShrub shrub = {.foot = in.position, .yaw = in.yaw, .scale = in.scale, .stretch = in.stretch, .height = m.height, .radius = m.radius};
            const uint32_t dice = diceOf(in);
            if (!m.cards || !carriesWeb(shrub, dice)) return;

            // to look for the leaves takes long: once per shrub
            auto known = shrubWebs.find(dice);
            if (known == shrubWebs.end()) known = shrubWebs.emplace(dice, webInShrub(shrub, m.cards->all(), dice)).first;
            add(known->second);
        });
        near(Layer::CAVES, [&](const Instance &in, const std::vector<Instance> &) {
            if (in.species == caveSpecies(CaveSpecies::TIMBER_FRAME)) add(webInFrame(in.position, in.yaw, diceOf(in)));
        });
        near(Layer::TREES, [&](const Instance &in, const std::vector<Instance> &others) {
            const TreeSpecies &kind = species[in.species];

            // stones that lie across others are broader than high
            if (kind.archetype != TreeArchetype::HEWN_STONE || kind.footprint.x < 2.0f * kind.height.y) return;
            float gap = 0;
            for (const Instance &other: others) {
                const TreeSpecies &post = species[other.species];
                const auto away = static_cast<float>(glm::distance(glm::dvec2(other.position.x, other.position.z), glm::dvec2(in.position.x, in.position.z)));
                const bool holds = post.archetype == TreeArchetype::HEWN_STONE && post.height.x > 5.0f && away < 0.5f * kind.footprint.x;
                if (holds) gap = away - 0.5f * post.footprint.x;
            }
            add(webUnderLintel(in.position, in.yaw, gap, diceOf(in)));
        });
        std::ranges::sort(webs, {}, [&camera](const Web &web) { return glm::distance(web.at, camera); });
        return webs;
    }

    uint32_t VegetationLibrary::writeFrame(const uint32_t frameIndex, const glm::dvec3 &camera,
                                           const glm::ivec3 &cameraChunk0, const glm::mat4 &viewProjRelative,
                                           const float time, const float gale, VkAccelerationStructureInstanceKHR *tlasInstances, const uint32_t tlasCapacity) {
        const auto planes = frustumPlanes(viewProjRelative);
        const glm::dvec3 chunkOrigin = glm::dvec3(cameraChunk0) * Constants::CHUNK_SIZE0;
        static constexpr uint32_t NO_TREE = UINT32_MAX;
        struct Visible {
            float distance;
            uint32_t mesh;
            VegetationInstanceGpu gpu;

            // place in this list, given to those that have children (addChild), and the place of the parent
            uint32_t id = NO_TREE;
            uint32_t parent = NO_TREE;

            // of a heap: the ground under it
            const GroundRelief *relief = nullptr;
            float reach = 1;
        };
        static thread_local std::vector<Visible> visible;
        visible.clear();
        snowHosts.clear();
        uint32_t tlasCount = 0;
        stats.shadowCasters = 0;

        static thread_local std::vector<NearCard> nearCards;
        nearCards.clear();

        /**
         * Something that hangs on a tree or shrub and sways with it (KIND_PART, KIND_TWIG). parent: a copy of its entry, whose id is set; local, angle,
         * size: place in the unscaled frame of the tree, turn around the trunk and scale; radius: > 0 bent around a trunk that thick
         * (slope: change per m upward), < 0 hangs down so many metres, 0 rigid.
         */
        const auto addPart = [&](const Visible &parent, const uint32_t species, const uint32_t variant, const uint32_t lod, const glm::vec3 local, const float angle,
                                 const float size, const float radius, const float slope, const float tint, const glm::vec3 bark, const LeafShape shape) {
            const uint32_t index = meshIndex(species, variant, lod);
            if (!meshes[index].generated) wantedMeshes.insert(index);
            if (meshes[index].indexCount == 0) return;

            // steps of 2^-20, exact in the fraction of a number between 8 and 16
            const auto bent = static_cast<uint32_t>(std::lround(std::clamp(std::abs(radius) / (radius < 0 ? 16.0f : 4.0f), 0.0f, 1.0f) * 1023.0f));
            const auto sloping = static_cast<uint32_t>(std::lround((std::clamp(slope, -1.5f, 0.5f) + 1.5f) * 127.5f));
            const uint32_t bits = bent | sloping << 10 | (radius < 0 ? 1u << 18 : 0u);
            VegetationInstanceGpu gpu = parent.gpu;
            const uint32_t material = static_cast<uint32_t>(parent.gpu.params.y / 4.0f) & 63u;
            gpu.positionYaw = glm::vec4(local, angle);
            gpu.params = glm::vec4(size, 4.0f * static_cast<float>(material + 64u * static_cast<uint32_t>(shape)) + tint,
                                   static_cast<float>(InstanceKind::PART) + static_cast<float>(bits) / 1048576.0f, 0.0f);

            // no soil at its foot: the colour of the bark instead
            gpu.foot = glm::vec4(bark, -1.0f);
            visible.push_back({parent.distance, index, gpu});
            visible.back().parent = parent.id;
        };

        /** addPart for what has its own colours. */
        [[maybe_unused]] const auto addChild = [&](const Visible &parent, const uint32_t species, const uint32_t variant, const uint32_t lod, const glm::vec3 local, const float angle,
                                                   const float size, const float radius, const float tint) {
            addPart(parent, species, variant, lod, local, angle, size, radius, 0.0f, tint, glm::vec3(0.0f), LeafShape::OVATE);
        };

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

                    // what is tilted does not lean: tiltRotation in vegetation_common.glsl
                    const float flat = std::cos(in.tilt), rise = std::sin(in.tilt);
                    const VkTransformMatrixKHR transform = {{{c * flat, sway.lean.x * vertical - c * rise, s, relChunk.x},
                                                             {rise * in.scale, flat * vertical, 0, relChunk.y},
                                                             {-s * flat, sway.lean.y * vertical + s * rise, c, relChunk.z}}};
                    tlasInstances[tlasCount++] = vkh::AccelerationStructureUtils::makeInstance(
                            shadow.blas, transform,
                            Constants::VEGETATION_INSTANCE_BIT | (species.rock ? Constants::ROCK_INSTANCE_BIT : 0u) |
                                    (glowing ? Constants::GLOW_INSTANCE_BIT : 0u) | tlasCount,
                            static_cast<uint8_t>(Constants::VEGETATION_RAY_MASK | (species.rock ? Constants::ROCK_RAY_MASK : 0u)));
                }
            }

            const size_t nearBegin = nearCards.size();
            const std::vector<TreePart> *parts = nullptr;
            if (in.layer != Layer::CAVES && distance < PARTS_DISTANCE && meshes[meshIndex(in.species, in.variant, 0)].generated) {
                // cards that may open, also the ones behind the eye: turning around must not change the reach
                if (m.cards && lod == 0 && distance < std::max(height, 2.0f * radius) + TWIG_REACH * m.cards->longest() * in.scale && twigReady(species.leafShape)) {
                    static thread_local std::vector<NearCards::Near> found;
                    found.clear();
                    const float c = std::cos(in.yaw), s = std::sin(in.yaw);
                    const glm::vec3 eye = glm::vec3(-c * rel.x + s * rel.z, -rel.y, -s * rel.x - c * rel.z) / in.scale;
                    m.cards->within(eye, TWIG_REACH * 1.02f, found);
                    for (const auto &[card, lengths]: found) {
                        const glm::vec3 at = in.scale * card.centre;
                        nearCards.push_back({lengths, NO_TREE, m.vertexOffset + card.first, species.leafShape,
                                             rel + glm::vec3(c * at.x + s * at.z, at.y, -s * at.x + c * at.z), in.scale * card.length, at.y});
                    }
                }
                if (in.layer == Layer::TREES) parts = &partsOn(in);
            }

            // rigid parts, in the frame of their tree
            for (size_t k = 0; parts != nullptr && distance < PART_SHADOW_DISTANCE + radius && k < parts->size(); ++k) {
                const TreePart &part = (*parts)[k];
                if (part.part != TrunkPart::STUB && part.part != TrunkPart::BRACKETS) continue;

                // as the tree leans and turns: restPoint in tree_details.glsl
                glm::mat4 leaning = glm::translate(glm::mat4(1.0f), relChunk);
                leaning[1] = glm::vec4(sway.lean.x, 1.0f, sway.lean.y, 0.0f);
                const glm::mat4 tree = glm::scale(glm::rotate(leaning, in.yaw + sway.twist, glm::vec3(0, 1, 0)), glm::vec3(in.scale));
                const glm::mat4 place = glm::scale(tree * glm::rotate(glm::translate(glm::mat4(1.0f), part.local), part.angle, glm::vec3(0, 1, 0)), glm::vec3(part.size));
                const float away = glm::length(glm::vec3(place[3]) + glm::vec3(chunkOrigin - camera));

                // as it is drawn: rays from its surface would start inside of a coarser one
                const Mesh &mesh = meshes[meshIndex(partSpecies(part.part), part.variant, partLod(part.part, away))];
                if (away < PART_SHADOW_DISTANCE && mesh.blas.valid() && tlasCount < tlasCapacity) {
                    const glm::mat4 rows = glm::transpose(place);
                    VkTransformMatrixKHR transform;
                    std::memcpy(&transform, &rows, sizeof(transform));
                    tlasInstances[tlasCount++] = vkh::AccelerationStructureUtils::makeInstance(mesh.blas, transform, Constants::VEGETATION_INSTANCE_BIT | tlasCount,
                                                                                               Constants::VEGETATION_RAY_MASK);
                }
            }

            // sideways ones reach as far as they are high, in the direction they are turned to
            const float reach = 0.5f * height;
            const glm::vec3 middle = species.sideways ? reach * glm::vec3(std::cos(in.yaw), 0, -std::sin(in.yaw)) : glm::vec3(0, species.hanging ? -reach : reach, 0);
            if (!sphereVisible(planes, rel + middle, radius)) return;
            VegetationInstanceGpu gpu = {
                    .positionYaw = glm::vec4(relChunk, in.yaw),
                    .params = glm::vec4(in.scale, 4.0f * static_cast<float>(species.material) + in.tint, static_cast<float>(kind) + flexible / 5.0f, in.stretch)};

            if (kind == InstanceKind::PLANT) {
                // the reach of the twigs follows when it is known
                gpu.params.y += 4.0f * 64.0f * static_cast<float>(species.leafShape);
                gpu.params.w = mossOf(in);
            }

            // a log lies in the reach of the splashes with its whole height: they end lower on it
            const float lower = species.archetype == TreeArchetype::LOG ? 0.28f : 0.0f;
            if (in.soil != UINT32_MAX) gpu.foot = glm::vec4(in.slope, in.ground - lower, static_cast<float>(in.soil));

            gpu.lean = in.tilt != 0.0f ? glm::vec2(in.tilt, 0.0f) : sway.lean;
            gpu.twist = sway.twist;
            gpu.snow = in.snow | (in.frozen ? 128u : 0u);

            visible.push_back({distance, index, gpu});
            const size_t own = visible.size() - 1;

            if (nearCards.size() > nearBegin || (parts != nullptr && !parts->empty())) {
                visible.back().id = static_cast<uint32_t>(visible.size() - 1);
                const Visible tree = visible.back();
                for (size_t k = nearBegin; k < nearCards.size(); ++k) nearCards[k].tree = tree.id;
                for (size_t k = 0; parts != nullptr && k < parts->size(); ++k) {
                    const TreePart &part = (*parts)[k];
                    const float c = std::cos(in.yaw), s = std::sin(in.yaw);
                    const glm::vec3 at = in.scale * part.local;
                    const float away = glm::length(rel + glm::vec3(c * at.x + s * at.z, at.y, -s * at.x + c * at.z)), range = partRange(part.part);

                    // it shrinks into the trunk before it is left out
                    const float size = part.size * (1.0f - glm::smoothstep(0.75f, 1.0f, away / range));
                    if (size <= 0.0f) continue;
                    const bool leafy = part.part == TrunkPart::CLIMBER || part.part == TrunkPart::LIANA;
                    addPart(tree, partSpecies(part.part), part.variant, partLod(part.part, away), part.local, part.angle, size, part.radius,
                            part.slope, part.tint * in.tint, part.part == TrunkPart::BRACKETS ? glm::vec3(0.0f) : leafy ? glm::vec3(0.23f, 0.18f, 0.13f) : species.barkColor,
                            part.broad ? LeafShape::OVATE : LeafShape::NEEDLES);
                }
            }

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

                    // on stones and logs it is shaded like the snow of the ground, in crowns like leaves
                    const bool solid = species.rock || species.archetype == TreeArchetype::HEWN_STONE || species.archetype == TreeArchetype::LOG;
                    gpu.params.y = solid ? 5.0f : 1.0f;
                    gpu.snow |= 1u << 24 | static_cast<uint32_t>(stands) << 25;
                    visible.push_back({distance, cushions, gpu});
                }
            }

            const Mesh &finest = meshes[meshIndex(in.species, in.variant, 0)];
            if (in.layer == Layer::TREES && distance < NEST_REACH + height && finest.generated) {
                const std::optional<Nest> nest = nestIn(species, finest.form, finest.height, calc::hash_lattice(glm::ivec3(glm::floor(in.position * 16.0)), 940u + 108u));
                if (nest) {
                    const float c = std::cos(in.yaw), s = std::sin(in.yaw);
                    const glm::vec3 at = in.scale * nest->at;
                    const float away = glm::length(rel + glm::vec3(c * at.x + s * at.z, at.y, -s * at.x + c * at.z));
                    visible[own].id = static_cast<uint32_t>(own);
                    const float size = nest->size * (1.0f - glm::smoothstep(NEST_WHOLE, NEST_REACH, away));

                    // of its own material, not of the bark of the tree
                    Visible host = visible[own];
                    host.gpu.params.y = 4.0f * static_cast<float>(defaultSpecies()[nestSpecies()].material);

                    // little snow falls through its twigs
                    host.gpu.snow = in.snow * in.snow / 127u | (in.frozen ? 128u : 0u);
                    if (size > 0.0f) addChild(host, nestSpecies(), nest->variant, 0, nest->at, nest->turn, size, 0.0f, 1.0f);
                }
            }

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
            float scale = thing.scale, stretch = 1.0f, tint = 0.92f + 0.16f * std::abs(std::sin(40.0f * thing.yaw));
            uint32_t covering = thing.material, snow = thing.snow | (thing.frozen ? 128u : 0u);

            // m, how far it goes down until nothing of it is left
            float depth = 0.07f;
            if (thing.part == GroundPart::MOUND) {
                if (thing.host != UINT16_MAX) scale *= footOf(thing.host, thing.hostVariant);
                if (scale <= 0.0f) return;
                const float height = thing.height * std::clamp(scale / 0.35f, 0.65f, 1.5f);
                species = moundSpecies(thing.mound, scale);
                stretch = height / scale;
                depth = 1.7f * height;

                // its rim is the ground it lies on, in its colour: MaterialLayer + 1 of that behind the own one. Only leaves and snow lie on
                // something else: where two biomes meet the soil may name the other one
                tint = 1.0f;
                const bool covers = thing.material == MaterialLayer::LITTER || thing.material == MaterialLayer::SNOW;
                covering += 64u * ((covers ? groundLayer(static_cast<Biome>(thing.soil >> ((thing.soil >> 12 & 63u) > 31u ? 6 : 0) & 63u)) : thing.material) + 1u);
            } else if (thing.part == GroundPart::ROOTS) {
                variant = thing.hostVariant;
                first = ROOT_SLOT;
                depth = 0.25f;
                tint = thing.tint;
                stretch = mossOf({.position = thing.position, .species = thing.host, .damp = thing.damp});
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
            const glm::vec3 relChunk = glm::vec3(thing.position - chunkOrigin);
            visible.push_back({distance, index,
                               {.positionYaw = glm::vec4(relChunk, thing.yaw),
                                .params = glm::vec4(scale, 4.0f * static_cast<float>(covering) + tint, static_cast<float>(kind), stretch),
                                .foot = glm::vec4(thing.ground.slope, thing.seen + 64.0f * std::round(100.0f * depth), static_cast<float>(thing.soil)),
                                .lean = glm::vec2(thing.ground.bend),
                                .twist = thing.ground.bend.z,
                                .snow = snow}});
            if (thing.part != GroundPart::MOUND) return;
            visible.back().relief = &thing.relief;
            visible.back().reach = std::min(1.0f, MOUND_REACH / (std::max(m.radius - 1.0f, 0.01f) * scale));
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

        // the nearest cards give way to twigs
        moveTwigReach(camera, time, nearCards);
        for (const NearCard &card: nearCards) {
            if (card.tree == NO_TREE || card.lengths >= twigReach * 1.02f) continue;

            // also when none of its open cards is in the picture: the wind may carry one into it
            float &reach = visible[card.tree].gpu.params.w;
            reach = std::floor(reach) + twigReach / 8.0f;
            if (sphereVisible(planes, card.centre, 0.8f * card.length + 0.35f * std::max(card.height, 0.0f) * (0.15f + gale))) {
                const VegetationInstanceGpu tree = visible[card.tree].gpu;
                VegetationInstanceGpu gpu = tree;
                gpu.positionYaw = glm::vec4(static_cast<float>(card.first), 0.0f, 0.0f, 0.0f);
                gpu.params.z = static_cast<float>(InstanceKind::TWIG);
                gpu.foot.w = -1.0f;
                visible.push_back({glm::length(card.centre), meshIndex(twigSpecies(card.shape), card.first / 4 % 4, card.lengths < TWIG_LOD0_REACH ? 0 : 1), gpu});
                visible.back().parent = card.tree;
            }
        }

        // near plants on which the shadow of an animal may fall. Twigs and parts ask their tree, cushions have no room for it
        constexpr float SHADED_PLANTS = 60.0f;
        for (Visible &one: visible) {
            if (animals.empty() || one.distance > SHADED_PLANTS || one.parent != NO_TREE || (one.gpu.snow & 1u << 24) != 0) continue;
            const Mesh &m = meshes[one.mesh];

            // mounds and roots have other numbers in the place of the stretch
            const float scale = one.gpu.params.x, high = m.height * scale * (one.gpu.params.z < static_cast<float>(InstanceKind::GROUND) ? std::max(one.gpu.params.w, 1.0f) : 1.0f);
            const glm::vec3 middle = glm::vec3(one.gpu.positionYaw) + glm::vec3(0.0f, 0.5f * high, 0.0f);
            const float wide = glm::length(glm::vec2(0.5f * high, m.radius * scale));
            const bool beside = std::ranges::any_of(animals, [&](const glm::dvec4 &ball) {
                return besideAnimal(middle - glm::vec3(glm::dvec3(ball) - chunkOrigin), wide, static_cast<float>(ball.w), animalSun);
            });
            if (beside) one.gpu.snow |= 1u << 31;
        }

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

        // the children find their trees
        static thread_local std::vector<uint32_t> places;
        places.assign(visible.size(), NO_TREE);
        cursor.assign(counts.begin(), counts.end() - 1);
        for (size_t i = 0; i < n; ++i) {
            const uint32_t place = cursor[visible[i].mesh]++;
            if (visible[i].id != NO_TREE) places[visible[i].id] = place;
        }
        cursor.assign(counts.begin(), counts.end() - 1);
        for (size_t i = 0; i < n; ++i) {
            const uint32_t place = cursor[visible[i].mesh]++;
            if (visible[i].parent == NO_TREE) continue;
            const uint32_t tree = places[visible[i].parent];

            // the tree was one too many: nothing is left of its child
            if (tree == NO_TREE) gpu[place].params.x = 0.0f;
            gpu[place].params.w = static_cast<float>(frameIndex * Constants::MAX_VEGETATION_DRAWS + (tree == NO_TREE ? place : tree));
        }
        // the ground under the heaps lies behind all instances, its place in VegetationInstanceGpu::twist
        size_t last = n;
        cursor.assign(counts.begin(), counts.end() - 1);
        for (size_t i = 0; i < n; ++i) {
            const uint32_t place = cursor[visible[i].mesh]++;
            if (visible[i].relief == nullptr) continue;
            if (last == Constants::MAX_VEGETATION_DRAWS) {
                gpu[place].params.x = 0.0f;
                continue;
            }
            GroundRelief relief = *visible[i].relief;
            relief.reach = visible[i].reach;
            std::memcpy(&gpu[last], &relief, sizeof(relief));
            gpu[place].twist = static_cast<float>(frameIndex * Constants::MAX_VEGETATION_DRAWS + last++);
        }
        stats.drawn = static_cast<uint32_t>(n);
        stats.draws = static_cast<uint32_t>(frameDraws.size());
        return tlasCount;
    }
} // namespace merutilm::biome
