//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-27.
//

#ifndef SCENE_COMMON_GLSL
#define SCENE_COMMON_GLSL

// Mirrors ScenePush in src/vulkan/ScenePipelines.hpp (128 bytes, the guaranteed push constant size).
// Rendering is camera-relative: viewProj has no translation, positions are built from integer chunk coordinates.
struct ScenePush {
    mat4 viewProj;     // rotation + projection only (camera at the origin)
    ivec4 cameraChunk; // xyz: camera LOD-0 chunk (64 m units), w: world seed and sight (worldSeed, sightRange)
    vec4 cameraFrac;   // xyz: camera position inside that chunk (m), w: time (s)
    vec4 sunDir;       // xyz towards the sun, its length: 1 + the light of a flash of lightning (skyLight), w: sun intensity
    vec4 params;       // x: reach of the detailed terrain and plateau mist (viewDistance, mistLevel), y: camera depth below the local terrain surface (m, < 0 above),
                       // z: flags (bits 0-10: CAMERA_*, RENDER_*; bits 11-22: moon age / 4096), w: light shafts, storm, wetness (packWeather)
};

// must equal Constants in src/terrain/TerrainLayout.hpp
const float SEA_LEVEL = 0.0;
const float LAVA_LEVEL = -15000.0;

const uint CAMERA_IN_ROCK = 1u;  // inside solid rock (no collision): black
const uint CAMERA_IN_WATER = 2u; // below the sea surface, above the seabed, or in a river in flood (waterMud)
const uint RENDER_NO_SHADOWS = 4u;     // graphics options (same flag word)
const uint RENDER_NO_REFLECTIONS = 8u;
const uint RENDER_HEADLAMP = 1024u;
const uint MOON_AGE_SHIFT = 11u;       // 12 bits: 0 new, 1024 first quarter, 2048 full, 3072 last quarter

/** Strength of the light shafts, below 0: their debug view (packWeather). */
float shaftStrength(ScenePush s) {
    uint strength = uint(s.params.w) >> 17;
    return strength == 127u ? -1.0 : float(strength) / 32.0;
}

/** Weather of the moment (WeatherCycle), 0 .. 1: 0 as the climate wants it, 0.5 rain, 1 storm. It fades above the clouds. */
float stormLevel(ScenePush s) { return float((uint(s.params.w) >> 7) & 1023u) / 1023.0; }

/** How wet its rain left the ground, 0 .. 1. */
float stormWetness(ScenePush s) { return float(uint(s.params.w) & 127u) / 127.0; }

/** m above the sea that the highest breakers reach on a flat beach: shore_reach in Breakers.hpp. sea: its state, 0 .. 1 (WeatherCycle) */
float shoreReach(float sea) { return 0.4 + 2.6 * sea; }

uint cameraFlags(ScenePush s) {
    return uint(s.params.z);
}

/** Bits 0-23 of cameraChunk.w. */
uint worldSeed(ScenePush s) { return uint(s.cameraChunk.w) & 0xFFFFFFu; }

/** m, how far one sees in the air at sea level: the setting (bits 24-31 of cameraChunk.w), half as far again in clear weather. */
float sightRange(ScenePush s) {
    const float CLEAR = 23.0 / 15.0;
    return float(uint(s.cameraChunk.w) >> 24) * 250.0 * mix(CLEAR, 1.0, smoothstep(0.0, 0.3, stormLevel(s)));
}

// params.x, see packViewAndMist: bits 0-15 mist level (1/4 m), bits 16-23 reach of the detailed terrain (64 m)
float viewDistance(ScenePush s) {
    return float(uint(s.params.x) >> 16) * 64.0;
}

// height of the mist in the valleys of a plateau (m), 0: none
float mistLevel(ScenePush s) {
    return float(uint(s.params.x) & 0xFFFFu) * 0.25;
}

// waterMud of 1 in place of the mist, MUD_LEVEL in src/vulkan/ScenePipelines.hpp
const float MUD_LEVEL = 10000.0;

/** 0 .. 1, how muddy the water around a submerged camera is, 0 in the sea. Under water nobody asks for the mist. */
float waterMud(ScenePush s) { return (cameraFlags(s) & CAMERA_IN_WATER) != 0u ? min(mistLevel(s) / MUD_LEVEL, 1.0) : 0.0; }

vec3 cameraWorld(ScenePush s) {
    return vec3(s.cameraChunk.xyz) * 64.0 + s.cameraFrac.xyz;
}

/** Number of the coarsest chunk level (ChunkStreamer::levelsForViewDistance). */
int detailLevel(ScenePush s) { return max(int(ceil(log2(viewDistance(s) / 256.0))), 0); }

/** m, half the side of the box that the chunks fill. */
float detailReach(ScenePush s) { return 256.0 * exp2(float(detailLevel(s))); }

/** Whether p (world) lies in the box of the chunks, margin m from its sides. It moves by two of the largest chunks at a time (ChunkStreamer::rebuildDesired). */
bool insideDetail(vec3 p, float margin, ScenePush s) {
    int shift = detailLevel(s) + 1;
    vec3 d = abs(p - vec3((s.cameraChunk.xyz >> shift) << shift) * 64.0);
    return max(max(d.x, d.y), d.z) < detailReach(s) - margin;
}

/** m along dir (unit length) until a ray from p (world) leaves the box of the chunks; 0 outside of it. */
float detailExit(vec3 p, vec3 dir, ScenePush s) {
    if (!insideDetail(p, 0.0, s)) return 0.0;
    int shift = detailLevel(s) + 1;
    vec3 q = p - vec3((s.cameraChunk.xyz >> shift) << shift) * 64.0;
    vec3 way = (detailReach(s) - q * sign(dir)) / max(abs(dir), vec3(1e-5));
    return min(way.x, min(way.y, way.z));
}

/** m by which the round Earth has sunk away at this distance; the air bends the light a little after it. */
float earthDrop(float way) { return way * way / (2.0 * 7430000.0); }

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
const float MIE_G = 0.85;
const float MIE_HALO = 0.6; // artistic: a smaller halo around the sun than the aerosol would give
const float SKY_RADIANCE = 80.0;          // sun irradiance in sky radiance units
const float SUN_DISC_RADIANCE = 1800.0;   // HDR: drives bloom / glare
const float SUN_COS_RADIUS = 0.999989;    // 0.27 degrees
const float AERIAL_PATH_SCALE = 2.5;      // aerosol haze: the lower air is hazier than the clear-air model
const vec3 NIGHT_SKY = vec3(0.0004, 0.0006, 0.0014); // starlight and airglow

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

/**
 * In-scattered radiance along dir over pathLength (m), sunlight and sky as at altitude h. density: of the air (x) and the
 * aerosol (y) on the way, 1 at sea level. transmittance: of that path; lit: the same, but never below that of the whole sky,
 * for the light alone: no haze is brighter than the sky behind it.
 */
vec3 airLight(vec3 dir, vec3 sunDir, float h, vec2 density, float pathLength, out vec3 transmittance, out vec3 lit) {
    float mu = dot(dir, sunDir);
    vec3 betaR = BETA_R * density.x;
    float betaM = BETA_M * density.y;
    vec3 betaExt = betaR + vec3(betaM * 1.11);

    // the horizon of the lowlands stays blue, from high mountains it is the white rim below a dark sky
    vec3 tauColumn = columnDepth(h) * min(airMass(max(dir.y, 0.0)), mix(5.0, 12.0, smoothstep(1000.0, 7000.0, h)));
    vec3 tau = betaExt * pathLength;
    transmittance = exp(-tau);
    lit = exp(-tauColumn * (1.0 - exp(-tau / tauColumn)));
    float twilight = smoothstep(-0.18, 0.03, sunDir.y);
    vec3 sunT = exp(-columnDepth(h) * airMass(max(sunDir.y, 0.0) + 0.02));
    vec3 scatter = (betaR * phaseRayleigh(mu) + vec3(betaM * MIE_HALO * phaseMie(mu))) / betaExt;
    vec3 single = SKY_RADIANCE * sunT * scatter * (1.0 - lit);
    vec3 multiple = SKY_RADIANCE * 0.012 * (1.0 - lit) * vec3(0.35, 0.55, 1.0) * (0.3 + 0.7 * sunT.g);
    return (single + multiple) * twilight;
}

/** Density of the air and of the aerosol at altitude h, 1 at sea level. */
vec2 airDensity(float h) { return exp(-max(h, 0.0) / vec2(H_R, H_M)); }

/** Their means over a straight way from altitude h to h + rise. */
vec2 airDensity(float h, float rise) {
    float a = max(h, 0.0), b = max(h + rise, 0.0);
    const vec2 H = vec2(H_R, H_M);
    if (abs(b - a) < 20.0) return exp(-0.5 * (a + b) / H);
    return H * (exp(-a / H) - exp(-b / H)) / (b - a);
}

/** Light of the whole sky along dir, seen from altitude h. */
vec3 atmosphereInscatter(vec3 dir, vec3 sunDir, float h) {
    vec3 transmittance, lit;
    return airLight(dir, sunDir, h, airDensity(h), 1e9, transmittance, lit);
}

// ---------------- night: moon, stars, Milky Way ----------------
// The moon follows the sun's great circle, moonAge x 360 degrees behind it (new moon: beside the sun, full moon:
// opposite). The angle to the sun gives its phase and brightness, at new moon both vanish. At night it is the key
// light (KEY_DIR / KEY_COLOR) and lights the sky through the same atmosphere model.
const vec3 SKY_AXIS = vec3(0.0, -0.468, 0.884); // normal of the sun's daily path

/** Sun and moon, unpacked once per use from the push constant. */
struct SkyLight {
    vec3 sunDir;
    vec3 moonDir;
    float moonLight; // 0 new moon .. 1 full moon

    // 0 clear .. 1 closed grey deck of a storm
    float overcast;

    // light of a flash of lightning on the land around the camera, 0: none
    float flash;
};

// radiance of the deck of clouds in a flash of 1
const vec3 FLASH_SKY = vec3(0.50, 0.58, 0.80);

vec3 moonDirection(vec3 sunDir, float moonAge) {
    vec3 pole = normalize(SKY_AXIS - sunDir * dot(SKY_AXIS, sunDir));
    float lag = -2.0 * PI * moonAge;
    vec3 onPath = sunDir * cos(lag) + cross(pole, sunDir) * sin(lag);
    return normalize(onPath + pole * 0.06); // tilted orbit: passes beside the sun, not in front of it
}

/** Moonlight relative to the full moon (Allen's phase law); 0 while less than 1 % of the disc is lit. */
float moonPhaseLight(vec3 sunDir, vec3 moonDir) {
    float c = clamp(dot(sunDir, moonDir), -1.0, 1.0);
    float phase = 180.0 - degrees(acos(c));
    float lit = 0.5 - 0.5 * c;
    return pow(10.0, -0.4 * (0.026 * phase + 4e-9 * pow(phase, 4.0))) * smoothstep(0.01, 0.02, lit);
}

SkyLight skyLight(ScenePush s) {
    SkyLight l;
    l.sunDir = normalize(s.sunDir.xyz);
    l.moonDir = moonDirection(l.sunDir, float((cameraFlags(s) >> MOON_AGE_SHIFT) & 4095u) / 4096.0);
    l.moonLight = moonPhaseLight(l.sunDir, l.moonDir);
    l.overcast = smoothstep(0.2, 0.9, stormLevel(s));
    l.flash = max(length(s.sunDir.xyz) - 1.0005, 0.0);
    return l;
}

float nightFactor(vec3 sunDir) { return 1.0 - smoothstep(-0.2, -0.09, sunDir.y); } // after civil twilight

vec3 keyLightDir(SkyLight l) { return nightFactor(l.sunDir) > 0.5 ? l.moonDir : l.sunDir; }

const vec3 MOON_IRRADIANCE = vec3(0.62, 0.70, 0.86) * 0.105; // full moon, in the units of SUN_COLOR * intensity
const float MOON_SKY = 0.018;                               // sky lit by the full moon / sunlit sky
const float MOON_COS_RADIUS = 0.99993;                      // ~0.68 deg (drawn a little larger than the real 0.5)

vec3 moonColorAt(SkyLight l, float h) {
    vec3 m = l.moonDir;
    return MOON_IRRADIANCE * l.moonLight * exp(-columnDepth(h) * airMass(max(m.y, 0.0) + 0.02)) * smoothstep(-0.02, 0.08, m.y) *
           nightFactor(l.sunDir);
}

/** Brightness of the sky and of lit water: 1 by day, down to starlight. */
float skyLevel(SkyLight l) {
    return max(daylight(l.sunDir), 0.05 * l.moonLight * smoothstep(-0.02, 0.2, l.moonDir.y) + 0.002) * (1.0 - 0.7 * l.overcast);
}

vec3 starHash3(vec3 p) {
    p = fract(p * vec3(443.897, 441.423, 437.195));
    p += dot(p, p.yxz + 19.19);
    return fract((p.xxy + p.yxx) * p.zyx);
}

// stars + Milky Way + moon disc, in the frame that turns with the time of day (axis of the sun's daily path)
vec3 nightSky(vec3 dir, SkyLight l, float h, float time) {
    vec3 sunDir = l.sunDir;
    float night = nightFactor(sunDir) * smoothstep(-0.05, 0.12, dir.y);
    vec3 result = vec3(0.0);
    vec3 m = l.moonDir;
    if (night > 0.0) {
        const vec3 E1 = vec3(1.0, 0.0, 0.0);
        const vec3 E2 = vec3(0.0, 0.884, 0.468);
        float a = atan(dot(sunDir, E2), dot(sunDir, E1));
        float ca = cos(-a), sa = sin(-a);
        vec3 d = vec3(dot(dir, E1), dot(dir, E2), dot(dir, SKY_AXIS));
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
        result *= 1.0 - 0.7 * l.moonLight * smoothstep(0.6, 0.99, dot(dir, m));
        result *= night;
    }
    // moon disc: phase from the sun direction, maria, limb darkening; slightly reddened near the horizon
    float c = dot(dir, m);
    if (c > MOON_COS_RADIUS && m.y > -0.02 && l.moonLight > 0.0) {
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

/** Light of the sky below the closed deck of a storm: grey, share: how much of it is left. */
vec3 underDeck(vec3 light, SkyLight l, float share) {
    float grey = 0.92 * l.overcast;
    return mix(light, vec3(0.88, 0.96, 1.04) * dot(light, vec3(0.2126, 0.7152, 0.0722)) * share, grey);
}

/**
 * Brightness of the drawn sky and haze over the light they give (skyAmbient has its own factor, 0.11). By day the
 * sunlit ground is about as bright as the sky, after sunset the eye keeps the sky bright and blue. Below the deck of a
 * storm no ground is sunlit.
 */
float skyScale(vec3 sunDir, float overcast) {
    return mix(1.0, 0.38, daylight(sunDir) * (1.0 - 0.8 * overcast));
}

/**
 * Light of the air along dir as seen from altitude h: from high mountains the light scattered many times over the lowlands
 * whitens it toward the horizon and below, the sky above stays dark.
 */
vec3 whitened(vec3 light, vec3 dir, float h) {
    float share = 0.75 * smoothstep(1500.0, 7500.0, h) * smoothstep(0.19, -0.03, dir.y) * mix(1.0, 0.45, smoothstep(-0.08, -0.4, dir.y));
    return mix(light, vec3(1.70, 1.78, 1.90) * dot(light, vec3(0.2126, 0.7152, 0.0722)), share);
}

/** Light of the sky along dir without the disc of the sun, in the units of SKY_RADIANCE. */
vec3 skyLightAt(vec3 dir, SkyLight l, float h) {

    // from a mountain the way to the horizon leads down into the denser air
    float eye = h;
    h *= mix(0.35, 1.0, smoothstep(-0.04, 0.14, dir.y));
    vec3 d = normalize(vec3(dir.x, max(dir.y, 0.0) + 0.002, dir.z)); // below the horizon: horizon haze
    vec3 sky = atmosphereInscatter(d, l.sunDir, h) + NIGHT_SKY;
    float night = nightFactor(l.sunDir) * l.moonLight;
    if (night > 0.0) { // moonlit sky: the same scattering lit by the moon
        sky += atmosphereInscatter(d, l.moonDir, h) * MOON_SKY * night * smoothstep(-0.05, 0.1, l.moonDir.y);
    }

    return underDeck(whitened(sky, dir, eye), l, mix(0.32, 0.55, clamp(dir.y, 0.0, 1.0))) + FLASH_SKY * l.flash;
}

/** The sky as it is drawn, without the disc of the sun. */
vec3 skyColorNoDiscAt(vec3 dir, SkyLight l, float h) {
    return skyLightAt(dir, l, h) * skyScale(l.sunDir, l.overcast);
}

vec3 skyColorAt(vec3 dir, SkyLight l, float h) {
    vec3 sunDir = l.sunDir;
    vec3 sky = skyColorNoDiscAt(dir, l, h);
    float c = dot(dir, sunDir);
    if (c > SUN_COS_RADIUS && dir.y > -0.01) {
        float r = sqrt(clamp((1.0 - c) / (1.0 - SUN_COS_RADIUS), 0.0, 1.0));
        float limb = 1.0 - 0.6 * (1.0 - sqrt(1.0 - r * r)); // limb darkening
        sky += (1.0 - l.overcast) * SUN_DISC_RADIANCE * sunTransmittance(sunDir, h) * limb * smoothstep(-0.02, 0.01, sunDir.y);
    }
    return sky;
}

vec3 skyColor(vec3 dir, SkyLight l) {
    return skyColorAt(dir, l, 0.0);
}

/** Brightness of the closed deck of a storm over skyColor. The clouds are drawn before the sky: what lies behind them or mirrors them needs it. */
float deckShade(SkyLight l) { return 1.0 - 0.7 * l.overcast; }

/**
 * Ambient light of the sky at altitude h: cosine-weighted mean of its radiance (+ starlight), in lighting units.
 * One look at the sky beside the sun gives the scattering of the air, the glow around the sun is added in closed form:
 * a sample in it would stand for a much larger part of the sky. Fitted to the integral, within 11 % (sun 0 .. 80 degrees, 0 .. 12 km).
 */
vec3 skyAmbient(SkyLight l, float h) {
    vec3 across = normalize(vec3(-l.sunDir.z, 0.0, l.sunDir.x) + vec3(1e-4, 0.0, 0.0));
    vec3 air = skyLightAt(normalize(across + vec3(0.0, 0.4, 0.0)), l, h);

    float a = max(h, 0.0);
    float mie = BETA_M * exp(-a / H_M);
    vec3 column = columnDepth(h);
    vec3 scattered = 1.0 - exp(-column * min(airMass(l.sunDir.y), 5.0));
    vec3 glow = SKY_RADIANCE * exp(-column * airMass(max(l.sunDir.y, 0.0) + 0.02)) * mie * MIE_HALO /
                (BETA_R * exp(-a / H_R) + vec3(mie * 1.11)) * scattered * (max(l.sunDir.y, 0.0) + 0.04) / PI *
                smoothstep(-0.18, 0.03, l.sunDir.y);
    return (0.837 * air + 0.720 * underDeck(glow, l, 0.4)) * 0.11 + vec3(0.0008, 0.0010, 0.0015);
}

#define SKY_LIGHT skyLight(scene)
#define SUN_COLOR sunColorAt(normalize(scene.sunDir.xyz), cameraWorld(scene).y)
// key light: the sun by day, the moon at night (shading, shadow rays and cloud lighting follow it)
#define KEY_DIR keyLightDir(SKY_LIGHT)
#define KEY_COLOR (nightFactor(normalize(scene.sunDir.xyz)) > 0.5 ? moonColorAt(SKY_LIGHT, cameraWorld(scene).y) \
                                                                   : SUN_COLOR * scene.sunDir.w)
#define KEY_ON (nightFactor(normalize(scene.sunDir.xyz)) > 0.5 ? SKY_LIGHT.moonLight > 0.0 && SKY_LIGHT.moonDir.y > -0.02 \
                                                               : scene.sunDir.w > 0.0)
#define SKY_AMBIENT skyAmbient(SKY_LIGHT, cameraWorld(scene).y)
// sky radiance in the lighting units of SKY_AMBIENT (diffuse ambient = albedo * radiance for a uniform sky)
#define SKY_AMBIENT_RADIANCE(dir) (0.11 * skyLightAt(dir, SKY_LIGHT, cameraWorld(scene).y))

/** Length of the way through the air (m) in applyFog: the haze is a matter of the first tens of km. */
float airPath(float dist) { return dist * (1.0 + (AERIAL_PATH_SCALE - 1.0) * exp(-dist / 20000.0)); }

/**
 * Share of a surface that the haze has turned into the sky behind it. sight: m, how far one sees at sea level (sightRange);
 * the aerosol lies low, over the valleys one sees farther, from mountain to mountain up to 200 km. density: airDensity of
 * the way.
 */
float hazeShare(float dist, float sight, vec2 density) {
    const float FARTHEST = 200000.0;
    float range = min(sight / max(density.y, 1e-4), FARTHEST);
    return 1.0 - exp(-3.0 * dist * dist / (range * range));
}

// aerial perspective: physical in-scattering / extinction over the path, and the haze that ends the sight
vec3 applyFog(vec3 color, vec3 relPos, SkyLight l, float sight, float camHeight) {
    float dist = length(relPos);
    vec3 dir = relPos / max(dist, 1e-3);
    vec2 density = airDensity(camHeight, relPos.y);
    vec3 t, lit;
    vec3 inscatter = airLight(dir, l.sunDir, camHeight + relPos.y * 0.5, density, airPath(dist), t, lit);
    vec3 c = color * t + underDeck(whitened(inscatter, dir, camHeight), l, 0.4) * skyScale(l.sunDir, l.overcast);
    return mix(c, skyColorNoDiscAt(dir, l, camHeight), hazeShare(dist, sight, density));
}

// share of applyFog that makes the halo around the sun (forward scattering of the aerosol). The fog takes all air as
// sunlit; the light shaft pass subtracts this for the air in the shadow of a mountain (or the halo shines through it).
vec3 sunHalo(vec3 relPos, vec3 sunDir, float sight, float camHeight) {
    float dist = length(relPos);
    vec3 dir = relPos / max(dist, 1e-3);
    vec3 unused, pathT, skyT;
    float h = camHeight + relPos.y * 0.5;
    vec2 density = airDensity(camHeight, relPos.y);
    airLight(dir, sunDir, h, density, airPath(dist), unused, pathT);
    airLight(dir, sunDir, camHeight, airDensity(camHeight), 1e9, unused, skyT);
    float betaM = BETA_M * density.y;
    vec3 share = betaM * MIE_HALO * phaseMie(dot(dir, sunDir)) / (BETA_R * density.x + vec3(betaM * 1.11));
    vec3 sunT = exp(-columnDepth(h) * airMass(max(sunDir.y, 0.0) + 0.02));
    float edge = hazeShare(dist, sight, density);
    return skyScale(sunDir, 0.0) * SKY_RADIANCE * sunT * share * (1.0 - mix(pathT, skyT, edge)) * smoothstep(-0.18, 0.03, sunDir.y);
}

// 0 near the surface, 1 at the mantle: drives the hot strata, lava and the reddish haze
float heatAt(float y) {
    return smoothstep(6000.0, 14700.0, -y);
}

// cave air is dark; only the lava sea lights the air of the mantle cavern
vec3 caveHazeColor(float y) {
    return vec3(0.09, 0.030, 0.010) * smoothstep(14200.0, 14800.0, -y);
}

// light coming back from deep sea water
const vec3 WATER_TINT = vec3(0.010, 0.055, 0.080);

// the same of a river in flood, full of soil
const vec3 MUDDY_WATER = vec3(0.074, 0.062, 0.0385);

// sunlit water column colour, darkening with depth (y < 0)
vec3 waterColor(float y, SkyLight l) {
    return WATER_TINT * skyLevel(l) * exp(min(y - SEA_LEVEL, 0.0) / 150.0);
}

// the water around the camera seen along dir, without an end: brighter toward the surface
vec3 waterGlow(vec3 dir, float y, SkyLight l) {
    return waterColor(y, l) * mix(0.55, 1.75, smoothstep(-1.0, 1.0, dir.y));
}

/** waterGlow around a submerged camera; in a river in flood only some light from above is left in the mud. */
vec3 submergedGlow(vec3 dir, ScenePush s, SkyLight l) {
    if (waterMud(s) <= 0.0) return waterGlow(dir, cameraWorld(s).y, l);

    // the mud right before the eye throws the light of the lamp back
    vec3 lamp = (cameraFlags(s) & RENDER_HEADLAMP) != 0u ? vec3(0.16, 0.12, 0.08) : vec3(0.0);
    return MUDDY_WATER * (skyLevel(l) * mix(0.3, 1.3, smoothstep(-0.7, 1.0, dir.y)) + lamp);
}

// Optical depth of a fog layer between the camera and a point: density (1/m) up to the height base, thinning out above
// it with a scale height of 30 m.
float fogLayerDepth(vec3 relPos, float camHeight, float base, float density) {
    const float H = 30.0;
    float y0 = max(camHeight - base, 0.0), y1 = max(camHeight + relPos.y - base, 0.0);
    float dy = y1 - y0;
    float column = abs(dy) > 0.5 ? H * (exp(-y0 / H) - exp(-y1 / H)) / dy : exp(-0.5 * (y0 + y1) / H);
    return density * length(relPos) * column;
}

// Fog for any surface seen from the camera: air, cave haze (camera underground) or water (camera submerged).
vec3 sceneFog(vec3 color, vec3 relPos, ScenePush s) {
    vec3 cam = cameraWorld(s);
    SkyLight l = skyLight(s);
    vec3 sunDir = l.sunDir;
    float dist = length(relPos);
    if ((cameraFlags(s) & CAMERA_IN_WATER) != 0u) {
        float mud = waterMud(s);
        vec3 glow = submergedGlow(relPos / max(dist, 1e-3), s, l);
        if (mud <= 0.0) return color * exp(-dist / vec3(9.0, 32.0, 45.0)) + glow * (1.0 - exp(-dist / 35.0));

        // through the mud one hardly sees one's hand, red light gets the farthest
        return mix(glow, color, exp(-dist * mud / vec3(0.75, 0.62, 0.45)));
    }
    vec3 air = applyFog(color, relPos, l, sightRange(s), cam.y);
    // valley fog over the valleys around the viewer, in calm mornings after sunrise, or forced (RENDER_WEATHER_FOG),
    // and the mist of the plateaus at all hours; coloured like the horizon sky in the view direction
    float morning = smoothstep(-0.02, 0.06, sunDir.y) * (1.0 - smoothstep(0.2, 0.45, sunDir.y)) * step(0.0, sunDir.x);
    float valleyFog = (cameraFlags(s) & 512u) != 0u ? 1.0 : morning * 0.45;
    float layers = 0.0;

    // these layers are those of the land around the camera, not of the lowlands on the horizon
    vec3 local = relPos * min(1.0, 6000.0 / max(dist, 1.0));
    if (valleyFog > 0.0) {
        // layer base: just below the ground under the camera (valleys around the viewer fill, ridges stay clear)
        float base = max(cam.y + s.params.y - 15.0, 0.0); // params.y: camera depth below the surface (< 0 above)
        layers += fogLayerDepth(local, cam.y, base, 0.006 * valleyFog);
    }
    if (mistLevel(s) > 0.0) {
        layers += fogLayerDepth(local, cam.y, mistLevel(s), 0.003);
    }

    // rain hides what is farther than some km
    if (l.overcast > 0.0) layers += 0.0007 * l.overcast * dist;
    if (layers > 0.0) {
        vec3 fogColor = skyColorNoDiscAt(normalize(vec3(relPos.x, 0.02, relPos.z) + vec3(1e-4)), l, cam.y) * 0.9;
        air = mix(air, fogColor, 1.0 - exp(-layers));
    }
    float underground = smoothstep(4.0, 20.0, s.params.y);
    if (underground <= 0.0) {
        return air;
    }
    // caves: dusty air dims what lies further away, at most to a third (the world outside, seen through an opening)
    float mantle = smoothstep(14200.0, 14800.0, -cam.y);
    float tau = mix(min(dist, 400.0) / 400.0, dist / 1500.0, mantle);
    vec3 cave = mix(color, caveHazeColor(cam.y), 1.0 - exp(-tau));
    return mix(air, cave, underground);
}

/** The same for the scene. By day the moon, which is not cheap to place, makes no difference: its term stays below 0.052. */
float skyLevel(ScenePush s) {
    float day = daylight(normalize(s.sunDir.xyz));
    if (day > 0.052) return day * (1.0 - 0.7 * smoothstep(0.2, 0.9, stormLevel(s)));
    return skyLevel(skyLight(s));
}

/**
 * Water between a camera above it and a submerged (not underground) surface point. absorbed: waterAbsorption over that
 * point, gives the depth: another value kept across the ray queries of the terrain costs a third of its time.
 */
vec3 submergedView(vec3 color, vec3 relPos, vec3 worldPos, vec3 absorbed, ScenePush s) {
    vec3 cam = cameraWorld(s);
    float depth = -8.0 * log(max(absorbed.r, 1e-6));
    float level = worldPos.y + depth;
    if (depth <= 0.0 || cam.y <= level || (cameraFlags(s) & CAMERA_IN_WATER) != 0u) {
        return color;
    }

    // the ray is refracted at the surface: below it runs steeper
    float across = length(relPos.xz) / max(length(relPos), 1e-3) / 1.33;
    float path = depth / sqrt(1.0 - across * across);

    // red goes first; rivers and lakes are more turbid than the sea and have the colour of water.frag
    bool sea = level <= SEA_LEVEL + 0.01;
    vec3 clear = exp(-path / (sea ? vec3(9.0, 19.0, 24.0) : vec3(5.0, 9.0, 8.0)));
    return mix((sea ? WATER_TINT : vec3(0.018, 0.055, 0.060)) * skyLevel(s), color, clear);
}

#endif
