//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Per-frame camera data for the temporal / camera passes (src/vulkan/FrameData.hpp), one slot per frame in flight.

#ifndef FRAME_DATA_GLSL
#define FRAME_DATA_GLSL

struct FrameData {
    mat4 invViewProj;  // current, jittered (reconstructs camera-relative positions from depth)
    mat4 prevViewProj; // previous frame, unjittered, relative to the previous camera
    vec4 cameraDelta;  // xyz: current camera - previous camera (m), w: 1 = history valid
    vec4 jitter;       // xy: current jitter (uv units), z: s since the last frame (scene time), w: number of the frame, 0 .. 63
    vec4 camera;       // x: focus distance (m, 0 = auto), y: aperture (DOF strength, 0 = off), z: motion blur, w: frame dt
    vec4 look;         // x: vignette, y: grain, z: grading (0 = off), w: time

    // x: strength of the dreamy glow (Orton effect, halation), 0 = off
    vec4 dream;

    // the blurred part of the frame behind the menu: rgb mixed into it, a: opacity (0 = no menu)
    vec4 panelShade;

    // x: right end, y: width of the soft edge before it (uv units)
    vec4 panelShape;

    // xyz: foot of the bolt of lightning, relative to the camera (m), w: its brightness, 0 = none
    vec4 lightning;

    // x: random number of the bolt, y: 1 it reaches the ground, 0 it stays in the clouds, z: its brightness,
    // w: height of the bottom of the clouds there (m)
    vec4 lightningForm;

    // how much brighter than in the frame before, x: the bolt (lightning.w), y: its light on the land and the sky (SkyLight.flash)
    vec4 lightningRise;

    // pads the struct to the 512-byte slot stride of the buffer
    vec4 reserved[14];
};

#endif
