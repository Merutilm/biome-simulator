//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#include "MammalRig.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include "WildlifeMath.hpp"

namespace merutilm::biome {

    namespace {
        constexpr float TWO_PI = 6.2831853f;

        /** Turns about the axis from side to side; a > 0: what points forward rises, what hangs down swings forward. */
        glm::mat3 pitched(const float a) {
            const float c = std::cos(a), s = std::sin(a);
            return {{1, 0, 0}, {0, c, -s}, {0, s, c}};
        }

        /** a > 0: to its left (+x). */
        glm::mat3 yawed(const float a) {
            const float c = std::cos(a), s = std::sin(a);
            return {{c, 0, -s}, {0, 1, 0}, {s, 0, c}};
        }

        glm::mat3 rolled(const float a) {
            const float c = std::cos(a), s = std::sin(a);
            return {{c, s, 0}, {-s, c, 0}, {0, 0, 1}};
        }

        /** In the plane (z, y) of a leg. */
        glm::vec2 flatten(const glm::vec3 &p) { return {p.z, p.y}; }

        /** Direction of a bone: 0 straight down, > 0 forward. */
        float leanOf(const glm::vec2 &way) { return std::atan2(way.x, -way.y); }

        glm::vec2 along(const float lean) { return {std::sin(lean), -std::cos(lean)}; }

        Bone boneOf(const Bone left, const bool right) { return right ? mirroredBone(left) : left; }

        float wave(const float cycles) { return std::sin(TWO_PI * cycles); }
    } // namespace

    MammalRig::MammalRig(const MammalPlan &plan) : plan(plan) {
        const float lips = plan.head.back().high;
        limbs = {limbOf(plan.fore, false), limbOf(plan.hind, true)};
        reaches = !plan.trunk.empty();
        if (!plan.trunk.empty() || plan.reach.browse > 0.0f) return;
        std::array<Grazing, 13> learned = {};

        // the chest sinks for the rest of the way
        for (size_t k = 0; k < grazing.size(); ++k) {
            const float slope = STEEPEST * (2.0f * static_cast<float>(k) / static_cast<float>(grazing.size() - 1) - 1.0f);
            float low = 0.0f, high = 0.6f * plan.pelvis.y;
            const auto mouth = [&](const float kneels) {
                grazing.fill({.kneels = kneels});
                return pose({.head = 1.0f, .slope = slope})[static_cast<size_t>(Bone::HEAD)](plan.muzzle());
            };
            for (int32_t i = 0; i < 14; ++i) {
                const float middle = 0.5f * (low + high);
                const glm::vec3 at = mouth(middle);
                (at.y - slope * at.z > lips + 0.002f ? low : high) = middle;
            }
            learned[k] = {.kneels = high < 0.005f ? 0.0f : high, .ahead = mouth(high).z};
        }
        grazing = learned;
        reaches = true;
    }

    MammalRig::Grazing MammalRig::grazingAt(const float slope) const {
        const float at = 0.5f * (std::clamp(slope / STEEPEST, -1.0f, 1.0f) + 1.0f) * static_cast<float>(grazing.size() - 1);
        const size_t k = std::min(static_cast<size_t>(at), grazing.size() - 2);
        const float u = at - static_cast<float>(k);
        return {.kneels = glm::mix(grazing[k].kneels, grazing[k + 1].kneels, u), .ahead = glm::mix(grazing[k].ahead, grazing[k + 1].ahead, u)};
    }

    float MammalRig::neckDown(const Move &chest, const float height, const float slope) const {
        float low = 0.0f, high = plan.reach.down;
        for (int32_t i = 0; i < 14; ++i) {
            const float middle = 0.5f * (low + high);
            const glm::vec3 a = neckAngles(middle);
            const Move neck = chest * Move::about(plan.neck, pitched(a.x)), top = neck * Move::about(plan.neckTop, pitched(a.y));
            const glm::vec3 mouth = (top * Move::about(plan.poll, pitched(a.z)))(plan.muzzle());
            (mouth.y - slope * mouth.z > height ? low : high) = middle;
        }
        return high;
    }

    const MammalRig &MammalRig::of(const Mammal mammal) {
        static const std::vector<MammalRig> RIGS = [] {
            std::vector<MammalRig> rigs;
            for (size_t i = 0; i < MAMMALS; ++i) rigs.emplace_back(planOf(static_cast<Mammal>(i)));
            return rigs;
        }();
        return RIGS[static_cast<size_t>(mammal)];
    }

    float MammalRig::lidsOf(const State &state) {
        // they close faster than they open, now and then twice
        const auto blink = [&](const int32_t key, const float every) {
            const float x = fidget(state.time, state.luck, key, every, 0.20f);
            return std::min(x / 0.35f, (1.0f - x) / 0.65f) * (x > 0.0f ? 1.0f : 0.0f);
        };

        // half closed while it looks down into the grass
        const float rests = 0.32f * glm::smoothstep(0.5f, 1.0f, state.head) * (1.0f - state.alert);
        return std::clamp(std::max({rests, blink(11, 4.7f), blink(12, 13.0f)}), 0.0f, 1.0f);
    }

    glm::vec3 MammalRig::neckAngles(const float down) const {
        const glm::vec3 face = plan.muzzle() - plan.poll;
        const float rest = std::atan2(-face.y, face.z);
        const float share = down / std::max(plan.reach.down, 1e-3f);
        return {-down, -down * plan.reach.top, down * (1.0f + plan.reach.top) - (plan.reach.face - rest) * glm::smoothstep(0.0f, 0.7f, share)};
    }

    float MammalRig::trunkLifted(const float eats, const float drinks, const float time, const float luck) {
        return eats * glm::smoothstep(0.25f + 0.35f * drinks, 0.65f + 0.30f * drinks, 0.5f + 0.5f * wave(0.12f * time + luck));
    }

    GaitPlan MammalRig::gaitAt(const MammalPlan &plan, const float speed) {
        const std::vector<GaitPlan> &gaits = plan.gaits;
        size_t i = 0;
        while (i + 2 < gaits.size() && gaits[i + 1].speed < speed) ++i;
        const GaitPlan &a = gaits[i], &b = gaits[std::min(i + 1, gaits.size() - 1)];
        const float u = std::clamp((speed - a.speed) / std::max(b.speed - a.speed, 1e-3f), 0.0f, 1.0f);

        // the order of the feet changes in a short time; into a gallop early, a fast trot would be a row of leaps
        const bool gallops = b.bounces < 2.0f && a.bounces >= 2.0f;
        const float turned = gallops ? glm::smoothstep(0.05f, 0.4f, u) : glm::smoothstep(0.3f, 0.7f, u);
        GaitPlan out = a;
        out.speed = speed;
        out.stride = glm::mix(a.stride, b.stride, u);

        // no farther than the legs reach. At a run they swing wide until each foot has a fifth of the cycle, so that the ground carries
        // the body for most of the time; whole feet cannot follow so far
        const float shoulder = plan.fore.joints[1].at.y, running = glm::smoothstep(0.3f, 0.8f, speed / gaits.back().speed);
        const float reach = glm::mix(1.12f, 0.92f, running) * shoulder / out.stride, wide = glm::mix(1.12f, plan.hind.flat ? 1.05f : 1.35f, running) * shoulder / out.stride;
        out.duty = std::min(glm::mix(a.duty, b.duty, u), std::max(reach, std::min(wide, 0.20f)));
        out.lift = glm::mix(a.lift, b.lift, u);
        for (size_t k = 0; k < out.starts.size(); ++k) {
            const float way = b.starts[k] - a.starts[k];
            out.starts[k] = a.starts[k] + turned * (way - std::round(way));
        }

        // of a gallop: the second foot of a pair comes down when the first one is about to leave, not beside it
        for (const size_t k: {0, 2}) {
            const float apart = out.starts[k + 1] - out.starts[k], middle = 0.5f * (out.starts[k] + out.starts[k + 1]);
            if (std::abs(apart) > 0.25f) continue;
            const float wider = std::copysign(std::max(std::abs(apart), 0.85f * out.duty), apart);
            out.starts[k] = middle - 0.5f * wider;
            out.starts[k + 1] = middle + 0.5f * wider;
        }
        out.bounce = turned < 0.5f ? glm::mix(a.bounce, 0.0f, turned * 2.0f) : glm::mix(0.0f, b.bounce, turned * 2.0f - 1.0f);
        out.bounces = turned < 0.5f ? a.bounces : b.bounces;
        out.highest = turned < 0.5f ? a.highest : b.highest;
        out.bend = glm::mix(a.bend, b.bend, u);
        out.rock = glm::mix(a.rock, b.rock, u);
        out.rise = glm::mix(a.rise, b.rise, u);
        out.behind = glm::mix(a.behind, b.behind, u);
        out.sway = glm::mix(a.sway, b.sway, u);
        return out;
    }

    glm::vec2 MammalRig::landing(const MammalPlan &plan, const GaitPlan &gait, const size_t leg) {
        const glm::vec3 toe = (leg >= 2 ? plan.hind : plan.fore).joints.back().at;
        return {(leg & 1) != 0 ? -toe.x : toe.x, toe.z + 0.5f * gait.stride * gait.duty - (leg >= 2 ? gait.behind : 0.0f)};
    }

    float MammalRig::movingAt(const float speed) { return glm::smoothstep(0.02f, 0.35f, speed); }

    std::array<glm::vec2, 4> MammalRig::footing(const State &state) const {
        const GaitPlan gait = gaitAt(plan, state.speed);
        std::array<glm::vec2, 4> feet = {};
        for (size_t leg = 0; leg < feet.size(); ++leg) {
            const float aside = (leg >= 2 ? plan.hind : plan.fore).joints.back().at.x;
            feet[leg] = {(leg & 1) != 0 ? -aside : aside, footAt(gait, movingAt(state.speed), state.phase, leg).at.x};
        }
        return feet;
    }

    std::array<MammalRig::Capsule, MammalRig::CAPSULES> MammalRig::outline(const Pose &pose) const {
        std::array<Capsule, CAPSULES> out = {};
        size_t next = 0;
        const auto add = [&](const Bone bone, const glm::vec3 &from, const glm::vec3 &to, const float radius) {
            const Move &move = pose[static_cast<size_t>(bone)];
            out[next++] = {move(from), move(to), radius};
        };

        // as thick as the flesh around the middle of the piece
        const auto thickAt = [&](const glm::vec3 &from, const glm::vec3 &to) {
            const glm::vec3 middle = 0.5f * (from + to);
            const auto node = std::ranges::min_element(plan.spine, {}, [&](const Flesh::Node &n) { return glm::distance(n.at, middle); });
            return 0.5f * (node->wide + node->high);
        };
        const glm::vec3 rump = plan.spine.front().at, muzzle = plan.muzzle();
        add(Bone::PELVIS, rump, plan.loin, thickAt(rump, plan.loin));
        add(Bone::LOIN, plan.loin, plan.chest, thickAt(plan.loin, plan.chest));
        add(Bone::NECK, plan.neck, plan.neckTop, thickAt(plan.neck, plan.neckTop));
        add(Bone::NECK_TOP, plan.neckTop, plan.poll, thickAt(plan.neckTop, plan.poll));
        add(Bone::HEAD, plan.poll, muzzle, 1.3f * plan.head.back().high);
        for (const bool hind: {false, true}) {
            const std::vector<LegPlan::Joint> &joints = (hind ? plan.hind : plan.fore).joints;
            for (const bool right: {false, true}) {
                // in front without the shoulder blade
                const size_t first = hind ? 0 : 1;
                for (size_t i = 0; i < 3; ++i) {
                    glm::vec3 from = joints[first + i].at, to = joints[i == 2 ? joints.size() - 1 : first + i + 1].at;
                    if (right) {
                        from.x = -from.x;
                        to.x = -to.x;
                    }
                    const LegPlan::Joint &joint = joints[first + i + (i == 0 ? 0 : 1)];
                    const auto bone = static_cast<Bone>(static_cast<size_t>(hind ? Bone::FEMUR : Bone::SCAPULA) + first + i);
                    add(boneOf(bone, right), from, to, 0.5f * (joint.wide + joint.high));
                }
            }
        }
        return out;
    }

    MammalRig::Foot MammalRig::footAt(const GaitPlan &gait, const float moving, const float phase, const size_t leg) const {
        const bool hind = leg >= 2;
        const LegPlan &legs = hind ? plan.hind : plan.fore;
        const float cycle = phase - gait.starts[leg], at = cycle - std::floor(cycle);
        const float reach = gait.stride * gait.duty;
        Foot foot = {.at = flatten(legs.joints.back().at), .tilt = 0, .fold = 0};

        foot.at.x -= hind ? moving * gait.behind : 0.0f;

        // rad: a pillar rolls less, of a whole foot the heel comes up before the toes
        const float push = plan.toes == 0 ? 0.25f : legs.flat ? 0.95f : 0.55f;
        if (at < gait.duty) {
            // on the ground: it stays where it is while the body moves on
            const float u = at / gait.duty;
            foot.at.x += moving * reach * (0.5f - u);
            foot.tilt = -push * moving * glm::smoothstep(legs.flat ? 0.5f : 0.62f, 1.0f, u);
            foot.at.y -= 0.22f * legs.sole.y * std::sin(foot.tilt);
            return foot;
        }
        const float u = (at - gait.duty) / (1.0f - gait.duty);

        // leaves and meets the ground with the speed of the ground
        const float steep = -std::min((1.0f - gait.duty) / gait.duty, 1.1f);
        const float u2 = u * u, u3 = u2 * u;
        const float way = -0.5f * (2 * u3 - 3 * u2 + 1) + steep * (u3 - 2 * u2 + u) + 0.5f * (3 * u2 - 2 * u3) + steep * (u3 - u2);
        const float up = std::sin(0.5f * TWO_PI * std::pow(u, 0.8f));
        foot.at.x += moving * reach * way;
        foot.at.y += moving * gait.lift * up;
        foot.fold = moving * std::sin(0.5f * TWO_PI * std::pow(u, 0.7f));
        const float back = -push - (legs.flat ? 0.2f : 1.0f) * push * std::sin(0.5f * TWO_PI * std::min(u / 0.6f, 1.0f));
        foot.tilt = moving * (glm::mix(back, 0.18f, glm::smoothstep(0.35f, 0.8f, u)) - 0.18f * glm::smoothstep(0.85f, 1.0f, u));
        foot.at.y += 0.22f * legs.sole.y * std::abs(std::sin(foot.tilt));
        return foot;
    }

    MammalRig::Limb MammalRig::limbOf(const LegPlan &legs, const bool hind) {
        const auto count = static_cast<int32_t>(legs.joints.size());
        Limb limb = {.plan = &legs, .count = count, .first = hind ? 0 : 1, .solved = count - (legs.flat ? 3 : 2)};
        for (int32_t i = 0; i < count; ++i) limb.rest[i] = flatten(legs.joints[i].at);
        for (int32_t i = 0; i + 1 < count; ++i) {
            limb.leans[i] = leanOf(limb.rest[i + 1] - limb.rest[i]);
            limb.lengths[i] = glm::distance(limb.rest[i], limb.rest[i + 1]);
        }
        std::array<float, 4> bent = {};
        const float closed = std::abs(limb.leans[limb.first + 1] - limb.leans[limb.first]);
        limb.longest = glm::length(reached(limb, hind, -0.45f * closed, 0.0f, bent));
        return limb;
    }

    glm::vec2 MammalRig::reached(const Limb &limb, const bool hind, const float bend, const float fold, std::array<float, 4> &bent) {
        // for a bend of the joint below the first one: in front the elbow, behind the stifle
        glm::vec2 tip = {};
        float lean = limb.leans[limb.first];
        for (int32_t i = 0; i < limb.solved - limb.first; ++i) {
            if (i > 0) lean += limb.leans[limb.first + i] - limb.leans[limb.first + i - 1];
            if (i == 1) lean += hind ? -bend : bend;
            if (i == 2) lean += hind ? 0.95f * bend : -fold;
            bent[i] = lean;
            tip += limb.lengths[limb.first + i] * along(lean);
        }
        return tip;
    }

    glm::vec2 MammalRig::heelAt(const Limb &limb, const Foot &foot, const float slope, std::array<float, 5> &turned) {
        const float ground = std::atan(slope);
        glm::vec2 end = foot.at + glm::vec2(0.0f, slope * foot.at.x + foot.floor);
        for (int32_t i = limb.count - 2; i >= limb.solved; --i) {
            // the toes stay flatter than the foot above them
            turned[i] = (limb.plan->flat && i == limb.count - 2 ? 0.35f : 1.0f) * foot.tilt + ground;
            end -= limb.lengths[i] * along(limb.leans[i] + turned[i]);
        }
        return end;
    }

    MammalRig::Move MammalRig::bladeOf(const Move &chest, const Foot &foot, const bool right) const {
        const Limb &limb = limbs[0];
        const glm::vec3 at = plan.fore.joints.front().at * glm::vec3(right ? -1.0f : 1.0f, 1.0f, 1.0f);
        const float swing = (foot.at.x - limb.rest[limb.count - 1].x) / std::max(limb.rest[1].y, 0.1f);
        return chest * Move::about(at, pitched(0.7f * std::clamp(swing, -0.8f, 0.8f)));
    }

    float MammalRig::lacking(const size_t leg, const Move &body, const Foot &foot, const float slope) const {
        const bool hind = leg >= 2;
        const Limb &limb = limbs[hind ? 1 : 0];
        std::array<float, 5> turned = {};
        const glm::vec2 heel = heelAt(limb, foot, slope, turned), hip = flatten((hind ? body : bladeOf(body, foot, false))(limb.plan->joints[limb.first].at));

        // so much lower the hip has to be
        const float aside = heel.x - hip.x, below = std::sqrt(std::max(limb.longest * limb.longest - aside * aside, 0.0f));
        return std::max(hip.y - heel.y - below, 0.0f);
    }

    void MammalRig::bendLeg(const size_t leg, const Move &body, const Foot &foot, const float slope, Pose &pose, Strain *strain) const {
        const bool hind = leg >= 2, right = (leg & 1) != 0;
        const Limb &limb = limbs[hind ? 1 : 0];
        const LegPlan &legs = *limb.plan;
        const auto &[ignored, rest, leans, lengths, count, first, solved, longest] = limb;
        const auto jointOf = [&](const int32_t i) { return legs.joints[i].at * glm::vec3(right ? -1.0f : 1.0f, 1.0f, 1.0f); };
        const auto boneAt = [&](const int32_t i) { return static_cast<size_t>(boneOf(static_cast<Bone>(static_cast<int32_t>(hind ? Bone::FEMUR : Bone::SCAPULA) + i), right)); };
        const Move top = hind ? body : bladeOf(body, foot, right);
        if (!hind) pose[boneAt(0)] = top;
        std::array<float, 5> turned = {};
        glm::vec2 end = heelAt(limb, foot, slope, turned);
        const glm::vec3 hipAt = top(jointOf(first));
        const glm::vec2 hip = flatten(hipAt);

        // the heel never comes near the hip; the foot stays above the ground
        const float lifted = std::max(foot.at.y - rest[count - 1].y, 0.0f);
        end.y = std::max(std::min(end.y, hip.y - 0.50f * (rest[first].y - rest[solved].y)), end.y - lifted);
        const float want = glm::distance(hip, end);
        const int32_t bones = solved - first;
        const float fold = legs.fold * foot.fold;

        std::array<float, 4> bent = {};
        const float closed = std::abs(leans[first + 1] - leans[first]);
        float low = -0.75f * closed, high = (legs.flat ? 2.85f : 2.35f) - closed;
        const auto beyond = [&](const float at) { return glm::length(reached(limb, hind, at, fold, bent)) - want; };

        // it gets shorter all the way: the zero of the chord, and half the weight for an end that stays
        float over = beyond(low), under = beyond(high), bend = over <= 0.0f ? low : high;
        int32_t stays = 0;
        for (int32_t i = 0; i < 9 && over > 0.0f && under < 0.0f; ++i) {
            bend = (low * under - high * over) / (under - over);
            const float now = beyond(bend);
            const bool longer = now > 0.0f;
            (longer ? low : high) = bend;
            (longer ? over : under) = std::abs(now) < 1e-4f * want ? 0.0f : now;
            if (stays == (longer ? 1 : -1)) (longer ? under : over) *= 0.5f;
            stays = longer ? 1 : -1;
        }
        const glm::vec2 tip = reached(limb, hind, bend, fold, bent);
        const float aim = leanOf(end - hip) - leanOf(tip);
        glm::vec2 at = hip;
        for (int32_t i = 0; i < bones; ++i) {
            const int32_t k = first + i;
            const float turn = wrapped(bent[i] + aim - leans[k]);
            const glm::vec3 joint = jointOf(k);
            pose[boneAt(k)] = {pitched(turn), glm::vec3(joint.x, at.y, at.x) - pitched(turn) * joint};
            at += lengths[k] * along(leans[k] + turn);
        }
        if (strain != nullptr) {
            strain->missed = std::max(strain->missed, glm::distance(at, end));
            if (hind) strain->shank = std::max(strain->shank, -(leans[first + 1] + wrapped(bent[1] + aim - leans[first + 1])));
            strain->lowest = std::min(strain->lowest, hip.y + lengths[first] * along(leans[first] + wrapped(bent[0] + aim - leans[first])).y - legs.joints[first + 1].high);
            const size_t k = hind ? 2 : 0;
            strain->least[k] = std::min(strain->least[k], bend);
            strain->most[k] = std::max(strain->most[k], bend);
            strain->least[k + 1] = std::min(strain->least[k + 1], hind ? 0.95f * bend : fold);
            strain->most[k + 1] = std::max(strain->most[k + 1], hind ? 0.95f * bend : fold);
        }
        for (int32_t i = solved; i + 1 < count; ++i) {
            const glm::vec3 joint = jointOf(i);
            pose[boneAt(i)] = {pitched(turned[i]), glm::vec3(joint.x, at.y, at.x) - pitched(turned[i]) * joint};
            at += lengths[i] * along(leans[i] + turned[i]);
        }
    }

    void MammalRig::bendNeck(const State &state, const float moving, const float running, Pose &pose) const {
        const ReachPlan &reach = plan.reach;
        const float eats = glm::smoothstep(0.25f, 1.0f, state.head) * (1.0f - running), calm = glm::smoothstep(0.0f, 0.25f, state.head) * (1.0f - eats);
        const Move &chest = pose[static_cast<size_t>(Bone::CHEST)];

        // the lips on the ground, as it lies there
        float down = eats > 0.0f && reach.browse <= 0.0f && plan.trunk.empty() ? neckDown(chest, plan.head.back().high + state.turf, state.slope) : 0.0f;

        // the lips just under the water, wherever that is
        if (state.drinks > 0.0f && plan.trunk.empty()) down = glm::mix(down, neckDown(chest, state.water + 0.4f * plan.head.back().high), state.drinks);

        // a trunk brings something to the mouth now and then; it hangs in the water for longer, and the head goes down with it
        const float wet = state.water - 0.06f;
        const float lifts = plan.trunk.empty() ? 0.0f : trunkLifted(eats, state.drinks, state.time, state.luck);
        if (state.drinks > 0.0f && !plan.trunk.empty()) {
            const float lacks = std::clamp(chest(plan.trunk.back()).y - wet, 0.0f, 0.3f * plan.pelvis.y);
            down = (1.0f - lifts) * state.drinks * neckDown(chest, chest(plan.muzzle()).y - lacks);
        }
        glm::vec3 angles = eats * neckAngles(down);
        const float up = reach.alert * (1.0f - calm - eats) * (1.0f - running) - reach.walking * calm - reach.running * running + reach.browse * eats;
        angles += glm::vec3(0.8f * up, 0.2f * up, -0.85f * up);

        // it nods with the steps, and tears at the grass
        const float nod = 0.035f * moving * (1.0f - running) * wave(2.0f * state.phase + 0.1f) + 0.012f * wave(0.21f * state.time + state.luck);
        const float chews = eats * (1.0f - state.drinks) * 0.05f * wave(0.9f * state.time + 3.0f * state.luck) * std::max(wave(0.13f * state.time + state.luck), 0.0f);
        angles += glm::vec3(nod, 0.5f * nod, chews - 0.6f * nod);
        const float look = state.look * (1.0f - 0.7f * running);
        const auto on = [&](const Bone parent, const Bone bone, const glm::vec3 &pivot, const glm::mat3 &turn) {
            pose[static_cast<size_t>(bone)] = pose[static_cast<size_t>(parent)] * Move::about(pivot, turn);
        };
        on(Bone::CHEST, Bone::NECK, plan.neck, yawed(0.35f * look) * pitched(angles.x));

        // now and then it shakes its head
        const float calmly = 1.0f - glm::smoothstep(0.0f, 0.3f, running), shaken = fidget(state.time, state.luck, 3, 32.0f, 0.9f);
        const float shake = 0.24f * plan.fidgets.shake * calmly * std::sin(0.5f * TWO_PI * shaken) * wave(4.5f * shaken);
        on(Bone::NECK, Bone::NECK_TOP, plan.neckTop, yawed(0.35f * look) * pitched(angles.y) * rolled(0.35f * shake));
        on(Bone::NECK_TOP, Bone::HEAD, plan.poll, yawed(0.3f * look) * pitched(angles.z) * rolled(shake));

        // each ear turns for itself, back at a run, toward whoever it has noticed
        for (const float side: {1.0f, -1.0f}) {
            const glm::vec3 root = plan.ear.root * glm::vec3(side, 1.0f, 1.0f);
            const float slow = 0.30f * wave(0.11f * state.time + state.luck + 0.2f * side);
            if (!plan.trunk.empty()) {
                // it fans itself with both of them when it is warm
                const float fans = fidget(state.time, state.luck, 4, 9.0f, 4.5f);
                const float open = 0.06f + 0.5f * std::abs(slow) + 0.40f * state.flies * calmly * std::sin(0.5f * TWO_PI * fans) * (0.5f - 0.5f * std::cos(TWO_PI * 4.0f * fans));
                on(Bone::HEAD, side > 0.0f ? Bone::EAR_LEFT : Bone::EAR_RIGHT, root, yawed(-side * open));
                continue;
            }

            // a flick is over in a quarter of a second: more often when there are flies
            const int32_t own = side > 0.0f ? 0 : 1;
            const float often = fidget(state.time, state.luck, 5 + own, 2.7f, 0.26f), seldom = fidget(state.time, state.luck, 7 + own, 6.5f, 0.24f);
            const auto flick = [](const float x) { return std::sin(0.5f * TWO_PI * x) * wave(1.5f * x); };
            const float turn = glm::mix(slow, -0.35f, state.alert) + 0.60f * plan.fidgets.ears * calmly * (flick(seldom) + state.flies * flick(often)) + 0.5f * shake;
            on(Bone::HEAD, side > 0.0f ? Bone::EAR_LEFT : Bone::EAR_RIGHT, root, yawed(side * (turn - 0.6f * running)) * pitched(0.5f * running - 0.12f * state.alert * calmly));
        }
        if (plan.trunk.empty()) {
            for (size_t i = static_cast<size_t>(Bone::TRUNK); i <= static_cast<size_t>(Bone::TRUNK_TIP); ++i) pose[i] = pose[static_cast<size_t>(Bone::HEAD)];
            return;
        }

        // it hangs and swings; eating it picks something up
        const auto hang = [&](const float rolls) {
            Bone last = Bone::HEAD;
            for (int32_t i = 0; i < 4; ++i) {
                const auto bone = static_cast<Bone>(static_cast<int32_t>(Bone::TRUNK) + i);
                constexpr std::array<float, 4> CURL = {0.48f, -0.25f, -1.17f, -1.72f}, AWAY = {0.0f, -0.25f, -0.9f, -1.1f};
                const float later = 0.13f * static_cast<float>(i);
                const float swings = 0.07f * wave(0.16f * state.time + state.luck - later) + 0.06f * moving * wave(state.phase - later);
                on(last, bone, plan.trunk[i], rolled(0.06f * wave(0.11f * state.time + 2.0f * state.luck - later)) * pitched(swings + lifts * CURL[i] + rolls * AWAY[i]));
                last = bone;
            }
            // the lowest joint above the slope or the water, as far as it may go
            float above = 1e9f;
            for (size_t i = 1; i < plan.trunk.size(); ++i) {
                const glm::vec3 joint = pose[static_cast<size_t>(Bone::TRUNK) + std::min<size_t>(i - 1, 3)](plan.trunk[i]);
                above = std::min(above, joint.y - glm::mix(state.slope * joint.z + 0.05f * plan.pelvis.y, wet, state.drinks));
            }
            return above;
        };

        // rolled up as far as the ground asks for
        float least = 0.0f, most = 1.0f;
        if (hang(0.0f) > 0.0f) return;
        for (int32_t i = 0; i < 10; ++i) {
            const float middle = 0.5f * (least + most);
            (hang(middle) > 0.0f ? most : least) = middle;
        }
        hang(most);
    }

    MammalRig::Pose MammalRig::pose(const State &state, Strain *strain) const {
        const GaitPlan gait = gaitAt(plan, state.speed);
        const float fastest = plan.gaits.back().speed;
        const float moving = movingAt(state.speed), running = glm::smoothstep(0.35f, 0.9f, state.speed / fastest);
        Pose pose;

        std::array<Foot, 4> feet;
        for (size_t leg = 0; leg < 4; ++leg) {
            feet[leg] = footAt(gait, moving, state.phase, leg);
            feet[leg].floor = state.floors[leg];
        }

        // legs that reach far apart carry the body lower
        const float height = plan.hind.joints.front().at.y, apart = 0.42f * moving * gait.stride * gait.duty;
        const float sinks = std::min(height - std::sqrt(std::max(height * height - apart * apart, 0.25f * height * height)), ((plan.hind.flat ? 0.01f : 0.03f) + 0.05f * running) * height);
        const float bobs = moving * gait.bounce * std::cos(TWO_PI * (gait.bounces * state.phase - gait.highest));
        const float eats = glm::smoothstep(0.25f, 1.0f, state.head) * (1.0f - running);

        // where the neck alone does not reach: deeper into a hollow, less on a hump
        const float kneels = eats > 0.0f ? grazingAt((1.0f - state.drinks) * state.slope).kneels : 0.0f;
        const float length = plan.neck.z - plan.pelvis.z, kneeling = kneels > 0.0f ? std::max(kneels - (1.0f - state.drinks) * state.turf, 0.0f) : 0.0f;
        const float rock = moving * gait.rock * wave(state.phase - gait.starts[2] + 0.1f) - std::asin(std::min(0.75f * kneeling * eats / length, 0.5f));
        // the back closes when the hind feet come forward
        const float bend = moving * gait.bend * std::cos(TWO_PI * (state.phase - 0.5f * (gait.starts[2] + gait.starts[3]) - 0.04f));
        const float tucked = std::max(0.6f * bend, 0.0f) * (plan.loin.z - plan.hind.joints.front().at.z);

        const float breath = 0.003f * height * (1.0f + 2.0f * state.effort) * wave(state.breath);
        const glm::vec3 centre = plan.loin;
        // over the hind foot that stands
        const float sway = moving * gait.sway * wave(state.phase - gait.starts[2] - 0.5f * gait.duty + 0.25f);
        const Move rise = {glm::mat3(1.0f), glm::vec3(sway, bobs - sinks + tucked + moving * gait.rise + state.slope * centre.z + breath - 0.3f * kneeling * eats, 0.0f)};
        Move body = rise * Move::about(centre, pitched(0.75f * std::atan(state.slope) + rock));
        const Move hips = Move::about(plan.loin, pitched(0.6f * bend)), ribs = Move::about(plan.chest, pitched(-0.45f * bend));

        // it sinks at the end whose legs are too short for their feet
        const float before = std::max(lacking(0, body * ribs, feet[0], state.slope), lacking(1, body * ribs, feet[1], state.slope));
        const float behind = std::max(lacking(2, body * hips, feet[2], state.slope), lacking(3, body * hips, feet[3], state.slope));
        const float steep = std::min(std::abs(state.slope) / 0.2f, 1.0f), most = (0.16f + 0.10f * std::max(steep, running)) * height;
        const float ahead = std::min(before, most), astern = std::min(behind, most);

        // on a slope as a whole: it would tip over
        const float down = glm::mix(0.5f * (ahead + astern), std::max(ahead, astern), steep);
        body = Move{glm::mat3(1.0f), glm::vec3(0.0f, -down, 0.0f)} * body * Move::about(centre, pitched((1.0f - steep) * std::atan((astern - ahead) / length)));
        const Move pelvis = body * hips, chest = body * ribs;
        pose[static_cast<size_t>(Bone::LOIN)] = body;
        pose[static_cast<size_t>(Bone::PELVIS)] = pelvis;
        pose[static_cast<size_t>(Bone::CHEST)] = chest;
        bendNeck(state, moving, running, pose);

        const float swish = 0.25f * wave(0.33f * state.time + state.luck) * std::max(wave(0.07f * state.time + 0.4f * state.luck), 0.0f);

        // a blow at the flies: over to one side, a little back to the other, and the tip comes after
        const auto swat = [&](const float later) {
            const float x = fidget(state.time - later, state.luck, 9, 4.3f, 0.8f), way = wave(state.luck + 0.37f * std::floor((state.time - later) / 4.3f)) > 0.0f ? 1.0f : -1.0f;
            return way * plan.fidgets.tail * state.flies * (1.0f - running) * std::sin(0.5f * TWO_PI * x) * wave(x + 0.04f);
        };
        const float flagged = std::max(plan.reach.tail * running, plan.fidgets.flag * state.alert);
        const glm::vec3 root = plan.tail.front().at, middle = plan.tail[plan.tail.size() / 2].at;
        const Move tail = pelvis * Move::about(root, yawed(swish + 0.4f * swat(0.0f)) * rolled(swish + 0.9f * swat(0.0f)) * pitched(-flagged + 0.05f * moving * wave(state.phase)));
        pose[static_cast<size_t>(Bone::TAIL)] = tail;
        pose[static_cast<size_t>(Bone::TAIL_TIP)] = tail * Move::about(middle, rolled(1.4f * swish + 0.9f * swat(0.09f)) * pitched(-0.3f * flagged));
        for (size_t leg = 0; leg < 4; ++leg) bendLeg(leg, leg >= 2 ? pelvis : chest, feet[leg], state.slope, pose, strain);
        return pose;
    }
} // namespace merutilm::biome
