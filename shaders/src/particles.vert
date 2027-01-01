#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Floating dust / pollen motes around the camera: PARTICLES world-anchored points wrapped into a BOX-sized cube that
// follows the camera, drifting slowly. Each mote is lit only where the sun reaches it (one TLAS ray per mote), with
// strong forward scattering: they sparkle inside light shafts and when looking toward the sun, and vanish in shade.
// Denser in forests and humid air. Drawn as small additive screen-aligned quads (>= ~1.5 px, energy conserved).

// It is marine snow under water and fireflies in warm humid nights (ENVIRONMENT_EFFECTS_DESIGN.md).

// Instance 1: precipitation (rain streaks / snow flakes) in a box around the camera while it rains or snows there
// (clouds.glsl precipitation, blizzard), hidden under cover (one upward TLAS ray: canopies, overhangs, caves).
// Instance 2: the drops that fall from wet crowns and from under wet stones, the longer after the rain the fewer.

#include "terrain_common.glsl"
#include "scene_common.glsl"
#include "density.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (set = 0, binding = 0) uniform accelerationStructureEXT tlas;

#define SURFACE_BINDING 1
#include "clouds.glsl"
#include "climate.glsl"
#include "cave.glsl"
#include "underwater.glsl"
#define HEADLAMP_BEAM_ONLY
#include "headlamp.glsl"

layout (location = 0) out vec2 outCorner;
layout (location = 1) out vec3 outColor;

const uint PARTICLES = 6144u; // GPCParticles::PARTICLES
const float BOX = 18.0;
const float WORLD_RADIUS = 0.004; // m
const float MIN_NDC = 2.0 * 1.4 / 1440.0;

uint hashU(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

vec3 hash3(uint i) {
    uint a = hashU(i), b = hashU(a ^ 0x68E31DA4u), c = hashU(b ^ 0xB5297A4Du);
    return vec3(float(a >> 8), float(b >> 8), float(c >> 8)) / 16777216.0;
}

/** Place in a box around the camera that a point fixed in the world (start, then moving by drift) wraps into. */
vec3 wrapped(vec3 start, vec3 drift, float box) {
    vec3 chunk = mod(vec3(scene.cameraChunk.xyz) * 64.0, box);
    return mod(start * box + drift - chunk - scene.cameraFrac.xyz + box * 0.5, box) - box * 0.5;
}

/**
 * Corner of a quad stretched from rel to tail. radius: in m, minNdc: least half width; coverage: share of the quad that
 * the streak really covers. w = 0: behind the camera.
 */
vec4 streakCorner(vec3 rel, vec3 tail, float radius, float minNdc, vec2 corner, out float coverage) {
    vec4 c0 = scene.viewProj * vec4(rel, 1.0);
    vec4 c1 = scene.viewProj * vec4(tail, 1.0);
    coverage = 0.0;
    if (c0.w <= 0.1 || c1.w <= 0.1) return vec4(0.0);
    float aspect = abs(scene.viewProj[1][1] / scene.viewProj[0][0]);
    vec2 n0 = c0.xy / c0.w, n1 = c1.xy / c1.w;
    float trueNdc = radius * abs(scene.viewProj[1][1]) / c0.w * 2.0;
    float width = max(trueNdc, minNdc);
    vec2 along = n1 - n0;
    vec2 axis = length(along * vec2(aspect, 1.0)) > 1e-5 ? normalize(along * vec2(aspect, 1.0)) : vec2(0.0, 1.0);
    vec2 side = vec2(-axis.y, axis.x);
    vec2 ndc = 0.5 * (n0 + n1) + 0.5 * along * corner.y + vec2(side.x / aspect, side.y) * width * corner.x;
    coverage = (trueNdc * trueNdc) / (width * width);
    return vec4(ndc * c0.w, c0.z, c0.w);
}

const uint PRECIP_PARTICLES = 12288u; // GPCParticles::PRECIP_PARTICLES
const float PRECIP_BOX = 26.0;

void precipitationParticle(uint id, vec2 corner) {
    if ((cameraFlags(scene) & (CAMERA_IN_ROCK | CAMERA_IN_WATER)) != 0u) return;
    vec3 cam = cameraWorld(scene);
    float t = scene.cameraFrac.w;
    SurfaceSample column = surfaceAt(cam.xz);
    float temperature = column.temperature - 0.0065 * max(cam.y, 0.0);
    float sunY = normalize(scene.sunDir.xyz).y;

    // height of the camera in the layer of the clouds
    float above = cloudSpace(cam).y;
    float storm = blizzard(cam.y + scene.params.y, 0.0, temperature, above, sunY);
    if (storm > 0.0) { // cold night in the mountains: are there trees?
        BiomeSample bs = biomeSample(column.height, 1.0, column.temperature, column.humidity, column.zone, column.water);
        storm = blizzard(column.height, mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend), bs.temperature, above, sunY);
    }
    bool driven = storm > 0.3; // flakes racing by instead of falling

    // above the clouds nothing falls
    float top = stormy() ? cloudTop(stormMap(cam.xz)) : CLOUD_TOP;
    float amount = max(rainAt(cam.xz).y * (1.0 - smoothstep(CLOUD_BOTTOM, top, above)), storm);
    vec3 h = hash3(id ^ 0x2545F491u);
    if (h.z > amount) return;
    bool snow = temperature < 0.5;
    float speed = snow ? 1.1 : 8.5;
    vec3 streak = vec3(0.0);
    vec3 wind = vec3(2.2, 0.0, 1.0); // along the cloud drift

    // in a storm ever more drops are swept along, each with a gust of its own
    float swept = smoothstep(0.65, 1.0, stormLevel(scene));
    if (fract(h.x * 57.0) < swept) {
        wind = vec3(12.0, 0.0, 8.0) * (0.7 + 0.7 * fract(h.y * 31.0));
        speed *= snow ? 2.5 : 1.15;
    }
    vec3 vel = vec3(wind.x, -speed, wind.z);
    vec3 drivenSway = vec3(0.0);
    vec3 g = hash3(id ^ 0x1B873593u); // variety of the driven flakes
    if (driven) {
        // every flake has its own speed and direction and tumbles through eddies on the way
        vel = BLIZZARD_WIND * (0.55 + 0.9 * g.x) + vec3(0.0, 9.0 * (g.y - 0.55), 14.0 * (g.z - 0.5));
        vec3 rate = 2.0 + 5.0 * g.yzx, phase = t * rate + g.zxy * 40.0;
        vec3 reach = vec3(0.3, 0.5, 0.5) * g.zxy;
        drivenSway = sin(phase) * reach;
        streak = vel + cos(phase) * rate * reach; // its velocity at this moment
    }
    vec3 sway = driven ? drivenSway : snow ? vec3(sin(t * 1.3 + h.x * 40.0), 0.0, cos(t * 1.1 + h.y * 40.0)) * 0.35 : vec3(0.0);
    vec3 rel = wrapped(h, vel * t + sway, PRECIP_BOX);
    float d = length(rel);
    float fade = smoothstep(PRECIP_BOX * 0.5, PRECIP_BOX * 0.3, d) * (driven ? smoothstep(1.5, 5.0, d) : smoothstep(0.3, 1.2, d));
    if (fade <= 0.0) return;
    // under cover: no rain. Driven snow flies almost level, where the next slope would always count as cover: look up
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF,
                          rel + scene.cameraFrac.xyz, 0.0, driven ? vec3(0.0, 1.0, 0.0) : normalize(-vel), 300.0);
    while (rayQueryProceedEXT(query)) {
    }
    if (rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionNoneEXT) return;

    vec3 light = SKY_AMBIENT + KEY_COLOR * 0.25;

    // rain: a streak over the exposure time (1/60 s); snow: a round flake
    vec3 tail = rel - (driven ? streak * mix(0.002, 0.012, g.y * g.y) : snow ? vec3(0.0) : vel * 0.022);
    float radius = driven ? mix(0.004, 0.016, h.y * h.y) : snow ? 0.006 : 0.0009;
    float coverageRatio;
    vec4 place = streakCorner(rel, tail, radius, MIN_NDC * (snow ? 1.0 : 0.7), corner, coverageRatio);
    if (place.w <= 0.0) return;
    outCorner = snow && !driven ? corner : vec2(corner.x, 0.0);
    outColor = light * fade * (snow ? 1.4 * coverageRatio + 0.25 : 0.10) * (0.6 + 0.8 * h.x);
    if (storm > 0.0) {
        // the light shaft pass dims the picture by the driven snow in front of the surface behind the flake: only the
        // snow in front of the flake itself should count
        rayQueryInitializeEXT(query, tlas, gl_RayFlagsOpaqueEXT, 0xFF, rel + scene.cameraFrac.xyz, 0.0, rel / d, 60.0);
        while (rayQueryProceedEXT(query)) {
        }
        float behind = rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionNoneEXT
                               ? rayQueryGetIntersectionTEXT(query, true) : 60.0;
        float density = BLIZZARD_DENSITY * storm;
        SkyLight sky = skyLight(scene);
        outColor *= mix(1.0, smoothstep(0.0, 0.05, sky.moonLight), nightFactor(sky.sunDir)); // no moon: nothing to see
        outColor *= mix(0.8, 3.0, g.z * g.z) * exp(min(density * (d + behind), BLIZZARD_MAX_DEPTH) - min(density * d, BLIZZARD_MAX_DEPTH));
    }
    gl_Position = place;
}

// GPCParticles::DRIPS
const int DRIPS_PER_SIDE = 32;
const float DRIP_CELL = 0.5;

/** m that a drop has fallen after a time (s): the air soon holds it. */
float dropFall(float age) { return age < 0.7 ? 4.9 * age * age : 2.4 + 6.9 * (age - 0.7); }

void drip(uint id, vec2 corner) {
    if ((cameraFlags(scene) & (CAMERA_IN_ROCK | CAMERA_IN_WATER)) != 0u || scene.params.y > 3.0) return;
    vec3 cam = cameraWorld(scene);
    vec2 rain = rainAt(cam.xz);
    if (rain.x < 0.3) return;
    float t = scene.cameraFrac.w;

    // places fixed in the world
    ivec2 cell = ivec2(floor(scene.cameraFrac.xz / DRIP_CELL)) - DRIPS_PER_SIDE / 2 + ivec2(int(id) % DRIPS_PER_SIDE, int(id) / DRIPS_PER_SIDE);
    ivec2 place = cell + scene.cameraChunk.xz * 128;
    uint own = hashU(uint(place.x) * 73856093u ^ hashU(uint(place.y) * 19349663u));
    vec3 h = hash3(own);
    vec2 across = (vec2(cell) + 0.1 + 0.8 * h.xy) * DRIP_CELL - scene.cameraFrac.xz;
    float d = length(across), fade = (1.0 - smoothstep(6.0, 8.0, d)) * smoothstep(0.5, 1.6, d);
    if (fade <= 0.0) return;

    // ever fewer drops fall while the leaves dry; in the rain itself one hardly tells them from it
    float period = 1.6 + 2.6 * h.z, clock = t / period + h.x;
    vec3 g = hash3(own ^ uint(int(floor(clock)) & 65535) * 0x9E3779B9u);
    if (g.x > smoothstep(0.3, 0.85, rain.x) * (rain.y > 0.5 ? 0.33 : 1.0)) return;
    float age = fract(clock) * period;
    const float LONGEST = 1.9;
    if (age > LONGEST || surfaceAt(cam.xz).temperature - 0.0065 * max(cam.y, 0.0) < 0.5) return;

    // what is wet up there: the crown of a tree, the lower side of a stone. Not the ground of a slope
    vec3 from = vec3(across.x, 0.35, across.y);
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsOpaqueEXT, 0xFF, from + scene.cameraFrac.xyz, 0.0, vec3(0.0, 1.0, 0.0), 9.0);
    while (rayQueryProceedEXT(query)) {
    }
    if (rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT ||
        uint(rayQueryGetIntersectionInstanceCustomIndexEXT(query, true)) < VEGETATION_INSTANCE_BIT) return;
    float top = from.y + rayQueryGetIntersectionTEXT(query, true) - 0.03;

    // in a storm it is swept along, not as far as the rain: the wind is weaker under the crowns. m per m that it falls
    vec3 lean = vec3(12.0, 0.0, 8.0) * smoothstep(0.65, 1.0, stormLevel(scene)) * 0.03 * (0.7 + 0.7 * g.z);
    vec3 down = lean - vec3(0.0, 1.0, 0.0);
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsOpaqueEXT, 0xFF, vec3(from.x, top, from.z) + scene.cameraFrac.xyz, 0.0, down, 14.0);
    while (rayQueryProceedEXT(query)) {
    }
    float deep = rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 14.0 : rayQueryGetIntersectionTEXT(query, true);
    float way = dropFall(age);
    vec3 light = SKY_AMBIENT + KEY_COLOR * 0.25;
    if (way > deep) {
        // it bursts
        float gone = age - (deep < 2.4 ? sqrt(deep / 4.9) : 0.7 + (deep - 2.4) / 6.9);
        if (gone > 0.11 || deep >= 14.0) return;
        vec3 rel = vec3(from.x, top + 0.012, from.z) + deep * down;
        vec4 clip = scene.viewProj * vec4(rel, 1.0);
        if (clip.w <= 0.1) return;
        float size = mix(0.006, 0.025, gone / 0.11) * abs(scene.viewProj[1][1]) / clip.w, seen = min(size / MIN_NDC, 1.0);
        outColor = light * 0.20 * fade * (1.0 - gone / 0.11) * seen;
        size = max(size, MIN_NDC);
        gl_Position = clip + vec4(corner.x * size * abs(scene.viewProj[0][0] / scene.viewProj[1][1]), corner.y * 0.6 * size, 0.0, 0.0) * clip.w;
        return;
    }
    float speed = min(9.8 * age, 6.9), coverage;
    vec3 rel = vec3(from.x, top, from.z) + way * down;
    vec4 at = streakCorner(rel, rel - max(speed * 0.012, 0.008) * down, 0.002, MIN_NDC, corner, coverage);
    if (at.w <= 0.0) return;
    outCorner = vec2(corner.x, 0.0);
    outColor = light * 0.25 * fade * (0.7 + 0.6 * g.y) * max(coverage, 0.55);
    gl_Position = at;
}

/** Round spot at rel. radius: in m; a spot smaller than a pixel is drawn larger and dimmer. */
void drawSpot(vec3 rel, vec2 corner, float radius, vec3 radiance) {
    vec4 clip = scene.viewProj * vec4(rel, 1.0);
    if (clip.w <= 0.05) return;
    float trueNdc = radius * abs(scene.viewProj[1][1]) / clip.w * 2.0;
    float ndc = max(trueNdc, MIN_NDC);

    // a larger quad than the mote: spread its light
    outColor = radiance * (trueNdc * trueNdc) / (ndc * ndc);
    float aspect = abs(scene.viewProj[1][1] / scene.viewProj[0][0]);
    gl_Position = clip + vec4(corner.x * ndc / aspect, corner.y * ndc, 0.0, 0.0) * clip.w;
}

const float SNOW_BOX = 12.0;

/** Marine snow: flakes of dead plankton sinking slowly, lit by what light is left at their depth and by the headlamp. */
void marineSnow(uint id, vec2 corner) {
    float t = scene.cameraFrac.w;
    vec3 h = hash3(id);
    vec3 g = hash3(id ^ 0x2545F491u);
    vec3 sway = vec3(sin(t * 0.21 + g.x * 40.0), 0.5 * sin(t * 0.17 + g.y * 40.0), cos(t * 0.19 + g.z * 40.0)) * 0.3;
    vec3 rel = wrapped(h, sway + vec3(0.03, -0.02 - 0.05 * g.x, 0.02) * t, SNOW_BOX);
    float d = length(rel);
    float depth = SEA_LEVEL - cameraWorld(scene).y - rel.y;
    float fade = smoothstep(SNOW_BOX * 0.5, SNOW_BOX * 0.3, d) * smoothstep(0.2, 0.8, d) * smoothstep(0.1, 1.0, depth) * step(waterMud(scene), 0.0);
    if (fade <= 0.0) return;
    vec3 l;
    float lampDistance;
    vec3 light = (SKY_AMBIENT + KEY_COLOR * 0.15) * waterAbsorption(depth) + headlampBeam(rel, l, lampDistance) * exp(-lampDistance / vec3(9.0, 32.0, 45.0)) * 0.3;
    float radius = mix(0.0012, 0.0050, g.y * g.y * g.y);
    drawSpot(rel, corner, radius, light * exp(-d / vec3(9.0, 32.0, 45.0)) * fade * 2.0);
}

const float CAVE_BOX = 24.0;
const uint FIREFLIES = 1500u;
const float FIREFLY_BOX = 60.0;

/** Fireflies: warm humid nights without rain, near the ground of forests, meadows and swamps, each blinking on its own. */
void firefly(uint id, vec2 corner) {
    if (id >= FIREFLIES) return;
    float night = nightFactor(normalize(scene.sunDir.xyz));
    vec3 cam = cameraWorld(scene);
    float t = scene.cameraFrac.w;
    vec3 h = hash3(id);
    vec3 g = hash3(id ^ 0x1B873593u);

    // light up quickly, die down slowly, stay dark for most of the time
    float phase = fract(t / mix(3.0, 6.0, g.x) + g.y);
    float glow = smoothstep(0.0, 0.04, phase) * (1.0 - smoothstep(0.06, 0.32, phase));
    if (night * glow <= 0.0) return;
    vec3 wander = vec3(sin(t * 0.31 + g.x * 40.0) + 0.4 * sin(t * 0.9 + g.y * 40.0), 0.0,
                       cos(t * 0.27 + g.z * 40.0) + 0.4 * cos(t * 0.8 + g.x * 40.0));
    vec3 rel = wrapped(h, wander, FIREFLY_BOX);
    float d = length(rel.xz);
    float fade = smoothstep(FIREFLY_BOX * 0.5, FIREFLY_BOX * 0.35, d) * smoothstep(1.5, 4.0, d);
    if (fade <= 0.0) return;
    vec2 xz = cam.xz + rel.xz;
    SurfaceSample column = surfaceAt(xz);
    BiomeSample bs = biomeSample(column.height, 1.0, column.temperature, column.humidity, column.zone, column.water);
    float habitat = smoothstep(11.0, 16.0, bs.temperature) * smoothstep(0.40, 0.60, bs.humidity) * (1.0 - rainAt(xz).y);
    if (g.z > habitat || column.height < 0.5) return;

    // the ground under it: the texture has the height without the small relief
    const float ABOVE = 14.0;
    rayQueryEXT query;
    vec3 origin = vec3(rel.x, column.height + ABOVE - cam.y, rel.z) + scene.cameraFrac.xyz;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsOpaqueEXT, TERRAIN_RAY_MASK, origin, 0.0, vec3(0.0, -1.0, 0.0), 2.0 * ABOVE);
    while (rayQueryProceedEXT(query)) {
    }
    if (rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT) return;
    float ground = column.height + ABOVE - rayQueryGetIntersectionTEXT(query, true);
    rel.y = ground + 0.5 + 2.0 * h.y * h.y + 0.25 * sin(t * 0.5 + g.y * 40.0) - cam.y;

    // the glare around the point of light: never smaller than a pixel or two
    drawSpot(rel, corner, max(0.008, 0.0017 * length(rel)), vec3(0.62, 1.0, 0.16) * 1.2 * glow * night * fade);
}

const uint LAVA_SPARKS = 5400u;
const uint SPARKS_PER_BURST = 15u;
const float LAVA_BOX = 38.0;

/** Whether lava lies under a place of a cave, rel: from the camera; then rel becomes the point on it. */
bool lavaBelow(vec3 cam, inout vec3 rel, CaveShares cave) {
    rel.y = 2.0;
    if (lavaCover(cam + rel, cave) <= 0.0 && lavaCover(cam + rel - vec3(0.0, 8.0, 0.0), cave) <= 0.0) return false;
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsOpaqueEXT, TERRAIN_RAY_MASK, rel + scene.cameraFrac.xyz, 0.0, vec3(0.0, -1.0, 0.0), 30.0);
    while (rayQueryProceedEXT(query)) {
    }
    if (rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT) return false;
    rel.y -= rayQueryGetIntersectionTEXT(query, true);
    return lavaCover(cam + rel, cave) >= 0.5;
}

/**
 * Drops spat out of the lava: every burst picks a place on the lava around the camera, its drops fly in arcs and cool down.
 * outside: of the craters and streams under the sky, larger fountains in a wider circle.
 */
void lavaSpark(uint id, vec2 corner, vec3 cam, CaveShares cave, bool outside) {
    float wide = outside ? 420.0 : LAVA_BOX, strength = outside ? 2.7 : 1.0;
    float t = scene.cameraFrac.w;
    uint burst = id / SPARKS_PER_BURST;
    vec3 b = hash3(burst ^ 0x3C6EF372u);
    float period = (1.8 + 2.6 * b.x) * (outside ? 1.6 : 1.0);
    float turn = floor(t / period + b.y);
    float age = (fract(t / period + b.y)) * period;
    vec3 g = hash3(id ^ 0x1B873593u ^ (uint(turn) * 0x9E3779B9u));
    age -= 0.25 * g.z * g.z; // not all at once
    if (age <= 0.0 || age > (outside ? 3.6 : 1.6)) return;

    // the lava under that place
    vec3 rel = wrapped(hash3(burst ^ (uint(turn) * 0x85EBCA6Bu)), vec3(0.0), wide);
    float fade = smoothstep(wide * 0.5, wide * 0.42, length(rel.xz));
    if (outside) {
        // the noise hardly moves the ground there: no ray
        SurfaceSample column = surfaceAt(cam.xz + rel.xz);
        if (fade <= 0.0 || column.lava < 0.9 || column.cooled > 0.25) return;
        rel.y = column.height - cam.y;
    } else {
        if (fade <= 0.0 || !lavaBelow(cam, rel, cave)) return;
    }

    float angle = 6.2831853 * g.x;
    float force = (0.45 + 0.55 * b.z) * strength;
    vec3 velocity = vec3(cos(angle) * 1.7 * g.y, 2.0 + 4.0 * g.z, sin(angle) * 1.7 * g.y) * force;
    rel += velocity * age - vec3(0.0, 4.9 * age * age, 0.0);
    velocity.y -= 9.8 * age;
    if (age > 2.0 * force * (2.0 + 4.0 * g.z) / 9.8) return; // back in the lava

    float hot = exp(-1.3 * age / strength);
    float coverage;
    float size = mix(0.010, 0.045, g.y * g.y * g.y) * (outside ? 4.0 : 1.0);
    vec4 place = streakCorner(rel, rel - velocity * 0.022, max(size, 0.0018 * length(rel)), MIN_NDC, corner, coverage);
    if (place.w <= 0.0) return;
    outColor = vec3(1.0, 0.10 + 0.45 * hot, 0.12 * hot * hot) * 11.0 * hot * fade * coverage;
    gl_Position = place;
}

// spores that sink through the caves of the mushrooms, sparks that rise above the lava
void caveParticle(uint id, vec2 corner) {
    vec3 cam = cameraWorld(scene);
    SurfaceSample column = surfaceAt(cam.xz);
    CaveShares cave = caveShares(cam, column.height - cam.y, caveSurroundings(column.temperature, column.humidity, column.zone, column.height),
                                 worldSeed(scene));
    vec3 h = hash3(id);
    vec3 g = hash3(id ^ 0x2c1b3c6du);
    float t = scene.cameraFrac.w;
    bool spark = float(id % 64u) / 64.0 >= cave.mushroom;
    if (cave.lava > 0.05 && id < LAVA_SPARKS) {
        lavaSpark(id, corner, cam, cave, false);
        return;
    }
    float abundance = spark ? 0.25 * cave.lava : cave.mushroom;
    if (g.x > abundance) return;
    vec3 wander = vec3(sin(t * 0.17 + g.y * 40.0) + 0.05 * t, 0.0, cos(t * 0.13 + g.z * 40.0) + 0.03 * t) * 0.5;
    wander.y = spark ? t * (0.5 + 0.8 * g.y) : 0.25 * sin(t * 0.21 + g.x * 40.0) - 0.05 * t;
    vec3 rel = wrapped(h, wander, CAVE_BOX);
    float d = length(rel);
    float fade = smoothstep(CAVE_BOX * 0.5, CAVE_BOX * 0.3, d) * smoothstep(0.4, 1.5, d);
    if (fade <= 0.0) return;
    float flicker = 0.6 + 0.4 * sin(t * (0.6 + g.y) + g.z * 40.0);
    vec3 color = spark ? vec3(1.0, 0.36, 0.08) * 2.4 : vec3(0.25, 0.85, 0.70) * 0.55;
    drawSpot(rel, corner, max(spark ? 0.006 : 0.009, 0.0011 * d), color * fade * flicker);
}

void main() {
    const vec2 CORNERS[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    uint id = uint(gl_VertexIndex) / 6u;
    vec2 corner = CORNERS[gl_VertexIndex % 6];
    outCorner = corner;
    outColor = vec3(0.0);
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0); // culled unless lit
    if (gl_InstanceIndex == 1) {
        precipitationParticle(id, corner);
        return;
    }

    if (gl_InstanceIndex == 2) {
        drip(id, corner);
        return;
    }

    vec3 sunDir = normalize(scene.sunDir.xyz);
    if ((cameraFlags(scene) & CAMERA_IN_ROCK) != 0u) return;
    if ((cameraFlags(scene) & CAMERA_IN_WATER) != 0u) {
        marineSnow(id, corner);
        return;
    }
    if (scene.params.y > 20.0) {
        caveParticle(id, corner);
        return;
    }
    if (id < LAVA_SPARKS) {
        SurfaceSample column = surfaceAt(cameraWorld(scene).xz);
        if (column.zone.first % ZONE_YOUNG == BIOME_VOLCANIC) {
            lavaSpark(id, corner, cameraWorld(scene), NO_CAVE, true);
            return;
        }
    }
    if (scene.sunDir.w <= 0.0) {
        firefly(id, corner);
        return;
    }
    float t = scene.cameraFrac.w;
    vec3 h = hash3(id);
    vec3 drift = vec3(sin(t * 0.13 + float(id) * 1.7), 0.6 * sin(t * 0.09 + float(id) * 2.3) - 0.02 * t,
                      cos(t * 0.11 + float(id) * 0.7)) * 0.7 + vec3(0.8, 0.0, 0.6) * t * 0.12;
    // wrap around the camera in its chunk frame (small numbers): world-stable motes, always around the viewer
    vec3 rel = wrapped(h, drift, BOX);
    float d = length(rel);
    float fade = smoothstep(BOX * 0.5, BOX * 0.32, d) * smoothstep(0.25, 0.9, d);
    if (fade <= 0.0) return;

    vec3 cam = cameraWorld(scene);
    SurfaceSample column = surfaceAt(cam.xz);
    BiomeSample bs = biomeSample(column.height, 1.0, column.temperature, column.humidity, column.zone, column.water);
    float abundance = 0.15 + 0.85 * mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend) * (0.5 + bs.humidity);
    if (hash3(id ^ 0x5bd1e995u).x > abundance) return;

    float open = 1.0 - smoothstep(4.0, 20.0, scene.params.y); // no sky light underground
    // sun reaching the mote
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF,
                          rel + scene.cameraFrac.xyz, 0.0, sunDir, 40000.0);
    while (rayQueryProceedEXT(query)) {
    }
    float lit = rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.04 * open;
    float mu = dot(normalize(rel), sunDir);
    float g = 0.8, g2 = g * g;
    float phase = (1.0 - g2) / (4.0 * PI * pow(1.0 + g2 - 2.0 * g * mu, 1.5));
    vec3 radiance = SUN_COLOR * scene.sunDir.w * lit * phase * 18.0 + SKY_AMBIENT * 0.4 * open;

    drawSpot(rel, corner, WORLD_RADIUS, radiance * fade * (0.6 + 0.8 * h.y));
}
