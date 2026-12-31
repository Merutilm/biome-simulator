//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#include "MammalPlan.hpp"

namespace merutilm::biome {

    /** Bodies of grown animals in m: joints and thickness from skeletons and measurements of the species. */
    namespace {
        MammalPlan deer() {
            MammalPlan plan;
            plan.name = "deer";
            plan.spine = {{{0.0f, 1.04f, -0.66f}, 0.05f, 0.055f, Bone::PELVIS},
                          {{0.0f, 0.98f, -0.45f}, 0.17f, 0.235f, Bone::PELVIS},
                          {{0.0f, 0.965f, -0.2f}, 0.185f, 0.235f, Bone::LOIN},
                          {{0.0f, 0.945f, 0.08f}, 0.2f, 0.265f, Bone::CHEST},
                          {{0.0f, 0.96f, 0.32f}, 0.17f, 0.285f, Bone::CHEST},
                          {{0.0f, 1.0f, 0.4375f}, 0.15f, 0.2081f, Bone::NECK},
                          {{0.0f, 1.2068f, 0.6736f}, 0.112f, 0.17f, Bone::NECK_TOP},
                          {{0.0f, 1.4493f, 0.8136f}, 0.07f, 0.095f, Bone::HEAD}};
            plan.head = {{{0.0f, 1.4493f, 0.8136f}, 0.07f, 0.095f, Bone::HEAD},
                         {{0.0f, 1.3454f, 0.9254f}, 0.0693f, 0.084f, Bone::HEAD},
                         {{0.0f, 1.2704f, 1.0472f}, 0.05f, 0.063f, Bone::HEAD},
                         {{0.0f, 1.2084f, 1.1576f}, 0.042f, 0.045f, Bone::HEAD}};
            plan.tail = {{{0.0f, 1.04f, -0.66f}, 0.05f, 0.055f, Bone::TAIL}, {{0.0f, 0.985f, -0.7f}, 0.044f, 0.045f, Bone::TAIL_TIP}, {{0.0f, 0.93f, -0.74f}, 0.035f, 0.03f, Bone::TAIL_TIP}};
            plan.muscles = {
                    {{{{0.0f, 1.3089f, 0.8383f}, 0.054f, 0.058f, Bone::HEAD}, {{0.0f, 1.2653f, 0.966f}, 0.0475f, 0.0499f, Bone::HEAD}, {{0.0f, 1.2217f, 1.0937f}, 0.0361f, 0.0306f, Bone::HEAD}}, 0.0294f},
                    {{{{0.075f, 0.9516f, -0.556f}, 0.062f, 0.104f, Bone::PELVIS}, {{0.0969f, 0.766f, -0.4806f}, 0.068f, 0.104f, Bone::FEMUR}, {{0.1187f, 0.5803f, -0.4052f}, 0.0437f, 0.0726f, Bone::TIBIA}}, 0.0686f},
                    {{{{0.1196f, 0.7181f, -0.3174f}, 0.0375f, 0.0688f, Bone::FEMUR}, {{0.0806f, 0.7737f, -0.1049f}, 0.0375f, 0.0438f, Bone::LOIN}}, 0.075f},
                    {{{{0.0f, 1.02f, 0.62f}, 0.075f, 0.1f, Bone::NECK}, {{0.0f, 1.13f, 0.72f}, 0.07f, 0.085f, Bone::NECK_TOP}, {{0.0f, 1.26f, 0.8f}, 0.05f, 0.055f, Bone::NECK_TOP}}, 0.09f}};
            plan.pelvis = {0.0f, 0.9875f, -0.42f};
            plan.loin = {0.0f, 0.965f, -0.2f};
            plan.chest = {0.0f, 0.945f, 0.08f};
            plan.neck = {0.0f, 1.0f, 0.4375f};
            plan.neckTop = {0.0f, 1.2068f, 0.6736f};
            plan.poll = {0.0f, 1.4493f, 0.8136f};
            plan.fore = {{{{0.08f, 1.1471f, 0.3471f}, 0.04f, 0.08f},
                          {{0.13f, 0.8645f, 0.4973f}, 0.0635f, 0.1089f},
                          {{0.115f, 0.6787f, 0.33f}, 0.056f, 0.084f, {0.04f, 0.05f}},
                          {{0.105f, 0.3938f, 0.335f}, 0.036f, 0.04f, {0.02f, 0.023f}},
                          {{0.1f, 0.1188f, 0.335f}, 0.027f, 0.03f},
                          {{0.1f, 0.0f, 0.4181f}, 0.04f, 0.045f}}, false, 1.1f, {0.045f, 0.1f}};
            plan.hind = {{{{0.1f, 0.9875f, -0.42f}, 0.1f, 0.2f},
                          {{0.13f, 0.7056f, -0.3174f}, 0.0638f, 0.1105f, {0.0486f, 0.0854f}},
                          {{0.105f, 0.4271f, -0.5124f}, 0.034f, 0.05f, {0.022f, 0.026f}},
                          {{0.1f, 0.1188f, -0.48f}, 0.027f, 0.03f},
                          {{0.1f, 0.0f, -0.3968f}, 0.04f, 0.045f}}, false, 1.1f, {0.042f, 0.095f}};
            plan.spikes = {
                    {.line = {{0.045f, 1.5293f, 0.8436f}, {0.1f, 1.6693f, 0.7336f}, {0.24f, 1.8693f, 0.6136f}, {0.33f, 2.0693f, 0.6136f}, {0.33f, 2.2293f, 0.6936f}}, .thick = 0.031f, .thin = 0.01f, .base = true, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.2f, 0.145f, 0.095f}},
                    {.line = {{0.05f, 1.5493f, 0.8436f}, {0.08f, 1.5793f, 0.9836f}, {0.09f, 1.6893f, 1.0736f}}, .thick = 0.016f, .thin = 0.003f, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.42f, 0.36f, 0.27f}},
                    {.line = {{0.065f, 1.5893f, 0.7936f}, {0.12f, 1.6193f, 0.9336f}, {0.14f, 1.7193f, 1.0136f}}, .thick = 0.014f, .thin = 0.003f, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.42f, 0.36f, 0.27f}},
                    {.line = {{0.23f, 1.8493f, 0.6236f}, {0.28f, 1.8793f, 0.7736f}, {0.28f, 1.9793f, 0.8536f}}, .thick = 0.014f, .thin = 0.003f, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.42f, 0.36f, 0.27f}},
                    {.line = {{0.33f, 2.0993f, 0.6136f}, {0.4f, 2.2293f, 0.5536f}, {0.41f, 2.3493f, 0.5336f}}, .thick = 0.013f, .thin = 0.003f, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.42f, 0.36f, 0.27f}},
                    {.line = {{0.33f, 2.1493f, 0.6436f}, {0.25f, 2.2793f, 0.6336f}, {0.23f, 2.3793f, 0.6536f}}, .thick = 0.012f, .thin = 0.003f, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.42f, 0.36f, 0.27f}}};
            plan.ear = {{0.055f, 1.4993f, 0.8036f}, {0.1875f, 1.6103f, 0.7571f}, 0.045f, {0.7f, 0.1f, 1.0f}, {0.3f, 0.2f, 0.16f}};
            plan.ear.base = true;
            plan.eye = {0.0651f, 1.3681f, 0.9515f};
            plan.eyeSize = 0.019f;
            plan.coat = {.back = {0.17f, 0.085f, 0.036f}, .belly = {0.24f, 0.17f, 0.11f}, .edge = 0.3f, .legs = {0.1f, 0.056f, 0.03f},
                         .paints = {{{0.0f, 0.98f, -0.7f}, {0.15f, 0.25f, 0.16f}, {0.42f, 0.31f, 0.18f}, 1.0f},
                                    {{0.0f, 1.04f, 0.56f}, {0.32f, 0.46f, 0.34f}, {0.085f, 0.048f, 0.026f}, 0.8f},
                                    {{0.0f, 1.225f, 1.195f}, {0.055f, 0.055f, 0.06f}, {0.012f, 0.01f, 0.009f}, 1.0f},
                                    {{0.0f, 1.2f, 1.1f}, {0.05f, 0.045f, 0.1f}, {0.3f, 0.25f, 0.2f}, 0.6f}},
                         .hooves = {0.02f, 0.017f, 0.015f}, .pattern = 0u};
            plan.reach = {.face = 1.3963f, .down = 1.9062f, .top = 0.2269f, .alert = 0.12f, .walking = 0.3f, .running = 0.45f, .tail = 0.9f};
            plan.fidgets = {.tail = 0.5f, .flag = 0.7f};
            plan.gaits = {
                    // walk
                    {.speed = 1.3f, .stride = 1.38f, .duty = 0.62f, .lift = 0.12f, .starts = {0.24f, 0.74f, 0.0f, 0.5f}, .bounce = 0.012f, .bounces = 2.0f, .highest = 0.0f, .bend = 0.0f, .rock = 0.0f},
                    // trot
                    {.speed = 4.0f, .stride = 2.5f, .duty = 0.42f, .lift = 0.2f, .starts = {0.5f, 0.0f, 0.0f, 0.5f}, .bounce = 0.035f, .bounces = 2.0f, .highest = 0.25f, .bend = 0.0f, .rock = 0.0f},
                    // gallop
                    {.speed = 12.0f, .stride = 5.2f, .duty = 0.24f, .lift = 0.3f, .starts = {0.6f, 0.5f, 0.0f, 0.1f}, .bounce = 0.09f, .bounces = 1.0f, .highest = 0.4f, .bend = 0.22f, .rock = 0.07f}};
            plan.grain = 0.0137f;
            plan.toes = 2;
            return plan;
        }

        MammalPlan reindeer() {
            MammalPlan plan;
            plan.name = "reindeer";
            plan.spine = {{{0.0f, 0.94f, -0.63f}, 0.05f, 0.055f, Bone::PELVIS},
                          {{0.0f, 0.865f, -0.42f}, 0.17f, 0.205f, Bone::PELVIS},
                          {{0.0f, 0.85f, -0.18f}, 0.195f, 0.22f, Bone::LOIN},
                          {{0.0f, 0.83f, 0.08f}, 0.205f, 0.245f, Bone::CHEST},
                          {{0.0f, 0.845f, 0.3f}, 0.175f, 0.255f, Bone::CHEST},
                          {{0.0f, 0.85f, 0.415f}, 0.13f, 0.1672f, Bone::NECK},
                          {{0.0f, 0.9105f, 0.7126f}, 0.09f, 0.145f, Bone::NECK_TOP},
                          {{0.0f, 1.0278f, 0.9333f}, 0.075f, 0.1f, Bone::HEAD}};
            plan.head = {{{0.0f, 1.0278f, 0.9333f}, 0.075f, 0.1f, Bone::HEAD},
                         {{0.0f, 0.9416f, 1.0365f}, 0.0611f, 0.074f, Bone::HEAD},
                         {{0.0f, 0.8812f, 1.1471f}, 0.051f, 0.062f, Bone::HEAD},
                         {{0.0f, 0.8318f, 1.2471f}, 0.048f, 0.052f, Bone::HEAD}};
            plan.tail = {{{0.0f, 0.94f, -0.63f}, 0.05f, 0.055f, Bone::TAIL}, {{0.0f, 0.885f, -0.665f}, 0.046f, 0.047f, Bone::TAIL_TIP}, {{0.0f, 0.83f, -0.7f}, 0.04f, 0.035f, Bone::TAIL_TIP}};
            plan.muscles = {
                    {{{{0.0f, 0.9055f, 0.9616f}, 0.052f, 0.055f, Bone::HEAD}, {{0.0f, 0.8721f, 1.0758f}, 0.0458f, 0.0473f, Bone::HEAD}, {{0.0f, 0.8387f, 1.19f}, 0.0413f, 0.0354f, Bone::HEAD}}, 0.0259f},
                    {{{{0.075f, 0.8479f, -0.5395f}, 0.062f, 0.0884f, Bone::PELVIS}, {{0.098f, 0.6718f, -0.4727f}, 0.068f, 0.0884f, Bone::FEMUR}, {{0.121f, 0.4957f, -0.4059f}, 0.0437f, 0.0674f, Bone::TIBIA}}, 0.0606f},
                    {{{{0.1196f, 0.6136f, -0.3311f}, 0.033f, 0.0605f, Bone::FEMUR}, {{0.0806f, 0.6685f, -0.1441f}, 0.033f, 0.0385f, Bone::LOIN}}, 0.066f},
                    {{{{0.0f, 0.72f, 0.5f}, 0.06f, 0.06f, Bone::NECK}, {{0.0f, 0.745f, 0.66f}, 0.05f, 0.062f, Bone::NECK}, {{0.0f, 0.84f, 0.82f}, 0.04f, 0.045f, Bone::NECK_TOP}}, 0.13f}};
            plan.pelvis = {0.0f, 0.8469f, -0.42f};
            plan.loin = {0.0f, 0.85f, -0.18f};
            plan.chest = {0.0f, 0.83f, 0.08f};
            plan.neck = {0.0f, 0.85f, 0.415f};
            plan.neckTop = {0.0f, 0.9105f, 0.7126f};
            plan.poll = {0.0f, 1.0278f, 0.9333f};
            plan.fore = {{{{0.08f, 1.0059f, 0.3191f}, 0.04f, 0.08f},
                          {{0.13f, 0.7587f, 0.4506f}, 0.0756f, 0.1188f},
                          {{0.115f, 0.5915f, 0.3f}, 0.056f, 0.0784f, {0.04f, 0.05f}},
                          {{0.11f, 0.3365f, 0.3045f}, 0.038f, 0.042f, {0.023f, 0.027f}},
                          {{0.11f, 0.1065f, 0.3045f}, 0.031f, 0.034f},
                          {{0.11f, 0.0f, 0.379f}, 0.055f, 0.055f}}, false, 1.1f, {0.058f, 0.12f}};
            plan.hind = {{{{0.1f, 0.8469f, -0.42f}, 0.1f, 0.17f},
                          {{0.13f, 0.6026f, -0.3311f}, 0.0638f, 0.0978f, {0.0486f, 0.0793f}},
                          {{0.11f, 0.3651f, -0.4974f}, 0.036f, 0.048f, {0.025f, 0.029f}},
                          {{0.11f, 0.1065f, -0.4702f}, 0.031f, 0.034f},
                          {{0.11f, 0.0f, -0.3957f}, 0.055f, 0.055f}}, false, 1.1f, {0.056f, 0.115f}};
            plan.spikes = {
                    {.line = {{0.04f, 1.0978f, 0.9633f}, {0.11f, 1.1778f, 0.7933f}, {0.22f, 1.3578f, 0.6733f}, {0.29f, 1.5878f, 0.6933f}, {0.27f, 1.7678f, 0.8533f}}, .thick = 0.022f, .thin = 0.012f, .base = true, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.2f, 0.145f, 0.095f}},
                    {.line = {{0.07f, 1.1478f, 0.8933f}, {0.12f, 1.2078f, 1.0733f}, {0.12f, 1.2978f, 1.1933f}}, .thick = 0.013f, .thin = 0.004f, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.42f, 0.36f, 0.27f}},
                    {.line = {{0.279f, 1.6f, 0.7f}, {0.29f, 1.7478f, 0.6733f}, {0.29f, 1.8378f, 0.6833f}}, .thick = 0.013f, .thin = 0.004f, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.42f, 0.36f, 0.27f}, .flat = 0.45f},
                    {.line = {{0.276f, 1.72f, 0.81f}, {0.245f, 1.8278f, 0.9233f}, {0.22f, 1.8678f, 0.9833f}}, .thick = 0.013f, .thin = 0.004f, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.42f, 0.36f, 0.27f}, .flat = 0.45f},
                    {.line = {{0.045f, 1.098f, 0.955f}, {0.04f, 1.128f, 1.03f}, {0.034f, 1.15f, 1.1f}, {0.028f, 1.158f, 1.165f}}, .thick = 0.017f, .thin = 0.05f, .oneSided = true, .colour = {0.15f, 0.105f, 0.068f}, .tip = {0.2f, 0.145f, 0.095f}, .flat = 0.2f},
                    {.line = {{0.029f, 1.2f, 1.14f}, {0.026f, 1.228f, 1.175f}, {0.024f, 1.258f, 1.225f}}, .thick = 0.014f, .thin = 0.004f, .oneSided = true, .colour = {0.2f, 0.145f, 0.095f}, .tip = {0.36f, 0.3f, 0.22f}, .flat = 0.45f},
                    {.line = {{0.028f, 1.16f, 1.15f}, {0.025f, 1.17f, 1.205f}, {0.024f, 1.19f, 1.255f}}, .thick = 0.014f, .thin = 0.004f, .oneSided = true, .colour = {0.2f, 0.145f, 0.095f}, .tip = {0.36f, 0.3f, 0.22f}, .flat = 0.45f},
                    {.line = {{0.029f, 1.118f, 1.135f}, {0.026f, 1.104f, 1.18f}, {0.024f, 1.112f, 1.23f}}, .thick = 0.014f, .thin = 0.004f, .oneSided = true, .colour = {0.2f, 0.145f, 0.095f}, .tip = {0.36f, 0.3f, 0.22f}, .flat = 0.45f},
                    {.line = {{0.04f, 1.0978f, 0.9633f}, {0.075f, 1.1378f, 0.8783f}, {0.13f, 1.2278f, 0.8183f}, {0.165f, 1.3428f, 0.8283f}, {0.155f, 1.4328f, 0.9083f}}, .thick = 0.0132f, .thin = 0.0072f, .wearer = SpikePlan::Wearer::FEMALES, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.2f, 0.145f, 0.095f}},
                    {.line = {{0.055f, 1.1228f, 0.9283f}, {0.08f, 1.1528f, 1.0183f}, {0.08f, 1.1978f, 1.0783f}}, .thick = 0.0078f, .thin = 0.0024f, .wearer = SpikePlan::Wearer::FEMALES, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.42f, 0.36f, 0.27f}},
                    {.line = {{0.1595f, 1.3489f, 0.8317f}, {0.165f, 1.4228f, 0.8183f}, {0.165f, 1.4678f, 0.8233f}}, .thick = 0.0078f, .thin = 0.0024f, .wearer = SpikePlan::Wearer::FEMALES, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.42f, 0.36f, 0.27f}, .flat = 0.45f},
                    {.line = {{0.158f, 1.4089f, 0.8867f}, {0.1425f, 1.4628f, 0.9433f}, {0.13f, 1.4828f, 0.9733f}}, .thick = 0.0078f, .thin = 0.0024f, .wearer = SpikePlan::Wearer::FEMALES, .colour = {0.13f, 0.085f, 0.05f}, .tip = {0.42f, 0.36f, 0.27f}, .flat = 0.45f},
                    {.line = {{0.0425f, 1.0979f, 0.9591f}, {0.04f, 1.1129f, 0.9967f}, {0.037f, 1.1239f, 1.0316f}, {0.034f, 1.1279f, 1.0642f}}, .thick = 0.0102f, .thin = 0.03f, .wearer = SpikePlan::Wearer::FEMALES, .oneSided = true, .colour = {0.15f, 0.105f, 0.068f}, .tip = {0.2f, 0.145f, 0.095f}, .flat = 0.2f}};
            plan.ear = {{0.05f, 1.0728f, 0.9233f}, {0.1337f, 1.1251f, 0.8888f}, 0.036f, {0.7f, 0.1f, 1.0f}, {0.4f, 0.34f, 0.28f}};
            plan.ear.base = true;
            plan.eye = {0.0573f, 0.9628f, 1.0584f};
            plan.eyeSize = 0.017f;
            plan.coat = {.back = {0.145f, 0.105f, 0.075f}, .belly = {0.4f, 0.36f, 0.3f}, .edge = 0.35f, .legs = {0.075f, 0.055f, 0.042f},
                         .paints = {{{0.0f, 0.9105f, 0.7526f}, {0.5f, 0.56f, 0.5f}, {0.37f, 0.33f, 0.27f}, 0.42f},
                                    {{0.0f, 0.72f, 0.71f}, {0.44f, 0.48f, 0.44f}, {0.4f, 0.36f, 0.29f}, 0.5f},
                                    {{0.0f, 0.94f, -0.63f}, {0.13f, 0.19f, 0.12f}, {0.42f, 0.385f, 0.33f}, 1.0f},
                                    {{0.0f, 0.8518f, 1.1471f}, {0.07f, 0.07f, 0.14f}, {0.05f, 0.04f, 0.033f}, 0.7f},
                                    {{0.0f, 0.8318f, 1.2771f}, {0.05f, 0.05f, 0.035f}, {0.24f, 0.205f, 0.17f}, 0.7f},
                                    {{0.0f, 0.9416f, 1.0365f}, {0.15f, 0.13f, 0.15f}, {0.085f, 0.064f, 0.048f}, 0.75f},
                                    {{0.0f, 0.9255f, 0.9916f}, {0.12f, 0.1f, 0.13f}, {0.085f, 0.064f, 0.048f}, 0.7f}},
                         .hooves = {0.02f, 0.017f, 0.015f}, .pattern = 0u};
            plan.reach = {.face = 1.3572f, .down = 1.3542f, .top = 0.2878f, .alert = 0.22f, .walking = 0.02f, .running = 0.1f, .tail = 1.0f};
            plan.fidgets = {.tail = 0.5f, .flag = 0.5f};
            plan.gaits = {
                    // walk
                    {.speed = 1.3f, .stride = 1.22f, .duty = 0.62f, .lift = 0.11f, .starts = {0.22f, 0.72f, 0.0f, 0.5f}, .bounce = 0.01f, .bounces = 2.0f, .highest = 0.0f, .bend = 0.0f, .rock = 0.0f},
                    // trot
                    {.speed = 4.5f, .stride = 2.6f, .duty = 0.36f, .lift = 0.2f, .starts = {0.5f, 0.0f, 0.0f, 0.5f}, .bounce = 0.032f, .bounces = 2.0f, .highest = 0.25f, .bend = 0.0f, .rock = 0.0f},
                    // gallop
                    {.speed = 14.0f, .stride = 5.0f, .duty = 0.22f, .lift = 0.24f, .starts = {0.6f, 0.5f, 0.0f, 0.1f}, .bounce = 0.08f, .bounces = 1.0f, .highest = 0.92f, .bend = 0.18f, .rock = 0.07f}};
            plan.grain = 0.0121f;
            plan.toes = 2;
            return plan;
        }

        MammalPlan antelope() {
            MammalPlan plan;
            plan.name = "antelope";
            plan.spine = {{{0.0f, 0.79f, -0.49f}, 0.028f, 0.03f, Bone::PELVIS},
                          {{0.0f, 0.735f, -0.35f}, 0.115f, 0.155f, Bone::PELVIS},
                          {{0.0f, 0.725f, -0.16f}, 0.12f, 0.15f, Bone::LOIN},
                          {{0.0f, 0.7f, 0.05f}, 0.13f, 0.175f, Bone::CHEST},
                          {{0.0f, 0.71f, 0.22f}, 0.11f, 0.185f, Bone::CHEST},
                          {{0.0f, 0.745f, 0.305f}, 0.075f, 0.121f, Bone::NECK},
                          {{0.0f, 0.9059f, 0.485f}, 0.052f, 0.07f, Bone::NECK_TOP},
                          {{0.0f, 1.1051f, 0.6f}, 0.043f, 0.055f, Bone::HEAD}};
            plan.head = {{{0.0f, 1.1051f, 0.6f}, 0.043f, 0.055f, Bone::HEAD},
                         {{0.0f, 1.0432f, 0.6665f}, 0.0413f, 0.05f, Bone::HEAD},
                         {{0.0f, 0.9985f, 0.739f}, 0.03f, 0.038f, Bone::HEAD},
                         {{0.0f, 0.9617f, 0.8048f}, 0.025f, 0.027f, Bone::HEAD}};
            plan.tail = {{{0.0f, 0.79f, -0.49f}, 0.017f, 0.018f, Bone::TAIL}, {{0.0f, 0.65f, -0.525f}, 0.014f, 0.013f, Bone::TAIL_TIP}, {{0.0f, 0.51f, -0.56f}, 0.006f, 0.005f, Bone::TAIL_TIP}};
            plan.muscles = {
                    {{{{0.0f, 1.0215f, 0.6147f}, 0.034f, 0.036f, Bone::HEAD}, {{0.0f, 0.9956f, 0.6907f}, 0.0299f, 0.031f, Bone::HEAD}, {{0.0f, 0.9696f, 0.7668f}, 0.0215f, 0.0184f, Bone::HEAD}}, 0.0221f},
                    {{{{0.0488f, 0.7216f, -0.421f}, 0.0403f, 0.0676f, Bone::PELVIS}, {{0.0624f, 0.5789f, -0.3727f}, 0.0442f, 0.0676f, Bone::FEMUR}, {{0.076f, 0.4362f, -0.3243f}, 0.0262f, 0.0436f, Bone::TIBIA}}, 0.0515f},
                    {{{{0.0782f, 0.5362f, -0.2582f}, 0.027f, 0.0495f, Bone::FEMUR}, {{0.0527f, 0.6065f, -0.1052f}, 0.027f, 0.0315f, Bone::LOIN}}, 0.054f}};
            plan.pelvis = {0.0f, 0.7245f, -0.33f};
            plan.loin = {0.0f, 0.725f, -0.16f};
            plan.chest = {0.0f, 0.7f, 0.05f};
            plan.neck = {0.0f, 0.745f, 0.305f};
            plan.neckTop = {0.0f, 0.9059f, 0.485f};
            plan.poll = {0.0f, 1.1051f, 0.6f};
            plan.fore = {{{{0.05f, 0.7904f, 0.2265f}, 0.025f, 0.055f},
                          {{0.08f, 0.6138f, 0.3204f}, 0.0359f, 0.0599f},
                          {{0.07f, 0.4912f, 0.21f}, 0.0336f, 0.0504f, {0.024f, 0.03f}},
                          {{0.065f, 0.2912f, 0.2135f}, 0.021f, 0.024f, {0.011f, 0.013f}},
                          {{0.06f, 0.0912f, 0.2135f}, 0.016f, 0.018f},
                          {{0.06f, 0.0f, 0.275f}, 0.023f, 0.026f}}, false, 1.1f, {0.025f, 0.062f}};
            plan.hind = {{{{0.065f, 0.7245f, -0.33f}, 0.065f, 0.13f},
                          {{0.085f, 0.5272f, -0.2582f}, 0.0408f, 0.0723f, {0.0292f, 0.0512f}},
                          {{0.065f, 0.3249f, -0.4051f}, 0.021f, 0.032f, {0.013f, 0.015f}},
                          {{0.06f, 0.0912f, -0.3806f}, 0.016f, 0.018f},
                          {{0.06f, 0.0f, -0.319f}, 0.023f, 0.026f}}, false, 1.1f, {0.024f, 0.06f}};
            plan.spikes = {
                    {.line = {{0.024f, 1.118f, 0.642f}, {0.05f, 1.2451f, 0.6f}, {0.14f, 1.3551f, 0.51f}, {0.19f, 1.4651f, 0.47f}, {0.17f, 1.5751f, 0.5f}, {0.145f, 1.6651f, 0.54f}}, .thick = 0.019f, .thin = 0.003f, .rings = 14, .base = true, .colour = {0.035f, 0.028f, 0.022f}, .tip = {0.05f, 0.042f, 0.035f}}};
            plan.ear = {{0.035f, 1.1351f, 0.59f}, {0.1196f, 1.2127f, 0.5641f}, 0.03f, {0.7f, 0.1f, 1.0f}, {0.5f, 0.4f, 0.33f}};
            plan.ear.base = true;
            plan.eye = {0.0387f, 1.0567f, 0.6821f};
            plan.eyeSize = 0.013f;
            plan.coat = {.back = {0.27f, 0.115f, 0.048f}, .belly = {0.66f, 0.61f, 0.53f}, .edge = 0.22f, .legs = {0.38f, 0.21f, 0.11f},
                         .paints = {{{0.115f, 0.62f, 0.0f}, {0.09f, 0.075f, 0.5f}, {0.44f, 0.25f, 0.13f}, 0.95f},
                                    {{0.06f, 0.7f, -0.485f}, {0.018f, 0.13f, 0.05f}, {0.02f, 0.014f, 0.011f}, 0.9f},
                                    {{0.0f, 0.6f, -0.53f}, {0.035f, 0.16f, 0.045f}, {0.66f, 0.61f, 0.53f}, 1.0f},
                                    {{0.0f, 0.9697f, 0.8268f}, {0.032f, 0.03f, 0.03f}, {0.012f, 0.01f, 0.009f}, 1.0f},
                                    {{0.0f, 1.0015f, 0.6647f}, {0.04f, 0.035f, 0.12f}, {0.66f, 0.61f, 0.53f}, 0.9f},
                                    {{0.041f, 1.078f, 0.668f}, {0.024f, 0.01f, 0.032f}, {0.46f, 0.36f, 0.25f}, 0.8f},
                                    {{0.06f, 0.115f, -0.4f}, {0.03f, 0.035f, 0.04f}, {0.02f, 0.014f, 0.011f}, 0.9f},
                                    {{0.08f, 0.6138f, 0.3204f}, {0.11f, 0.13f, 0.1f}, {0.27f, 0.115f, 0.048f}, 0.75f}},
                         .hooves = {0.02f, 0.017f, 0.015f}, .pattern = 0u};
            plan.reach = {.face = 1.3963f, .down = 1.9163f, .top = 0.2205f, .alert = 0.1f, .walking = 0.18f, .running = 0.4f, .tail = 0.3f};
            plan.fidgets = {.tail = 0.9f};
            plan.gaits = {
                    // walk
                    {.speed = 1.1f, .stride = 1.0f, .duty = 0.62f, .lift = 0.09f, .starts = {0.23f, 0.73f, 0.0f, 0.5f}, .bounce = 0.009f, .bounces = 2.0f, .highest = 0.0f, .bend = 0.0f, .rock = 0.0f},
                    // trot
                    {.speed = 3.5f, .stride = 2.0f, .duty = 0.4f, .lift = 0.15f, .starts = {0.5f, 0.0f, 0.0f, 0.5f}, .bounce = 0.03f, .bounces = 2.0f, .highest = 0.25f, .bend = 0.0f, .rock = 0.0f},
                    // gallop
                    {.speed = 16.0f, .stride = 5.6f, .duty = 0.17f, .lift = 0.22f, .starts = {0.6f, 0.5f, 0.0f, 0.1f}, .bounce = 0.12f, .bounces = 1.0f, .highest = 0.38f, .bend = 0.32f, .rock = 0.08f}};
            plan.grain = 0.0099f;
            plan.toes = 2;
            return plan;
        }

        MammalPlan hare() {
            MammalPlan plan;
            plan.name = "hare";
            plan.spine = {{{0.0f, 0.162f, -0.223f}, 0.024f, 0.026f, Bone::PELVIS},
                          {{0.0f, 0.177f, -0.15f}, 0.062f, 0.085f, Bone::PELVIS},
                          {{0.0f, 0.22f, -0.07f}, 0.062f, 0.088f, Bone::LOIN},
                          {{0.0f, 0.213f, 0.02f}, 0.056f, 0.078f, Bone::CHEST},
                          {{0.0f, 0.195f, 0.1f}, 0.049f, 0.0749f, Bone::CHEST},
                          {{0.0f, 0.21f, 0.15f}, 0.0388f, 0.05f, Bone::NECK},
                          {{0.0f, 0.2354f, 0.1782f}, 0.0358f, 0.0448f, Bone::NECK_TOP},
                          {{0.0f, 0.2666f, 0.2f}, 0.028f, 0.035f, Bone::HEAD}};
            plan.head = {{{0.0f, 0.2666f, 0.2f}, 0.028f, 0.035f, Bone::HEAD},
                         {{0.0f, 0.2463f, 0.228f}, 0.025f, 0.031f, Bone::HEAD},
                         {{0.0f, 0.2374f, 0.2474f}, 0.0195f, 0.0235f, Bone::HEAD},
                         {{0.0f, 0.2303f, 0.2649f}, 0.0155f, 0.0165f, Bone::HEAD}};
            plan.tail = {{{0.0f, 0.18f, -0.213f}, 0.018f, 0.018f, Bone::TAIL}, {{0.0f, 0.198f, -0.246f}, 0.024f, 0.024f, Bone::TAIL_TIP}, {{0.0f, 0.214f, -0.264f}, 0.018f, 0.016f, Bone::TAIL_TIP}};
            plan.muscles = {
                    {{{{0.0f, 0.2357f, 0.2095f}, 0.017f, 0.019f, Bone::HEAD}, {{0.0f, 0.2323f, 0.2317f}, 0.015f, 0.0163f, Bone::HEAD}, {{0.0f, 0.2289f, 0.2538f}, 0.0133f, 0.0112f, Bone::HEAD}}, 0.0053f},
                    {{{{0.0263f, 0.1495f, -0.1842f}, 0.0217f, 0.0322f, Bone::PELVIS}, {{0.0384f, 0.1133f, -0.1349f}, 0.0238f, 0.0322f, Bone::FEMUR}, {{0.0505f, 0.0771f, -0.0856f}, 0.018f, 0.0238f, Bone::TIBIA}}, 0.0124f},
                    {{{{0.0f, 0.18f, 0.15f}, 0.029f, 0.032f, Bone::NECK}, {{0.0f, 0.207f, 0.185f}, 0.024f, 0.026f, Bone::NECK_TOP}}, 0.02f},
                    {{{{0.011f, 0.227f, 0.236f}, 0.012f, 0.015f, Bone::HEAD}, {{0.009f, 0.222f, 0.256f}, 0.01f, 0.012f, Bone::HEAD}}, 0.008f},
                    {{{{0.032f, 0.2068f, 0.1729f}, 0.02f, 0.026f, Bone::CHEST}, {{0.0355f, 0.1784f, 0.1415f}, 0.018f, 0.024f, Bone::HUMERUS}}, 0.026f}};
            plan.pelvis = {0.0f, 0.1883f, -0.13f};
            plan.loin = {0.0f, 0.22f, -0.07f};
            plan.chest = {0.0f, 0.213f, 0.02f};
            plan.neck = {0.0f, 0.21f, 0.15f};
            plan.neckTop = {0.0f, 0.2354f, 0.1782f};
            plan.poll = {0.0f, 0.2666f, 0.2f};
            plan.fore = {{{{0.025f, 0.244f, 0.1386f}, 0.011f, 0.017f},
                          {{0.04f, 0.2028f, 0.1829f}, 0.019f, 0.024f},
                          {{0.035f, 0.1541f, 0.1f}, 0.013f, 0.018f, {0.01f, 0.012f}},
                          {{0.03f, 0.0587f, 0.1066f}, 0.009f, 0.01f, {0.008f, 0.009f}},
                          {{0.028f, 0.0201f, 0.117f}, 0.009f, 0.01f},
                          {{0.028f, 0.0f, 0.1457f}, 0.01f, 0.011f}}, false, 1.1f, {0.012f, 0.034f}};
            plan.hind = {{{{0.035f, 0.1883f, -0.13f}, 0.035f, 0.062f},
                          {{0.055f, 0.1207f, -0.0371f}, 0.03f, 0.045f, {0.02f, 0.028f}},
                          {{0.045f, 0.0237f, -0.1449f}, 0.012f, 0.014f, {0.011f, 0.011f}},
                          {{0.045f, 0.0039f, -0.0519f}, 0.012f, 0.012f},
                          {{0.045f, 0.0f, -0.0071f}, 0.013f, 0.012f}}, true, 1.1f, {0.014f, 0.052f}};
            plan.spikes = {};
            plan.ear = {{0.012f, 0.2946f, 0.2f}, {0.028f, 0.3916f, 0.155f}, 0.019f, {0.55f, -0.1f, 1.0f}, {0.36f, 0.24f, 0.17f}};
            plan.eye = {0.019f, 0.2521f, 0.2332f};
            plan.eyeSize = 0.007f;
            plan.mouth = 0.86f;
            plan.coat = {.back = {0.2f, 0.125f, 0.065f}, .belly = {0.62f, 0.57f, 0.5f}, .edge = 0.1f, .legs = {0.3f, 0.19f, 0.1f},
                         .paints = {{{0.028f, 0.387f, 0.157f}, {0.02f, 0.022f, 0.02f}, {0.012f, 0.01f, 0.009f}, 1.0f},
                                    {{0.0f, 0.225f, -0.262f}, {0.03f, 0.03f, 0.02f}, {0.65f, 0.6f, 0.54f}, 1.0f},
                                    {{0.0f, 0.205f, -0.235f}, {0.012f, 0.05f, 0.05f}, {0.02f, 0.016f, 0.013f}, 0.6f},
                                    {{0.012f, 0.225f, 0.285f}, {0.012f, 0.01f, 0.012f}, {0.16f, 0.09f, 0.07f}, 0.8f},
                                    {{0.0f, 0.214f, 0.255f}, {0.02f, 0.012f, 0.05f}, {0.5f, 0.42f, 0.34f}, 0.6f},
                                    {{0.02f, 0.252f, 0.233f}, {0.014f, 0.013f, 0.017f}, {0.42f, 0.3f, 0.19f}, 0.6f}},
                         .hooves = {0.3f, 0.2f, 0.11f}, .pattern = 0u};
            plan.reach = {.face = 1.05f, .down = 1.0497f, .top = 0.2067f, .alert = 0.24f, .walking = 0.0f, .running = 0.1f, .tail = 0.3f};
            plan.fidgets = {.ears = 0.7f, .shake = 0.6f};
            plan.gaits = {
                    // walk
                    {.speed = 0.35f, .stride = 0.26f, .duty = 0.68f, .lift = 0.03f, .starts = {0.45f, 0.58f, 0.0f, 0.05f}, .bounce = 0.006f, .bounces = 1.0f, .highest = 0.35f, .bend = 0.1f, .rock = 0.0f},
                    // hop
                    {.speed = 2.5f, .stride = 0.85f, .duty = 0.272f, .lift = 0.051f, .starts = {0.52f, 0.45f, 0.0f, 0.03f}, .bounce = 0.022f, .bounces = 1.0f, .highest = 0.35f, .bend = 0.25f, .rock = 0.12f, .behind = 0.055f},
                    // gallop
                    {.speed = 14.0f, .stride = 2.9f, .duty = 0.117f, .lift = 0.0825f, .starts = {0.62f, 0.5f, 0.0f, 0.04f}, .bounce = 0.028f, .bounces = 1.0f, .highest = 0.33f, .bend = 0.45f, .rock = 0.08f, .behind = 0.1f}};
            plan.grain = 0.0036f;
            plan.toes = 3;
            return plan;
        }

        MammalPlan boar() {
            MammalPlan plan;
            plan.name = "boar";
            plan.spine = {{{0.0f, 0.64f, -0.6f}, 0.03f, 0.03f, Bone::PELVIS},
                          {{0.0f, 0.575f, -0.42f}, 0.145f, 0.185f, Bone::PELVIS},
                          {{0.0f, 0.585f, -0.18f}, 0.165f, 0.205f, Bone::LOIN},
                          {{0.0f, 0.59f, 0.08f}, 0.175f, 0.23f, Bone::CHEST},
                          {{0.0f, 0.6f, 0.3f}, 0.16f, 0.25f, Bone::CHEST},
                          {{0.0f, 0.6f, 0.47f}, 0.145f, 0.21f, Bone::NECK},
                          {{0.0f, 0.6084f, 0.5897f}, 0.135f, 0.19f, Bone::NECK_TOP},
                          {{0.0f, 0.6126f, 0.7096f}, 0.115f, 0.155f, Bone::HEAD}};
            plan.head = {{{0.0f, 0.6126f, 0.7096f}, 0.115f, 0.155f, Bone::HEAD},
                         {{0.0f, 0.5319f, 0.8392f}, 0.08f, 0.105f, Bone::HEAD},
                         {{0.0f, 0.4815f, 0.9731f}, 0.066f, 0.084f, Bone::HEAD},
                         {{0.0f, 0.4485f, 1.058f}, 0.05f, 0.055f, Bone::HEAD}};
            plan.tail = {{{0.0f, 0.64f, -0.6f}, 0.019f, 0.019f, Bone::TAIL}, {{0.0f, 0.51f, -0.625f}, 0.012f, 0.012f, Bone::TAIL_TIP}, {{0.0f, 0.38f, -0.65f}, 0.015f, 0.015f, Bone::TAIL_TIP}};
            plan.muscles = {
                    {{{{0.0f, 0.488f, 0.745f}, 0.08f, 0.088f, Bone::HEAD}, {{0.0f, 0.4681f, 0.8702f}, 0.0704f, 0.0757f, Bone::HEAD}, {{0.0f, 0.4482f, 0.9954f}, 0.043f, 0.0374f, Bone::HEAD}}, 0.0345f},
                    {{{{0.0675f, 0.5674f, -0.521f}, 0.0558f, 0.0832f, Bone::PELVIS}, {{0.0892f, 0.4318f, -0.4568f}, 0.0612f, 0.0832f, Bone::FEMUR}, {{0.111f, 0.2962f, -0.3925f}, 0.036f, 0.0476f, Bone::TIBIA}}, 0.0403f},
                    {{{{0.1104f, 0.3803f, -0.3396f}, 0.0255f, 0.0467f, Bone::FEMUR}, {{0.0744f, 0.4098f, -0.1951f}, 0.0255f, 0.0298f, Bone::LOIN}}, 0.085f},
                    {{{{0.0f, 0.76f, -0.25f}, 0.012f, 0.02f, Bone::LOIN}, {{0.0f, 0.83f, 0.05f}, 0.021f, 0.035f, Bone::CHEST}, {{0.0f, 0.865f, 0.3f}, 0.027f, 0.045f, Bone::CHEST}, {{0.0f, 0.82f, 0.5f}, 0.024f, 0.04f, Bone::NECK}, {{0.0f, 0.77f, 0.66f}, 0.012f, 0.02f, Bone::NECK}}, 0.14f},
                    {{{{0.036f, 0.44f, 0.985f}, 0.016f, 0.02f, Bone::HEAD}, {{0.03f, 0.434f, 1.02f}, 0.014f, 0.016f, Bone::HEAD}}, 0.012f}};
            plan.pelvis = {0.0f, 0.5926f, -0.42f};
            plan.loin = {0.0f, 0.585f, -0.18f};
            plan.chest = {0.0f, 0.59f, 0.08f};
            plan.neck = {0.0f, 0.6f, 0.47f};
            plan.neckTop = {0.0f, 0.6084f, 0.5897f};
            plan.poll = {0.0f, 0.6126f, 0.7096f};
            plan.fore = {{{{0.07f, 0.6776f, 0.307f}, 0.04f, 0.08f},
                          {{0.12f, 0.4746f, 0.415f}, 0.07f, 0.11f},
                          {{0.11f, 0.3296f, 0.27f}, 0.05f, 0.07f, {0.038f, 0.046f}},
                          {{0.1f, 0.1646f, 0.2729f}, 0.032f, 0.036f, {0.023f, 0.025f}},
                          {{0.095f, 0.0696f, 0.2729f}, 0.026f, 0.028f},
                          {{0.095f, 0.0f, 0.3216f}, 0.034f, 0.036f}}, false, 1.1f, {0.034f, 0.075f}};
            plan.hind = {{{{0.09f, 0.5926f, -0.42f}, 0.09f, 0.16f},
                          {{0.12f, 0.3718f, -0.3396f}, 0.068f, 0.105f, {0.04f, 0.056f}},
                          {{0.1f, 0.2039f, -0.4572f}, 0.03f, 0.042f, {0.023f, 0.026f}},
                          {{0.095f, 0.0696f, -0.4431f}, 0.026f, 0.028f},
                          {{0.095f, 0.0f, -0.3943f}, 0.034f, 0.036f}}, false, 1.1f, {0.032f, 0.072f}};
            plan.spikes = {
                    {.line = {{0.036f, 0.428f, 0.995f}, {0.058f, 0.455f, 1.004f}, {0.066f, 0.492f, 0.998f}, {0.06f, 0.52f, 0.982f}}, .thick = 0.009f, .thin = 0.002f, .colour = {0.45f, 0.38f, 0.27f}, .tip = {0.7f, 0.64f, 0.52f}},
                    {.line = {{0.0f, 0.452f, 1.055f}, {0.0f, 0.449f, 1.085f}, {0.0f, 0.447f, 1.112f}}, .thick = 0.04f, .thin = 0.045f, .wearer = SpikePlan::Wearer::BOTH, .flatEnd = true, .colour = {0.085f, 0.055f, 0.047f}, .tip = {0.1f, 0.064f, 0.055f}}};
            plan.ear = {{0.06f, 0.7326f, 0.7296f}, {0.095f, 0.8676f, 0.7046f}, 0.038f, {0.6f, -0.1f, 1.0f}, {0.09f, 0.06f, 0.05f}};
            plan.eye = {0.062f, 0.5592f, 0.8606f};
            plan.eyeSize = 0.012f;
            plan.nostril = {0.018f, 0.449f, 1.112f};
            plan.coat = {.back = {0.052f, 0.039f, 0.029f}, .belly = {0.06f, 0.046f, 0.035f}, .edge = 0.2f, .legs = {0.02f, 0.016f, 0.013f},
                         .paints = {{{0.0f, 0.4485f, 1.058f}, {0.07f, 0.07f, 0.05f}, {0.1f, 0.065f, 0.055f}, 0.9f},
                                    {{0.06f, 0.47f, 0.9f}, {0.06f, 0.08f, 0.16f}, {0.1f, 0.08f, 0.062f}, 0.6f},
                                    {{0.0f, 0.83f, 0.1f}, {0.05f, 0.1f, 0.6f}, {0.025f, 0.019f, 0.015f}, 0.8f}},
                         .hooves = {0.02f, 0.017f, 0.015f}, .pattern = 3u};
            plan.reach = {.face = 1.0472f, .down = 0.9427f, .top = 0.0369f, .alert = 0.0f, .walking = 0.12f, .running = 0.05f, .tail = 1.35f};
            plan.fidgets = {.tail = 0.9f, .shake = 0.7f};
            plan.gaits = {
                    // walk
                    {.speed = 1.0f, .stride = 0.8f, .duty = 0.64f, .lift = 0.06f, .starts = {0.23f, 0.73f, 0.0f, 0.5f}, .bounce = 0.007f, .bounces = 2.0f, .highest = 0.0f, .bend = 0.0f, .rock = 0.0f},
                    // trot
                    {.speed = 3.2f, .stride = 1.55f, .duty = 0.43f, .lift = 0.11f, .starts = {0.5f, 0.0f, 0.0f, 0.5f}, .bounce = 0.02f, .bounces = 2.0f, .highest = 0.25f, .bend = 0.0f, .rock = 0.0f},
                    // gallop
                    {.speed = 9.5f, .stride = 2.9f, .duty = 0.24f, .lift = 0.14f, .starts = {0.5f, 0.6f, 0.0f, 0.1f}, .bounce = 0.05f, .bounces = 1.0f, .highest = 0.92f, .bend = 0.15f, .rock = 0.09f}};
            plan.grain = 0.0093f;
            plan.toes = 2;
            return plan;
        }

        MammalPlan wolf() {
            MammalPlan plan;
            plan.name = "wolf";
            plan.spine = {{{0.0f, 0.59f, -0.5f}, 0.036f, 0.04f, Bone::PELVIS},
                          {{0.0f, 0.585f, -0.34f}, 0.09f, 0.135f, Bone::PELVIS},
                          {{0.0f, 0.595f, -0.15f}, 0.105f, 0.14f, Bone::LOIN},
                          {{0.0f, 0.58f, 0.05f}, 0.118f, 0.172f, Bone::CHEST},
                          {{0.0f, 0.59f, 0.24f}, 0.1f, 0.185f, Bone::CHEST},
                          {{0.0f, 0.62f, 0.311f}, 0.095f, 0.1276f, Bone::NECK},
                          {{0.0f, 0.6687f, 0.4705f}, 0.095f, 0.125f, Bone::NECK_TOP},
                          {{0.0f, 0.7387f, 0.5918f}, 0.08f, 0.09f, Bone::HEAD}};
            plan.head = {{{0.0f, 0.7387f, 0.5918f}, 0.08f, 0.09f, Bone::HEAD},
                         {{0.0f, 0.6989f, 0.6815f}, 0.066f, 0.066f, Bone::HEAD},
                         {{0.0f, 0.6814f, 0.7595f}, 0.044f, 0.05f, Bone::HEAD},
                         {{0.0f, 0.6688f, 0.8292f}, 0.034f, 0.04f, Bone::HEAD}};
            plan.tail = {{{0.0f, 0.59f, -0.5f}, 0.035f, 0.035f, Bone::TAIL}, {{0.0f, 0.47f, -0.6f}, 0.055f, 0.055f, Bone::TAIL}, {{0.0f, 0.34f, -0.65f}, 0.055f, 0.055f, Bone::TAIL_TIP}, {{0.0f, 0.24f, -0.66f}, 0.015f, 0.015f, Bone::TAIL_TIP}};
            plan.muscles = {
                    {{{{0.0f, 0.6585f, 0.6362f}, 0.056f, 0.046f, Bone::HEAD}, {{0.0f, 0.6596f, 0.7134f}, 0.0493f, 0.0396f, Bone::HEAD}, {{0.0f, 0.6607f, 0.7906f}, 0.0292f, 0.0272f, Bone::HEAD}}, 0.0175f},
                    {{{{0.0413f, 0.5328f, -0.436f}, 0.0341f, 0.0598f, Bone::PELVIS}, {{0.0523f, 0.3978f, -0.3909f}, 0.0374f, 0.0598f, Bone::FEMUR}, {{0.0633f, 0.2627f, -0.3458f}, 0.0233f, 0.0373f, Bone::TIBIA}}, 0.041f},
                    {{{{0.0644f, 0.3786f, -0.2453f}, 0.0234f, 0.0585f, Bone::FEMUR}, {{0.0434f, 0.4823f, -0.1439f}, 0.0234f, 0.0273f, Bone::LOIN}}, 0.1014f},
                    {{{{0.0f, 0.605f, 0.4f}, 0.125f, 0.165f, Bone::NECK}, {{0.0f, 0.665f, 0.52f}, 0.118f, 0.128f, Bone::NECK_TOP}}, 0.05f},
                    {{{{0.045f, 0.678f, 0.635f}, 0.032f, 0.044f, Bone::HEAD}, {{0.04f, 0.672f, 0.675f}, 0.024f, 0.03f, Bone::HEAD}}, 0.035f},
                    {{{{0.052f, 0.665f, 0.61f}, 0.034f, 0.046f, Bone::HEAD}, {{0.05f, 0.64f, 0.64f}, 0.026f, 0.036f, Bone::HEAD}}, 0.04f}};
            plan.pelvis = {0.0f, 0.5417f, -0.35f};
            plan.loin = {0.0f, 0.595f, -0.15f};
            plan.chest = {0.0f, 0.58f, 0.05f};
            plan.neck = {0.0f, 0.62f, 0.311f};
            plan.neckTop = {0.0f, 0.6687f, 0.4705f};
            plan.poll = {0.0f, 0.7387f, 0.5918f};
            plan.fore = {{{{0.05f, 0.6525f, 0.2411f}, 0.028f, 0.055f},
                          {{0.075f, 0.5009f, 0.3286f}, 0.0486f, 0.0756f},
                          {{0.065f, 0.3477f, 0.2f}, 0.0336f, 0.047f, {0.022f, 0.027f}},
                          {{0.055f, 0.1378f, 0.2073f}, 0.021f, 0.024f, {0.019f, 0.019f}},
                          {{0.055f, 0.0344f, 0.2256f}, 0.022f, 0.024f},
                          {{0.055f, 0.0f, 0.2807f}, 0.03f, 0.026f}}, false, 1.1f, {0.04f, 0.098f}};
            plan.hind = {{{{0.055f, 0.5417f, -0.35f}, 0.055f, 0.115f},
                          {{0.07f, 0.3396f, -0.2765f}, 0.03f, 0.0514f, {0.0259f, 0.0439f}},
                          {{0.055f, 0.1687f, -0.4304f}, 0.018f, 0.026f, {0.016f, 0.018f}},
                          {{0.055f, 0.0344f, -0.4163f}, 0.02f, 0.022f},
                          {{0.055f, 0.0f, -0.3611f}, 0.028f, 0.026f}}, false, 1.1f, {0.036f, 0.09f}};
            plan.spikes = {
                    {.line = {{0.0326f, 0.0163f, 0.2553f}, {0.0326f, 0.0163f, 0.2676f}, {0.0326f, 0.004f, 0.277f}}, .thick = 0.004f, .thin = 0.0008f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.03f, 0.022f, 0.018f}, .tip = {0.048f, 0.0352f, 0.0288f}, .bone = Bone::FORE_HOOF},
                    {.line = {{0.0475f, 0.0163f, 0.2674f}, {0.0475f, 0.0163f, 0.2797f}, {0.0475f, 0.004f, 0.289f}}, .thick = 0.004f, .thin = 0.0008f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.03f, 0.022f, 0.018f}, .tip = {0.048f, 0.0352f, 0.0288f}, .bone = Bone::FORE_HOOF},
                    {.line = {{0.0625f, 0.0163f, 0.2674f}, {0.0625f, 0.0163f, 0.2797f}, {0.0625f, 0.004f, 0.289f}}, .thick = 0.004f, .thin = 0.0008f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.03f, 0.022f, 0.018f}, .tip = {0.048f, 0.0352f, 0.0288f}, .bone = Bone::FORE_HOOF},
                    {.line = {{0.0774f, 0.0163f, 0.2553f}, {0.0774f, 0.0163f, 0.2676f}, {0.0774f, 0.004f, 0.277f}}, .thick = 0.004f, .thin = 0.0008f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.03f, 0.022f, 0.018f}, .tip = {0.048f, 0.0352f, 0.0288f}, .bone = Bone::FORE_HOOF},
                    {.line = {{0.0345f, 0.0157f, -0.3852f}, {0.0345f, 0.0157f, -0.3733f}, {0.0345f, 0.004f, -0.364f}}, .thick = 0.004f, .thin = 0.0008f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.03f, 0.022f, 0.018f}, .tip = {0.048f, 0.0352f, 0.0288f}, .bone = Bone::HIND_HOOF},
                    {.line = {{0.0482f, 0.0157f, -0.3738f}, {0.0482f, 0.0157f, -0.3619f}, {0.0482f, 0.004f, -0.3526f}}, .thick = 0.004f, .thin = 0.0008f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.03f, 0.022f, 0.018f}, .tip = {0.048f, 0.0352f, 0.0288f}, .bone = Bone::HIND_HOOF},
                    {.line = {{0.0618f, 0.0157f, -0.3738f}, {0.0618f, 0.0157f, -0.3619f}, {0.0618f, 0.004f, -0.3526f}}, .thick = 0.004f, .thin = 0.0008f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.03f, 0.022f, 0.018f}, .tip = {0.048f, 0.0352f, 0.0288f}, .bone = Bone::HIND_HOOF},
                    {.line = {{0.0755f, 0.0157f, -0.3852f}, {0.0755f, 0.0157f, -0.3733f}, {0.0755f, 0.004f, -0.364f}}, .thick = 0.004f, .thin = 0.0008f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.03f, 0.022f, 0.018f}, .tip = {0.048f, 0.0352f, 0.0288f}, .bone = Bone::HIND_HOOF}};
            plan.ear = {{0.0387f, 0.8037f, 0.6218f}, {0.0499f, 0.9087f, 0.6118f}, 0.04f, {0.35f, 0.0f, 1.0f}, {0.3f, 0.23f, 0.17f}};
            plan.ear.base = true;
            plan.eye = {0.042f, 0.7182f, 0.6926f};
            plan.eyeSize = 0.011f;
            plan.iris = {0.22f, 0.13f, 0.035f};
            plan.nostrilApart = 0.72f;
            plan.mouth = 0.52f;
            plan.coat = {.back = {0.135f, 0.115f, 0.092f}, .belly = {0.4f, 0.33f, 0.25f}, .edge = 0.45f, .legs = {0.2f, 0.16f, 0.115f},
                         .paints = {{{0.0f, 0.72f, -0.05f}, {0.09f, 0.1f, 0.5f}, {0.05f, 0.044f, 0.038f}, 0.65f},
                                    {{0.0f, 0.24f, -0.66f}, {0.06f, 0.1f, 0.06f}, {0.025f, 0.022f, 0.02f}, 0.9f},
                                    {{0.0f, 0.0f, 0.0f}, {0.01f, 0.01f, 0.01f}, {0.012f, 0.01f, 0.009f}, 0.0f},
                                    {{0.0f, 0.6585f, 0.6962f}, {0.075f, 0.05f, 0.19f}, {0.5f, 0.44f, 0.36f}, 0.9f},
                                    {{0.055f, 0.665f, 0.66f}, {0.03f, 0.04f, 0.06f}, {0.42f, 0.36f, 0.28f}, 0.5f},
                                    {{0.0f, 0.56f, 0.44f}, {0.12f, 0.13f, 0.1f}, {0.48f, 0.41f, 0.32f}, 0.7f},
                                    {{0.0f, 0.69f, 0.78f}, {0.022f, 0.03f, 0.09f}, {0.17f, 0.12f, 0.08f}, 0.6f},
                                    {{0.0f, 0.6808f, 0.8592f}, {0.036f, 0.028f, 0.028f}, {0.004f, 0.0035f, 0.003f}, 1.0f}},
                         .hooves = {0.3f, 0.22f, 0.14f}, .pattern = 0u};
            plan.reach = {.face = 1.0472f, .down = 1.3435f, .top = 0.2729f, .alert = 0.28f, .walking = 0.05f, .running = 0.12f, .tail = 0.75f};
            plan.fidgets = {.ears = 0.8f, .shake = 0.8f};
            plan.gaits = {
                    // walk
                    {.speed = 1.3f, .stride = 0.9f, .duty = 0.6f, .lift = 0.07f, .starts = {0.22f, 0.72f, 0.0f, 0.5f}, .bounce = 0.007f, .bounces = 2.0f, .highest = 0.0f, .bend = 0.0f, .rock = 0.0f},
                    // trot
                    {.speed = 3.0f, .stride = 1.55f, .duty = 0.42f, .lift = 0.1f, .starts = {0.5f, 0.0f, 0.0f, 0.5f}, .bounce = 0.022f, .bounces = 2.0f, .highest = 0.25f, .bend = 0.0f, .rock = 0.0f},
                    // gallop
                    {.speed = 14.0f, .stride = 4.2f, .duty = 0.18f, .lift = 0.16f, .starts = {0.57f, 0.47f, 0.0f, 0.09f}, .bounce = 0.06f, .bounces = 1.0f, .highest = 0.9f, .bend = 0.5f, .rock = 0.07f}};
            plan.grain = 0.0086f;
            plan.toes = 4;
            return plan;
        }

        MammalPlan bear() {
            MammalPlan plan;
            plan.name = "bear";
            plan.spine = {{{0.0f, 0.795f, -0.8f}, 0.06f, 0.06f, Bone::PELVIS},
                          {{0.0f, 0.73f, -0.56f}, 0.23f, 0.27f, Bone::PELVIS},
                          {{0.0f, 0.72f, -0.25f}, 0.265f, 0.285f, Bone::LOIN},
                          {{0.0f, 0.715f, 0.08f}, 0.28f, 0.305f, Bone::CHEST},
                          {{0.0f, 0.765f, 0.38f}, 0.25f, 0.335f, Bone::CHEST},
                          {{0.0f, 0.765f, 0.62f}, 0.195f, 0.255f, Bone::NECK},
                          {{0.0f, 0.7709f, 0.7899f}, 0.175f, 0.215f, Bone::NECK_TOP},
                          {{0.0f, 0.796f, 0.9681f}, 0.155f, 0.165f, Bone::HEAD}};
            plan.head = {{{0.0f, 0.796f, 0.9681f}, 0.155f, 0.165f, Bone::HEAD},
                         {{0.0f, 0.7415f, 1.0911f}, 0.134f, 0.13f, Bone::HEAD},
                         {{0.0f, 0.7205f, 1.1846f}, 0.086f, 0.095f, Bone::HEAD},
                         {{0.0f, 0.7054f, 1.268f}, 0.06f, 0.066f, Bone::HEAD}};
            plan.tail = {{{0.0f, 0.795f, -0.8f}, 0.06f, 0.06f, Bone::TAIL}, {{0.0f, 0.76f, -0.835f}, 0.052f, 0.05f, Bone::TAIL_TIP}, {{0.0f, 0.725f, -0.87f}, 0.04f, 0.035f, Bone::TAIL_TIP}};
            plan.muscles = {
                    {{{{0.0f, 0.6861f, 1.029f}, 0.09f, 0.07f, Bone::HEAD}, {{0.0f, 0.6889f, 1.1246f}, 0.0792f, 0.0602f, Bone::HEAD}, {{0.0f, 0.6916f, 1.2202f}, 0.0516f, 0.0449f, Bone::HEAD}}, 0.0219f},
                    {{{{0.105f, 0.6886f, -0.6885f}, 0.0806f, 0.1248f, Bone::PELVIS}, {{0.143f, 0.4681f, -0.5692f}, 0.0884f, 0.1248f, Bone::FEMUR}, {{0.181f, 0.2477f, -0.4499f}, 0.072f, 0.0892f, Bone::TIBIA}}, 0.0511f},
                    {{{{0.0f, 0.95f, 0.06f}, 0.05f, 0.05f, Bone::CHEST}, {{0.0f, 1.025f, 0.3f}, 0.085f, 0.085f, Bone::CHEST}, {{0.0f, 1.025f, 0.46f}, 0.085f, 0.085f, Bone::CHEST}, {{0.0f, 0.955f, 0.7f}, 0.05f, 0.05f, Bone::NECK}}, 0.2f},
                    {{{{0.108f, 0.9f, 0.962f}, 0.04f, 0.024f, Bone::HEAD}, {{0.12f, 0.945f, 0.964f}, 0.045f, 0.021f, Bone::EAR_LEFT}, {{0.124f, 0.968f, 0.964f}, 0.034f, 0.018f, Bone::EAR_LEFT}}, 0.02f}};
            plan.pelvis = {0.0f, 0.7311f, -0.55f};
            plan.loin = {0.0f, 0.72f, -0.25f};
            plan.chest = {0.0f, 0.715f, 0.08f};
            plan.neck = {0.0f, 0.765f, 0.62f};
            plan.neckTop = {0.0f, 0.7709f, 0.7899f};
            plan.poll = {0.0f, 0.796f, 0.9681f};
            plan.fore = {{{{0.12f, 0.9104f, 0.4542f}, 0.07f, 0.13f},
                          {{0.19f, 0.6546f, 0.5681f}, 0.11f, 0.16f},
                          {{0.18f, 0.3958f, 0.38f}, 0.085f, 0.115f, {0.075f, 0.09f}},
                          {{0.17f, 0.1012f, 0.3954f}, 0.075f, 0.075f, {0.08f, 0.062f}},
                          {{0.17f, 0.034f, 0.4626f}, 0.085f, 0.055f},
                          {{0.17f, 0.0f, 0.5672f}, 0.075f, 0.03f}}, true, 1.1f, {0.085f, 0.19f}};
            plan.hind = {{{{0.14f, 0.7311f, -0.55f}, 0.13f, 0.24f},
                          {{0.19f, 0.3822f, -0.4236f}, 0.105f, 0.165f, {0.08f, 0.105f}},
                          {{0.17f, 0.0832f, -0.4821f}, 0.068f, 0.075f, {0.072f, 0.06f}},
                          {{0.17f, 0.0139f, -0.3106f}, 0.08f, 0.05f},
                          {{0.17f, 0.0f, -0.2116f}, 0.07f, 0.03f}}, true, 1.1f, {0.078f, 0.18f}};
            plan.spikes = {
                    {.line = {{0.1139f, 0.0389f, 0.5123f}, {0.1139f, 0.0389f, 0.5446f}, {0.1139f, 0.004f, 0.5699f}}, .thick = 0.0145f, .thin = 0.0029f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.05f, 0.035f, 0.024f}, .tip = {0.08f, 0.056f, 0.0384f}, .bone = Bone::FORE_HOOF},
                    {.line = {{0.142f, 0.0389f, 0.5351f}, {0.142f, 0.0389f, 0.5674f}, {0.142f, 0.004f, 0.5927f}}, .thick = 0.0145f, .thin = 0.0029f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.05f, 0.035f, 0.024f}, .tip = {0.08f, 0.056f, 0.0384f}, .bone = Bone::FORE_HOOF},
                    {.line = {{0.17f, 0.0389f, 0.5427f}, {0.17f, 0.0389f, 0.575f}, {0.17f, 0.004f, 0.6003f}}, .thick = 0.0145f, .thin = 0.0029f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.05f, 0.035f, 0.024f}, .tip = {0.08f, 0.056f, 0.0384f}, .bone = Bone::FORE_HOOF},
                    {.line = {{0.1981f, 0.0389f, 0.5351f}, {0.1981f, 0.0389f, 0.5674f}, {0.1981f, 0.004f, 0.5927f}}, .thick = 0.0145f, .thin = 0.0029f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.05f, 0.035f, 0.024f}, .tip = {0.08f, 0.056f, 0.0384f}, .bone = Bone::FORE_HOOF},
                    {.line = {{0.2261f, 0.0389f, 0.5123f}, {0.2261f, 0.0389f, 0.5446f}, {0.2261f, 0.004f, 0.5699f}}, .thick = 0.0145f, .thin = 0.0029f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.05f, 0.035f, 0.024f}, .tip = {0.08f, 0.056f, 0.0384f}, .bone = Bone::FORE_HOOF},
                    {.line = {{0.1185f, 0.0376f, -0.2641f}, {0.1185f, 0.0376f, -0.2328f}, {0.1185f, 0.004f, -0.2075f}}, .thick = 0.0145f, .thin = 0.0029f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.05f, 0.035f, 0.024f}, .tip = {0.08f, 0.056f, 0.0384f}, .bone = Bone::HIND_HOOF},
                    {.line = {{0.1443f, 0.0376f, -0.2425f}, {0.1443f, 0.0376f, -0.2112f}, {0.1443f, 0.004f, -0.1859f}}, .thick = 0.0145f, .thin = 0.0029f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.05f, 0.035f, 0.024f}, .tip = {0.08f, 0.056f, 0.0384f}, .bone = Bone::HIND_HOOF},
                    {.line = {{0.17f, 0.0376f, -0.2353f}, {0.17f, 0.0376f, -0.204f}, {0.17f, 0.004f, -0.1787f}}, .thick = 0.0145f, .thin = 0.0029f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.05f, 0.035f, 0.024f}, .tip = {0.08f, 0.056f, 0.0384f}, .bone = Bone::HIND_HOOF},
                    {.line = {{0.1957f, 0.0376f, -0.2425f}, {0.1957f, 0.0376f, -0.2112f}, {0.1957f, 0.004f, -0.1859f}}, .thick = 0.0145f, .thin = 0.0029f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.05f, 0.035f, 0.024f}, .tip = {0.08f, 0.056f, 0.0384f}, .bone = Bone::HIND_HOOF},
                    {.line = {{0.2215f, 0.0376f, -0.2641f}, {0.2215f, 0.0376f, -0.2328f}, {0.2215f, 0.004f, -0.2075f}}, .thick = 0.0145f, .thin = 0.0029f, .wearer = SpikePlan::Wearer::BOTH, .fine = true, .colour = {0.05f, 0.035f, 0.024f}, .tip = {0.08f, 0.056f, 0.0384f}, .bone = Bone::HIND_HOOF}};
            plan.ear = {{0.112f, 0.915f, 0.968f}, {0.128f, 0.985f, 0.972f}, -1.0f, {0.3f, 0.0f, 1.0f}, {0.05f, 0.03f, 0.018f}};
            plan.ear.round = 1.0f;
            plan.eye = {0.068f, 0.7679f, 1.1064f};
            plan.eyeSize = 0.0155f;
            plan.iris = {0.05f, 0.026f, 0.012f};
            plan.nostrilApart = 0.36f;
            plan.mouth = 0.52f;
            plan.coat = {.back = {0.085f, 0.047f, 0.024f}, .belly = {0.06f, 0.034f, 0.019f}, .edge = 0.2f, .legs = {0.036f, 0.021f, 0.013f},
                         .paints = {{{0.0f, 0.6954f, 1.208f}, {0.1f, 0.1f, 0.14f}, {0.17f, 0.105f, 0.06f}, 0.7f},
                                    {{0.0f, 0.7354f, 1.323f}, {0.062f, 0.05f, 0.045f}, {0.012f, 0.01f, 0.009f}, 1.0f},
                                    {{0.0f, 1.0f, 0.3f}, {0.25f, 0.2f, 0.4f}, {0.13f, 0.078f, 0.042f}, 0.5f},
                                    {{0.124f, 0.952f, 0.99f}, {0.026f, 0.026f, 0.012f}, {0.035f, 0.021f, 0.013f}, 0.9f}},
                         .hooves = {0.022f, 0.015f, 0.011f}, .pattern = 4u};
            plan.reach = {.face = 1.0821f, .down = 0.9423f, .top = 0.2228f, .alert = 0.1f, .walking = 0.12f, .running = 0.02f, .tail = 0.0f};
            plan.fidgets = {.ears = 0.6f, .shake = 0.8f};
            plan.gaits = {
                    // walk
                    {.speed = 1.0f, .stride = 0.8976f, .duty = 0.66f, .lift = 0.09f, .starts = {0.17f, 0.67f, 0.0f, 0.5f}, .bounce = 0.012f, .bounces = 2.0f, .highest = 0.0f, .bend = 0.0f, .rock = 0.0f, .sway = 0.025f},
                    // lope
                    {.speed = 4.5f, .stride = 2.1f, .duty = 0.378f, .lift = 0.119f, .starts = {0.5f, 0.64f, 0.0f, 0.12f}, .bounce = 0.05f, .bounces = 1.0f, .highest = 0.92f, .bend = 0.14f, .rock = 0.08f},
                    // gallop
                    {.speed = 12.0f, .stride = 4.0f, .duty = 0.2064f, .lift = 0.15f, .starts = {0.58f, 0.48f, 0.0f, 0.1f}, .bounce = 0.08f, .bounces = 1.0f, .highest = 0.92f, .bend = 0.3f, .rock = 0.1f}};
            plan.grain = 0.0121f;
            plan.toes = 5;
            return plan;
        }

        MammalPlan ibex() {
            MammalPlan plan;
            plan.name = "ibex";
            plan.spine = {{{0.0f, 0.77f, -0.57f}, 0.035f, 0.035f, Bone::PELVIS},
                          {{0.0f, 0.7f, -0.38f}, 0.14f, 0.175f, Bone::PELVIS},
                          {{0.0f, 0.685f, -0.17f}, 0.16f, 0.19f, Bone::LOIN},
                          {{0.0f, 0.675f, 0.06f}, 0.17f, 0.21f, Bone::CHEST},
                          {{0.0f, 0.685f, 0.26f}, 0.145f, 0.22f, Bone::CHEST},
                          {{0.0f, 0.72f, 0.365f}, 0.11f, 0.1694f, Bone::NECK},
                          {{0.0f, 0.8404f, 0.5438f}, 0.102f, 0.14f, Bone::NECK_TOP},
                          {{0.0f, 0.9801f, 0.6527f}, 0.068f, 0.074f, Bone::HEAD}};
            plan.head = {{{0.0f, 0.9801f, 0.6527f}, 0.068f, 0.074f, Bone::HEAD},
                         {{0.0f, 0.9293f, 0.7246f}, 0.0401f, 0.0562f, Bone::HEAD},
                         {{0.0f, 0.881f, 0.8029f}, 0.036f, 0.045f, Bone::HEAD},
                         {{0.0f, 0.8412f, 0.8739f}, 0.032f, 0.034f, Bone::HEAD}};
            plan.tail = {{{0.0f, 0.77f, -0.57f}, 0.035f, 0.035f, Bone::TAIL}, {{0.0f, 0.735f, -0.605f}, 0.0314f, 0.0298f, Bone::TAIL_TIP}, {{0.0f, 0.7f, -0.64f}, 0.026f, 0.022f, Bone::TAIL_TIP}};
            plan.muscles = {
                    {{{{0.0f, 0.9058f, 0.6687f}, 0.038f, 0.038f, Bone::HEAD}, {{0.0f, 0.8774f, 0.7508f}, 0.0334f, 0.0327f, Bone::HEAD}, {{0.0f, 0.849f, 0.8329f}, 0.0275f, 0.0231f, Bone::HEAD}}, 0.021f},
                    {{{{0.06f, 0.6928f, -0.4885f}, 0.0527f, 0.078f, Bone::PELVIS}, {{0.0816f, 0.544f, -0.4295f}, 0.0578f, 0.078f, Bone::FEMUR}, {{0.1032f, 0.3953f, -0.3705f}, 0.0369f, 0.056f, Bone::TIBIA}}, 0.049f},
                    {{{{0.1012f, 0.4971f, -0.303f}, 0.027f, 0.0495f, Bone::FEMUR}, {{0.0682f, 0.5265f, -0.15f}, 0.027f, 0.0315f, Bone::LOIN}}, 0.054f},
                    {{{{0.0f, 0.8241f, 0.8277f}, 0.02f, 0.02f, Bone::HEAD}, {{0.0f, 0.7841f, 0.8227f}, 0.016f, 0.016f, Bone::HEAD}, {{0.0f, 0.7491f, 0.8237f}, 0.005f, 0.005f, Bone::HEAD}}, 0.02f}};
            plan.pelvis = {0.0f, 0.6995f, -0.38f};
            plan.loin = {0.0f, 0.685f, -0.17f};
            plan.chest = {0.0f, 0.675f, 0.06f};
            plan.neck = {0.0f, 0.72f, 0.365f};
            plan.neckTop = {0.0f, 0.8404f, 0.5438f};
            plan.poll = {0.0f, 0.9801f, 0.6527f};
            plan.fore = {{{{0.065f, 0.7906f, 0.2886f}, 0.035f, 0.065f},
                          {{0.11f, 0.6052f, 0.3872f}, 0.0544f, 0.0862f},
                          {{0.1f, 0.4529f, 0.25f}, 0.047f, 0.0672f, {0.034f, 0.04f}},
                          {{0.09f, 0.2479f, 0.2536f}, 0.033f, 0.036f, {0.021f, 0.023f}},
                          {{0.09f, 0.0829f, 0.2536f}, 0.026f, 0.028f},
                          {{0.09f, 0.0f, 0.3095f}, 0.034f, 0.036f}}, false, 1.1f, {0.034f, 0.075f}};
            plan.hind = {{{{0.08f, 0.6995f, -0.38f}, 0.085f, 0.15f},
                          {{0.11f, 0.4881f, -0.303f}, 0.0527f, 0.085f, {0.041f, 0.0659f}},
                          {{0.095f, 0.2818f, -0.4529f}, 0.03f, 0.042f, {0.021f, 0.024f}},
                          {{0.09f, 0.0829f, -0.432f}, 0.026f, 0.028f},
                          {{0.09f, 0.0f, -0.3761f}, 0.034f, 0.036f}}, false, 1.1f, {0.032f, 0.072f}};
            plan.spikes = {
                    {.line = {{0.031f, 1.0f, 0.7f}, {0.055f, 1.2161f, 0.6827f}, {0.1f, 1.3661f, 0.5827f}, {0.15f, 1.4461f, 0.4227f}, {0.19f, 1.4261f, 0.2427f}, {0.215f, 1.3261f, 0.1027f}}, .thick = 0.043f, .thin = 0.006f, .rings = 13, .swell = 0.16f, .base = true, .colour = {0.078f, 0.06f, 0.046f}, .tip = {0.045f, 0.035f, 0.028f}},
                    {.line = {{0.031f, 1.0f, 0.7f}, {0.0411f, 1.0908f, 0.6927f}, {0.06f, 1.1538f, 0.6507f}, {0.081f, 1.1874f, 0.5835f}, {0.0978f, 1.179f, 0.5079f}, {0.1083f, 1.137f, 0.4491f}}, .thick = 0.03f, .thin = 0.0036f, .rings = 7, .swell = 0.08f, .wearer = SpikePlan::Wearer::FEMALES, .colour = {0.078f, 0.06f, 0.046f}, .tip = {0.045f, 0.035f, 0.028f}}};
            plan.ear = {{0.045f, 1.0261f, 0.6527f}, {0.1443f, 1.0677f, 0.6111f}, 0.024f, {0.7f, 0.1f, 1.0f}, {0.3f, 0.23f, 0.18f}};
            plan.ear.base = true;
            plan.eye = {0.0389f, 0.9439f, 0.7414f};
            plan.eyeSize = 0.0115f;
            plan.iris = {0.34f, 0.2f, 0.06f};
            plan.coat = {.back = {0.155f, 0.112f, 0.074f}, .belly = {0.36f, 0.31f, 0.25f}, .edge = 0.2f, .legs = {0.045f, 0.032f, 0.024f},
                         .paints = {{{0.0f, 0.78f, 0.46f}, {0.2f, 0.24f, 0.2f}, {0.075f, 0.054f, 0.038f}, 0.6f},
                                    {{0.0f, 0.8412f, 0.8739f}, {0.05f, 0.05f, 0.045f}, {0.03f, 0.022f, 0.018f}, 0.8f},
                                    {{0.0f, 0.79f, 0.765f}, {0.03f, 0.06f, 0.04f}, {0.04f, 0.03f, 0.022f}, 0.8f},
                                    {{0.0f, 0.7f, -0.575f}, {0.07f, 0.12f, 0.05f}, {0.45f, 0.4f, 0.33f}, 0.7f}},
                         .hooves = {0.02f, 0.017f, 0.015f}, .pattern = 0u};
            plan.reach = {.face = 1.3963f, .down = 1.7795f, .top = 0.2364f, .alert = 0.08f, .walking = 0.16f, .running = 0.32f, .tail = 0.6f};
            plan.fidgets = {.tail = 0.5f};
            plan.gaits = {
                    // walk
                    {.speed = 0.9f, .stride = 0.92f, .duty = 0.66f, .lift = 0.08f, .starts = {0.24f, 0.74f, 0.0f, 0.5f}, .bounce = 0.009f, .bounces = 2.0f, .highest = 0.0f, .bend = 0.0f, .rock = 0.0f},
                    // trot
                    {.speed = 3.0f, .stride = 1.75f, .duty = 0.43f, .lift = 0.13f, .starts = {0.5f, 0.0f, 0.0f, 0.5f}, .bounce = 0.026f, .bounces = 2.0f, .highest = 0.25f, .bend = 0.0f, .rock = 0.0f},
                    // gallop
                    {.speed = 10.0f, .stride = 3.2f, .duty = 0.23f, .lift = 0.2f, .starts = {0.5f, 0.6f, 0.0f, 0.1f}, .bounce = 0.08f, .bounces = 1.0f, .highest = 0.4f, .bend = 0.18f, .rock = 0.09f}};
            plan.grain = 0.0099f;
            plan.toes = 2;
            return plan;
        }

        MammalPlan elephant() {
            MammalPlan plan;
            plan.name = "elephant";
            plan.spine = {{{0.0f, 2.45f, -1.76f}, 0.12f, 0.13f, Bone::PELVIS},
                          {{0.0f, 2.2f, -1.1f}, 0.6f, 0.76f, Bone::PELVIS},
                          {{0.0f, 2.13f, -0.55f}, 0.76f, 0.87f, Bone::LOIN},
                          {{0.0f, 2.115f, 0.1f}, 0.82f, 0.92f, Bone::CHEST},
                          {{0.0f, 2.21f, 0.72f}, 0.68f, 0.86f, Bone::CHEST},
                          {{0.0f, 2.28f, 1.15f}, 0.47f, 0.64f, Bone::NECK},
                          {{0.0f, 2.4134f, 1.3877f}, 0.43f, 0.55f, Bone::NECK_TOP},
                          {{0.0f, 2.5f, 1.6253f}, 0.46f, 0.56f, Bone::HEAD}};
            plan.head = {{{0.0f, 2.5f, 1.6253f}, 0.46f, 0.56f, Bone::HEAD},
                         {{0.0f, 2.1326f, 1.7931f}, 0.4f, 0.42f, Bone::HEAD},
                         {{0.0f, 1.8745f, 2.0048f}, 0.2925f, 0.333f, Bone::HEAD},
                         {{0.0f, 1.654f, 2.2014f}, 0.2375f, 0.2684f, Bone::HEAD}};
            plan.tail = {{{0.0f, 2.45f, -1.72f}, 0.08f, 0.09f, Bone::TAIL}, {{0.0f, 2.1f, -1.86f}, 0.05f, 0.055f, Bone::TAIL}, {{0.0f, 1.7f, -1.9f}, 0.036f, 0.04f, Bone::TAIL_TIP}, {{0.0f, 1.35f, -1.9f}, 0.04f, 0.045f, Bone::TAIL_TIP}, {{0.0f, 1.12f, -1.9f}, 0.03f, 0.05f, Bone::TAIL_TIP}};
            plan.muscles = {
                    {{{{0.0f, 2.1183f, 1.5733f}, 0.26f, 0.24f, Bone::HEAD}, {{0.0f, 1.9124f, 1.8245f}, 0.2288f, 0.2064f, Bone::HEAD}, {{0.0f, 1.7066f, 2.0758f}, 0.2042f, 0.1825f, Bone::HEAD}}, 0.066f},
                    {{{{0.2475f, 2.1439f, -1.4535f}, 0.1674f, 0.3016f, Bone::PELVIS}, {{0.3347f, 1.4391f, -1.1957f}, 0.1836f, 0.3016f, Bone::FEMUR}, {{0.422f, 0.7343f, -0.9379f}, 0.1845f, 0.1997f, Bone::TIBIA}}, 0.154f},
                    {{{{0.0f, 2.15f, 1.98f}, 0.3f, 0.31f, Bone::HEAD}, {{0.0f, 1.84f, 2.22f}, 0.225f, 0.235f, Bone::HEAD}}, 0.15f},
                    {{{{0.16f, 1.84f, 2.02f}, 0.105f, 0.115f, Bone::HEAD}, {{0.205f, 1.62f, 2.26f}, 0.09f, 0.095f, Bone::HEAD}}, 0.08f},
                    {{{{0.15f, 1.9f, 1.96f}, 0.13f, 0.135f, Bone::HEAD}, {{0.2f, 1.66f, 2.2f}, 0.112f, 0.12f, Bone::HEAD}}, 0.1f}};
            plan.pelvis = {0.0f, 2.1553f, -1.05f};
            plan.loin = {0.0f, 2.13f, -0.55f};
            plan.chest = {0.0f, 2.115f, 0.1f};
            plan.neck = {0.0f, 2.28f, 1.15f};
            plan.neckTop = {0.0f, 2.4134f, 1.3877f};
            plan.poll = {0.0f, 2.5f, 1.6253f};
            plan.fore = {{{{0.3f, 2.5f, 0.8141f}, 0.16f, 0.3f},
                          {{0.5f, 1.9855f, 1.2f}, 0.24f, 0.4f},
                          {{0.46f, 1.1888f, 0.74f}, 0.21f, 0.27f, {0.185f, 0.2f}},
                          {{0.44f, 0.4488f, 0.74f}, 0.185f, 0.19f, {0.182f, 0.185f}},
                          {{0.44f, 0.1691f, 0.7547f}, 0.195f, 0.195f},
                          {{0.44f, 0.0f, 0.8162f}, 0.22f, 0.215f}}, false, 0.8f, {0.208f, 0.42f}};
            plan.hind = {{{{0.33f, 2.1553f, -1.05f}, 0.27f, 0.58f},
                          {{0.44f, 1.0462f, -0.8941f}, 0.23f, 0.31f, {0.205f, 0.235f}},
                          {{0.4f, 0.353f, -0.9915f}, 0.155f, 0.2f, {0.175f, 0.19f}},
                          {{0.4f, 0.1589f, -0.9432f}, 0.172f, 0.185f},
                          {{0.4f, 0.0f, -0.8587f}, 0.185f, 0.205f}}, false, 0.8f, {0.186f, 0.4f}};
            plan.spikes = {
                    {.line = {{0.105f, 2.02f, 1.8f}, {0.23f, 1.4668f, 2.4253f}, {0.27f, 1.3168f, 2.7053f}, {0.26f, 1.3268f, 3.0053f}, {0.23f, 1.4468f, 3.2253f}}, .thick = 0.07f, .thin = 0.012f, .wearer = SpikePlan::Wearer::BOTH, .colour = {0.6f, 0.52f, 0.4f}, .tip = {0.72f, 0.66f, 0.55f}}};
            plan.ear = {{0.4f, 2.1f, 1.68f}, {0.7f, 2.3f, 0.8f}, 0.3f, {0.5f, 0.0f, 1.0f}, {0.16f, 0.125f, 0.11f}};
            plan.ear.outline = {{0.368f, 2.77f, 1.705f}, {0.506f, 2.93f, 1.345f}, {0.644f, 2.77f, 0.845f}, {0.6624f, 2.22f, 0.705f}, {0.5888f, 1.72f, 0.965f}, {0.5f, 1.44f, 1.32f}, {0.385f, 1.72f, 1.6f}, {0.375f, 2.35f, 1.705f}};
            plan.eye = {0.37f, 2.1628f, 1.868f};
            plan.eyeSize = 0.036f;
            plan.iris = {0.1f, 0.055f, 0.025f};
            plan.coat = {.back = {0.165f, 0.145f, 0.128f}, .belly = {0.15f, 0.128f, 0.11f}, .edge = 0.2f, .legs = {0.15f, 0.128f, 0.11f},
                         .paints = {{{0.0f, 1.12f, -1.9f}, {0.12f, 0.22f, 0.12f}, {0.03f, 0.026f, 0.022f}, 0.9f},
                                    {{0.33f, 0.05f, 0.8562f}, {0.045f, 0.045f, 0.07f}, {0.3f, 0.265f, 0.22f}, 0.8f},
                                    {{0.29f, 0.05f, -0.8187f}, {0.045f, 0.045f, 0.07f}, {0.3f, 0.265f, 0.22f}, 0.8f},
                                    {{0.44f, 0.05f, 0.9162f}, {0.045f, 0.045f, 0.07f}, {0.3f, 0.265f, 0.22f}, 0.8f},
                                    {{0.4f, 0.05f, -0.7587f}, {0.045f, 0.045f, 0.07f}, {0.3f, 0.265f, 0.22f}, 0.8f},
                                    {{0.55f, 0.05f, 0.8562f}, {0.045f, 0.045f, 0.07f}, {0.3f, 0.265f, 0.22f}, 0.8f},
                                    {{0.51f, 0.05f, -0.8187f}, {0.045f, 0.045f, 0.07f}, {0.3f, 0.265f, 0.22f}, 0.8f}},
                         .hooves = {0.22f, 0.19f, 0.16f}, .pattern = 2u};
            plan.reach = {.alert = 0.05f, .walking = 0.03f, .running = -0.05f, .tail = 0.5f, .browse = 0.0f};
            plan.fidgets = {.tail = 0.6f, .shake = 0.0f};
            plan.gaits = {
                    // walk
                    {.speed = 1.3f, .stride = 2.1f, .duty = 0.68f, .lift = 0.16f, .starts = {0.2f, 0.7f, 0.0f, 0.5f}, .bounce = 0.015f, .bounces = 2.0f, .highest = 0.0f, .bend = 0.0f, .rock = 0.0f, .sway = 0.03f},
                    // walkFast
                    {.speed = 3.0f, .stride = 3.0f, .duty = 0.52f, .lift = 0.18f, .starts = {0.23f, 0.73f, 0.0f, 0.5f}, .bounce = 0.02f, .bounces = 2.0f, .highest = 0.0f, .bend = 0.0f, .rock = 0.0f},
                    // amble
                    {.speed = 5.5f, .stride = 3.9f, .duty = 0.4f, .lift = 0.2f, .starts = {0.25f, 0.75f, 0.0f, 0.5f}, .bounce = 0.025f, .bounces = 2.0f, .highest = 0.0f, .bend = 0.0f, .rock = 0.0f}};
            plan.grain = 0.036f;
            plan.toes = 0;
            plan.trunk = {{0.0f, 1.8968f, 2.2453f}, {0.0f, 1.4968f, 2.4253f}, {0.0f, 1.0968f, 2.4853f}, {0.0f, 0.6968f, 2.4853f}, {0.0f, 0.3468f, 2.5253f}, {0.0f, 0.1668f, 2.6253f}};
            return plan;
        }

        MammalPlan giraffe() {
            MammalPlan plan;
            plan.name = "giraffe";
            plan.spine = {{{0.0f, 2.22f, -0.86f}, 0.07f, 0.08f, Bone::PELVIS},
                          {{0.0f, 2.15f, -0.55f}, 0.27f, 0.35f, Bone::PELVIS},
                          {{0.0f, 2.21f, -0.25f}, 0.32f, 0.56f, Bone::LOIN},
                          {{0.0f, 2.29f, 0.1f}, 0.36f, 0.58f, Bone::CHEST},
                          {{0.0f, 2.43f, 0.45f}, 0.3f, 0.55f, Bone::CHEST},
                          {{0.0f, 2.62f, 0.678f}, 0.2f, 0.37f, Bone::NECK},
                          {{0.0f, 3.52f, 1.27f}, 0.135f, 0.205f, Bone::NECK_TOP},
                          {{0.0f, 4.4362f, 1.7086f}, 0.105f, 0.13f, Bone::HEAD}};
            plan.head = {{{0.0f, 4.4362f, 1.7086f}, 0.105f, 0.13f, Bone::HEAD},
                         {{0.0f, 4.2916f, 1.8814f}, 0.095f, 0.115f, Bone::HEAD},
                         {{0.0f, 4.1904f, 2.0668f}, 0.07f, 0.088f, Bone::HEAD},
                         {{0.0f, 4.1076f, 2.2344f}, 0.064f, 0.07f, Bone::HEAD}};
            plan.tail = {{{0.0f, 2.22f, -0.86f}, 0.055f, 0.06f, Bone::TAIL}, {{0.0f, 1.95f, -0.96f}, 0.03f, 0.032f, Bone::TAIL}, {{0.0f, 1.62f, -0.99f}, 0.022f, 0.022f, Bone::TAIL_TIP}, {{0.0f, 1.32f, -0.99f}, 0.045f, 0.045f, Bone::TAIL_TIP}, {{0.0f, 1.02f, -0.99f}, 0.02f, 0.02f, Bone::TAIL_TIP}};
            plan.muscles = {
                    {{{{0.0f, 4.2311f, 1.7559f}, 0.07f, 0.075f, Bone::HEAD}, {{0.0f, 4.1764f, 1.9473f}, 0.0616f, 0.0645f, Bone::HEAD}, {{0.0f, 4.1218f, 2.1387f}, 0.055f, 0.0476f, Bone::HEAD}}, 0.0645f},
                    {{{{0.1275f, 2.0492f, -0.7185f}, 0.1054f, 0.1716f, Bone::PELVIS}, {{0.1698f, 1.6766f, -0.6245f}, 0.1156f, 0.1716f, Bone::FEMUR}, {{0.212f, 1.3039f, -0.5306f}, 0.0826f, 0.1244f, Bone::TIBIA}}, 0.1505f},
                    {{{{0.2116f, 1.583f, -0.4039f}, 0.0915f, 0.1677f, Bone::FEMUR}, {{0.1426f, 1.7567f, 0.1146f}, 0.0915f, 0.1067f, Bone::LOIN}}, 0.183f},
                    {{{{0.0f, 2.86f, 0.66f}, 0.0378f, 0.042f, Bone::NECK}, {{0.0f, 3.62f, 1.14f}, 0.052f, 0.0578f, Bone::NECK}, {{0.0f, 4.1f, 1.35f}, 0.052f, 0.0578f, Bone::NECK_TOP}, {{0.0f, 4.53f, 1.6f}, 0.0378f, 0.042f, Bone::HEAD}}, 0.1f},
                    {{{{0.0f, 4.385f, 1.875f}, 0.075f, 0.075f, Bone::HEAD}, {{0.0f, 4.425f, 1.885f}, 0.055f, 0.055f, Bone::HEAD}}, 0.09f}};
            plan.pelvis = {0.0f, 2.062f, -0.55f};
            plan.loin = {0.0f, 2.21f, -0.25f};
            plan.chest = {0.0f, 2.29f, 0.1f};
            plan.neck = {0.0f, 2.62f, 0.678f};
            plan.neckTop = {0.0f, 3.52f, 1.27f};
            plan.poll = {0.0f, 4.4362f, 1.7086f};
            plan.fore = {{{{0.14f, 2.76f, 0.4625f}, 0.09f, 0.17f},
                          {{0.24f, 2.3012f, 0.7309f}, 0.1404f, 0.2484f},
                          {{0.21f, 1.9019f, 0.43f}, 0.1176f, 0.168f, {0.078f, 0.092f}},
                          {{0.19f, 1.002f, 0.4457f}, 0.082f, 0.092f, {0.045f, 0.052f}},
                          {{0.18f, 0.212f, 0.4457f}, 0.062f, 0.068f},
                          {{0.18f, 0.0f, 0.5782f}, 0.085f, 0.095f}}, false, 1.1f, {0.088f, 0.19f}};
            plan.hind = {{{{0.17f, 2.062f, -0.55f}, 0.17f, 0.33f},
                          {{0.23f, 1.5525f, -0.4039f}, 0.1105f, 0.1785f, {0.0918f, 0.1464f}},
                          {{0.19f, 1.0001f, -0.6854f}, 0.066f, 0.09f, {0.047f, 0.054f}},
                          {{0.18f, 0.212f, -0.6303f}, 0.06f, 0.066f},
                          {{0.18f, 0.0f, -0.4978f}, 0.082f, 0.092f}}, false, 1.1f, {0.084f, 0.18f}};
            plan.spikes = {
                    {.line = {{0.05f, 4.5262f, 1.7786f}, {0.065f, 4.6362f, 1.7386f}, {0.07f, 4.7062f, 1.7186f}}, .thick = 0.035f, .thin = 0.034f, .wearer = SpikePlan::Wearer::BOTH, .colour = {0.3f, 0.17f, 0.08f}, .tip = {0.02f, 0.015f, 0.012f}}};
            plan.ear = {{0.09f, 4.4862f, 1.7086f}, {0.2433f, 4.5797f, 1.6562f}, 0.045f, {0.7f, 0.1f, 1.0f}, {0.5f, 0.4f, 0.32f}};
            plan.ear.base = true;
            plan.eye = {0.098f, 4.3271f, 1.9182f};
            plan.eyeSize = 0.03f;
            plan.coat = {.back = {0.27f, 0.125f, 0.048f}, .belly = {0.58f, 0.46f, 0.31f}, .edge = 0.3f, .legs = {0.56f, 0.43f, 0.28f},
                         .paints = {{{0.0f, 1.14f, -0.99f}, {0.1f, 0.33f, 0.1f}, {0.015f, 0.012f, 0.01f}, 1.0f},
                                    {{0.0f, 4.12f, 2.2f}, {0.14f, 0.14f, 0.16f}, {0.4f, 0.3f, 0.21f}, 0.7f}},
                         .hooves = {0.02f, 0.017f, 0.015f}, .pattern = 1u};
            plan.reach = {.face = 1.3963f, .down = 1.722f, .top = 0.18f, .alert = 0.05f, .walking = 0.12f, .running = 0.3f, .tail = 0.6f, .browse = 0.18f};
            plan.fidgets = {.tail = 0.8f, .shake = 0.4f};
            plan.gaits = {
                    // walk
                    {.speed = 1.1f, .stride = 2.25f, .duty = 0.68f, .lift = 0.18f, .starts = {0.14f, 0.64f, 0.0f, 0.5f}, .bounce = 0.02f, .bounces = 2.0f, .highest = 0.0f, .bend = 0.0f, .rock = 0.0f},
                    // gallop
                    {.speed = 6.0f, .stride = 4.6f, .duty = 0.36f, .lift = 0.45f, .starts = {0.58f, 0.48f, 0.0f, 0.11f}, .bounce = 0.12f, .bounces = 1.0f, .highest = 0.45f, .bend = 0.06f, .rock = 0.07f}};
            plan.grain = 0.026f;
            plan.toes = 2;
            return plan;
        }

        MammalPlan camel() {
            MammalPlan plan;
            plan.name = "camel";
            plan.spine = {{{0.0f, 1.5f, -0.92f}, 0.055f, 0.06f, Bone::PELVIS},
                          {{0.0f, 1.45f, -0.62f}, 0.2f, 0.26f, Bone::PELVIS},
                          {{0.0f, 1.47f, -0.28f}, 0.29f, 0.34f, Bone::LOIN},
                          {{0.0f, 1.43f, 0.08f}, 0.34f, 0.42f, Bone::CHEST},
                          {{0.0f, 1.43f, 0.45f}, 0.26f, 0.42f, Bone::CHEST},
                          {{0.0f, 1.33f, 0.8f}, 0.15f, 0.25f, Bone::NECK},
                          {{0.0f, 1.4845f, 1.2755f}, 0.11f, 0.165f, Bone::NECK_TOP},
                          {{0.0f, 2.0045f, 1.6132f}, 0.085f, 0.11f, Bone::HEAD}};
            plan.head = {{{0.0f, 2.0045f, 1.6132f}, 0.085f, 0.11f, Bone::HEAD},
                         {{0.0f, 1.9263f, 1.761f}, 0.088f, 0.105f, Bone::HEAD},
                         {{0.0f, 1.8813f, 1.9111f}, 0.06f, 0.078f, Bone::HEAD},
                         {{0.0f, 1.8471f, 2.0455f}, 0.056f, 0.064f, Bone::HEAD}};
            plan.tail = {{{0.0f, 1.5f, -0.92f}, 0.033f, 0.036f, Bone::TAIL}, {{0.0f, 1.28f, -1.0f}, 0.02f, 0.021f, Bone::TAIL}, {{0.0f, 1.08f, -1.02f}, 0.03f, 0.034f, Bone::TAIL_TIP}, {{0.0f, 0.9f, -1.02f}, 0.01f, 0.01f, Bone::TAIL_TIP}};
            plan.muscles = {
                    {{{{0.0f, 1.8629f, 1.6791f}, 0.062f, 0.068f, Bone::HEAD}, {{0.0f, 1.8518f, 1.8257f}, 0.0546f, 0.0585f, Bone::HEAD}, {{0.0f, 1.8407f, 1.9722f}, 0.0482f, 0.0435f, Bone::HEAD}}, 0.0435f},
                    {{{{0.0975f, 1.3971f, -0.79f}, 0.0806f, 0.13f, Bone::PELVIS}, {{0.1325f, 1.0971f, -0.6869f}, 0.0884f, 0.13f, Bone::FEMUR}, {{0.1675f, 0.7971f, -0.5838f}, 0.0603f, 0.0933f, Bone::TIBIA}}, 0.1015f},
                    {{{{0.1748f, 0.9895f, -0.499f}, 0.0555f, 0.1018f, Bone::FEMUR}, {{0.1178f, 1.1947f, -0.1845f}, 0.0555f, 0.0648f, Bone::LOIN}}, 0.185f},
                    {{{{0.0f, 1.62f, -0.36f}, 0.1625f, 0.13f, Bone::LOIN}, {{0.0f, 1.87f, -0.14f}, 0.2687f, 0.215f, Bone::LOIN}, {{0.0f, 1.92f, 0.04f}, 0.2937f, 0.235f, Bone::CHEST}, {{0.0f, 1.83f, 0.22f}, 0.2562f, 0.205f, Bone::CHEST}, {{0.0f, 1.62f, 0.42f}, 0.1625f, 0.13f, Bone::CHEST}}, 0.24f},
                    {{{{0.0f, 1.02f, 0.42f}, 0.1f, 0.1f, Bone::CHEST}, {{0.0f, 0.985f, 0.42f}, 0.09f, 0.09f, Bone::CHEST}}, 0.08f},
                    {{{{0.0f, 1.8651f, 2.0055f}, 0.044f, 0.045f, Bone::HEAD}, {{0.0f, 1.8121f, 2.0675f}, 0.043f, 0.034f, Bone::HEAD}}, 0.02f},
                    {{{{0.0f, 1.8111f, 1.9755f}, 0.03f, 0.024f, Bone::HEAD}, {{0.0f, 1.7971f, 2.0235f}, 0.026f, 0.018f, Bone::HEAD}}, 0.03f},
                    {{{{0.0f, 1.8991f, 1.8055f}, 0.04f, 0.04f, Bone::HEAD}, {{0.0f, 1.8921f, 1.9255f}, 0.04f, 0.04f, Bone::HEAD}}, 0.04f},
                    {{{{0.0f, 1.6f, -0.42f}, 0.26f, 0.27f, Bone::LOIN}, {{0.0f, 1.66f, 0.02f}, 0.31f, 0.3f, Bone::CHEST}, {{0.0f, 1.6f, 0.4f}, 0.25f, 0.27f, Bone::CHEST}}, 0.16f}};
            plan.pelvis = {0.0f, 1.4561f, -0.62f};
            plan.loin = {0.0f, 1.47f, -0.28f};
            plan.chest = {0.0f, 1.43f, 0.08f};
            plan.neck = {0.0f, 1.33f, 0.8f};
            plan.neckTop = {0.0f, 1.4845f, 1.2755f};
            plan.poll = {0.0f, 2.0045f, 1.6132f};
            plan.fore = {{{{0.12f, 1.7234f, 0.5214f}, 0.06f, 0.13f},
                          {{0.2f, 1.3279f, 0.7143f}, 0.108f, 0.1836f},
                          {{0.17f, 1.0455f, 0.46f}, 0.0952f, 0.1344f, {0.065f, 0.08f}},
                          {{0.14f, 0.5556f, 0.4686f}, 0.075f, 0.085f, {0.04f, 0.045f}},
                          {{0.13f, 0.1556f, 0.4686f}, 0.05f, 0.055f},
                          {{0.13f, 0.0f, 0.6241f}, 0.095f, 0.085f}}, false, 1.1f, {0.125f, 0.215f}};
            plan.hind = {{{{0.13f, 1.4561f, -0.62f}, 0.13f, 0.25f},
                          {{0.19f, 0.971f, -0.499f}, 0.0808f, 0.1275f, {0.067f, 0.1098f}},
                          {{0.14f, 0.5845f, -0.6875f}, 0.055f, 0.07f, {0.038f, 0.043f}},
                          {{0.13f, 0.1556f, -0.6575f}, 0.046f, 0.05f},
                          {{0.13f, 0.0f, -0.502f}, 0.088f, 0.08f}}, false, 1.1f, {0.114f, 0.2f}};
            plan.spikes = {};
            plan.ear = {{0.065f, 2.0752f, 1.613f}, {0.1073f, 2.1585f, 1.6019f}, 0.034f, {0.5f, 0.1f, 1.0f}, {0.28f, 0.19f, 0.12f}};
            plan.ear.round = 0.8f;
            plan.ear.base = true;
            plan.eye = {0.08f, 1.9576f, 1.7822f};
            plan.eyeSize = 0.024f;
            plan.toeHigh = 0.62f;
            plan.coat = {.back = {0.33f, 0.215f, 0.12f}, .belly = {0.4f, 0.275f, 0.165f}, .edge = 0.2f, .legs = {0.4f, 0.28f, 0.17f},
                         .paints = {{{0.0f, 1.95f, 0.03f}, {0.42f, 0.42f, 0.62f}, {0.2f, 0.115f, 0.058f}, 0.75f},
                                    {{0.0f, 1.2f, 1.0f}, {0.2f, 0.3f, 0.52f}, {0.215f, 0.125f, 0.065f}, 0.6f},
                                    {{0.0f, 1.8271f, 2.0455f}, {0.1f, 0.08f, 0.09f}, {0.21f, 0.14f, 0.088f}, 0.8f},
                                    {{0.0f, 0.98f, -1.02f}, {0.08f, 0.17f, 0.08f}, {0.075f, 0.045f, 0.026f}, 0.95f}},
                         .hooves = {0.3f, 0.21f, 0.13f}, .pattern = 4u};
            plan.reach = {.face = 1.1205f, .down = 1.1359f, .top = 0.7308f, .alert = 0.06f, .walking = 0.06f, .running = 0.18f, .tail = 0.4f};
            plan.fidgets = {.tail = 0.6f, .shake = 0.6f};
            plan.gaits = {
                    // walk
                    {.speed = 1.25f, .stride = 1.85f, .duty = 0.66f, .lift = 0.14f, .starts = {0.12f, 0.62f, 0.0f, 0.5f}, .bounce = 0.02f, .bounces = 2.0f, .highest = 0.0f, .bend = 0.0f, .rock = 0.0f},
                    // pace
                    {.speed = 4.5f, .stride = 3.4f, .duty = 0.42f, .lift = 0.22f, .starts = {0.03f, 0.53f, 0.0f, 0.5f}, .bounce = 0.05f, .bounces = 2.0f, .highest = 0.25f, .bend = 0.0f, .rock = 0.0f},
                    // gallop
                    {.speed = 11.0f, .stride = 5.4f, .duty = 0.27f, .lift = 0.32f, .starts = {0.5f, 0.62f, 0.0f, 0.11f}, .bounce = 0.1f, .bounces = 1.0f, .highest = 0.92f, .bend = 0.06f, .rock = 0.07f}};
            plan.grain = 0.019f;
            plan.toes = 2;
            return plan;
        }
    } // namespace

    const MammalPlan &planOf(const Mammal mammal) {
        // in the order of Mammal
        static const std::array<MammalPlan, MAMMALS> PLANS = {deer(), reindeer(), antelope(), hare(), boar(), wolf(), bear(), ibex(), elephant(), giraffe(), camel()};
        return PLANS[static_cast<size_t>(mammal)];
    }
} // namespace merutilm::biome
