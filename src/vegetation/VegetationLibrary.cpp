//
// Created by Claude Opus 5.5 on 2026-12-23.
//

#include "VegetationLibrary.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vulkan-helper/util/Constants.hpp>
#include "../terrain/Climate.hpp"

namespace merutilm::biome {

    namespace {
        uint32_t hash32(uint32_t x) {
            x ^= x >> 16;
            x *= 0x7feb352du;
            x ^= x >> 15;
            x *= 0x846ca68bu;
            x ^= x >> 16;
            return x;
        }

        float unit(const uint32_t h) { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f); }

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
    } // namespace

    VegetationLibrary::VegetationLibrary(vkh::Engine &engine, TerrainAccel &accel, const uint32_t worldSeed) :
        engine(engine), accel(accel), seed(worldSeed) {
        vkh::Core &core = engine.getCore();
        constexpr VkMemoryPropertyFlags HOST = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        vertexBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(VegetationVertex) * VERTEX_CAPACITY,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | vkh::AccelerationStructureUtils::GEOMETRY_INPUT_USAGE,
                       .properties = HOST});
        indexBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(uint32_t) * INDEX_CAPACITY,
                       .usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT | vkh::AccelerationStructureUtils::GEOMETRY_INPUT_USAGE,
                       .properties = HOST});
        instanceBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(VegetationInstanceGpu) * Constants::MAX_VEGETATION_DRAWS *
                               vkh::Constants::MAX_FRAMES_IN_FLIGHT,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       .properties = HOST});
        vkh::BufferContext::mapMemory(core, vertexBuffer);
        vkh::BufferContext::mapMemory(core, indexBuffer);
        vkh::BufferContext::mapMemory(core, instanceBuffer);
        meshes.resize(meshIndex(static_cast<uint32_t>(defaultSpecies().size()), 0, 0));
        if (const char *clear = std::getenv("BIOME_SIM_CLEAR_RADIUS")) clearRadius = static_cast<float>(std::atof(clear));
        worker = std::thread([this] { workerLoop(); });
    }

    VegetationLibrary::~VegetationLibrary() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        wake.notify_all();
        worker.join();
        vkh::Core &core = engine.getCore();
        core.getLogicalDevice().waitDeviceIdle();
        for (Mesh &m: meshes) {
            if (m.blas.valid()) accel.destroyBlas(m.blas);
        }
        for (auto *b: {&vertexBuffer, &indexBuffer, &instanceBuffer}) vkh::BufferContext::destroyContext(core, *b);
    }

    // ---------------- placement ----------------

    std::vector<VegetationLibrary::Instance> VegetationLibrary::placeCell(const uint32_t seed, const int32_t cellX,
                                                                          const int32_t cellZ, const bool shrubs) {
        const auto &species = defaultSpecies();
        float maxDensity = 0;
        for (const BiomeVegetation &v: BIOME_VEGETATION) maxDensity = std::max(maxDensity, shrubs ? v.understory : v.trees);
        const double spacing = 1.0 / std::sqrt(static_cast<double>(maxDensity));
        const int perAxis = static_cast<int>(std::ceil(CELL_SIZE / spacing));
        const double step = CELL_SIZE / perAxis;
        std::vector<Instance> out;
        std::vector<float> weights(species.size());
        for (int j = 0; j < perAxis; ++j) {
            for (int i = 0; i < perAxis; ++i) {
                const uint32_t h = hash32(static_cast<uint32_t>(cellX * perAxis + i) * 0x9E3779B1u ^
                                          hash32(static_cast<uint32_t>(cellZ * perAxis + j) ^ seed ^ (shrubs ? 0x5A5A5A5Au : 0u)));
                const double x = (cellX * perAxis + i + unit(h)) * step;
                const double z = (cellZ * perAxis + j + unit(hash32(h))) * step;
                const glm::vec2 xz = {static_cast<float>(x), static_cast<float>(z)};
                float mountain;
                const float base = calc::base_height(xz, seed, &mountain);
                if (base < 0.5f) continue; // sea floor
                const float bx = calc::base_height(xz + glm::vec2(2, 0), seed, &mountain) - base;
                const float bz = calc::base_height(xz + glm::vec2(0, 2), seed, &mountain) - base;
                const float upY = 2.0f / std::sqrt(4.0f + bx * bx + bz * bz);
                const BiomeSample bs = climate::sample(xz, base, upY, seed);
                const BiomeVegetation v0 = BIOME_VEGETATION[static_cast<size_t>(bs.primary)];
                const BiomeVegetation v1 = BIOME_VEGETATION[static_cast<size_t>(bs.secondary)];
                const float density = glm::mix(shrubs ? v0.understory : v0.trees, shrubs ? v1.understory : v1.trees, bs.blend);
                if (unit(hash32(h ^ 0x1234567u)) * maxDensity >= density) continue;
                float total = 0;
                for (size_t s = 0; s < species.size(); ++s) {
                    weights[s] = species[s].understory == shrubs ? speciesFitness(species[s], bs.temperature, bs.humidity) : 0.0f;
                    if (species[s].beachOnly && (base < 0.5f || base > 3.5f)) weights[s] = 0.0f;
                    if (species[s].mountainOnly && mountain < 0.3f) weights[s] = 0.0f;
                    total += weights[s];
                }
                if (total <= 0) continue;
                float pick = unit(hash32(h ^ 0x77777u)) * total;
                size_t chosen = 0;
                for (; chosen + 1 < species.size(); ++chosen) {
                    pick -= weights[chosen];
                    if (pick < 0) break;
                }
                if (weights[chosen] <= 0) continue;
                const float y = calc::surface_height(xz.x, xz.y, seed);
                if (y < 0.8f) continue; // water / wet beach
                {   // rivers and lakes: nothing in the water or on the wet margin
                    const calc::InlandWater water = calc::inland_water(xz, seed);
                    if (water.kind != calc::InlandWater::NONE && y < water.level + 0.6f) continue;
                }
                // standing swamp water: only bald cypress grows in it
                if (y < base + calc::SWAMP_WATER_OFFSET && calc::swamp_weight(xz, base, seed) >= 0.5f &&
                    species[chosen].name != "낙우송") {
                    continue;
                }
                // steep ground (true surface): sample two neighbours
                const float sx = calc::surface_height(xz.x + 1.5f, xz.y, seed) - y;
                const float sz = calc::surface_height(xz.x, xz.y + 1.5f, seed) - y;
                if (std::sqrt(sx * sx + sz * sz) / 1.5f > (species[chosen].mountainOnly ? 1.5f : shrubs ? 1.0f : 0.75f)) continue;
                const uint32_t h2 = hash32(h ^ 0xABCDEFu);
                out.push_back({.position = {x, y - 0.25, z},
                               .yaw = unit(h2) * 6.2831853f,
                               .scale = 0.82f + 0.36f * unit(hash32(h2)),
                               .tint = 0.86f + 0.28f * unit(hash32(h2 ^ 0x55u)),
                               .species = static_cast<uint16_t>(chosen),
                               .variant = static_cast<uint8_t>(hash32(h2 ^ 0x99u) & 3u),
                               .understory = shrubs});
            }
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
            std::vector<Instance> result = placeCell(seed, job.x, job.z, job.shrubs);
            {
                std::lock_guard lock(mutex);
                finished.push_back({cellKey(job.x, job.z), job.shrubs, std::move(result)});
                --busy;
            }
        }
    }

    void VegetationLibrary::update(const glm::dvec3 &camera) {
        // merge finished cells
        {
            std::lock_guard lock(mutex);
            for (auto &[key, shrubs, instances]: finished) {
                if (!requested[shrubs].contains(key)) continue;
                // prefetch: every LOD of the (species, variant) pairs of the cell (generated before they are drawn)
                for (const Instance &in: instances) {
                    for (uint32_t lod = 0; lod < TREE_LODS; ++lod) {
                        const uint32_t index = meshIndex(in.species, in.variant, lod);
                        if (!meshes[index].generated) wantedMeshes.insert(index);
                    }
                }
                cells[shrubs][key] = std::move(instances);
            }
            finished.clear();
        }
        if (placementEnabled && explicitInstances.empty()) {
            const auto cx = static_cast<int32_t>(std::floor(camera.x / CELL_SIZE));
            const auto cz = static_cast<int32_t>(std::floor(camera.z / CELL_SIZE));
            std::vector<std::pair<double, Job>> wanted;
            std::unordered_set<CellKey> keep[2];
            for (const bool shrubs: {false, true}) {
                const double radius = shrubs ? SHRUB_RADIUS : TREE_RADIUS;
                const int r = static_cast<int>(std::ceil(radius / CELL_SIZE)) + 1;
                for (int dz = -r; dz <= r; ++dz) {
                    for (int dx = -r; dx <= r; ++dx) {
                        const double ox = (cx + dx + 0.5) * CELL_SIZE - camera.x, oz = (cz + dz + 0.5) * CELL_SIZE - camera.z;
                        const double d = std::sqrt(ox * ox + oz * oz) - CELL_SIZE * 0.71;
                        if (d > radius + CELL_SIZE) continue; // hysteresis: keep one extra cell
                        const CellKey key = cellKey(cx + dx, cz + dz);
                        keep[shrubs].insert(key);
                        if (d <= radius && !requested[shrubs].contains(key)) wanted.push_back({d, {cx + dx, cz + dz, shrubs}});
                    }
                }
            }
            for (int layer = 0; layer < 2; ++layer) {
                std::erase_if(cells[layer], [&](const auto &kv) { return !keep[layer].contains(kv.first); });
                std::erase_if(requested[layer], [&](const CellKey k) { return !keep[layer].contains(k); });
            }
            std::sort(wanted.begin(), wanted.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
            if (!wanted.empty()) {
                std::lock_guard lock(mutex);
                // re-prioritise: drop queued jobs that are no longer wanted
                std::erase_if(jobs, [&](const Job &j) { return !keep[j.shrubs].contains(cellKey(j.x, j.z)); });
                for (const auto &[d, job]: wanted) {
                    requested[job.shrubs].insert(cellKey(job.x, job.z));
                    jobs.push_back(job);
                }
            }
            wake.notify_one();
        }

        // meshes wanted by the last frame: generate within a time budget
        const auto begin = std::chrono::steady_clock::now();
        for (auto it = wantedMeshes.begin(); it != wantedMeshes.end();) {
            generateMesh(*it);
            it = wantedMeshes.erase(it);
            static const double budgetMs = std::getenv("BIOME_SIM_FAST_LOAD") ? 1e9 : 40.0;
            if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count() > budgetMs) break;
        }
        {
            std::lock_guard lock(mutex);
            stats.pendingJobs = static_cast<uint32_t>(jobs.size()) + busy + static_cast<uint32_t>(finished.size());
        }
        stats.treeCells = stats.shrubCells = 0;
        stats.instances = 0;
        stats.treeCells = static_cast<uint32_t>(cells[0].size());
        stats.shrubCells = static_cast<uint32_t>(cells[1].size());
        for (const auto &layer: cells) for (const auto &[key, instances]: layer) stats.instances += instances.size();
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

    bool VegetationLibrary::generateMesh(const uint32_t index) {
        Mesh &m = meshes[index];
        if (m.generated) return true;
        const uint32_t lod = index % TREE_LODS;
        const uint32_t variant = index / TREE_LODS % 4;
        const uint32_t species = index / TREE_LODS / 4;
        const VegetationMesh generated = generateTree(defaultSpecies()[species], seed, species, variant, lod);
        if (verticesUsed + generated.vertices.size() > VERTEX_CAPACITY ||
            indicesUsed + generated.indices.size() > INDEX_CAPACITY) {
            std::fprintf(stderr, "[vegetation] pools full, %s k%u L%u skipped\n", defaultSpecies()[species].name.c_str(),
                         variant, lod);
            m.generated = true; // empty mesh: never asked again
            return false;
        }
        m.vertexOffset = verticesUsed;
        m.firstIndex = indicesUsed;
        m.indexCount = static_cast<uint32_t>(generated.indices.size());
        m.height = generated.height;
        m.radius = generated.radius;
        std::memcpy(vertexBuffer.mappedMemory + sizeof(VegetationVertex) * verticesUsed, generated.vertices.data(),
                    sizeof(VegetationVertex) * generated.vertices.size());
        std::memcpy(indexBuffer.mappedMemory + sizeof(uint32_t) * indicesUsed, generated.indices.data(),
                    sizeof(uint32_t) * generated.indices.size());
        verticesUsed += static_cast<uint32_t>(generated.vertices.size());
        indicesUsed += static_cast<uint32_t>(generated.indices.size());
        stats.meshBytes = static_cast<uint64_t>(verticesUsed) * sizeof(VegetationVertex) +
                          static_cast<uint64_t>(indicesUsed) * sizeof(uint32_t);
        ++stats.meshes;
        // shadow geometry: LOD 0 and 1 (LOD 2 instances are beyond the shadow distance)
        if (lod <= 1 && generated.triangles() > 0) {
            vkh::Core &core = engine.getCore();
            const vkh::TriangleGeometry geometry = {
                    .vertexAddress = vkh::BufferContext::getDeviceAddress(core, vertexBuffer) +
                                     static_cast<VkDeviceAddress>(m.vertexOffset) * sizeof(VegetationVertex),
                    .vertexStride = sizeof(VegetationVertex),
                    .maxVertex = static_cast<uint32_t>(generated.vertices.size() - 1),
                    .vertexFormat = VK_FORMAT_R32G32B32_SFLOAT,
                    .indexAddress = vkh::BufferContext::getDeviceAddress(core, indexBuffer) +
                                    static_cast<VkDeviceAddress>(m.firstIndex) * sizeof(uint32_t),
                    .indexType = VK_INDEX_TYPE_UINT32,
                    .primitiveCount = generated.triangles(),
                    .flags = VK_GEOMETRY_OPAQUE_BIT_KHR};
            m.blas = accel.buildBlas(std::span(&geometry, 1))[0];
            stats.blasBytes += m.blas.size();
        }
        m.generated = true;
        return true;
    }

    VegetationLibrary::Mesh &VegetationLibrary::mesh(const uint32_t species, const uint32_t variant, const uint32_t lod) {
        const uint32_t index = meshIndex(species, variant, lod);
        generateMesh(index);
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
                                             .variant = static_cast<uint8_t>(k % 4),
                                             .understory = false});
            }
        }
    }

    // ---------------- per frame ----------------

    uint32_t VegetationLibrary::writeFrame(const uint32_t frameIndex, const glm::dvec3 &camera,
                                           const glm::ivec3 &cameraChunk0, const glm::mat4 &viewProjRelative,
                                           VkAccelerationStructureInstanceKHR *tlasInstances, const uint32_t tlasCapacity) {
        const auto planes = frustumPlanes(viewProjRelative);
        const glm::dvec3 chunkOrigin = glm::dvec3(cameraChunk0) * Constants::CHUNK_SIZE0;
        struct Visible {
            uint32_t mesh;
            VegetationInstanceGpu gpu;
        };
        static thread_local std::vector<Visible> visible;
        visible.clear();
        uint32_t tlasCount = 0;
        stats.shadowCasters = 0;

        const auto process = [&](const Instance &in) {
            const glm::vec3 rel = glm::vec3(in.position - camera);
            const float distance = glm::length(rel);
            if (clearRadius > 0 && glm::length(glm::vec2(rel.x, rel.z)) < clearRadius) return;
            const float lod0 = in.understory ? SHRUB_LOD0_DISTANCE : LOD0_DISTANCE;
            const float lod1 = in.understory ? SHRUB_LOD1_DISTANCE : LOD1_DISTANCE;
            if (in.understory && distance > static_cast<float>(SHRUB_RADIUS)) return;
            const uint32_t wantLod = distance < lod0 ? 0 : (distance < lod1 ? 1 : 2);
            // pick the wanted LOD if ready, else the nearest ready one; request the wanted one
            uint32_t lod = wantLod;
            uint32_t index = meshIndex(in.species, in.variant, lod);
            if (!meshes[index].generated) {
                wantedMeshes.insert(index);
                bool found = false;
                for (const uint32_t alt: {wantLod == 0 ? 1u : 1u, 2u, 0u}) {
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
            const float height = m.height * in.scale;
            const float radius = std::max(height * 0.5f, m.radius * in.scale);
            const glm::vec3 relChunk = glm::vec3(in.position - chunkOrigin);
            // shadow casters: near instances regardless of the frustum (off-screen trees shade the view)
            const float shadowDistance = in.understory ? SHRUB_SHADOW_DISTANCE : TREE_SHADOW_DISTANCE;
            if (distance < shadowDistance && tlasCount < tlasCapacity) {
                const uint32_t shadowIndex = meshIndex(in.species, in.variant, distance < lod0 ? 0 : 1);
                const Mesh &shadow = meshes[shadowIndex].blas.valid() ? meshes[shadowIndex] : meshes[index];
                if (shadow.blas.valid()) {
                    const float c = std::cos(in.yaw) * in.scale, s = std::sin(in.yaw) * in.scale;
                    const VkTransformMatrixKHR transform = {
                            {{c, 0, s, relChunk.x}, {0, in.scale, 0, relChunk.y}, {-s, 0, c, relChunk.z}}};
                    tlasInstances[tlasCount++] = vkh::AccelerationStructureUtils::makeInstance(
                            shadow.blas, transform, Constants::VEGETATION_INSTANCE_BIT | tlasCount,
                            Constants::VEGETATION_RAY_MASK);
                }
            }
            if (!sphereVisible(planes, rel + glm::vec3(0, height * 0.5f, 0), radius)) return;
            visible.push_back({index, {glm::vec4(relChunk, in.yaw),
                                       glm::vec4(in.scale, in.tint, defaultSpecies()[in.species].rock ? 1.0f : 0.0f, 0)}});
        };

        if (!explicitInstances.empty()) {
            for (const Instance &in: explicitInstances) process(in);
        } else {
            for (const auto &layer: cells) for (const auto &[key, instances]: layer) {
                // cell-level frustum / distance skip for far cells (shadow casters are near: always processed)
                const int32_t cx = cellX(key), cz = cellZ(key);
                const glm::vec3 centre = glm::vec3((cx + 0.5) * CELL_SIZE - camera.x, 0.0, (cz + 0.5) * CELL_SIZE - camera.z);
                const float d = glm::length(glm::vec2(centre.x, centre.z));
                if (d > TREE_SHADOW_DISTANCE + CELL_SIZE && !instances.empty()) {
                    const glm::vec3 c = glm::vec3(centre.x, static_cast<float>(instances.front().position.y - camera.y), centre.z);
                    if (!sphereVisible(planes, c, static_cast<float>(CELL_SIZE) * 0.71f + 60.0f)) continue;
                }
                for (const Instance &in: instances) process(in);
            }
        }
        stats.shadowCasters = tlasCount;

        // group by mesh (counting sort) and write this frame's slice
        auto *gpu = reinterpret_cast<VegetationInstanceGpu *>(instanceBuffer.mappedMemory) +
                    static_cast<size_t>(frameIndex) * Constants::MAX_VEGETATION_DRAWS;
        static thread_local std::vector<uint32_t> counts;
        counts.assign(meshes.size() + 1, 0);
        const size_t n = std::min<size_t>(visible.size(), Constants::MAX_VEGETATION_DRAWS);
        for (size_t i = 0; i < n; ++i) counts[visible[i].mesh + 1]++;
        for (size_t i = 1; i < counts.size(); ++i) counts[i] += counts[i - 1];
        frameDraws.clear();
        stats.drawnTriangles = 0;
        for (size_t mIndex = 0; mIndex < meshes.size(); ++mIndex) {
            const uint32_t count = counts[mIndex + 1] - counts[mIndex];
            if (count == 0) continue;
            const Mesh &m = meshes[mIndex];
            frameDraws.push_back({m.indexCount, m.firstIndex, static_cast<int32_t>(m.vertexOffset), count,
                                  frameIndex * Constants::MAX_VEGETATION_DRAWS + counts[mIndex]});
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
