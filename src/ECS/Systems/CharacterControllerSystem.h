#pragma once
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include "Core/Input.h"
#include "Physics/PhysicsWorld.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/CharacterControllerComponent.h"
namespace Binax
{
    class CharacterControllerSystem
    {
    public:
        static constexpr float kMaxDelta = 0.05f;
        static void Update(entt::registry &registry, float delta)
        {
            if (!PhysicsWorld::Get().IsSimulating())
                return;
            const float dt = std::min(delta, kMaxDelta);
            if (dt <= 1e-6f)
                return;
            auto view = registry.view<Transform, CharacterControllerComponent>();
            for (const entt::entity e : view)
            {
                if (registry.any_of<EntityFlags>(e) &&
                    !registry.get<EntityFlags>(e).Enabled)
                    continue;
                auto &tr = view.get<Transform>(e);
                auto &cc = view.get<CharacterControllerComponent>(e);
                if (!cc.Enabled)
                    continue;
                Step(registry, e, tr, cc, dt);
            }
        }

    private:
        static glm::vec3 Up() { return glm::vec3(0.0f, 1.0f, 0.0f); }
        static float ClampRadius(float r) { return std::max(r, 0.02f); }
        static float ClampHalf(float h) { return std::max(h, 0.0f); }
        static bool SlopeWalkable(const CharacterControllerComponent &cc,
                                  const glm::vec3 &normal)
        {
            const float c = glm::clamp(glm::dot(normal, Up()), -1.0f, 1.0f);
            return glm::degrees(std::acos(c)) <= cc.MaxSlopeAngle + 0.01f;
        }
        static bool Sweep(entt::registry &reg, entt::entity self,
                          const glm::vec3 &center, float radius, float halfHeight,
                          const glm::vec3 &dir, float distance, float skin,
                          bool vertical, PhysicsRayHit &outHit, float &outTravel)
        {
            const float len = glm::length(dir);
            if (len < 1e-6f || distance <= 1e-7f)
                return false;
            const glm::vec3 d = dir / len;
            const float reach = distance + skin + radius;
            glm::vec3 perp = glm::cross(d, Up());
            if (glm::dot(perp, perp) < 1e-6f)
                perp = glm::cross(d, glm::vec3(1.0f, 0.0f, 0.0f));
            perp = glm::normalize(perp);
            const float lateral = radius * 0.7f;
            const float surfaceSide =
                std::sqrt(std::max(radius * radius - lateral * lateral, 1e-8f));
            float heights[3];
            int heightCount = 0;
            if (vertical)
            {
                heights[0] = (d.y >= 0.0f) ? halfHeight : -halfHeight;
                heightCount = 1;
            }
            else
            {
                heights[0] = -halfHeight;
                heights[1] = 0.0f;
                heights[2] = halfHeight;
                heightCount = 3;
            }
            bool found = false;
            float bestTravel = reach;
            PhysicsRayHit best{};
            for (int h = 0; h < heightCount; ++h)
            {
                for (int l = 0; l < 3; ++l)
                {
                    const glm::vec3 side =
                        (l == 0)   ? glm::vec3(0.0f)
                        : (l == 1) ? perp * lateral
                                   : -perp * lateral;
                    const float surface = (l == 0) ? radius : surfaceSide;
                    const glm::vec3 origin =
                        center + Up() * heights[h] + side;
                    PhysicsRayHit hit;
                    if (!PhysicsWorld::Get().Raycast(origin, d, reach, hit, self))
                        continue;
                    const float travel = hit.Distance - surface;
                    if (travel < bestTravel)
                    {
                        bestTravel = travel;
                        best = hit;
                        found = true;
                    }
                }
            }
            if (!found)
                return false;
            outHit = best;
            outTravel = std::max(bestTravel - skin, 0.0f);
            return true;
        }
        static bool ProbeGround(entt::registry &reg, entt::entity self,
                                const glm::vec3 &center, CharacterControllerComponent &cc)
        {
            const float radius = ClampRadius(cc.Radius);
            const float half = ClampHalf(cc.HalfHeight);
            const float skin = std::max(cc.SkinWidth, 0.002f);
            const glm::vec3 bottom = center - Up() * half;
            const float reach = radius + cc.GroundSnap + skin;
            const float offs = radius * 0.6f;
            const glm::vec3 probes[5] = {
                glm::vec3(0.0f),
                glm::vec3(offs, 0.0f, 0.0f),
                glm::vec3(-offs, 0.0f, 0.0f),
                glm::vec3(0.0f, 0.0f, offs),
                glm::vec3(0.0f, 0.0f, -offs)};
            bool found = false;
            float bestGap = reach;
            PhysicsRayHit best{};
            for (const glm::vec3 &p : probes)
            {
                PhysicsRayHit hit;
                if (!PhysicsWorld::Get().Raycast(bottom + p, -Up(), reach, hit, self))
                    continue;
                if (!SlopeWalkable(cc, hit.Normal))
                    continue;
                const float gap = hit.Distance - radius;
                if (gap < bestGap)
                {
                    bestGap = gap;
                    best = hit;
                    found = true;
                }
            }
            if (!found)
            {
                cc.Grounded = false;
                cc.GroundEntity = entt::null;
                cc.GroundNormal = Up();
                cc.GroundDistance = cc.GroundSnap;
                return false;
            }
            cc.GroundNormal = best.Normal;
            cc.GroundEntity = best.Entity;
            cc.GroundDistance = std::max(bestGap, 0.0f);
            cc.Grounded = bestGap <= cc.GroundSnap + skin;
            return cc.Grounded;
        }
        static void MoveVertical(entt::registry &reg, entt::entity self,
                                 glm::vec3 &center, CharacterControllerComponent &cc, float dy)
        {
            if (std::abs(dy) <= 1e-7f)
                return;
            const float radius = ClampRadius(cc.Radius);
            const float half = ClampHalf(cc.HalfHeight);
            const float skin = std::max(cc.SkinWidth, 0.002f);
            PhysicsRayHit hit;
            float travel = 0.0f;
            const glm::vec3 dir = (dy >= 0.0f) ? Up() : -Up();
            if (Sweep(reg, self, center, radius, half, dir,
                      std::abs(dy), skin, true, hit, travel))
            {
                center += dir * travel;
                if (dy < 0.0f)
                {
                    cc.Grounded = SlopeWalkable(cc, hit.Normal);
                    cc.GroundNormal = hit.Normal;
                    cc.GroundEntity = hit.Entity;
                    cc.GroundDistance = 0.0f;
                }
                cc.Velocity.y = 0.0f;
            }
            else
            {
                center += dir * std::abs(dy);
            }
        }
        static bool MoveHorizontal(entt::registry &reg, entt::entity self,
                                   glm::vec3 &center, CharacterControllerComponent &cc,
                                   const glm::vec3 &delta)
        {
            const float radius = ClampRadius(cc.Radius);
            const float half = ClampHalf(cc.HalfHeight);
            const float skin = std::max(cc.SkinWidth, 0.002f);
            const float intended = glm::length(delta);
            if (intended <= 1e-7f)
                return true;
            glm::vec3 remaining = delta;
            glm::vec3 pos = center;
            float moved = 0.0f;
            bool blocked = false;
            for (int iter = 0; iter < 3; ++iter)
            {
                const float dist = glm::length(remaining);
                if (dist <= 1e-6f)
                    break;
                const glm::vec3 dir = remaining / dist;
                PhysicsRayHit hit;
                float travel = 0.0f;
                if (!Sweep(reg, self, pos, radius, half, dir, dist, skin,
                           false, hit, travel))
                {
                    pos += remaining;
                    moved += dist;
                    remaining = glm::vec3(0.0f);
                    break;
                }
                const float step = std::min(travel, dist);
                pos += dir * step;
                moved += step;
                blocked = true;
                glm::vec3 rest = remaining - dir * step;
                glm::vec3 n = hit.Normal;
                const float nl = glm::length(n);
                n = (nl > 1e-6f) ? (n / nl) : -dir;
                rest -= n * glm::dot(rest, n);
                const float into = glm::dot(cc.Velocity, n);
                if (into < 0.0f)
                    cc.Velocity -= n * into;
                remaining = rest;
            }
            center = pos;
            return !blocked || moved > intended * 0.5f;
        }
        static bool TryStepUp(entt::registry &reg, entt::entity self,
                              glm::vec3 &center, CharacterControllerComponent &cc,
                              const glm::vec3 &horizontal)
        {
            if (cc.StepOffset <= 1e-4f || !cc.Grounded)
                return false;
            const float radius = ClampRadius(cc.Radius);
            const float half = ClampHalf(cc.HalfHeight);
            const float skin = std::max(cc.SkinWidth, 0.002f);
            const float rise = cc.StepOffset + skin;
            const glm::vec3 start = center;
            glm::vec3 lifted = start;
            PhysicsRayHit upHit;
            float upTravel = 0.0f;
            if (Sweep(reg, self, lifted, radius, half, Up(), rise, skin,
                      true, upHit, upTravel))
            {
                if (upTravel < rise * 0.9f)
                    return false;
                lifted += Up() * upTravel;
            }
            else
            {
                lifted += Up() * rise;
            }
            if (!MoveHorizontal(reg, self, lifted, cc, horizontal))
                return false;
            if (glm::length(glm::vec2(lifted.x - start.x, lifted.z - start.z)) < 1e-4f)
                return false;
            PhysicsRayHit downHit;
            float downTravel = 0.0f;
            if (!Sweep(reg, self, lifted, radius, half, -Up(), rise + skin, skin,
                       true, downHit, downTravel))
                return false;
            if (!SlopeWalkable(cc, downHit.Normal))
                return false;
            const glm::vec3 landed = lifted - Up() * downTravel;
            if (landed.y <= start.y + 1e-4f)
                return false;
            center = landed;
            cc.Grounded = true;
            cc.GroundNormal = downHit.Normal;
            cc.GroundEntity = downHit.Entity;
            cc.GroundDistance = 0.0f;
            cc.Velocity.y = 0.0f;
            return true;
        }
        static void ReadBuiltInInput(const Transform &tr,
                                     CharacterControllerComponent &cc)
        {
            const glm::quat rot = tr.Rotation;
            glm::vec3 fwd = rot * glm::vec3(0.0f, 0.0f, -1.0f);
            glm::vec3 right = rot * glm::vec3(1.0f, 0.0f, 0.0f);
            fwd.y = 0.0f;
            right.y = 0.0f;
            const float fl = glm::length(fwd);
            const float rl = glm::length(right);
            fwd = (fl > 1e-5f) ? (fwd / fl) : glm::vec3(0.0f, 0.0f, -1.0f);
            right = (rl > 1e-5f) ? (right / rl) : glm::vec3(1.0f, 0.0f, 0.0f);
            glm::vec3 wish(0.0f);
            if (Input::IsKeyPressed(GLFW_KEY_W))
                wish += fwd;
            if (Input::IsKeyPressed(GLFW_KEY_S))
                wish -= fwd;
            if (Input::IsKeyPressed(GLFW_KEY_D))
                wish += right;
            if (Input::IsKeyPressed(GLFW_KEY_A))
                wish -= right;
            const float wl = glm::length(wish);
            cc.WishDir = (wl > 1e-5f) ? (wish / wl) : glm::vec3(0.0f);
            cc.WishSpeed = (wl > 1e-5f) ? cc.MoveSpeed : 0.0f;
            cc.Sprint = Input::IsKeyPressed(GLFW_KEY_LEFT_SHIFT);
            if (Input::IsKeyJustPressed(GLFW_KEY_SPACE))
                cc.JumpQueued = true;
        }
        static void Step(entt::registry &reg, entt::entity e,
                         Transform &tr, CharacterControllerComponent &cc, float dt)
        {
            const float radius = ClampRadius(cc.Radius);
            const float half = ClampHalf(cc.HalfHeight);
            const float skin = std::max(cc.SkinWidth, 0.002f);
            if (cc.TeleportQueued)
            {
                cc.TeleportQueued = false;
                tr.Position = cc.TeleportTarget - cc.Offset;
                cc.Velocity = glm::vec3(0.0f);
                cc.Grounded = false;
                cc.WasGrounded = false;
                return;
            }
            if (cc.UseBuiltInInput)
                ReadBuiltInInput(tr, cc);
            glm::vec3 center = tr.Position + cc.Offset;
            cc.WasGrounded = cc.Grounded;
            ProbeGround(reg, e, center, cc);
            if (cc.JumpQueued)
            {
                cc.JumpQueued = false;
                if (cc.Grounded)
                {
                    cc.Velocity.y = std::max(cc.JumpSpeed, 0.0f);
                    cc.Grounded = false;
                }
            }
            if (cc.Grounded && cc.Velocity.y <= 0.0f)
            {
                cc.Velocity.y = -1.0f;
                const float target = skin * 0.5f;
                if (cc.GroundDistance > target)
                    MoveVertical(reg, e, center, cc, -(cc.GroundDistance - target));
            }
            else
            {
                cc.Velocity.y += cc.Gravity * dt;
                cc.Velocity.y = std::max(cc.Velocity.y, -55.0f);
            }
            glm::vec3 wish = cc.WishDir;
            const float wl = glm::length(wish);
            wish = (wl > 1e-5f) ? (wish / wl) : glm::vec3(0.0f);
            wish.y = 0.0f;
            const float hl = glm::length(wish);
            wish = (hl > 1e-5f) ? (wish / hl) : glm::vec3(0.0f);
            float speed = std::max(cc.WishSpeed, 0.0f);
            if (cc.Sprint)
                speed *= std::max(cc.SprintMultiplier, 1.0f);
            const glm::vec3 targetVel = wish * speed;
            glm::vec3 horiz(cc.Velocity.x, 0.0f, cc.Velocity.z);
            const float accel = std::max(cc.Acceleration, 0.1f) *
                                (cc.Grounded ? 1.0f : std::clamp(cc.AirControl, 0.0f, 1.0f));
            const glm::vec3 dv = targetVel - horiz;
            const float dvLen = glm::length(dv);
            const float maxDv = accel * dt;
            horiz += (dvLen > maxDv && dvLen > 1e-6f)
                         ? (dv / dvLen) * maxDv
                         : dv;
            cc.Velocity.x = horiz.x;
            cc.Velocity.z = horiz.z;
            MoveVertical(reg, e, center, cc, cc.Velocity.y * dt);
            const glm::vec3 horizontal = horiz * dt;
            const glm::vec3 beforeStep = center;
            if (!MoveHorizontal(reg, e, center, cc, horizontal))
            {
                glm::vec3 retry = beforeStep;
                if (!TryStepUp(reg, e, retry, cc, horizontal))
                    center = beforeStep;
                else
                    center = retry;
            }
            ProbeGround(reg, e, center, cc);
            tr.Position = center - cc.Offset;
        }
    };
}