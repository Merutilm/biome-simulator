//
// Created by Claude Opus 5.5 on 2026-12-22.
//

#ifndef SCENE_COMMON_GLSL
#define SCENE_COMMON_GLSL

// Mirrors ScenePush in src/vulkan/ScenePipelines.hpp (128 bytes, the guaranteed push constant size).
// Rendering is camera-relative: viewProj has no translation, positions are built from integer chunk coordinates.
struct ScenePush {
    mat4 viewProj;     // rotation + projection only (camera at the origin)
    ivec4 cameraChunk; // xyz: camera LOD-0 chunk (64 m units), w: world seed
    vec4 cameraFrac;   // xyz: camera position inside that chunk (m), w: time (s)
    vec4 sunDir;       // xyz towards the sun, w: sun intensity
    vec4 params;       // x: view distance (m), y: camera depth below the local terrain surface (m, < 0 above),
                       // z: CAMERA_* flags, w: light shaft strength (0 = off)
};

// must equal Constants in src/terrain/TerrainLayout.hpp
const float SEA_LEVEL = 0.0;
const float LAVA_LEVEL = -15000.0;

const uint CAMERA_IN_ROCK = 1u;  // inside solid rock (no collision): dark rock view with faint cave outlines
const uint CAMERA_IN_WATER = 2u; // below the sea surface, above the seabed
const uint RENDER_NO_SHADOWS = 4u;     // graphics options (same flag word)
const uint RENDER_NO_REFLECTIONS = 8u;

uint cameraFlags(ScenePush s) {
    return uint(s.params.z);
}

vec3 cameraWorld(ScenePush s) {
    return vec3(s.cameraChunk.xyz) * 64.0 + s.cameraFrac.xyz;
}

// 0 at night, 1 in daylight
float daylight(vec3 sunDir) {
    return smoothstep(-0.12, 0.18, sunDir.y);
}

// ---------------- atmosphere: analytic single scattering (Rayleigh + Mie) ----------------
// Sunlight and the sky come from one model: extinction along the sun path (Kasten-Young air mass, densities at the
// observer's altitude: thinner, darker-blue air on high mountains), in-scattering along the view path with
// Rayleigh / Cornette-Shanks phases. The sky is the infinite-path case; aerial perspective (fog) is the same formula
// over the distance to the surface. A small bluish term stands in for multiple scattering.

const float PI = 3.14159265;
const vec3 BETA_R = vec3(5.8e-6, 13.5e-6, 33.1e-6); // Rayleigh scattering at sea level (1/m)
const float BETA_M = 21e-6;                          // Mie scattering at sea level (1/m); extinction 1.11x
const float H_R = 8000.0;                            // scale heights (m)
const float H_M = 1200.0;
const float MIE_G = 0.76;
const float SKY_RADIANCE = 80.0;          // sun irradiance in sky radiance units
const float SUN_DISC_RADIANCE = 1800.0;   // HDR: drives bloom / glare
const float SUN_COS_RADIUS = 0.999989;    // 0.27 degrees
const float AERIAL_PATH_SCALE = 2.5;      // aerosol haze: the lower air is hazier than the clear-air model
const vec3 NIGHT_SKY = vec3(0.004, 0.006, 0.014);

float airMass(float cosZenith) {
    float c = clamp(cosZenith, 0.0, 1.0);
    float zenithDeg = degrees(acos(c));
    return 1.0 / (c + 0.50572 * pow(max(96.07995 - zenithDeg, 0.01), -1.6364));
}

// optical depth of the vertical column above altitude h, per unit air mass
vec3 columnDepth(float h) {
    float a = max(h, 0.0);
    return BETA_R * H_R * exp(-a / H_R) + vec3(BETA_M * 1.11 * H_M * exp(-a / H_M));
}

vec3 sunTransmittance(vec3 sunDir, float h) {
    return exp(-columnDepth(h) * airMass(max(sunDir.y, 0.0)));
}

// direct sunlight colour (white at noon at sea level, reddening toward sunset); intensity comes from sunDir.w
vec3 sunColorAt(vec3 sunDir, float h) {
    return sunTransmittance(sunDir, h) * vec3(1.08, 1.07, 1.10);
}

float phaseRayleigh(float mu) {
    return 3.0 / (16.0 * PI) * (1.0 + mu * mu);
}

float phaseMie(float mu) {
    float g2 = MIE_G * MIE_G;
    return 3.0 / (8.0 * PI) * ((1.0 - g2) * (1.0 + mu * mu)) / ((2.0 + g2) * pow(1.0 + g2 - 2.0 * MIE_G * mu, 1.5));
}

// in-scattered radiance along dir from altitude h over pathLength (m); transmittance of that path out
vec3 atmosphereInscatter(vec3 dir, vec3 sunDir, float h, float pathLength, out vec3 transmittance) {
    float mu = dot(dir, sunDir);
    float densR = exp(-max(h, 0.0) / H_R), densM = exp(-max(h, 0.0) / H_M);
    vec3 betaR = BETA_R * densR;
    float betaM = BETA_M * densM;
    vec3 betaExt = betaR + vec3(betaM * 1.11);
    vec3 tauColumn = columnDepth(h) * min(airMass(max(dir.y, 0.0)), 5.0);
    vec3 tau = min(betaExt * pathLength, tauColumn);
    transmittance = exp(-tau);
    float twilight = smoothstep(-0.18, 0.03, sunDir.y);
    vec3 sunT = exp(-columnDepth(h) * airMass(max(sunDir.y, 0.0) + 0.02));
    vec3 scatter = (betaR * phaseRayleigh(mu) + vec3(betaM * phaseMie(mu))) / betaExt;
    vec3 single = SKY_RADIANCE * sunT * scatter * (1.0 - transmittance);
    vec3 multiple = SKY_RADIANCE * 0.012 * (1.0 - transmittance) * vec3(0.35, 0.55, 1.0) * (0.3 + 0.7 * sunT.g);
    return (single + multiple) * twilight;
}

// ---------------- night: moon, stars, Milky Way ----------------
// The moon rides opposite the sun, tilted (a waxing gibbous moon: the sun lights it from the side a little);
// at night it is the key light (KEY_DIR / KEY_COLOR) and lights the sky through the same atmosphere model.
vec3 moonDirection(vec3 sunDir) {
    return normalize(vec3(-sunDir.x, -sunDir.y * 0.9 + 0.12, -sunDir.z * 0.4 + 0.3));
}

float nightFactor(vec3 sunDir) { return 1.0 - smoothstep(-0.2, -0.09, sunDir.y); } // after civil twilight

vec3 keyLightDir(vec3 sunDir) { return nightFactor(sunDir) > 0.5 ? moonDirection(sunDir) : sunDir; }

const vec3 MOON_IRRADIANCE = vec3(0.62, 0.70, 0.86) * 0.07; // in the units of SUN_COLOR * intensity
const float MOON_SKY = 0.012;                               // moonlit sky / sunlit sky
const float MOON_COS_RADIUS = 0.99993;                      // ~0.68 deg (drawn a little larger than the real 0.5)

vec3 moonColorAt(vec3 sunDir, float h) {
    vec3 m = moonDirection(sunDir);
    return MOON_IRRADIANCE * exp(-columnDepth(h) * airMass(max(m.y, 0.0) + 0.02)) * smoothstep(-0.02, 0.08, m.y) *
           nightFactor(sunDir);
}

vec3 starHash3(vec3 p) {
    p = fract(p * vec3(443.897, 441.423, 437.195));
    p += dot(p, p.yxz + 19.19);
    return fract((p.xxy + p.yxx) * p.zyx);
}

// stars + Milky Way + moon disc, in the frame that turns with the time of day (axis of the sun's daily path)
vec3 nightSky(vec3 dir, vec3 sunDir, float h, float time) {
    float night = nightFactor(sunDir) * smoothstep(-0.05, 0.12, dir.y);
    vec3 result = vec3(0.0);
    vec3 m = moonDirection(sunDir);
    if (night > 0.0) {
        const vec3 AXIS = vec3(0.0, -0.468, 0.884); // normal of the sun path plane
        const vec3 E1 = vec3(1.0, 0.0, 0.0);
        const vec3 E2 = vec3(0.0, 0.884, 0.468);
        float a = atan(dot(sunDir, E2), dot(sunDir, E1));
        float ca = cos(-a), sa = sin(-a);
        vec3 d = vec3(dot(dir, E1), dot(dir, E2), dot(dir, AXIS));
        d = vec3(ca * d.x - sa * d.y, sa * d.x + ca * d.y, d.z); // star frame
        // stars: one candidate per cell of a 3D grid over the sphere, sharp Gaussian, a few bright ones
        vec3 g = d * 110.0;
        vec3 cell = floor(g);
        vec3 r = starHash3(cell);
        if (r.x < 0.3) {
            vec3 star = normalize((cell + 0.2 + 0.6 * starHash3(cell + 7.1)) / 110.0);
            float ang = length(d - star); // chord ~ angle (acos is too coarse near 1 on some drivers)
            float mag = pow(r.y, 12.0) * 2.5 + 0.03; // mostly faint; a few bright ones reach the bloom
            float twinkle = 0.75 + 0.25 * sin(time * (2.0 + 6.0 * r.z) + r.x * 40.0);
            vec3 tint = mix(vec3(1.0, 0.82, 0.62), vec3(0.72, 0.82, 1.0), r.z);
            result += tint * mag * twinkle * exp(-ang * ang / (2.0 * 0.0006 * 0.0006)) * 0.2;
        }
        // Milky Way: a soft band along a great circle, clumpy, with dust lanes
        vec3 gal = normalize(vec3(0.35, 0.55, 0.76));
        float b = dot(d, gal);
        float band = exp(-b * b / (2.0 * 0.16 * 0.16));
        float clumps = 0.55 + 0.45 * sin(d.x * 23.0 + sin(d.y * 17.0) * 2.0) * sin(d.z * 19.0 + d.x * 7.0);
        float lane = 1.0 - 0.7 * exp(-pow((b - 0.02 + 0.03 * sin(d.x * 9.0)) / 0.035, 2.0));
        result += vec3(0.85, 0.82, 0.95) * band * clumps * lane * 0.012;
        // moonlight washes the faint stars out near the moon
        result *= 1.0 - 0.7 * smoothstep(0.6, 0.99, dot(dir, m));
        result *= night;
    }
    // moon disc: phase from the sun direction, maria, limb darkening; slightly reddened near the horizon
    float c = dot(dir, m);
    if (c > MOON_COS_RADIUS && m.y > -0.02) {
        vec3 t1 = normalize(cross(m, vec3(0.0, 1.0, 0.0)));
        vec3 t2 = cross(t1, m);
        vec2 q = vec2(dot(dir - m, t1), dot(dir - m, t2)) / sqrt(1.0 - MOON_COS_RADIUS * MOON_COS_RADIUS);
        float r2 = dot(q, q);
        if (r2 < 1.0) {
            vec3 nrm = t1 * q.x + t2 * q.y - m * sqrt(1.0 - r2); // facing the viewer
            float lit = smoothstep(-0.03, 0.08, dot(nrm, sunDir));
            float maria = 0.75 + 0.25 * sin(q.x * 5.3 + 1.0) * sin(q.y * 4.1 - 0.5) + 0.12 * sin(q.x * 13.0 + q.y * 11.0);
            vec3 trans = exp(-columnDepth(h) * airMass(max(m.y, 0.0) + 0.02));
            result += vec3(1.0, 0.96, 0.88) * 1.6 * lit * maria * (0.8 + 0.2 * sqrt(1.0 - r2)) * trans *
                      smoothstep(-0.25, 0.0, -sunDir.y + 0.15);
        }
    }
    return result;
}

vec3 skyColorNoDiscAt(vec3 dir, vec3 sunDir, float h) {
    vec3 d = normalize(vec3(dir.x, max(dir.y, 0.0) + 0.002, dir.z)); // below the horizon: horizon haze
    vec3 t;
    vec3 sky = atmosphereInscatter(d, sunDir, h, 1e9, t) + NIGHT_SKY;
    float night = nightFactor(sunDir);
    if (night > 0.0) { // moonlit sky: the same scattering lit by the moon
        vec3 m = moonDirection(sunDir);
        sky += atmosphereInscatter(d, m, h, 1e9, t) * MOON_SKY * night * smoothstep(-0.05, 0.1, m.y);
    }
    return sky;
}

vec3 skyColorAt(vec3 dir, vec3 sunDir, float h) {
    vec3 sky = skyColorNoDiscAt(dir, sunDir, h);
    float c = dot(dir, sunDir);
    if (c > SUN_COS_RADIUS && dir.y > -0.01) {
        float r = sqrt(clamp((1.0 - c) / (1.0 - SUN_COS_RADIUS), 0.0, 1.0));
        float limb = 1.0 - 0.6 * (1.0 - sqrt(1.0 - r * r)); // limb darkening
        sky += SUN_DISC_RADIANCE * sunTransmittance(sunDir, h) * limb * smoothstep(-0.02, 0.01, sunDir.y);
    }
    return sky;
}

vec3 skyColor(vec3 dir, vec3 sunDir) {
    return skyColorAt(dir, sunDir, 0.0);
}

vec3 skyColorNoDisc(vec3 dir, vec3 sunDir) {
    return skyColorNoDiscAt(dir, sunDir, 0.0);
}

// ambient irradiance-like sky light at altitude h (hemisphere average of the sky model) + night floor
vec3 skyAmbient(vec3 sunDir, float h) {
    vec3 side = normalize(vec3(sunDir.x, 0.0, sunDir.z) + vec3(1e-4, 0.0, 0.0));
    vec3 a = 0.5 * skyColorNoDiscAt(vec3(0.0, 1.0, 0.0), sunDir, h) +
             0.25 * (skyColorNoDiscAt(normalize(side + vec3(0, 0.2, 0)), sunDir, h) +
                     skyColorNoDiscAt(normalize(-side + vec3(0, 0.2, 0)), sunDir, h));
    return a * 0.11 + vec3(0.008, 0.010, 0.015);
}

#define SUN_COLOR sunColorAt(normalize(scene.sunDir.xyz), cameraWorld(scene).y)
// key light: the sun by day, the moon at night (shading, shadow rays and cloud lighting follow it)
#define KEY_DIR keyLightDir(normalize(scene.sunDir.xyz))
#define KEY_COLOR (nightFactor(normalize(scene.sunDir.xyz)) > 0.5 ? moonColorAt(normalize(scene.sunDir.xyz), cameraWorld(scene).y) \
                                                                   : SUN_COLOR * scene.sunDir.w)
#define KEY_ON (scene.sunDir.w > 0.0 || nightFactor(normalize(scene.sunDir.xyz)) > 0.5)
#define SKY_AMBIENT skyAmbient(normalize(scene.sunDir.xyz), cameraWorld(scene).y)
// sky radiance in the lighting units of SKY_AMBIENT (diffuse ambient = albedo * radiance for a uniform sky)
#define SKY_AMBIENT_RADIANCE(dir) (0.11 * skyColorNoDiscAt(dir, normalize(scene.sunDir.xyz), cameraWorld(scene).y))

// aerial perspective: physical in-scattering / extinction over the path, plus a fade that hides the world's edge
vec3 applyFog(vec3 color, vec3 relPos, vec3 sunDir, float viewDistance, float camHeight) {
    float dist = length(relPos);
    vec3 dir = relPos / max(dist, 1e-3);
    vec3 t;
    vec3 inscatter = atmosphereInscatter(dir, sunDir, camHeight + relPos.y * 0.5, dist * AERIAL_PATH_SCALE, t);
    vec3 c = color * t + inscatter;
    float edge = smoothstep(viewDistance * 0.75, viewDistance * 1.05, dist);
    return mix(c, skyColorNoDiscAt(dir, sunDir, camHeight), edge);
}

// 0 near the surface, 1 at the mantle: drives the hot strata, lava and the reddish haze
float heatAt(float y) {
    return smoothstep(6000.0, 14700.0, -y);
}

vec3 caveHazeColor(float y) {
    return mix(vec3(0.010, 0.0095, 0.009), vec3(0.09, 0.030, 0.010), heatAt(y));
}

// sunlit water column colour, darkening with depth (y < 0)
vec3 waterColor(float y, vec3 sunDir) {
    return vec3(0.010, 0.055, 0.080) * mix(0.05, 1.0, daylight(sunDir)) * exp(min(y - SEA_LEVEL, 0.0) / 150.0);
}

// Fog for any surface seen from the camera: air, cave haze (camera underground) or water (camera submerged).
vec3 sceneFog(vec3 color, vec3 relPos, ScenePush s) {
    vec3 cam = cameraWorld(s);
    vec3 sunDir = normalize(s.sunDir.xyz);
    float dist = length(relPos);
    if ((cameraFlags(s) & CAMERA_IN_WATER) != 0u) {
        return mix(color, waterColor(cam.y, sunDir), 1.0 - exp(-dist / 35.0));
    }
    vec3 air = applyFog(color, relPos, sunDir, s.params.x, cam.y);
    // valley fog: an exponential layer (scale height 30 m) over the valleys around the viewer, in calm mornings
    // after sunrise, or forced (RENDER_WEATHER_FOG); coloured like the horizon sky in the view direction
    float morning = smoothstep(-0.02, 0.06, sunDir.y) * (1.0 - smoothstep(0.2, 0.45, sunDir.y)) * step(0.0, sunDir.x);
    float valleyFog = (cameraFlags(s) & 512u) != 0u ? 1.0 : morning * 0.45;
    if (valleyFog > 0.0) {
        // layer base: just below the ground under the camera (valleys around the viewer fill, ridges stay clear)
        const float H = 30.0, RHO = 0.006;
        float base = max(cam.y + s.params.y - 15.0, 0.0); // params.y: camera depth below the surface (< 0 above)
        float y0 = max(cam.y - base, 0.0), y1 = max(cam.y + relPos.y - base, 0.0);
        float dy = y1 - y0;
        float column = abs(dy) > 0.5 ? H * (exp(-y0 / H) - exp(-y1 / H)) / dy : exp(-0.5 * (y0 + y1) / H);
        float tau = RHO * valleyFog * dist * column;
        vec3 fogColor = skyColorNoDiscAt(normalize(vec3(relPos.x, 0.02, relPos.z) + vec3(1e-4)), sunDir, cam.y) * 0.9;
        air = mix(air, fogColor, 1.0 - exp(-tau));
    }
    float underground = smoothstep(4.0, 20.0, s.params.y);
    if (underground <= 0.0) {
        return air;
    }
    // caves: ~90% at 280 m; the mantle cavern is vast, so the haze thins there
    float k = mix(1.0 / 120.0, 1.0 / 1500.0, smoothstep(14200.0, 14800.0, -cam.y));
    vec3 cave = mix(color, caveHazeColor(cam.y), 1.0 - exp(-dist * k));
    return mix(air, cave, underground);
}

// Water between a camera above the sea and a submerged (not underground) surface point.
vec3 submergedView(vec3 color, vec3 relPos, vec3 worldPos, ScenePush s) {
    vec3 cam = cameraWorld(s);
    if (worldPos.y >= SEA_LEVEL || cam.y <= SEA_LEVEL || (cameraFlags(s) & CAMERA_IN_WATER) != 0u) {
        return color;
    }
    float path = length(relPos) * (SEA_LEVEL - worldPos.y) / max(cam.y - worldPos.y, 1e-3);
    return mix(color, waterColor(SEA_LEVEL, normalize(s.sunDir.xyz)), 1.0 - exp(-path / 18.0));
}

// Inside rock: near-black, surfaces show only as faint rims fading within ~100 m (orientation in the rock).
vec3 inRockView(vec3 n, vec3 relPos, vec3 emission) {
    float dist = length(relPos);
    float rim = pow(1.0 - abs(dot(n, normalize(-relPos))), 2.0);
    float fall = exp(-dist / 140.0);
    return vec3(0.004) + vec3(0.30, 0.26, 0.20) * (0.05 + 0.95 * rim) * fall * 0.6 + emission * 0.25 * fall;
}

#endif
