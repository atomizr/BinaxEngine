#include <Jolt/Jolt.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Body/MotionQuality.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/CollisionGroup.h>
#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include "Physics/RagdollSystem.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/PhysicsConvert.h"
#include "Physics/PhysicsLayers.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/AnimatorComponent.h"
#include "ECS/Components/RagdollComponent.h"
#include "ECS/Systems/TransformSystem.h"
#include "ECS/Systems/AnimationSystem.h"
#include "Renderer/Skeleton.h"
#include "Renderer/AnimationClip.h"
#include "Utils/Log.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace Binax
{
    namespace
    {
        enum class RagdollPhase
        {
            Kinematic,
            BlendingIn,
            Dynamic,
            GettingUp
        };

        enum class JointKind
        {
            Spine,
            Neck,
            Head,
            Shoulder,
            Arm,
            Hip,
            Elbow,
            Knee,
            Hand,
            Foot,
            Generic
        };

        struct RagdollPart
        {
            int Node = -1;
            JPH::BodyID Body;
            glm::mat4 BodyToNode{1.0f};
            glm::mat4 NodeToBody{1.0f};
            glm::vec3 Center{0.0f};
            glm::vec3 Axis{0.0f, 1.0f, 0.0f};
            glm::vec3 Joint{0.0f};
            float Radius = 0.05f;
            float HalfHeight = 0.05f;
            float Volume = 1.0f;
            int ParentPart = -1;
            int Depth = 0;
        };
        struct RagdollPendingImpulse
        {
            int Part = -1;
            glm::vec3 Point{0.0f};
            glm::vec3 Impulse{0.0f};
        };
        struct RagdollInstance
        {
            SkeletonHandle Skeleton = kInvalidSkeleton;
            uint64_t Signature = 0;
            std::vector<RagdollPart> Parts;
            std::vector<int> NodeToPart;
            std::vector<JPH::Ref<JPH::TwoBodyConstraint>> Constraints;
            JPH::Ref<JPH::GroupFilterTable> SelfCollisionFilter;
            std::vector<std::pair<uint32_t, uint32_t>> SoftDisabledPairs;
            float CollisionRefreshTimer = 0.0f;
            std::vector<glm::mat4> GetUpFrom;
            std::vector<glm::mat4> AnimBodyPrev;
            std::vector<glm::mat4> AnimBodyCur;
            std::vector<glm::mat4> CachedPalette;
            std::vector<RagdollPendingImpulse> Pending;
            bool PaletteValid = false;
            float LastDelta = 1.0f / 60.0f;
            RagdollPhase Phase = RagdollPhase::Kinematic;
            float Timer = 0.0f;
            float Weight = 0.0f;
            bool LastActive = false;
        };

        std::unordered_map<entt::entity, RagdollInstance> g_Instances;
        uint32_t g_NextGroupID = 0;

        void HashU32(uint64_t &h, uint32_t v)
        {
            h ^= v;
            h *= 1099511628211ull;
        }

        void HashFloat(uint64_t &h, float v)
        {
            uint32_t bits = 0;
            std::memcpy(&bits, &v, sizeof(bits));
            HashU32(h, bits);
        }

        uint64_t ComputeSignature(const RagdollComponent &rc, SkeletonHandle skel,
                                  const glm::vec3 &scale)
        {
            uint64_t h = 1469598103934665603ull;
            HashU32(h, static_cast<uint32_t>(skel));
            HashFloat(h, rc.RadiusScale);
            HashFloat(h, rc.MinRadius);
            HashFloat(h, rc.TotalMass);
            HashFloat(h, rc.LinearDamping);
            HashFloat(h, rc.AngularDamping);
            HashFloat(h, rc.Friction);
            HashFloat(h, rc.JointLimitScale);
            HashFloat(h, rc.JointFriction);
            HashFloat(h, rc.CapsuleFill);
            HashU32(h, rc.SelfCollision ? 1u : 0u);
            HashU32(h, static_cast<uint32_t>(rc.MaxBodies));
            HashFloat(h, scale.x);
            HashFloat(h, scale.y);
            HashFloat(h, scale.z);
            for (char c : rc.BoneFilter)
                HashU32(h, static_cast<uint32_t>(static_cast<unsigned char>(c)));
            return h;
        }

        bool IsEntityEnabled(entt::registry &reg, entt::entity e)
        {
            return !reg.any_of<EntityFlags>(e) || reg.get<EntityFlags>(e).Enabled;
        }

        std::string LowerStrip(const std::string &in)
        {
            std::string s;
            s.reserve(in.size());
            for (char c : in)
            {
                const unsigned char u = static_cast<unsigned char>(c);
                if (u >= 'A' && u <= 'Z')
                    s.push_back(static_cast<char>(u - 'A' + 'a'));
                else if (u != ':' && u != '_' && u != '.' && u != ' ' && u != '|' && u != '-')
                    s.push_back(static_cast<char>(u));
            }
            return s;
        }

        bool IsExcluded(const std::string &n)
        {
            static const char *kBad[] = {
                "finger", "thumb", "index", "middle", "ring", "pinky", "toe",
                "twist", "roll", "pole", "nub", "eye", "jaw", "hair",
                "cloth", "skirt", "breast", "weapon", "prop", "helper", "dummy",
                "rootnode", "armature", "endeffector", "ikhandle"};
            for (const char *b : kBad)
                if (n.find(b) != std::string::npos)
                    return true;
            if (n.size() >= 2)
            {
                const size_t len = n.size();
                if (n.compare(len - 2, 2, "ik") == 0)
                    return true;
                if (n.compare(len - 3, 3, "end") == 0)
                    return true;
            }
            return false;
        }

        int BonePriority(const std::string &n)
        {
            if (n.find("hips") != std::string::npos ||
                n.find("pelvis") != std::string::npos ||
                n.find("root") != std::string::npos)
                return 0;
            if (n.find("spine") != std::string::npos ||
                n.find("chest") != std::string::npos ||
                n.find("torso") != std::string::npos)
                return 1;
            if (n.find("upleg") != std::string::npos ||
                n.find("upperleg") != std::string::npos ||
                n.find("thigh") != std::string::npos)
                return 2;
            if (n.find("leg") != std::string::npos ||
                n.find("calf") != std::string::npos ||
                n.find("shin") != std::string::npos)
                return 3;
            if (n.find("neck") != std::string::npos)
                return 4;
            if (n.find("head") != std::string::npos)
                return 5;
            if (n.find("forearm") != std::string::npos ||
                n.find("lowerarm") != std::string::npos)
                return 7;
            if (n.find("arm") != std::string::npos)
                return 6;
            if (n.find("foot") != std::string::npos ||
                n.find("ankle") != std::string::npos)
                return 8;
            if (n.find("hand") != std::string::npos ||
                n.find("wrist") != std::string::npos)
                return 9;
            if (n.find("shoulder") != std::string::npos ||
                n.find("clavicle") != std::string::npos)
                return 10;
            return -1;
        }

        JointKind ClassifyJoint(const std::string &n)
        {
            if (n.find("forearm") != std::string::npos ||
                n.find("lowerarm") != std::string::npos ||
                n.find("elbow") != std::string::npos)
                return JointKind::Elbow;
            if (n.find("upleg") != std::string::npos ||
                n.find("upperleg") != std::string::npos ||
                n.find("thigh") != std::string::npos)
                return JointKind::Hip;
            if (n.find("calf") != std::string::npos ||
                n.find("shin") != std::string::npos ||
                n.find("knee") != std::string::npos)
                return JointKind::Knee;
            if (n.find("leg") != std::string::npos)
                return JointKind::Knee;
            if (n.find("hand") != std::string::npos ||
                n.find("wrist") != std::string::npos)
                return JointKind::Hand;
            if (n.find("foot") != std::string::npos ||
                n.find("ankle") != std::string::npos)
                return JointKind::Foot;
            if (n.find("head") != std::string::npos)
                return JointKind::Head;
            if (n.find("neck") != std::string::npos)
                return JointKind::Neck;
            if (n.find("shoulder") != std::string::npos ||
                n.find("clavicle") != std::string::npos)
                return JointKind::Shoulder;
            if (n.find("arm") != std::string::npos)
                return JointKind::Arm;
            if (n.find("spine") != std::string::npos ||
                n.find("chest") != std::string::npos ||
                n.find("torso") != std::string::npos)
                return JointKind::Spine;
            return JointKind::Generic;
        }

        void JointLimits(JointKind kind, float &normalDeg, float &planeDeg,
                         float &twistDeg, float &frictionScale)
        {
            switch (kind)
            {
            case JointKind::Spine:
                normalDeg = 20.0f;
                planeDeg = 20.0f;
                twistDeg = 20.0f;
                frictionScale = 2.0f;
                break;
            case JointKind::Neck:
                normalDeg = 35.0f;
                planeDeg = 35.0f;
                twistDeg = 35.0f;
                frictionScale = 1.0f;
                break;
            case JointKind::Head:
                normalDeg = 30.0f;
                planeDeg = 30.0f;
                twistDeg = 30.0f;
                frictionScale = 1.0f;
                break;
            case JointKind::Shoulder:
                normalDeg = 20.0f;
                planeDeg = 20.0f;
                twistDeg = 10.0f;
                frictionScale = 1.5f;
                break;
            case JointKind::Arm:
                normalDeg = 80.0f;
                planeDeg = 80.0f;
                twistDeg = 45.0f;
                frictionScale = 0.8f;
                break;
            case JointKind::Hip:
                normalDeg = 55.0f;
                planeDeg = 75.0f;
                twistDeg = 25.0f;
                frictionScale = 1.2f;
                break;
            case JointKind::Hand:
                normalDeg = 30.0f;
                planeDeg = 20.0f;
                twistDeg = 15.0f;
                frictionScale = 0.6f;
                break;
            case JointKind::Foot:
                normalDeg = 25.0f;
                planeDeg = 35.0f;
                twistDeg = 10.0f;
                frictionScale = 0.8f;
                break;
            default:
                normalDeg = 35.0f;
                planeDeg = 35.0f;
                twistDeg = 20.0f;
                frictionScale = 1.0f;
                break;
            }
        }

        std::vector<std::string> SplitFilter(const std::string &filter)
        {
            std::vector<std::string> out;
            std::string cur;
            for (char c : filter)
            {
                if (c == ',' || c == ';' || c == ' ' || c == '\t' || c == '\n')
                {
                    if (!cur.empty())
                    {
                        out.push_back(LowerStrip(cur));
                        cur.clear();
                    }
                }
                else
                    cur.push_back(c);
            }
            if (!cur.empty())
                out.push_back(LowerStrip(cur));
            return out;
        }

        void EvaluateNodeWorld(const SkeletonAsset &skel, const AnimationClip *clip,
                               float time, std::vector<glm::mat4> &out)
        {
            const size_t n = skel.Nodes.size();
            out.assign(n, glm::mat4(1.0f));
            for (size_t i = 0; i < n; ++i)
            {
                const SkeletonNode &node = skel.Nodes[i];
                glm::vec3 pos = node.DefaultPosition;
                glm::quat rot = node.DefaultRotation;
                glm::vec3 scl = node.DefaultScale;
                if (clip)
                {
                    if (const AnimationChannel *ch = clip->FindChannel(node.Name))
                    {
                        pos = SampleVec3Keys(ch->Positions, time, pos);
                        rot = SampleQuatKeys(ch->Rotations, time, rot);
                        scl = SampleVec3Keys(ch->Scales, time, scl);
                    }
                }
                const glm::mat4 local =
                    glm::translate(glm::mat4(1.0f), pos) *
                    glm::mat4_cast(rot) *
                    glm::scale(glm::mat4(1.0f), scl);
                out[i] = (node.Parent >= 0 && node.Parent < static_cast<int>(i))
                             ? out[node.Parent] * local
                             : local;
            }
        }

        void EvaluateNodeWorldPose(const SkeletonAsset &skel, const AnimatorPose &pose,
                                   std::vector<glm::mat4> &out)
        {
            const size_t n = skel.Nodes.size();
            out.assign(n, glm::mat4(1.0f));
            if (pose.Positions.size() != n || pose.Rotations.size() != n ||
                pose.Scales.size() != n)
                return;
            for (size_t i = 0; i < n; ++i)
            {
                const SkeletonNode &node = skel.Nodes[i];
                const glm::mat4 local =
                    glm::translate(glm::mat4(1.0f), pose.Positions[i]) *
                    glm::mat4_cast(pose.Rotations[i]) *
                    glm::scale(glm::mat4(1.0f), pose.Scales[i]);
                out[i] = (node.Parent >= 0 && node.Parent < static_cast<int>(i))
                             ? out[node.Parent] * local
                             : local;
            }
        }

        void DecomposeRigid(const glm::mat4 &m, glm::vec3 &t, glm::quat &r, glm::vec3 &s)
        {
            t = glm::vec3(m[3]);
            s = glm::vec3(glm::length(glm::vec3(m[0])),
                          glm::length(glm::vec3(m[1])),
                          glm::length(glm::vec3(m[2])));
            glm::mat3 rot(1.0f);
            for (int i = 0; i < 3; ++i)
            {
                const glm::vec3 col(m[i]);
                const float len = glm::length(col);
                if (len > 1e-8f)
                    rot[i] = col / len;
                else
                    rot[i] = glm::vec3(i == 0 ? 1.0f : 0.0f,
                                       i == 1 ? 1.0f : 0.0f,
                                       i == 2 ? 1.0f : 0.0f);
            }
            r = glm::normalize(glm::quat_cast(rot));
        }

        glm::mat4 BlendTransform(const glm::mat4 &a, const glm::mat4 &b, float w)
        {
            if (w <= 1e-4f)
                return a;
            if (w >= 1.0f - 1e-4f)
                return b;
            glm::vec3 ta, tb, sa, sb;
            glm::quat qa, qb;
            DecomposeRigid(a, ta, qa, sa);
            DecomposeRigid(b, tb, qb, sb);
            const glm::vec3 t = glm::mix(ta, tb, w);
            const glm::quat q = glm::normalize(glm::slerp(qa, qb, w));
            const glm::vec3 s = glm::mix(sa, sb, w);
            return glm::translate(glm::mat4(1.0f), t) *
                   glm::mat4_cast(q) *
                   glm::scale(glm::mat4(1.0f), s);
        }

        glm::mat4 BodyMatrix(JPH::BodyInterface &bi, const JPH::BodyID &id)
        {
            const glm::vec3 p = PhysicsConvert::ToGlm(JPH::Vec3(bi.GetPosition(id)));
            const glm::quat q = PhysicsConvert::ToGlm(bi.GetRotation(id));
            return glm::translate(glm::mat4(1.0f), p) * glm::mat4_cast(q);
        }

        float SegmentDistanceSq(const glm::vec3 &p1, const glm::vec3 &q1,
                                const glm::vec3 &p2, const glm::vec3 &q2)
        {
            const glm::vec3 d1 = q1 - p1;
            const glm::vec3 d2 = q2 - p2;
            const glm::vec3 r = p1 - p2;
            const float a = glm::dot(d1, d1);
            const float e = glm::dot(d2, d2);
            const float f = glm::dot(d2, r);
            float s = 0.0f;
            float t = 0.0f;
            if (a <= 1e-8f && e <= 1e-8f)
                return glm::dot(r, r);
            if (a <= 1e-8f)
            {
                t = std::clamp(f / e, 0.0f, 1.0f);
            }
            else if (e <= 1e-8f)
            {
                s = std::clamp(-glm::dot(d1, r) / a, 0.0f, 1.0f);
            }
            else
            {
                const float c = glm::dot(d1, r);
                const float b = glm::dot(d1, d2);
                const float denom = a * e - b * b;
                s = (denom > 1e-8f)
                        ? std::clamp((b * f - c * e) / denom, 0.0f, 1.0f)
                        : 0.0f;
                t = (b * s + f) / e;
                if (t < 0.0f)
                {
                    t = 0.0f;
                    s = std::clamp(-c / a, 0.0f, 1.0f);
                }
                else if (t > 1.0f)
                {
                    t = 1.0f;
                    s = std::clamp((b - c) / a, 0.0f, 1.0f);
                }
            }
            const glm::vec3 c1 = p1 + d1 * s;
            const glm::vec3 c2 = p2 + d2 * t;
            const glm::vec3 diff = c1 - c2;
            return glm::dot(diff, diff);
        }

        float CapsuleDistance(const RagdollPart &a, const RagdollPart &b)
        {
            const glm::vec3 a0 = a.Center - a.Axis * a.HalfHeight;
            const glm::vec3 a1 = a.Center + a.Axis * a.HalfHeight;
            const glm::vec3 b0 = b.Center - b.Axis * b.HalfHeight;
            const glm::vec3 b1 = b.Center + b.Axis * b.HalfHeight;
            return std::sqrt(std::max(SegmentDistanceSq(a0, a1, b0, b1), 0.0f));
        }

        float CapsuleDistanceLive(JPH::BodyInterface &bi,
                                  const RagdollPart &a, const RagdollPart &b)
        {
            const glm::vec3 ca = PhysicsConvert::ToGlm(JPH::Vec3(bi.GetPosition(a.Body)));
            const glm::vec3 cb = PhysicsConvert::ToGlm(JPH::Vec3(bi.GetPosition(b.Body)));
            const glm::quat qa = PhysicsConvert::ToGlm(bi.GetRotation(a.Body));
            const glm::quat qb = PhysicsConvert::ToGlm(bi.GetRotation(b.Body));
            const glm::vec3 aa = glm::normalize(qa * glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::vec3 ab = glm::normalize(qb * glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::vec3 a0 = ca - aa * a.HalfHeight;
            const glm::vec3 a1 = ca + aa * a.HalfHeight;
            const glm::vec3 b0 = cb - ab * b.HalfHeight;
            const glm::vec3 b1 = cb + ab * b.HalfHeight;
            return std::sqrt(std::max(SegmentDistanceSq(a0, a1, b0, b1), 0.0f));
        }

        int TreeDistance(const std::vector<RagdollPart> &parts, int i, int j)
        {
            int a = i;
            int b = j;
            int dist = 0;
            int guard = 0;
            while (parts[a].Depth > parts[b].Depth && guard++ < 64)
            {
                a = parts[a].ParentPart;
                ++dist;
                if (a < 0)
                    return 1000;
            }
            while (parts[b].Depth > parts[a].Depth && guard++ < 64)
            {
                b = parts[b].ParentPart;
                ++dist;
                if (b < 0)
                    return 1000;
            }
            while (a != b && guard++ < 64)
            {
                a = parts[a].ParentPart;
                b = parts[b].ParentPart;
                dist += 2;
                if (a < 0 || b < 0)
                    return 1000;
            }
            return (a == b) ? dist : 1000;
        }

        JPH::Ref<JPH::TwoBodyConstraint> CreateJoint(
            JPH::PhysicsSystem &sys,
            const RagdollPart &parent,
            const RagdollPart &child,
            JointKind kind,
            const glm::vec3 &charForward,
            float limitScale,
            float friction)
        {
            const JPH::BodyID ids[2] = {parent.Body, child.Body};
            JPH::BodyLockMultiWrite lock(sys.GetBodyLockInterface(), ids, 2);
            JPH::Body *b1 = lock.GetBody(0);
            JPH::Body *b2 = lock.GetBody(1);
            if (!b1 || !b2)
                return nullptr;

            const float scale = std::clamp(limitScale, 0.05f, 1.5f);

            if (kind == JointKind::Knee || kind == JointKind::Elbow)
            {
                const glm::vec3 pd = parent.Axis;
                const glm::vec3 cd = child.Axis;
                glm::vec3 axis = glm::cross(pd, cd);
                float axisLen = glm::length(axis);
                if (axisLen < 0.08f)
                {
                    const glm::vec3 bend = (kind == JointKind::Knee)
                                               ? -charForward
                                               : charForward;
                    axis = glm::cross(pd, bend);
                    axisLen = glm::length(axis);
                }
                if (axisLen > 1e-4f)
                {
                    axis /= axisLen;
                    const float theta = std::acos(glm::clamp(glm::dot(pd, cd), -1.0f, 1.0f));
                    const float hyper = (kind == JointKind::Knee) ? 0.05f : 0.12f;
                    const float bendMax = glm::radians(140.0f) * scale;

                    JPH::HingeConstraintSettings s;
                    s.mSpace = JPH::EConstraintSpace::WorldSpace;
                    s.mPoint1 = PhysicsConvert::ToJolt(child.Joint);
                    s.mPoint2 = PhysicsConvert::ToJolt(child.Joint);
                    s.mHingeAxis1 = PhysicsConvert::ToJolt(axis);
                    s.mHingeAxis2 = PhysicsConvert::ToJolt(axis);
                    s.mNormalAxis1 = PhysicsConvert::ToJolt(pd);
                    s.mNormalAxis2 = PhysicsConvert::ToJolt(pd);
                    s.mLimitsMin = std::max(-(theta + hyper), -3.10f);
                    s.mLimitsMax = std::min(std::max(0.35f, bendMax - theta), 3.10f);
                    s.mMaxFrictionTorque = std::max(friction, 0.0f) * 0.6f;

                    JPH::Ref<JPH::TwoBodyConstraint> c = s.Create(*b1, *b2);
                    if (c.GetPtr() != nullptr)
                    {
                        sys.AddConstraint(c.GetPtr());
                        return c;
                    }
                }
            }

            float normalDeg = 35.0f;
            float planeDeg = 35.0f;
            float twistDeg = 20.0f;
            float frictionScale = 1.0f;
            JointLimits(kind, normalDeg, planeDeg, twistDeg, frictionScale);

            const glm::vec3 twist = child.Axis;
            glm::vec3 ref = charForward;
            if (std::abs(glm::dot(twist, ref)) > 0.9f)
                ref = glm::vec3(0.0f, 1.0f, 0.0f);
            glm::vec3 plane = glm::cross(twist, ref);
            float planeLen = glm::length(plane);
            if (planeLen < 1e-4f)
            {
                ref = glm::vec3(1.0f, 0.0f, 0.0f);
                plane = glm::cross(twist, ref);
                planeLen = glm::length(plane);
            }
            if (planeLen < 1e-4f)
                return nullptr;
            plane /= planeLen;

            JPH::SwingTwistConstraintSettings s;
            s.mSpace = JPH::EConstraintSpace::WorldSpace;
            s.mPosition1 = PhysicsConvert::ToJolt(child.Joint);
            s.mPosition2 = PhysicsConvert::ToJolt(child.Joint);
            s.mTwistAxis1 = PhysicsConvert::ToJolt(twist);
            s.mTwistAxis2 = PhysicsConvert::ToJolt(twist);
            s.mPlaneAxis1 = PhysicsConvert::ToJolt(plane);
            s.mPlaneAxis2 = PhysicsConvert::ToJolt(plane);
            s.mNormalHalfConeAngle = std::clamp(glm::radians(normalDeg) * scale, 0.02f, 3.0f);
            s.mPlaneHalfConeAngle = std::clamp(glm::radians(planeDeg) * scale, 0.02f, 3.0f);
            s.mTwistMinAngle = -std::clamp(glm::radians(twistDeg) * scale, 0.02f, 3.0f);
            s.mTwistMaxAngle = std::clamp(glm::radians(twistDeg) * scale, 0.02f, 3.0f);
            s.mMaxFrictionTorque = std::max(friction, 0.0f) * frictionScale;

            JPH::Ref<JPH::TwoBodyConstraint> c = s.Create(*b1, *b2);
            if (c.GetPtr() != nullptr)
                sys.AddConstraint(c.GetPtr());
            return c;
        }

        void DestroyInstance(JPH::PhysicsSystem *sys, JPH::BodyInterface &bi,
                             RagdollInstance &inst)
        {
            if (sys)
            {
                for (auto &c : inst.Constraints)
                    if (c.GetPtr() != nullptr)
                        sys->RemoveConstraint(c.GetPtr());
            }
            inst.Constraints.clear();
            inst.SelfCollisionFilter = nullptr;
            for (auto &p : inst.Parts)
            {
                if (p.Body.IsInvalid())
                    continue;
                bi.RemoveBody(p.Body);
                bi.DestroyBody(p.Body);
            }
            inst.Parts.clear();
            inst.NodeToPart.clear();
            inst.GetUpFrom.clear();
            inst.SoftDisabledPairs.clear();
            inst.CollisionRefreshTimer = 0.0f;
        }

        void DestroyAll(JPH::PhysicsSystem *sys)
        {
            if (g_Instances.empty())
                return;
            if (sys)
            {
                JPH::BodyInterface &bi = sys->GetBodyInterface();
                for (auto &entry : g_Instances)
                    DestroyInstance(sys, bi, entry.second);
            }
            g_Instances.clear();
        }

        bool BuildInstance(entt::registry &registry, JPH::PhysicsSystem &sys,
                           JPH::BodyInterface &bi, entt::entity e, RagdollInstance &out)
        {
            auto &ac = registry.get<AnimatorComponent>(e);
            const auto &rc = registry.get<RagdollComponent>(e);
            auto &skelLib = SkeletonLibrary::Get();
            auto &animLib = AnimationLibrary::Get();

            if (!skelLib.IsValid(ac.Skeleton))
                ac.Skeleton = skelLib.Find(ac.SkeletonName);
            if (!skelLib.IsValid(ac.Skeleton))
                return false;

            const SkeletonAsset &skel = skelLib.Get(ac.Skeleton);
            const size_t nodeCount = skel.Nodes.size();
            if (nodeCount < 2)
                return false;

            const AnimationClip *clip = nullptr;
            if (ac.CurrentClip >= 0 && ac.CurrentClip < static_cast<int>(ac.ClipNames.size()))
            {
                const AnimationHandle h = animLib.Find(ac.ClipNames[ac.CurrentClip]);
                if (animLib.IsValid(h))
                    clip = &animLib.Get(h);
            }

            std::vector<glm::mat4> animWorld;
            if (!ac.ControllerName.empty() && ac.Runtime.Pose.Positions.size() == nodeCount)
                EvaluateNodeWorldPose(skel, ac.Runtime.Pose, animWorld);
            else
                EvaluateNodeWorld(skel, clip, ac.Time, animWorld);

            const glm::mat4 skinRoot =
                TransformSystem::GetWorldMatrix(registry, e) * skel.GlobalInverse;

            std::vector<glm::vec3> worldPos(nodeCount);
            float minY = 0.0f, maxY = 0.0f;
            for (size_t i = 0; i < nodeCount; ++i)
            {
                worldPos[i] = glm::vec3(skinRoot * animWorld[i][3]);
                if (i == 0)
                {
                    minY = maxY = worldPos[i].y;
                }
                else
                {
                    minY = std::min(minY, worldPos[i].y);
                    maxY = std::max(maxY, worldPos[i].y);
                }
            }
            const float charHeight = std::max(maxY - minY, 0.2f);

            std::vector<std::vector<int>> children(nodeCount);
            for (size_t i = 0; i < nodeCount; ++i)
            {
                const int p = skel.Nodes[i].Parent;
                if (p >= 0 && p < static_cast<int>(nodeCount) && p != static_cast<int>(i))
                    children[p].push_back(static_cast<int>(i));
            }

            std::vector<std::string> lower(nodeCount);
            for (size_t i = 0; i < nodeCount; ++i)
                lower[i] = LowerStrip(skel.Nodes[i].Name);

            glm::vec3 charForward(0.0f, 0.0f, -1.0f);
            {
                auto findNode = [&](const char *key) -> int
                {
                    for (size_t i = 0; i < nodeCount; ++i)
                        if (lower[i].find(key) != std::string::npos)
                            return static_cast<int>(i);
                    return -1;
                };
                static const char *kPairs[][2] = {
                    {"lefthand", "righthand"},
                    {"leftarm", "rightarm"},
                    {"leftupleg", "rightupleg"},
                    {"leftfoot", "rightfoot"}};
                bool resolved = false;
                for (const auto &pair : kPairs)
                {
                    const int l = findNode(pair[0]);
                    const int r = findNode(pair[1]);
                    if (l < 0 || r < 0)
                        continue;
                    glm::vec3 right = worldPos[r] - worldPos[l];
                    right.y = 0.0f;
                    if (glm::length(right) < 1e-4f)
                        continue;
                    right = glm::normalize(right);
                    const glm::vec3 fwd = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), right);
                    if (glm::length(fwd) < 1e-4f)
                        continue;
                    charForward = glm::normalize(fwd);
                    resolved = true;
                    break;
                }
                if (!resolved)
                {
                    const glm::vec3 fwd = glm::vec3(skinRoot * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f));
                    if (glm::length(fwd) > 1e-4f)
                        charForward = glm::normalize(fwd);
                }
            }

            const std::vector<std::string> tokens = SplitFilter(rc.BoneFilter);
            struct Candidate
            {
                int Node;
                int Priority;
            };
            std::vector<Candidate> candidates;
            for (size_t i = 0; i < nodeCount; ++i)
            {
                if (IsExcluded(lower[i]))
                    continue;
                int pri = BonePriority(lower[i]);
                if (!tokens.empty())
                {
                    bool match = false;
                    for (const auto &t : tokens)
                        if (!t.empty() && lower[i].find(t) != std::string::npos)
                        {
                            match = true;
                            break;
                        }
                    if (!match)
                        continue;
                    if (pri < 0)
                        pri = 50;
                }
                else if (pri < 0)
                    continue;
                candidates.push_back({static_cast<int>(i), pri});
            }

            if (candidates.empty())
                return false;

            std::sort(candidates.begin(), candidates.end(),
                      [](const Candidate &a, const Candidate &b)
                      {
                          if (a.Priority != b.Priority)
                              return a.Priority < b.Priority;
                          return a.Node < b.Node;
                      });

            const int maxBodies = std::clamp(rc.MaxBodies, 1, 64);
            if (static_cast<int>(candidates.size()) > maxBodies)
                candidates.resize(static_cast<size_t>(maxBodies));

            std::sort(candidates.begin(), candidates.end(),
                      [](const Candidate &a, const Candidate &b)
                      { return a.Node < b.Node; });

            out.Skeleton = ac.Skeleton;
            out.NodeToPart.assign(nodeCount, -1);
            out.Signature = ComputeSignature(rc, ac.Skeleton,
                                             registry.get<Transform>(e).Scale);

            std::vector<int> priority(nodeCount, 500);
            for (const auto &c : candidates)
                priority[c.Node] = c.Priority;

            const JPH::EMotionType motion = rc.Active
                                                ? JPH::EMotionType::Dynamic
                                                : JPH::EMotionType::Kinematic;

            const JPH::uint tableSize = static_cast<JPH::uint>(candidates.size());
            out.SelfCollisionFilter = new JPH::GroupFilterTable(tableSize);
            const uint8_t groupID =
                static_cast<uint8_t>(1u + (g_NextGroupID++ % 255u));

            struct PreparedPart
            {
                int Node = -1;
                glm::vec3 Center{0.0f};
                glm::vec3 Axis{0.0f, 1.0f, 0.0f};
                glm::vec3 Joint{0.0f};
                glm::quat Rot{1.0f, 0.0f, 0.0f, 0.0f};
                float Radius = 0.05f;
                float HalfHeight = 0.05f;
                float Volume = 1.0f;
                JPH::ShapeRefC Shape;
            };
            std::vector<PreparedPart> prepared;
            prepared.reserve(candidates.size());

            for (const auto &cand : candidates)
            {
                const int n = cand.Node;

                const glm::vec3 p = worldPos[n];

                int bestChild = -1;
                int bestPri = 100000;
                float bestLen = -1.0f;
                for (int c : children[n])
                {
                    const float len = glm::length(worldPos[c] - p);
                    if (len < 1e-5f)
                        continue;
                    const int pri = priority[c];
                    if (pri < bestPri || (pri == bestPri && len > bestLen))
                    {
                        bestPri = pri;
                        bestLen = len;
                        bestChild = c;
                    }
                }

                glm::vec3 dir(0.0f, 1.0f, 0.0f);
                float segLen = 0.0f;
                glm::vec3 center = p;

                if (bestChild >= 0)
                {
                    const glm::vec3 d = worldPos[bestChild] - p;
                    segLen = glm::length(d);
                    dir = d / std::max(segLen, 1e-6f);
                    center = p + dir * (segLen * 0.5f);
                }
                else
                {
                    const int par = skel.Nodes[n].Parent;
                    if (par >= 0 && par < static_cast<int>(nodeCount))
                    {
                        const glm::vec3 d = p - worldPos[par];
                        const float l = glm::length(d);
                        if (l > 1e-5f)
                            dir = d / l;
                    }
                    segLen = (lower[n].find("head") != std::string::npos)
                                 ? charHeight * 0.20f
                                 : charHeight * 0.10f;
                    center = p + dir * (segLen * 0.5f);
                }

                if (segLen < 1e-4f)
                    continue;

                const float fill = std::clamp(rc.CapsuleFill, 0.4f, 1.0f);
                float radius = std::max(segLen * rc.RadiusScale, rc.MinRadius);
                radius = std::min(radius, segLen * fill * 0.45f);
                radius = std::max(radius, 0.005f);
                const float halfHeight = std::max(segLen * fill * 0.5f - radius, 0.005f);

                JPH::CapsuleShapeSettings shapeSettings(halfHeight, radius);
                JPH::Shape::ShapeResult sr = shapeSettings.Create();
                if (!sr.IsValid())
                {
                    BINAX_LOG_ERROR("Ragdoll: capsule failed for '{}': {}",
                                    skel.Nodes[n].Name, sr.GetError().c_str());
                    continue;
                }

                const glm::quat rot = glm::normalize(
                    glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), dir));

                PreparedPart pp;
                pp.Node = n;
                pp.Center = center;
                pp.Axis = dir;
                pp.Joint = p;
                pp.Rot = rot;
                pp.Radius = radius;
                pp.HalfHeight = halfHeight;
                pp.Volume = 3.14159265f * radius * radius * (2.0f * halfHeight) +
                            4.18879020f * radius * radius * radius;
                pp.Shape = sr.Get();
                prepared.push_back(std::move(pp));
            }

            if (prepared.empty())
                return false;

            float volumeSum = 0.0f;
            for (const auto &pp : prepared)
                volumeSum += pp.Volume;
            if (volumeSum < 1e-9f)
                volumeSum = 1.0f;

            const float totalMass = std::max(rc.TotalMass, 1.0f);
            const float minMass = totalMass * 0.03f;
            const float maxMass = totalMass * 0.35f;

            std::vector<float> masses(prepared.size(), 0.0f);
            float clampedSum = 0.0f;
            for (size_t i = 0; i < prepared.size(); ++i)
            {
                const float m = std::clamp(totalMass * (prepared[i].Volume / volumeSum),
                                           minMass, maxMass);
                masses[i] = m;
                clampedSum += m;
            }
            const float renorm = (clampedSum > 1e-6f) ? (totalMass / clampedSum) : 1.0f;

            for (size_t i = 0; i < prepared.size(); ++i)
            {
                const PreparedPart &pp = prepared[i];

                JPH::BodyCreationSettings bcs(
                    pp.Shape,
                    PhysicsConvert::ToJolt(pp.Center),
                    PhysicsConvert::ToJolt(pp.Rot),
                    motion,
                    static_cast<JPH::ObjectLayer>(
                        PhysicsLayers::GetEntityLayer(registry, e)));
                bcs.mUserData = static_cast<uint64_t>(entt::to_integral(e));
                bcs.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
                bcs.mMassPropertiesOverride.mMass = std::max(masses[i] * renorm, 0.05f);
                bcs.mLinearDamping = std::max(rc.LinearDamping, 0.0f);
                bcs.mAngularDamping = std::max(rc.AngularDamping, 0.0f);
                bcs.mFriction = std::clamp(rc.Friction, 0.0f, 1.0f);
                bcs.mRestitution = 0.0f;
                bcs.mMotionQuality = JPH::EMotionQuality::Discrete;
                bcs.mCollisionGroup = JPH::CollisionGroup(
                    out.SelfCollisionFilter.GetPtr(), groupID,
                    static_cast<JPH::CollisionGroup::SubGroupID>(out.Parts.size()));

                const JPH::BodyID id = bi.CreateAndAddBody(
                    bcs, rc.Active ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
                if (id.IsInvalid())
                {
                    BINAX_LOG_ERROR("Ragdoll: body creation failed for '{}'",
                                    skel.Nodes[pp.Node].Name);
                    continue;
                }

                RagdollPart part;
                part.Node = pp.Node;
                part.Body = id;
                part.Center = pp.Center;
                part.Axis = pp.Axis;
                part.Joint = pp.Joint;
                part.Radius = pp.Radius;
                part.HalfHeight = pp.HalfHeight;
                part.Volume = pp.Volume;

                const glm::mat4 bodyMat =
                    glm::translate(glm::mat4(1.0f), pp.Center) * glm::mat4_cast(pp.Rot);
                part.BodyToNode = glm::inverse(bodyMat) * (skinRoot * animWorld[pp.Node]);
                part.NodeToBody = glm::inverse(part.BodyToNode);

                out.NodeToPart[pp.Node] = static_cast<int>(out.Parts.size());
                out.Parts.push_back(part);
            }

            if (out.Parts.empty())
                return false;

            for (size_t i = 0; i < out.Parts.size(); ++i)
            {
                const int n = out.Parts[i].Node;
                int anc = skel.Nodes[n].Parent;
                int guard = 0;
                while (anc >= 0 && anc < static_cast<int>(nodeCount) &&
                       out.NodeToPart[anc] < 0 && guard++ < 64)
                    anc = skel.Nodes[anc].Parent;
                if (anc < 0 || anc >= static_cast<int>(nodeCount))
                    continue;
                const int parentPart = out.NodeToPart[anc];
                if (parentPart < 0 || parentPart == static_cast<int>(i))
                    continue;
                out.Parts[i].ParentPart = parentPart;
                out.Parts[i].Depth = out.Parts[parentPart].Depth + 1;
            }

            for (size_t i = 0; i < out.Parts.size(); ++i)
            {
                const int parentPart = out.Parts[i].ParentPart;
                if (parentPart < 0)
                    continue;
                const JointKind kind = ClassifyJoint(lower[out.Parts[i].Node]);
                JPH::Ref<JPH::TwoBodyConstraint> c = CreateJoint(
                    sys,
                    out.Parts[parentPart],
                    out.Parts[i],
                    kind,
                    charForward,
                    rc.JointLimitScale,
                    rc.JointFriction);
                if (c.GetPtr() != nullptr)
                    out.Constraints.push_back(c);
            }

            uint32_t disabledPairs = 0;
            if (rc.SelfCollision)
            {
                for (size_t i = 0; i < out.Parts.size(); ++i)
                {
                    for (size_t j = i + 1; j < out.Parts.size(); ++j)
                    {
                        const bool adjacent = TreeDistance(out.Parts,
                                                           static_cast<int>(i), static_cast<int>(j)) <= 2;
                        const float dist = CapsuleDistance(out.Parts[i], out.Parts[j]);
                        const bool overlapping =
                            dist < (out.Parts[i].Radius + out.Parts[j].Radius) * 1.02f;
                        if (adjacent || overlapping)
                        {
                            out.SelfCollisionFilter->DisableCollision(
                                static_cast<JPH::uint>(i), static_cast<JPH::uint>(j));
                            ++disabledPairs;
                            if (!adjacent)
                                out.SoftDisabledPairs.emplace_back(
                                    static_cast<uint32_t>(i), static_cast<uint32_t>(j));
                        }
                    }
                }
            }
            else
            {
                for (size_t i = 0; i < out.Parts.size(); ++i)
                    for (size_t j = i + 1; j < out.Parts.size(); ++j)
                        out.SelfCollisionFilter->DisableCollision(
                            static_cast<JPH::uint>(i), static_cast<JPH::uint>(j));
                disabledPairs = static_cast<uint32_t>(
                    out.Parts.size() * (out.Parts.size() - 1) / 2);
            }

            out.Phase = rc.Active ? RagdollPhase::BlendingIn : RagdollPhase::Kinematic;
            out.Timer = 0.0f;
            out.Weight = 0.0f;
            out.LastActive = rc.Active;
            out.GetUpFrom.assign(out.Parts.size(), glm::mat4(1.0f));
            out.AnimBodyPrev.assign(out.Parts.size(), glm::mat4(1.0f));
            out.AnimBodyCur.assign(out.Parts.size(), glm::mat4(1.0f));
            for (size_t i = 0; i < out.Parts.size(); ++i)
            {
                const glm::mat4 m = skinRoot * animWorld[out.Parts[i].Node] *
                                    out.Parts[i].NodeToBody;
                out.AnimBodyPrev[i] = m;
                out.AnimBodyCur[i] = m;
            }
            out.CachedPalette.clear();
            out.Pending.clear();
            out.PaletteValid = false;
            out.LastDelta = 1.0f / 60.0f;

            BINAX_LOG_INFO("Ragdoll: built {} bodies / {} joints for entity {} "
                           "(skeleton '{}', self-collision off for {} pairs)",
                           out.Parts.size(), out.Constraints.size(),
                           static_cast<uint32_t>(e), skel.Name, disabledPairs);
            return true;
        }
    }

    void RagdollSystem::Update(entt::registry &registry, float deltaTime)
    {
        JPH::PhysicsSystem *sys = static_cast<JPH::PhysicsSystem *>(
            PhysicsWorld::Get().GetNativePhysicsSystem());
        const bool simulating = PhysicsWorld::Get().IsSimulating();

        if (!sys || !simulating)
        {
            DestroyAll(sys);
            return;
        }

        JPH::BodyInterface &bi = sys->GetBodyInterface();

        for (auto it = g_Instances.begin(); it != g_Instances.end();)
        {
            const entt::entity e = it->first;
            bool stale = !registry.valid(e) ||
                         !registry.all_of<Transform, AnimatorComponent, RagdollComponent>(e);
            if (!stale)
            {
                const auto &rc = registry.get<RagdollComponent>(e);
                const auto &ac = registry.get<AnimatorComponent>(e);
                stale = !rc.Enabled ||
                        !IsEntityEnabled(registry, e) ||
                        ComputeSignature(rc, ac.Skeleton, registry.get<Transform>(e).Scale) != it->second.Signature;
            }
            if (stale)
            {
                DestroyInstance(sys, bi, it->second);
                it = g_Instances.erase(it);
                continue;
            }
            ++it;
        }

        auto view = registry.view<Transform, AnimatorComponent, RagdollComponent>();
        for (const entt::entity e : view)
        {
            if (g_Instances.find(e) != g_Instances.end())
                continue;
            const auto &rc = view.get<RagdollComponent>(e);
            if (!rc.Enabled || !IsEntityEnabled(registry, e))
                continue;
            RagdollInstance inst;
            if (BuildInstance(registry, *sys, bi, e, inst))
                g_Instances.emplace(e, std::move(inst));
        }

        if (g_Instances.empty())
            return;

        auto &skelLib = SkeletonLibrary::Get();
        auto &animLib = AnimationLibrary::Get();
        bool touched = false;

        for (auto &entry : g_Instances)
        {
            const entt::entity e = entry.first;
            RagdollInstance &inst = entry.second;
            if (!registry.valid(e) || !skelLib.IsValid(inst.Skeleton))
                continue;

            auto &ac = registry.get<AnimatorComponent>(e);
            const auto &rc = registry.get<RagdollComponent>(e);
            const SkeletonAsset &skel = skelLib.Get(inst.Skeleton);
            const size_t nodeCount = skel.Nodes.size();
            if (inst.NodeToPart.size() != nodeCount)
                continue;

            const AnimationClip *clip = nullptr;
            if (ac.CurrentClip >= 0 && ac.CurrentClip < static_cast<int>(ac.ClipNames.size()))
            {
                const AnimationHandle h = animLib.Find(ac.ClipNames[ac.CurrentClip]);
                if (animLib.IsValid(h))
                    clip = &animLib.Get(h);
            }

            std::vector<glm::mat4> animWorld;
            if (!ac.ControllerName.empty() && ac.Runtime.Pose.Positions.size() == nodeCount)
                EvaluateNodeWorldPose(skel, ac.Runtime.Pose, animWorld);
            else
                EvaluateNodeWorld(skel, clip, ac.Time, animWorld);

            const glm::mat4 skinRoot =
                TransformSystem::GetWorldMatrix(registry, e) * skel.GlobalInverse;
            const glm::mat4 invSkinRoot = glm::inverse(skinRoot);

            if (rc.Active && !inst.LastActive)
            {
                const float invDt = 1.0f / std::max(inst.LastDelta, 1e-4f);
                const float maxLin = std::max(rc.MaxInheritSpeed, 0.0f);
                constexpr float kMaxAng = 8.0f;
                for (size_t i = 0; i < inst.Parts.size(); ++i)
                {
                    const JPH::BodyID id = inst.Parts[i].Body;
                    bi.SetMotionType(id, JPH::EMotionType::Dynamic,
                                     JPH::EActivation::Activate);
                    glm::vec3 lin(0.0f);
                    glm::vec3 ang(0.0f);
                    if (rc.InheritVelocity &&
                        i < inst.AnimBodyCur.size() && i < inst.AnimBodyPrev.size())
                    {
                        glm::vec3 tc(0.0f), tp(0.0f), sc(1.0f), sp(1.0f);
                        glm::quat qc(1.0f, 0.0f, 0.0f, 0.0f);
                        glm::quat qp(1.0f, 0.0f, 0.0f, 0.0f);
                        DecomposeRigid(inst.AnimBodyCur[i], tc, qc, sc);
                        DecomposeRigid(inst.AnimBodyPrev[i], tp, qp, sp);
                        lin = (tc - tp) * invDt;
                        const float linLen = glm::length(lin);
                        if (linLen > maxLin && linLen > 1e-5f)
                            lin *= maxLin / linLen;
                        glm::quat dq = qc * glm::conjugate(qp);
                        if (dq.w < 0.0f)
                            dq = glm::quat(-dq.w, -dq.x, -dq.y, -dq.z);
                        const float s = std::sqrt(std::max(1.0f - dq.w * dq.w, 0.0f));
                        if (s > 1e-5f)
                        {
                            const float angle = 2.0f * std::atan2(s, dq.w);
                            ang = (glm::vec3(dq.x, dq.y, dq.z) / s) * (angle * invDt);
                        }
                        const float angLen = glm::length(ang);
                        if (angLen > kMaxAng && angLen > 1e-5f)
                            ang *= kMaxAng / angLen;
                        if (!std::isfinite(lin.x) || !std::isfinite(lin.y) || !std::isfinite(lin.z))
                            lin = glm::vec3(0.0f);
                        if (!std::isfinite(ang.x) || !std::isfinite(ang.y) || !std::isfinite(ang.z))
                            ang = glm::vec3(0.0f);
                    }
                    bi.SetLinearVelocity(id, PhysicsConvert::ToJolt(lin));
                    bi.SetAngularVelocity(id, PhysicsConvert::ToJolt(ang));
                }
                inst.PaletteValid = false;
                inst.Phase = RagdollPhase::BlendingIn;
                inst.Timer = 0.0f;
                BINAX_LOG_INFO("Ragdoll: entity {} -> DYNAMIC", static_cast<uint32_t>(e));
            }
            else if (!rc.Active && inst.LastActive)
            {
                for (size_t i = 0; i < inst.Parts.size(); ++i)
                {
                    inst.GetUpFrom[i] = BodyMatrix(bi, inst.Parts[i].Body);
                    bi.SetMotionType(inst.Parts[i].Body, JPH::EMotionType::Kinematic,
                                     JPH::EActivation::DontActivate);
                }
                inst.Phase = RagdollPhase::GettingUp;
                inst.Timer = 0.0f;
                BINAX_LOG_INFO("Ragdoll: entity {} -> GET UP", static_cast<uint32_t>(e));
            }
            inst.LastActive = rc.Active;

            float getUpT = 1.0f;
            switch (inst.Phase)
            {
            case RagdollPhase::Kinematic:
                inst.Weight = 0.0f;
                break;
            case RagdollPhase::BlendingIn:
                inst.Timer += deltaTime;
                inst.Weight = (rc.BlendInTime > 1e-4f)
                                  ? std::clamp(inst.Timer / rc.BlendInTime, 0.0f, 1.0f)
                                  : 1.0f;
                if (inst.Weight >= 1.0f)
                    inst.Phase = RagdollPhase::Dynamic;
                break;
            case RagdollPhase::Dynamic:
                inst.Weight = 1.0f;
                break;
            case RagdollPhase::GettingUp:
                inst.Timer += deltaTime;
                getUpT = (rc.GetUpTime > 1e-4f)
                             ? std::clamp(inst.Timer / rc.GetUpTime, 0.0f, 1.0f)
                             : 1.0f;
                inst.Weight = 1.0f;
                if (getUpT >= 1.0f)
                {
                    inst.Phase = RagdollPhase::Kinematic;
                    inst.Weight = 0.0f;
                }
                break;
            }
            if (!inst.Pending.empty() &&
                (inst.Phase == RagdollPhase::BlendingIn ||
                 inst.Phase == RagdollPhase::Dynamic))
            {
                for (const auto &pi : inst.Pending)
                {
                    if (pi.Part < 0 || pi.Part >= static_cast<int>(inst.Parts.size()))
                        continue;
                    const JPH::BodyID id = inst.Parts[static_cast<size_t>(pi.Part)].Body;
                    bi.ActivateBody(id);
                    bi.AddImpulse(id,
                                  PhysicsConvert::ToJolt(pi.Impulse),
                                  PhysicsConvert::ToJolt(pi.Point));
                }
                inst.Pending.clear();
                inst.PaletteValid = false;
            }
            if (inst.Phase == RagdollPhase::Dynamic && inst.PaletteValid &&
                inst.Pending.empty() && !inst.CachedPalette.empty())
            {
                bool allAsleep = true;
                for (const auto &p : inst.Parts)
                {
                    if (bi.IsActive(p.Body))
                    {
                        allAsleep = false;
                        break;
                    }
                }
                if (allAsleep)
                {
                    ac.Palette = inst.CachedPalette;
                    touched = true;
                    continue;
                }
            }
            const bool drive = (inst.Phase == RagdollPhase::Kinematic ||
                                inst.Phase == RagdollPhase::GettingUp);
            if (drive)
            {
                const float dt = std::max(deltaTime, 1e-4f);
                for (size_t i = 0; i < inst.Parts.size(); ++i)
                {
                    const RagdollPart &p = inst.Parts[i];
                    const glm::mat4 animBody =
                        skinRoot * animWorld[p.Node] * p.NodeToBody;
                    if (i < inst.AnimBodyCur.size())
                    {
                        inst.AnimBodyPrev[i] = inst.AnimBodyCur[i];
                        inst.AnimBodyCur[i] = animBody;
                    }
                    const glm::mat4 target = (inst.Phase == RagdollPhase::GettingUp)
                                                 ? BlendTransform(inst.GetUpFrom[i], animBody, getUpT)
                                                 : animBody;
                    glm::vec3 tp(0.0f), ts(1.0f);
                    glm::quat tq(1.0f, 0.0f, 0.0f, 0.0f);
                    DecomposeRigid(target, tp, tq, ts);
                    bi.MoveKinematic(p.Body,
                                     PhysicsConvert::ToJolt(tp),
                                     PhysicsConvert::ToJolt(tq),
                                     dt);
                }
            }

            if (rc.SelfCollision && !inst.SoftDisabledPairs.empty() &&
                (inst.Phase == RagdollPhase::Dynamic ||
                 inst.Phase == RagdollPhase::BlendingIn))
            {
                inst.CollisionRefreshTimer += deltaTime;
                if (inst.CollisionRefreshTimer >= 0.1f)
                {
                    inst.CollisionRefreshTimer = 0.0f;
                    for (size_t k = 0; k < inst.SoftDisabledPairs.size();)
                    {
                        const uint32_t a = inst.SoftDisabledPairs[k].first;
                        const uint32_t b = inst.SoftDisabledPairs[k].second;
                        if (a >= inst.Parts.size() || b >= inst.Parts.size())
                        {
                            inst.SoftDisabledPairs.erase(
                                inst.SoftDisabledPairs.begin() + k);
                            continue;
                        }
                        const RagdollPart &pa = inst.Parts[a];
                        const RagdollPart &pb = inst.Parts[b];
                        const float dist = CapsuleDistanceLive(bi, pa, pb);
                        if (dist > (pa.Radius + pb.Radius) * 1.35f)
                        {
                            inst.SelfCollisionFilter->EnableCollision(
                                static_cast<JPH::uint>(a), static_cast<JPH::uint>(b));
                            inst.SoftDisabledPairs.erase(
                                inst.SoftDisabledPairs.begin() + k);
                            continue;
                        }
                        ++k;
                    }
                }
            }

            std::vector<glm::mat4> locals(nodeCount, glm::mat4(1.0f));
            for (size_t i = 0; i < nodeCount; ++i)
            {
                const SkeletonNode &node = skel.Nodes[i];
                glm::vec3 lp = node.DefaultPosition;
                glm::quat lr = node.DefaultRotation;
                glm::vec3 ls = node.DefaultScale;
                if (clip)
                {
                    if (const AnimationChannel *ch = clip->FindChannel(node.Name))
                    {
                        lp = SampleVec3Keys(ch->Positions, ac.Time, lp);
                        lr = SampleQuatKeys(ch->Rotations, ac.Time, lr);
                        ls = SampleVec3Keys(ch->Scales, ac.Time, ls);
                    }
                }
                locals[i] =
                    glm::translate(glm::mat4(1.0f), lp) *
                    glm::mat4_cast(lr) *
                    glm::scale(glm::mat4(1.0f), ls);
            }

            std::vector<glm::mat4> world(nodeCount, glm::mat4(1.0f));
            for (size_t i = 0; i < nodeCount; ++i)
            {
                const int par = skel.Nodes[i].Parent;
                const glm::mat4 animRef =
                    (par >= 0 && par < static_cast<int>(i))
                        ? world[static_cast<size_t>(par)] * locals[i]
                        : locals[i];
                const int partIdx = inst.NodeToPart[i];
                if (partIdx < 0)
                {
                    world[i] = animRef;
                    continue;
                }
                const RagdollPart &p = inst.Parts[static_cast<size_t>(partIdx)];
                const glm::mat4 phys =
                    invSkinRoot * BodyMatrix(bi, p.Body) * p.BodyToNode;
                world[i] = BlendTransform(animRef, phys, inst.Weight);
            }

            ac.Palette.resize(skel.Bones.size());
            for (size_t b = 0; b < skel.Bones.size(); ++b)
            {
                const SkeletonBone &bone = skel.Bones[b];
                ac.Palette[b] = (bone.Node >= 0 && bone.Node < static_cast<int>(nodeCount))
                                    ? skel.GlobalInverse * world[bone.Node] * bone.Offset
                                    : glm::mat4(1.0f);
            }
            inst.CachedPalette = ac.Palette;
            inst.PaletteValid = true;
            inst.LastDelta = std::max(deltaTime, 1e-4f);
            touched = true;
        }

        if (touched)
            AnimationSystem::UploadPalettes(registry);
    }

    void RagdollSystem::Shutdown()
    {
        JPH::PhysicsSystem *sys = static_cast<JPH::PhysicsSystem *>(
            PhysicsWorld::Get().GetNativePhysicsSystem());
        DestroyAll(sys);
    }

    void RagdollSystem::Invalidate(entt::entity entity)
    {
        const auto it = g_Instances.find(entity);
        if (it == g_Instances.end())
            return;
        JPH::PhysicsSystem *sys = static_cast<JPH::PhysicsSystem *>(
            PhysicsWorld::Get().GetNativePhysicsSystem());
        if (sys)
        {
            JPH::BodyInterface &bi = sys->GetBodyInterface();
            DestroyInstance(sys, bi, it->second);
        }
        g_Instances.erase(it);
    }

    int RagdollSystem::GetBodyCount(entt::entity entity)
    {
        const auto it = g_Instances.find(entity);
        return (it == g_Instances.end()) ? 0 : static_cast<int>(it->second.Parts.size());
    }

    float RagdollSystem::GetPhysicsWeight(entt::entity entity)
    {
        const auto it = g_Instances.find(entity);
        return (it == g_Instances.end()) ? 0.0f : it->second.Weight;
    }

    const char *RagdollSystem::GetPhaseName(entt::entity entity)
    {
        const auto it = g_Instances.find(entity);
        if (it == g_Instances.end())
            return "not built";
        switch (it->second.Phase)
        {
        case RagdollPhase::Kinematic:
            return "kinematic (follows animation)";
        case RagdollPhase::BlendingIn:
            return "blending in";
        case RagdollPhase::Dynamic:
            return "dynamic (simulating)";
        case RagdollPhase::GettingUp:
            return "getting up";
        }
        return "unknown";
    }

    bool RagdollSystem::IsSleeping(entt::entity entity)
    {
        const auto it = g_Instances.find(entity);
        if (it == g_Instances.end() || it->second.Parts.empty())
            return false;
        JPH::PhysicsSystem *sys = static_cast<JPH::PhysicsSystem *>(
            PhysicsWorld::Get().GetNativePhysicsSystem());
        if (!sys)
            return false;
        JPH::BodyInterface &bi = sys->GetBodyInterface();
        for (const auto &p : it->second.Parts)
            if (bi.IsActive(p.Body))
                return false;
        return true;
    }

    bool RagdollSystem::ApplyImpulse(entt::entity entity,
                                     const glm::vec3 &worldPoint,
                                     const glm::vec3 &impulse)
    {
        const auto it = g_Instances.find(entity);
        if (it == g_Instances.end())
            return false;
        JPH::PhysicsSystem *sys = static_cast<JPH::PhysicsSystem *>(
            PhysicsWorld::Get().GetNativePhysicsSystem());
        if (!sys)
            return false;
        JPH::BodyInterface &bi = sys->GetBodyInterface();
        RagdollInstance &inst = it->second;

        int best = -1;
        float bestD = std::numeric_limits<float>::max();
        for (size_t i = 0; i < inst.Parts.size(); ++i)
        {
            const glm::vec3 c = PhysicsConvert::ToGlm(
                JPH::Vec3(bi.GetPosition(inst.Parts[i].Body)));
            const glm::vec3 d = c - worldPoint;
            const float dist2 = glm::dot(d, d);
            if (dist2 < bestD)
            {
                bestD = dist2;
                best = static_cast<int>(i);
            }
        }
        if (best < 0)
            return false;
        if (inst.Pending.size() >= 32)
            inst.Pending.erase(inst.Pending.begin());
        inst.Pending.push_back({best, worldPoint, impulse});
        return true;
    }

    bool RagdollSystem::ApplyImpulseToBone(entt::entity entity,
                                           const std::string &boneNamePart,
                                           const glm::vec3 &impulse)
    {
        const auto it = g_Instances.find(entity);
        if (it == g_Instances.end())
            return false;
        JPH::PhysicsSystem *sys = static_cast<JPH::PhysicsSystem *>(
            PhysicsWorld::Get().GetNativePhysicsSystem());
        if (!sys)
            return false;
        RagdollInstance &inst = it->second;
        auto &skelLib = SkeletonLibrary::Get();
        if (!skelLib.IsValid(inst.Skeleton))
            return false;
        const SkeletonAsset &skel = skelLib.Get(inst.Skeleton);
        const std::string needle = LowerStrip(boneNamePart);
        if (needle.empty())
            return false;

        JPH::BodyInterface &bi = sys->GetBodyInterface();
        int best = -1;
        for (size_t i = 0; i < inst.Parts.size(); ++i)
        {
            const int n = inst.Parts[i].Node;
            if (n < 0 || n >= static_cast<int>(skel.Nodes.size()))
                continue;
            if (LowerStrip(skel.Nodes[n].Name).find(needle) != std::string::npos)
            {
                best = static_cast<int>(i);
                break;
            }
        }
        if (best < 0)
            return false;
        const glm::vec3 point = PhysicsConvert::ToGlm(
            JPH::Vec3(bi.GetPosition(inst.Parts[static_cast<size_t>(best)].Body)));
        if (inst.Pending.size() >= 32)
            inst.Pending.erase(inst.Pending.begin());
        inst.Pending.push_back({best, point, impulse});
        return true;
    }

    int RagdollSystem::ApplyExplosion(entt::entity entity,
                                      const glm::vec3 &center,
                                      float radius,
                                      float strength)
    {
        const auto it = g_Instances.find(entity);
        if (it == g_Instances.end())
            return 0;
        JPH::PhysicsSystem *sys = static_cast<JPH::PhysicsSystem *>(
            PhysicsWorld::Get().GetNativePhysicsSystem());
        if (!sys)
            return 0;
        JPH::BodyInterface &bi = sys->GetBodyInterface();
        RagdollInstance &inst = it->second;
        const float r = std::max(radius, 1e-3f);

        int applied = 0;
        for (size_t i = 0; i < inst.Parts.size(); ++i)
        {
            const glm::vec3 c = PhysicsConvert::ToGlm(
                JPH::Vec3(bi.GetPosition(inst.Parts[i].Body)));
            const glm::vec3 d = c - center;
            const float dist = glm::length(d);
            if (dist > r)
                continue;
            const float falloff = 1.0f - dist / r;
            const glm::vec3 dir = (dist > 1e-4f)
                                      ? (d / dist)
                                      : glm::vec3(0.0f, 1.0f, 0.0f);
            if (inst.Pending.size() >= 32)
                inst.Pending.erase(inst.Pending.begin());
            inst.Pending.push_back({static_cast<int>(i), c,
                                    dir * (strength * falloff * falloff)});
            ++applied;
        }
        return applied;
    }

    bool RagdollSystem::GetDebugCapsules(entt::entity entity,
                                         std::vector<RagdollDebugCapsule> &out)
    {
        out.clear();
        const auto it = g_Instances.find(entity);
        if (it == g_Instances.end())
            return false;
        JPH::PhysicsSystem *sys = static_cast<JPH::PhysicsSystem *>(
            PhysicsWorld::Get().GetNativePhysicsSystem());
        if (!sys)
            return false;
        JPH::BodyInterface &bi = sys->GetBodyInterface();
        const RagdollInstance &inst = it->second;
        out.reserve(inst.Parts.size());
        for (const auto &p : inst.Parts)
        {
            RagdollDebugCapsule c;
            c.Center = PhysicsConvert::ToGlm(JPH::Vec3(bi.GetPosition(p.Body)));
            const glm::quat q = PhysicsConvert::ToGlm(bi.GetRotation(p.Body));
            c.Axis = glm::normalize(q * glm::vec3(0.0f, 1.0f, 0.0f));
            c.Radius = p.Radius;
            c.HalfHeight = p.HalfHeight;
            c.Node = p.Node;
            c.Asleep = !bi.IsActive(p.Body);
            out.push_back(c);
        }
        return true;
    }
}
