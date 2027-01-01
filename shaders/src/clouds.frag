#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Volumetric cumulus (clouds.glsl), quarter resolution, composited by taa.frag. Ray: camera -> min(scene depth,
// 60 km, from mountains 200 km) clipped to the cloud slab; 28 steps and more, longer with the distance, with a per-pixel,
// per-frame jittered start. The noise is averaged here over
// the last frames (accumulate): the TAA sees one value of the clouds per pixel and cannot tell noise from motion.
// Lighting per sample: sun transmittance from a 4-step light march (shape only), dual-lobe Henyey-Greenstein phase,
// a multiple-scattering approximation (Wrenninge 2013: 3 octaves of attenuated extinction / phase), sky ambient
// brighter at the cloud top, then aerial perspective toward the horizon sky.
// Below the clouds hangs the rain (marchRain), which hides what lies behind it.
// The smoke of the volcanoes (volcanic_smoke.glsl) is marched in the same way, before or behind the clouds.
// Output: rgb in-scattered light, a transmittance.

#include "scene_common.glsl"
#include "density.glsl"
#include "frame_data.glsl"
#include "quarter_depth.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (set = 0, binding = 0) uniform sampler2D sceneDepth;

#define SURFACE_BINDING 1
#include "clouds.glsl"

#define SMOKE_BINDING 7
#include "volcanic_smoke.glsl"
#include "night_events.glsl"

// the previous frame: its clouds (accumulated) and its scene depth
layout (set = 0, binding = 4) uniform sampler2D previousClouds;
layout (set = 0, binding = 5) uniform sampler2D previousDepth;
layout (std430, set = 0, binding = 6) readonly buffer Frames { FrameData frames[]; };

layout (location = 0) in vec2 inUV;
layout (location = 1) flat in mat4 inInvViewProj;
layout (location = 5) flat in uint frameSlot; // of frames
layout (location = 0) out vec4 outCloud;

const int STEPS = 28;
const int LIGHT_STEPS = 4;

/** m, how far clouds are seen: down in the haze not beyond 60 km. */
float cloudReach() { return mix(60000.0, 200000.0, smoothstep(1500.0, 5000.0, cameraWorld(scene).y)); }

float hg(float c, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (4.0 * PI * pow(1.0 + g2 - 2.0 * g * c, 1.5));
}

// ~linear depth (near plane 0.1 m)
float viewDepth(float d) { return 0.1 / max(1.0 - d, 1e-7); }

/**
 * Blends the clouds of this frame into those of the frames before, looked up where the same piece of cloud was seen then:
 * moved by the camera and by velocity (m/s). dir, distance: of that piece; depth: of the scene. Texels where the scene was much
 * nearer or further away than now (the edge of a mountain that moved) do not count.
 * rise: how much more light a flash of lightning gives than in the frame before. An average is too slow for it, so the clouds of before
 * are lit up by it first.
 */
vec4 accumulate(vec4 current, vec3 rise, vec3 dir, float distance, vec3 velocity, float depth) {
    FrameData fd = frames[frameSlot];

    // of the new frame
    const float SHARE = 0.07;
    if (fd.cameraDelta.w < 0.5) return current;
    vec4 clip = fd.prevViewProj * vec4(dir * distance + fd.cameraDelta.xyz - velocity * fd.camera.w, 1.0);
    if (clip.w <= 0.0) return current;
    vec2 size = vec2(textureSize(previousClouds, 0));
    vec2 at = (clip.xy / clip.w * 0.5 + 0.5) * size - 0.5;
    if (any(lessThan(at, vec2(-0.5))) || any(greaterThan(at, size - 0.5))) return current;
    ivec2 first = ivec2(floor(at));
    vec2 f = at - vec2(first);
    float farthest = cloudReach(), z = min(viewDepth(depth), farthest);
    vec4 sum = vec4(0.0);
    float total = 0.0;
    for (int i = 0; i < 4; ++i) {
        ivec2 o = ivec2(i & 1, i >> 1);
        ivec2 texel = clamp(first + o, ivec2(0), ivec2(size) - 1);
        float before = min(viewDepth(quarterDepth(previousDepth, (vec2(texel) + 0.5) / size)), farthest);
        float weight = (o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y);
        if (min(z, before) < 0.6 * max(z, before)) weight = 0.0;
        sum += texelFetch(previousClouds, texel, 0) * weight;
        total += weight;
    }
    if (total < 0.05) return current;
    sum /= total;
    return mix(vec4(max(sum.rgb + rise, vec3(0.0)), sum.a), current, SHARE);
}

/** Light on the clouds and the smoke along a ray. */
struct VeilLight {
    vec3 dir;       // toward the sun, at night the moon
    vec3 sun;
    float phase;
    vec3 skyTop;    // on the upper side
    vec3 skyBottom;

    // how much more a flash of lightning adds to them than in the frame before
    vec3 riseTop;
    vec3 riseBottom;
};

/** What a ray meets: scatter: light, over the share transmittance of what lies behind it. */
struct Veil {
    vec3 scatter;
    float transmittance;
    float first;    // m to it (of clouds and rain: to the middle of what is seen), < 0: nothing

    // how much more light a flash of lightning adds to scatter than in the frame before
    vec3 rise;
};

VeilLight veilLight(vec3 dir, vec3 cam) {
    VeilLight light;
    light.dir = KEY_DIR; // moonlit clouds at night
    light.sun = KEY_COLOR;
    float c = dot(dir, light.dir);
    light.phase = mix(hg(c, 0.75), hg(c, -0.25), 0.3);

    // ambient: the sky dome above the cloud tops, ground-bounced light under the bases
    // (by day the sun outshines them). After sunset they are all the light a cloud has: a cloud under an even sky is
    // almost as bright as that sky, not black
    SkyLight sky = SKY_LIGHT;
    float dark = 1.0 - daylight(sky.sunDir);
    vec3 dome = mix(skyColorNoDiscAt(vec3(0.0, 1.0, 0.0), sky, cam.y),
                    skyColorNoDiscAt(normalize(vec3(dir.x, 0.2, dir.z) + vec3(1e-4)), sky, cam.y), 0.5);
    light.skyTop = mix(SKY_AMBIENT * 1.1, dome, dark);
    light.skyBottom = mix(SKY_AMBIENT * 0.55, dome * 0.7, dark);

    // the part of the flash in skyAmbient and in the dome
    vec3 flash = FLASH_SKY * frames[frameSlot].lightningRise.y;
    float ambient = 0.837 * 0.11, drawn = skyScale(sky.sunDir, sky.overcast);
    light.riseTop = flash * mix(ambient * 1.1, drawn, dark);
    light.riseBottom = flash * mix(ambient * 0.55, drawn * 0.7, dark);
    return light;
}

/** Height of p (world) in the clouds there, 0: at their bottom, 1: at their top. */
float cloudShare(vec3 p) {
    float top = CLOUD_TOP;

    // a little early: the edge of a tower may lie between two places
    if (stormy()) top = cloudTop(1.25 * stormAround(p.xz, humidityAt(p.xz), scene.cameraFrac.w, worldSeed(scene)));
    return (cloudSpace(p).y - CLOUD_BOTTOM) / (top - CLOUD_BOTTOM);
}

/**
 * Part of the ray from the first to the last place in the layer of the clouds (m), y <= x: none. The layer follows the plateaus:
 * its height is taken at some places along the ray, closer together near the camera.
 */
vec2 cloudSpan(vec3 cam, vec3 dir, float sceneDist) {

    // thunderclouds stand here and there: more places, not to miss one
    int parts = stormy() ? 14 : 8;
    float last = min(sceneDist, cloudReach()), from = 0.0, before = cloudShare(cam);
    vec2 span = vec2(last, 0.0);
    [[dont_unroll]] for (int i = 1; i <= parts; ++i) {
        float share = float(i) / float(parts), to = last * share * share, here = cloudShare(cam + dir * to);
        float rise = abs(here - before) < 1e-5 ? 1e-5 : here - before;
        float a = -before / rise, b = (1.0 - before) / rise;
        float enter = max(min(a, b), 0.0), leave = min(max(a, b), 1.0);
        if (leave > enter) span = vec2(min(span.x, mix(from, to, enter)), max(span.y, mix(from, to, leave)));
        from = to;
        before = here;
    }
    return span;
}

/** The clouds on the part between of the ray (cloudSpan). */
Veil marchClouds(vec3 cam, vec3 dir, vec2 between, float jitter, VeilLight light) {
    if (between.y <= between.x) return Veil(vec3(0.0), 1.0, -1.0, vec3(0.0));
    float t0 = between.x, t1 = between.y;
    uint seed = worldSeed(scene);
    float time = scene.cameraFrac.w;
    float span = t1 - t0;

    // longer steps far away (the slab is crossed at grazing angles near the horizon): each by the same factor from START on
    const float START = 20000.0, COARSE = 2000.0;
    int steps = STEPS + int(20.0 * clamp((span - 40000.0) / 80000.0, 0.0, 1.0));
    float growth = pow((t1 + START) / (t0 + START), 1.0 / float(steps)), from = t0, reach = cloudReach();
    vec3 scatter = vec3(0.0);
    float transmittance = 1.0;
    float top = CLOUD_TOP, coverage = 0.0;
    int every = stormy() ? 2 : 7;
    float middle = 0.0;
    vec4 lightning = frames[frameSlot].lightning;
    vec3 flashAt = vec3(cam.x + lightning.x, frames[frameSlot].lightningForm.w + 500.0, cam.z + lightning.z);
    const vec3 FLASH_LIGHT = vec3(2.6, 2.8, 4.0);
    vec3 rise = vec3(0.0);
    for (int i = 0; i < steps; ++i) {
        float dt = (from + START) * (growth - 1.0), t = from + jitter * dt;
        from += dt;
        vec3 p = cam + dir * t;
        // coverage changes slowly: refresh it every 7 steps, the edge of a tower is steeper. From the first step on: that of a far
        // tower would put a cloud before the camera
        if (i % every == 0 || dt > COARSE) coverage = cloudCoverage(p.xz, time, seed, top);
        float lift = cloudLift(p.xz);

        // cloudSpace
        vec3 q = vec3(p.x, p.y - lift + earthDrop(t * length(dir.xz)), p.z);
        float room = cloudRoom(cloudGround(p.xz, lift), q.y, top);
        if (room <= 0.0) continue;
        float d = cloudDensity(q, time, seed, coverage, top, room, dt > COARSE ? 1 : 2) * (1.0 - smoothstep(0.75, 1.0, t / reach));
        if (d <= 0.0) continue;
        float sigma = d * CLOUD_EXTINCTION;
        // light march toward the sun (shape only)
        float tau = 0.0;
        if (light.dir.y > -0.05) {
            float ls = min(mix(220.0, 700.0, towering(top)), (top - q.y) / max(light.dir.y, 0.05) / float(LIGHT_STEPS));
            for (int j = 0; j < LIGHT_STEPS; ++j) {
                tau += cloudDensity(q + light.dir * ls * (float(j) + 0.5), time, seed, coverage, top, room, 1) * ls * CLOUD_EXTINCTION;
            }
        }
        // multiple scattering octaves: extinction a^n, phase contrast c^n, contribution b^n
        vec3 direct = vec3(0.0);
        float ea = 1.0, eb = 1.0, ec = 1.0;
        for (int o = 0; o < 3; ++o) {
            float ph = mix(1.0 / (4.0 * PI), light.phase, ec);
            direct += eb * light.sun * exp(-tau * ea) * ph;
            ea *= 0.25;
            eb *= 0.5;
            ec *= 0.5;
        }

        // a tower is lit white through and through on the side of the sun: what is left after many more scatterings
        direct += 0.55 * towering(top) * light.sun / (4.0 * PI) * exp(-0.03 * tau);
        float h = clamp((q.y - CLOUD_BOTTOM) / (top - CLOUD_BOTTOM), 0.0, 1.0);

        // kilometres of cloud above: little light gets down to the bottom of a tower
        float deep = mix(1.0, 0.35, towering(top));
        vec3 ambient = mix(light.skyBottom * deep, light.skyTop, h), ambientRise = mix(light.riseBottom * deep, light.riseTop, h);

        // thick clouds are grey in the shade: the light in them has been scattered many times
        const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722), SHADE = vec3(1.10, 1.0, 0.93) * 1.15;
        ambient = mix(ambient, SHADE * dot(ambient, LUMA), 0.9 * towering(top));
        ambientRise = mix(ambientRise, SHADE * dot(ambientRise, LUMA), 0.9 * towering(top));
        // sun term: phase-weighted, x 4 pi x cloud albedo ~0.8 (Lambert-white units of the scene)
        // lightning shines through the clouds around it
        vec3 flash = FLASH_LIGHT * exp(-length(p - flashAt) / 900.0);
        vec3 luminance = (direct * 9.0 + ambient + flash * lightning.w) * sigma;
        // energy-conserving integration (Hillaire 2015)
        float stepT = exp(-sigma * dt);
        scatter += transmittance * (luminance - luminance * stepT) / max(sigma, 1e-6);
        middle += t * transmittance * (1.0 - stepT);
        rise += transmittance * (ambientRise + flash * frames[frameSlot].lightningRise.x) * (1.0 - stepT);
        transmittance *= stepT;
        if (transmittance < 0.01) break;
    }

    // m, where most of it is seen: a few thin shreds near the camera do not take away the air in front of a far cloud
    return Veil(scatter, transmittance, transmittance < 0.999 ? middle / (1.0 - transmittance) : -1.0, rise);
}

/**
 * How dense the rain is at p (world), 1: some 3 km of sight. It hangs from the clouds in shafts that lean with the wind,
 * thicker and thinner side by side (shaft: 0 .. 1), and stands as mist over the wet ground.
 */
float rainDensity(vec3 p, float t, out float shaft) {
    shaft = 0.0;
    float height = cloudSpace(p).y, share = smoothstep(CLOUD_BOTTOM + 500.0, CLOUD_BOTTOM, height);
    if (share <= 0.0) return 0.0;
    vec2 from = p.xz + WIND_DIRECTION * 0.22 * (height - 1000.0);
    float rain = rainVeilAt(from);

    // the light rain at the border of a shower dries up on its way down
    float dry = 0.5 * (1.0 - clamp(height / CLOUD_BOTTOM, 0.0, 1.0));
    rain = max(rain - dry, 0.0) / (1.0 - dry);
    if (rain <= 0.0) return 0.0;

    // in a cave the rain is outside
    float above = p.y - surfaceHeight(p.xz, surfaceLevel(p.xz));
    if (above < -4.0) return 0.0;
    vec2 drift = from + 0.6 * cloudWind(t);
    shaft = smoothstep(0.3, 0.7, 0.6 * windNoise(drift / 2300.0) + 0.4 * windNoise(drift / 640.0 + 7.3));
    return rain * share * (mix(0.12, 1.6, shaft) + 0.8 * exp(-max(above, 0.0) / 200.0));
}

/** The rain between the camera and sceneDist (m). */
Veil marchRain(vec3 cam, vec3 dir, float sceneDist, float jitter, VeilLight light) {
    const int RAIN_STEPS = 16;
    const float REACH = RAIN_REACH * RAIN_VEIL_TEXEL, EXTINCTION = 1.0 / 1000.0, START = 1500.0;

    // the part of the ray below the clouds; the plateaus raise them by some hundred metres on the way
    float top = CLOUD_BOTTOM + 900.0 - cloudSpace(cam).y;
    float t0 = top < 0.0 && dir.y < 0.0 ? top / dir.y : 0.0, t1 = min(sceneDist, REACH);
    if (top > 0.0 && dir.y > 0.0) t1 = min(t1, top / dir.y);
    Veil veil = Veil(vec3(0.0), 1.0, -1.0, vec3(0.0));
    if (t1 <= t0 || (top < 0.0 && dir.y >= 0.0)) return veil;
    float growth = pow((t1 + START) / (t0 + START), 1.0 / float(RAIN_STEPS)), from = t0;

    // grey light of the deck above, darker in the thick of it; the sun comes in from the side
    float dome = dot(mix(light.skyBottom, light.skyTop, 0.35), vec3(0.2126, 0.7152, 0.0722));
    float under = SKY_LIGHT.overcast;
    vec3 grey = mix(vec3(1.06, 0.98, 0.94), vec3(0.93, 1.0, 1.05), under) * 0.62;

    float domeRise = dot(mix(light.riseBottom, light.riseTop, 0.35), vec3(0.2126, 0.7152, 0.0722));

    // none for a viewer under the closed deck
    vec3 side = light.sun * mix(1.0 / (4.0 * PI), light.phase, 0.5) * 0.5 * (1.0 - 0.95 * under);
    float middle = 0.0;
    [[dont_unroll]] for (int i = 0; i < RAIN_STEPS; ++i) {
        float dt = (from + START) * (growth - 1.0), t = from + jitter * dt;
        from += dt;
        float shaft, d = rainDensity(cam + dir * t, scene.cameraFrac.w, shaft);
        float through = exp(-d * EXTINCTION * dt);
        middle += t * veil.transmittance * (1.0 - through);
        float seen = mix(1.2, 0.55, shaft) * veil.transmittance * (1.0 - through);
        veil.scatter += (grey * dome + side) * seen;
        veil.rise += grey * domeRise * seen;
        veil.transmittance *= through;
    }

    // m, where most of it is seen
    if (veil.transmittance < 0.999) veil.first = middle / (1.0 - veil.transmittance);
    return veil;
}

/** Light of the sun on smoke at q (smokeSpace), of the smoke around it. dir: toward the sun, there */
float smokeSunlight(vec3 q, vec3 dir, SmokePlume plume, float radius, float t) {
    const int STEPS = 3;
    float tau = 0.0, before = 0.0;
    [[dont_unroll]] for (int i = 0; i < STEPS; ++i) {
        float next = radius * (0.35 + 0.35 * float(i) + 0.2 * float(i * i));
        vec3 at = q + dir * 0.5 * (before + next);
        SmokePlace place = smokePlace(at, plume, t);
        tau += smokeShape(place) * smokeExtinction(place, plume, at.y) * (next - before);
        before = next;
    }
    return tau;
}

/** Share of the light of the sun that the clouds let through to p (world). */
float underClouds(vec3 p, vec3 sunDir) {
    p = cloudSpace(p);
    if (sunDir.y < CLOUD_SHADOW_MIN_SUN || p.y > CLOUD_TOP) return 1.0;
    float through = cloudTransmittance(p + sunDir * ((CLOUD_BOTTOM - p.y) / sunDir.y), sunDir);

    // the lit smoke and clouds around still shine into the shadow
    return mix(0.2, 1.0, mix(through, 1.0, smoothstep(CLOUD_BOTTOM, CLOUD_TOP, p.y)));
}

/** One plume between the camera and sceneDist (m). age: s, of the smoke that is seen */
Veil marchSmoke(SmokePlume plume, vec3 cam, vec3 dir, float sceneDist, float jitter, VeilLight light, out float age) {
    const int SMOKE_STEPS = 56;
    age = 0.0;
    Veil veil = Veil(vec3(0.0), 1.0, -1.0, vec3(0.0));
    vec3 q = smokeSpace(cam, plume), along = smokeDirection(dir), toSun = smokeDirection(light.dir);
    vec2 span = smokeSpan(q, along, plume);
    float t = span.x, end = min(span.y, min(sceneDist, cloudReach())), time = scene.cameraFrac.w;
    float ash = plume.nature.w, shine = 1.0;
    vec3 albedo = mix(vec3(0.97), vec3(0.25, 0.225, 0.21), ash);
    [[dont_unroll]] for (int i = 0; i < SMOKE_STEPS && t < end && veil.transmittance > 0.01; ++i) {
        SmokePlace place = smokePlace(q + along * t, plume, time);
        float gap = (place.across - SMOKE_EDGE) * place.radius;
        if (gap > 0.0) {
            // the middle line may come nearer than the distance says
            t += max(0.75 * gap, 0.12 * place.radius);
            continue;
        }
        float dt = min(max(0.17 * place.radius, 0.006 * t), end - t);

        // the jitter hides the steps
        vec3 at = q + along * (t + dt * jitter);
        place = smokePlace(at, plume, time);
        float head;
        float sigma = smokeDensity(place, plume, time, head) * smokeExtinction(place, plume, at.y);
        if (sigma > 1e-6) {
            if (veil.first < 0.0) {
                veil.first = t;
                age = place.age;
                shine = underClouds(cam + dir * t, light.dir);
            }
            float tau = light.dir.y > -0.05 ? smokeSunlight(at, toSun, plume, place.radius, time) : 0.0;
            vec3 direct = vec3(0.0);
            float ea = 1.0, eb = 1.0, ec = 1.0;
            for (int o = 0; o < 3; ++o) {
                direct += eb * light.sun * exp(-tau * ea) * mix(1.0 / (4.0 * PI), light.phase, ec);
                ea *= 0.3;
                eb *= 0.55;
                ec *= 0.5;
            }
            float upper = clamp(0.5 + 0.5 * place.offset.x / place.radius, 0.0, 1.0);

            // the billows shade the folds between them
            vec3 luminance = (direct * 9.0 * shine * mix(0.30, 1.15, head) + mix(light.skyBottom, light.skyTop, upper) * mix(0.55, 1.0, head)) * albedo;

            // the lava below shines into the first few hundred metres
            float pond = plume.glow.x;
            float inside = 1.0 + 2.0 * place.across * place.across;
            luminance += vec3(1.0, 0.20, 0.035) * 1.6 * albedo * pond * pond / (pond * pond + 6.0 * at.y * at.y + 1.0) / inside * exp(-at.y / (2.5 * pond + 1.0));
            float stepT = exp(-sigma * dt);
            veil.scatter += veil.transmittance * luminance * (1.0 - stepT);
            veil.transmittance *= stepT;
        }
        t += dt;
    }
    return veil;
}

/** The air in front of it: distant clouds and smoke fade into the horizon sky. rise: that of the veil, seen through the same air */
vec3 throughAir(Veil veil, vec3 dir, vec3 cam, out vec3 rise) {
    rise = veil.rise;
    if (veil.first <= 0.0) return veil.scatter;
    SkyLight sky = SKY_LIGHT;
    // the air in front of the cloud: its own transmittance and in-scattering (covering the cloud's opacity)
    vec3 inscatter = applyFog(vec3(0.0), dir * veil.first, SKY_LIGHT, 1e9, cam.y);
    vec3 airT = applyFog(vec3(1.0), dir * veil.first, SKY_LIGHT, 1e9, cam.y) - inscatter;

    // applyFog knows the sun only: at night the glow of the sky fills the air instead
    inscatter += skyColorNoDiscAt(dir, sky, cam.y) * (1.0 - airT) * nightFactor(sky.sunDir);
    float haze = hazeShare(veil.first, 1e9, airDensity(cam.y, dir.y * veil.first));
    rise = veil.rise * airT + FLASH_SKY * frames[frameSlot].lightningRise.y * skyScale(sky.sunDir, sky.overcast) * haze * (1.0 - veil.transmittance);
    return veil.scatter * airT + inscatter * (1.0 - veil.transmittance);
}

void main() {

    // the pass lies in front of the water surface
    if ((cameraFlags(scene) & (RENDER_NO_CLOUDS | CAMERA_IN_ROCK | CAMERA_IN_WATER)) != 0u) {
        outCloud = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    // sub-texel jitter of the quarter-resolution sample per frame: TAA reconstructs smooth cloud edges
    // Counted, not taken from the time: at a low frame rate the time skips most of the 64 and the average keeps a grid of dots
    float counted = frames[frameSlot].jitter.w;
    float frame = mod(counted, 16.0);
    vec2 texel = 1.0 / vec2(textureSize(sceneDepth, 0)) * 4.0;
    vec2 centre = inUV + frames[frameSlot].jitter.xy; // the scene is jittered, the clouds are composited without it
    vec2 uv = centre + (vec2(fract(frame * 0.618034), fract(frame * 0.754878)) - 0.5) * texel;

    // not jittered: the depth by which quarterLayers tells the texels in front of the sky from those in front of a tree
    float depth = quarterDepth(sceneDepth, inUV);

    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy + 5.588238 * counted,
                                                vec2(0.06711056, 0.00583715))));

    // no surface, or one that the fog has turned into sky (applyFog)
    bool open = depth >= 0.999999;
    vec4 hp = inInvViewProj * vec4(uv * 2.0 - 1.0, open ? 0.5 : depth, 1.0);
    vec3 rel = hp.xyz / hp.w;
    if (hazeShare(length(rel), sightRange(scene), airDensity(cameraWorld(scene).y, rel.y)) > jitter) open = true;
    float sceneDist = open ? 1e9 : length(rel);
    vec3 dir = normalize(rel);
    vec3 cam = cameraWorld(scene);

    // most rays that end on the ground meet neither
    vec2 between = cloudSpan(cam, dir, sceneDist);
    int plumes = smokeCount();
    uint met = 0u;
    for (int i = 0; i < plumes; ++i) {
        SmokePlume plume = smokePlume(i);
        vec2 span = smokeSpan(smokeSpace(cam, plume), smokeDirection(dir), plume);
        if (span.x < min(span.y, min(sceneDist, cloudReach()))) met |= 1u << i;
    }
    VeilLight light = veilLight(dir, cam);
    Veil rain = marchRain(cam, dir, sceneDist, jitter, light);
    if (between.y <= between.x && met == 0u && rain.first < 0.0) {
        outCloud = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    Veil clouds = marchClouds(cam, dir, between, jitter, light);

    // around the moon their thin edges glow in the colours of the drops
    SkyLight night = SKY_LIGHT;
    vec3 corona = nightFactor(night.sunDir) > 0.5 ? moonCorona(dir, night.moonDir) : vec3(0.0);
    if (corona.r > 0.0) clouds.scatter += dot(skyColorNoDiscAt(dir, night, cam.y), vec3(0.2126, 0.7152, 0.0722)) * corona * 4.0 * clouds.transmittance * (1.0 - clouds.transmittance);
    vec3 rise, rainRise, smokeRise;
    vec4 result = vec4(throughAir(clouds, dir, cam, rise), clouds.transmittance);

    // under the clouds: behind them for a viewer above
    vec4 shower = vec4(throughAir(rain, dir, cam, rainRise), rain.transmittance);
    bool above = cloudSpace(cam).y > CLOUD_BOTTOM;
    rise = above ? rise + result.a * rainRise : rise * shower.a + rainRise;
    result = above ? vec4(result.rgb + result.a * shower.rgb, result.a * shower.a)
                   : vec4(result.rgb * shower.a + shower.rgb, result.a * shower.a);

    // what the eye follows: the clouds, or the thickest smoke
    float distance = clouds.first > 0.0 ? clouds.first : 0.5 * (between.x + max(between.y, 20000.0));
    vec3 velocity = vec3(WIND_DIRECTION.x, 0.0, WIND_DIRECTION.y) * SMOKE_SPEED;
    float covered = 0.4 * (1.0 - clouds.transmittance);
    for (int i = plumes - 1; i >= 0; --i) {
        if ((met & (1u << i)) == 0u) continue;
        SmokePlume plume = smokePlume(i);
        float age;
        Veil smoke = marchSmoke(plume, cam, dir, sceneDist, jitter, light, age);
        vec4 layer = vec4(throughAir(smoke, dir, cam, smokeRise), smoke.transmittance);

        // the plumes come from the farthest on
        bool before = clouds.first < 0.0 || smoke.first < 0.0 || smoke.first < clouds.first;
        if (before) rise *= layer.a;
        result = before ? vec4(result.rgb * layer.a + layer.rgb, result.a * layer.a) : vec4(result.rgb + result.a * layer.rgb, result.a * layer.a);
        if (1.0 - layer.a > covered) {
            covered = 1.0 - layer.a;
            distance = smoke.first;
            velocity.y = smokeVelocity(age, plume).y;
        }
    }

    if (rain.first > 0.0 && 1.0 - rain.transmittance > covered) distance = rain.first;

    // the texel's own direction, without the jitter inside of it
    vec4 middle = inInvViewProj * vec4(centre * 2.0 - 1.0, 0.5, 1.0);
    outCloud = accumulate(result, rise, normalize(middle.xyz / middle.w), distance, velocity, depth);
}
