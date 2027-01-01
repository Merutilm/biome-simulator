//
// Created by Claude Opus 5.6 on 2027-01-01.
//
// Rivers that rise in the rain and leave their beds. The ground and the net of the streams stay as they are, only the level of the water
// moves: FloodGround says how far, FloodField in src/terrain/Flood.hpp how much of it there is at the moment. The same as in Flood.hpp.
// Needs density.glsl; floodGround only with WATER_NET_BINDING.

#ifndef FLOOD_GLSL
#define FLOOD_GLSL

/** What the greatest flood does at a place. */
struct FloodGround {
    // m, of the river that floods the place, without the flood
    float level;

    // m, by which it rises; 0: no flood gets here
    float rise;

    // 1 .. 2 in the bed, 0 .. 1 on the land beside it: how far the water gets over the bank
    float spread;

    // 0 .. 1, how brown the water turns
    float mud;

    // m, by which the noise lifts the ground there over its base height, < 0: a hollow (groundLift)
    float lift;
};

const FloodGround NO_FLOOD = FloodGround(0.0, 0.0, 0.0, 0.0, 0.0);

// m, height of the bank above the river (riverBed): a flood has to rise over it
const float FLOOD_BANK = 0.4;

// m under the ground at which its water ends at the sides, so that no edge of it hangs over the land
const float FLOOD_SINK = 3.0;

#ifdef WATER_NET_BINDING
/** m by which a river of this width rises: small streams less. */
float floodRise(float halfWidth) { return 1.7 * halfWidth / (halfWidth + 3.5) * riverOpen(halfWidth); }

/** m by which the open ground lies over its base height: where terrainNoise makes the density of the rock 0. */
float groundLift(vec2 xz, float height, float mountain, float waterWeight, float swamp, float calm, uint seed) {
    float lift = 0.0;
    [[dont_unroll]] for (int i = 0; i < 2; ++i) lift = terrainNoise(vec3(xz.x, height + lift, xz.y), mountain, waterWeight, swamp, calm, seed) / 0.12;
    return lift;
}

/**
 * height, mountain, swamp, calm: of the column, water: InlandWater there without a flood, temperature: at sea level. The flood ends at the
 * sea and at lakes, where the water falls, and in the cold.
 */
FloodGround floodGround(vec2 xz, float height, float mountain, float swamp, float calm, InlandWater water, float temperature, uint seed) {
    uvec4 nearby = waterNearby(xz);
    bool river = water.kind == WATER_RIVER && water.weight > 0.0;
    if (nearby.y == 0u || water.heat > 0.0 || (water.kind != WATER_NONE && !river)) return NO_FLOOD;
    vec2 warp = channelWarp(xz, seed);

    // what one walks on: beside a river the noise digs hollows that lie metres below its level
    float lift = groundLift(xz, height, mountain, water.weight, swamp, calm, seed), land = height + lift;

    // a lobed edge, each bank for itself
    float lobes = 1.0 + 0.9 * gradientNoise(vec3(xz / 41.0, 29.5), seed + 173u) + 0.4 * gradientNoise(vec3(xz / 13.0, 30.5), seed + 174u);
    FloodGround sum = FloodGround(0.0, 0.0, 0.0, 0.0, lift);
    float shares = 0.0;
    ChannelPoint nearest = NO_CHANNEL;
    uint channel = ~0u;
    [[dont_unroll]] for (uint i = 0u; i <= nearby.y; ++i) {
        // behind the last piece of a channel
        bool end = i == nearby.y;
        Segment segment = waterSegment(waterListed(nearby.x + min(i, nearby.y - 1u)));
        if ((end || segment.channel != channel) && nearest.t < 1e8) {
            // a large river dams up the small one that joins it
            float beside = max(nearest.t - nearest.halfWidth, 0.0);
            float share = nearest.halfWidth * nearest.halfWidth * exp(-beside / 5.0);
            float calm = smoothstep(0.0, 2.5, nearest.level);

            // no step between the pieces above and below a waterfall
            float even = smoothstep(30.0, 140.0, abs(nearest.lip));
            shares += share;
            sum.level += share * nearest.level;
            sum.rise += share * calm * even * floodRise(nearest.halfWidth);
            sum.mud += share * calm * smoothstep(0.3, 4.0, nearest.halfWidth);

            // over the bank onto land that hardly falls away behind it
            float reach = (12.0 + 2.2 * nearest.halfWidth) * max(lobes, 0.3);
            float low = mix(1.0, 1.0 - smoothstep(0.8, 2.5, nearest.level - land), smoothstep(0.0, 4.0, beside));
            float over = (1.0 - smoothstep(0.35 * reach, reach, beside)) * low;
            sum.spread = max(sum.spread, over + 1.0 - smoothstep(0.0, 3.0, nearest.t - nearest.halfWidth));
            nearest = NO_CHANNEL;
        }
        if (!end) {
            ChannelPoint here = nearestOn(segment, xz, warp);
            if (here.t < nearest.t) nearest = here;
            channel = segment.channel;
        }
    }
    if (shares < 1e-20 || (sum.spread <= 0.0 && !river)) return NO_FLOOD;

    // the river that one sees, and without a step the nearest ones beyond its banks
    sum.level = mix(sum.level / shares, water.level, smoothstep(0.0, 0.3, water.weight));

    // frozen rivers stay as they are, and where the water is swift it runs off
    float thawed = smoothstep(-5.0, 1.0, temperature - 0.0065 * max(sum.level, 0.0)), open = thawed;
    [[dont_unroll]] for (uint i = 0u; i < nearby.w; ++i) {
        vec4 lake = uintBitsToFloat(waterNet[waterNet[1].w + waterListed(nearby.z + i)]);
        float away = distance(xz, lake.xy) / lake.z;
        if (away < 2.6) open = min(open, thawed * max(smoothstep(1.06, 2.0, lakeShape(xz, lake, height, seed)), smoothstep(2.0, 2.6, away)));
    }
    sum.rise *= open * (1.0 - 0.55 * smoothstep(1.5, 4.0, length(water.flow))) / shares;
    sum.mud *= open / shares;

    // deep below the ground nobody sees it
    return sum.level - land + sum.rise < -6.0 ? NO_FLOOD : sum;
}
#endif

/** m of water over the ground (height + lift) of a place, < 0: none. flood: 0 .. 1. At 0 only right in the bed: floodBegun */
float floodDepth(FloodGround ground, float height, float flood) {
    float up = ground.rise * flood, surface = ground.level - height - ground.lift + up;

    // low land behind the bank fills up from above, along its own slope
    float film = (up - FLOOD_BANK + FLOOD_SINK) * min(ground.spread, 1.0) - FLOOD_SINK;
    return mix(min(surface, film), surface, clamp(ground.spread - 1.0, 0.0, 1.0));
}

/** 0 .. 1: with the first rain the level that the land has in dry weather turns into that of the flood. */
float floodBegun(FloodGround ground, float flood) { return smoothstep(0.0, 0.25, ground.rise * flood); }

/** 0 .. 1, whether a place counts as water, also where no river is in dry weather. depth: floodDepth */
float floodCover(FloodGround ground, float depth, float flood) {
    return smoothstep(-2.5, -1.5, depth) * smoothstep(0.0, 0.1, ground.rise * flood);
}

/** 0 .. 1, how brown the water is. */
float floodMud(FloodGround ground, float flood) { return ground.mud * smoothstep(0.0, 0.5, flood); }

#endif
