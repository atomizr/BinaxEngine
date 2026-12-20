#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/MotionProperties.h>
#include <Jolt/Physics/Body/MotionQuality.h>
#include "Physics/PhysicsWorld.h"
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/TransformedShape.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include "Physics/PhysicsLayers.h"
#include "Physics/PhysicsShapeFactory.h"
#include "Physics/PhysicsConvert.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/PrevTransform.h"
#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/ParentComponent.h"
#include "ECS/Components/RigidbodyComponent.h"
#include "ECS/Components/BoxColliderComponent.h"
#include "ECS/Components/SphereColliderComponent.h"
#include "ECS/Components/CapsuleColliderComponent.h"
#include "Utils/Log.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <memory>
#include <thread>
#include <unordered_map>

namespace
{
    constexpr JPH::uint kMaxBodies = 4096;
    constexpr JPH::uint kNumBodyMutexes = 0;
    constexpr JPH::uint kMaxBodyPairs = 8192;
    constexpr JPH::uint kMaxContactConstraints = 8192;
    constexpr size_t kTempAllocatorSize = 10 * 1024 * 1024;
    const int kPhysicsThreads =
        std::max(1, static_cast<int>(std::thread::hardware_concurrency()) - 1);
    constexpr float kFixedDt = 1.0f / 60.0f;
    constexpr int kMaxSubSteps = 4;
    constexpr float kMaxFrameDelta = 0.1f;

    constexpr float kPoseEpsilon = 1e-4f;
    constexpr float kRotEpsilon = 1e-5f;

    void TraceImpl(const char *inFmt, ...)
    {
        char buffer[1024];
        va_list args;
        va_start(args, inFmt);
        vsnprintf(buffer, sizeof(buffer), inFmt, args);
        va_end(args);
        BINAX_LOG_INFO("Jolt: {}", buffer);
    }

#ifdef JPH_ENABLE_ASSERTS
    bool AssertFailedImpl(const char *inExpression, const char *inMessage,
                          const char *inFile, JPH::uint inLine)
    {
        BINAX_LOG_CRITICAL("Jolt assert: {} ({}) at {}:{}",
                           inExpression, inMessage ? inMessage : "", inFile, inLine);
        return false;
    }
#endif
}

namespace Binax
{
    namespace
    {
        struct BodyRecord
        {
            JPH::BodyID Id;
            uint64_t Signature = 0;
            glm::vec3 LastPos{0.0f};
            glm::quat LastRot{1.0f, 0.0f, 0.0f, 0.0f};
            RigidbodyMotionType Motion = RigidbodyMotionType::Static;
        };

        struct PoseSnapshot
        {
            glm::vec3 Position{0.0f};
            glm::quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
        };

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

        void HashVec3(uint64_t &h, const glm::vec3 &v)
        {
            HashFloat(h, v.x);
            HashFloat(h, v.y);
            HashFloat(h, v.z);
        }

        void HashBool(uint64_t &h, bool b)
        {
            HashU32(h, b ? 1u : 0u);
        }

        bool IsEntityEnabled(entt::registry &reg, entt::entity e)
        {
            return !reg.any_of<EntityFlags>(e) || reg.get<EntityFlags>(e).Enabled;
        }

        bool HasAnyCollider(entt::registry &reg, entt::entity e)
        {
            return reg.any_of<BoxColliderComponent>(e) ||
                   reg.any_of<CapsuleColliderComponent>(e) ||
                   reg.any_of<SphereColliderComponent>(e);
        }

        bool IsRootEntity(entt::registry &reg, entt::entity e)
        {
            const auto *pc = reg.try_get<ParentComponent>(e);
            return !pc || pc->Parent == entt::null || !reg.valid(pc->Parent);
        }

        
        RigidbodyMotionType MotionOf(entt::registry &reg, entt::entity e)
        {
            const auto *rb = reg.try_get<RigidbodyComponent>(e);
            return rb ? rb->Motion : RigidbodyMotionType::Static;
        }

        bool WantsBody(entt::registry &reg, entt::entity e)
        {
            return reg.valid(e) &&
                   reg.all_of<Transform>(e) &&
                   HasAnyCollider(reg, e) &&
                   IsEntityEnabled(reg, e) &&
                   IsRootEntity(reg, e);
        }

        uint64_t ComputeSignature(entt::registry &reg, entt::entity e)
        {
            uint64_t h = 1469598103934665603ull;

            const auto &tr = reg.get<Transform>(e);
            const auto *rb = reg.try_get<RigidbodyComponent>(e);

            HashBool(h, rb != nullptr);
            HashU32(h, static_cast<uint32_t>(MotionOf(reg, e)));

            if (rb)
            {
                HashFloat(h, rb->Mass);
                HashFloat(h, rb->LinearDamping);
                HashFloat(h, rb->AngularDamping);
                HashBool(h, rb->UseGravity);

                uint32_t locks = 0;
                if (rb->LockPositionX)
                    locks |= 1u << 0;
                if (rb->LockPositionY)
                    locks |= 1u << 1;
                if (rb->LockPositionZ)
                    locks |= 1u << 2;
                if (rb->LockRotationX)
                    locks |= 1u << 3;
                if (rb->LockRotationY)
                    locks |= 1u << 4;
                if (rb->LockRotationZ)
                    locks |= 1u << 5;
                HashU32(h, locks);
            }

            HashVec3(h, tr.Scale);

            if (const auto *c = reg.try_get<BoxColliderComponent>(e))
            {
                HashU32(h, 1u);
                HashVec3(h, c->HalfExtents);
                HashVec3(h, c->Offset);
                HashBool(h, c->IsTrigger);
                HashFloat(h, c->Friction);
                HashFloat(h, c->Restitution);
            }
            else if (const auto *c = reg.try_get<CapsuleColliderComponent>(e))
            {
                HashU32(h, 2u);
                HashFloat(h, c->Radius);
                HashFloat(h, c->HalfHeight);
                HashVec3(h, c->Offset);
                HashBool(h, c->IsTrigger);
                HashFloat(h, c->Friction);
                HashFloat(h, c->Restitution);
            }
            else if (const auto *c = reg.try_get<SphereColliderComponent>(e))
            {
                HashU32(h, 3u);
                HashFloat(h, c->Radius);
                HashVec3(h, c->Offset);
                HashBool(h, c->IsTrigger);
                HashFloat(h, c->Friction);
                HashFloat(h, c->Restitution);
            }
            else
            {
                HashU32(h, 0u);
            }

            return h;
        }

        bool PoseChangedExternally(const Transform &tr, const BodyRecord &rec)
        {
            const glm::vec3 dp = tr.Position - rec.LastPos;
            if (glm::dot(dp, dp) > kPoseEpsilon * kPoseEpsilon)
                return true;
            const float d = std::abs(glm::dot(tr.Rotation, rec.LastRot));
            return d < 1.0f - kRotEpsilon;
        }
    }

    struct PhysicsWorld::Impl
    {
        PhysicsLayers::BPLayerInterfaceImpl BPInterface;
        PhysicsLayers::ObjectVsBroadPhaseLayerFilterImpl ObjectVsBPFilter;
        PhysicsLayers::ObjectLayerPairFilterImpl ObjectPairFilter;
        std::unique_ptr<JPH::TempAllocatorImpl> TempAllocator;
        std::unique_ptr<JPH::JobSystemThreadPool> JobSystem;
        JPH::PhysicsSystem Physics;
        bool Initialized = false;
        std::unordered_map<entt::entity, BodyRecord> Bodies;
        std::unordered_map<entt::entity, PoseSnapshot> Snapshot;
        bool Simulating = false;
        float Accumulator = 0.0f;
        float LastStepMs = 0.0f;
    };

    PhysicsWorld &PhysicsWorld::Get()
    {
        static PhysicsWorld instance;
        return instance;
    }

    PhysicsWorld::PhysicsWorld() = default;

    PhysicsWorld::~PhysicsWorld()
    {
        Shutdown();
    }

    bool PhysicsWorld::IsInitialized() const
    {
        return m_Impl && m_Impl->Initialized;
    }

    bool PhysicsWorld::Init()
    {
        if (m_Impl && m_Impl->Initialized)
            return true;

        JPH::RegisterDefaultAllocator();
        JPH::Trace = TraceImpl;
        JPH_IF_ENABLE_ASSERTS(JPH::AssertFailed = AssertFailedImpl;)

        if (JPH::Factory::sInstance == nullptr)
            JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();

        m_Impl = std::make_unique<Impl>();
        m_Impl->TempAllocator = std::make_unique<JPH::TempAllocatorImpl>(kTempAllocatorSize);
        m_Impl->JobSystem = std::make_unique<JPH::JobSystemThreadPool>(
            JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, kPhysicsThreads);

        m_Impl->Physics.Init(
            kMaxBodies, kNumBodyMutexes, kMaxBodyPairs, kMaxContactConstraints,
            m_Impl->BPInterface, m_Impl->ObjectVsBPFilter, m_Impl->ObjectPairFilter);

        m_Impl->Physics.SetGravity(JPH::Vec3(0.0f, -9.81f, 0.0f));
        m_Impl->Physics.OptimizeBroadPhase();

        m_Impl->Initialized = true;
        BINAX_LOG_INFO("PhysicsWorld: Jolt initialized (SSE2, {} worker threads + main, max {} bodies)",
                       kPhysicsThreads, kMaxBodies);
        return true;
    }

    void PhysicsWorld::Shutdown()
    {
        if (!m_Impl)
            return;

        m_Impl.reset();

        if (JPH::Factory::sInstance != nullptr)
        {
            delete JPH::Factory::sInstance;
            JPH::Factory::sInstance = nullptr;
        }

        BINAX_LOG_INFO("PhysicsWorld: shutdown");
    }

    bool PhysicsWorld::IsSimulating() const
    {
        return m_Impl && m_Impl->Simulating;
    }

    uint32_t PhysicsWorld::GetBodyCount() const
    {
        return m_Impl ? static_cast<uint32_t>(m_Impl->Bodies.size()) : 0u;
    }

    float PhysicsWorld::GetLastStepMs() const
    {
        return m_Impl ? m_Impl->LastStepMs : 0.0f;
    }

    bool PhysicsWorld::GetBodyVelocity(entt::entity entity, glm::vec3 &outVelocity) const
    {
        if (!m_Impl || !m_Impl->Simulating)
            return false;
        const auto it = m_Impl->Bodies.find(entity);
        if (it == m_Impl->Bodies.end())
            return false;
        const JPH::Vec3 v = m_Impl->Physics.GetBodyInterface().GetLinearVelocity(it->second.Id);
        outVelocity = PhysicsConvert::ToGlm(v);
        return true;
    }

    bool PhysicsWorld::IsBodyAwake(entt::entity entity) const
    {
        if (!m_Impl || !m_Impl->Simulating)
            return false;
        const auto it = m_Impl->Bodies.find(entity);
        if (it == m_Impl->Bodies.end())
            return false;
        return m_Impl->Physics.GetBodyInterface().IsActive(it->second.Id);
    }
    bool PhysicsWorld::AddImpulse(entt::entity entity, const glm::vec3 &impulse)
    {
        if (!m_Impl || !m_Impl->Simulating)
            return false;
        const auto it = m_Impl->Bodies.find(entity);
        if (it == m_Impl->Bodies.end())
            return false;
        if (it->second.Motion != RigidbodyMotionType::Dynamic)
            return false;
        JPH::BodyInterface &bi = m_Impl->Physics.GetBodyInterface();
        bi.ActivateBody(it->second.Id);
        bi.AddImpulse(it->second.Id, PhysicsConvert::ToJolt(impulse));
        return true;
    }
    bool PhysicsWorld::SetBodyVelocity(entt::entity entity, const glm::vec3 &velocity)
    {
        if (!m_Impl || !m_Impl->Simulating)
            return false;
        const auto it = m_Impl->Bodies.find(entity);
        if (it == m_Impl->Bodies.end())
            return false;
        if (it->second.Motion != RigidbodyMotionType::Dynamic)
            return false;
        JPH::BodyInterface &bi = m_Impl->Physics.GetBodyInterface();
        bi.ActivateBody(it->second.Id);
        bi.SetLinearVelocity(it->second.Id, PhysicsConvert::ToJolt(velocity));
        return true;
    }
    bool PhysicsWorld::AddForce(entt::entity entity, const glm::vec3 &force)
    {
        if (!m_Impl || !m_Impl->Simulating)
            return false;
        const auto it = m_Impl->Bodies.find(entity);
        if (it == m_Impl->Bodies.end())
            return false;
        if (it->second.Motion != RigidbodyMotionType::Dynamic)
            return false;
        JPH::BodyInterface &bi = m_Impl->Physics.GetBodyInterface();
        bi.ActivateBody(it->second.Id);
        bi.AddForce(it->second.Id, PhysicsConvert::ToJolt(force));
        return true;
    }
    bool PhysicsWorld::AddTorque(entt::entity entity, const glm::vec3 &torque)
    {
        if (!m_Impl || !m_Impl->Simulating)
            return false;
        const auto it = m_Impl->Bodies.find(entity);
        if (it == m_Impl->Bodies.end())
            return false;
        if (it->second.Motion != RigidbodyMotionType::Dynamic)
            return false;
        JPH::BodyInterface &bi = m_Impl->Physics.GetBodyInterface();
        bi.ActivateBody(it->second.Id);
        bi.AddTorque(it->second.Id, PhysicsConvert::ToJolt(torque));
        return true;
    }
    bool PhysicsWorld::GetAngularVelocity(entt::entity entity, glm::vec3 &outVelocity) const
    {
        if (!m_Impl || !m_Impl->Simulating)
            return false;
        const auto it = m_Impl->Bodies.find(entity);
        if (it == m_Impl->Bodies.end())
            return false;
        outVelocity = PhysicsConvert::ToGlm(
            m_Impl->Physics.GetBodyInterface().GetAngularVelocity(it->second.Id));
        return true;
    }
    bool PhysicsWorld::SetAngularVelocity(entt::entity entity, const glm::vec3 &velocity)
    {
        if (!m_Impl || !m_Impl->Simulating)
            return false;
        const auto it = m_Impl->Bodies.find(entity);
        if (it == m_Impl->Bodies.end())
            return false;
        if (it->second.Motion != RigidbodyMotionType::Dynamic)
            return false;
        JPH::BodyInterface &bi = m_Impl->Physics.GetBodyInterface();
        bi.ActivateBody(it->second.Id);
        bi.SetAngularVelocity(it->second.Id, PhysicsConvert::ToJolt(velocity));
        return true;
    }
    bool PhysicsWorld::Raycast(const glm::vec3 &origin, const glm::vec3 &direction,
                               float maxDistance, PhysicsRayHit &outHit) const
    {
        return Raycast(origin, direction, maxDistance, outHit, entt::null);
    }
    bool PhysicsWorld::Raycast(const glm::vec3 &origin, const glm::vec3 &direction,
                               float maxDistance, PhysicsRayHit &outHit, entt::entity ignoreEntity) const
    {
        outHit = PhysicsRayHit{};
        if (!m_Impl || !m_Impl->Simulating)
            return false;
        const float len = glm::length(direction);
        if (len < 1e-6f || maxDistance <= 0.0f)
            return false;
        const glm::vec3 dir = direction / len;
        const JPH::RRayCast ray(
            PhysicsConvert::ToJolt(origin),
            PhysicsConvert::ToJolt(dir * maxDistance));
        JPH::RayCastResult result;
        JPH::BodyID ignoreId;
        if (ignoreEntity != entt::null)
        {
            const auto it = m_Impl->Bodies.find(ignoreEntity);
            if (it != m_Impl->Bodies.end())
                ignoreId = it->second.Id;
        }
        const JPH::IgnoreSingleBodyFilter bodyFilter(ignoreId);
        if (!m_Impl->Physics.GetNarrowPhaseQuery().CastRay(
                ray, result, {}, {}, bodyFilter))
            return false;
        JPH::BodyInterface &bi = m_Impl->Physics.GetBodyInterface();
        const JPH::Vec3 point = ray.GetPointOnRay(result.mFraction);
        outHit.Point = PhysicsConvert::ToGlm(point);
        const JPH::TransformedShape hitShape = bi.GetTransformedShape(result.mBodyID);
        const glm::vec3 hitNormal = PhysicsConvert::ToGlm(
            hitShape.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
        const float normalLen2 = glm::dot(hitNormal, hitNormal);
        outHit.Normal = (normalLen2 > 1e-12f)
                            ? (hitNormal / std::sqrt(normalLen2))
                            : -dir;
        outHit.Distance = result.mFraction * maxDistance;
        outHit.Entity = static_cast<entt::entity>(
            static_cast<uint32_t>(bi.GetUserData(result.mBodyID)));
        return true;
    }
    void *PhysicsWorld::GetNativePhysicsSystem()
    {
        return (m_Impl && m_Impl->Initialized)
                   ? static_cast<void *>(&m_Impl->Physics)
                   : nullptr;
    }
    void PhysicsWorld::StartSimulation(entt::registry &registry)
    {
        if (!m_Impl || !m_Impl->Initialized || m_Impl->Simulating)
            return;

        m_Impl->Snapshot.clear();
        uint32_t nStatic = 0, nKinematic = 0, nDynamic = 0, nSensor = 0;

        auto view = registry.view<Transform>();
        for (const entt::entity e : view)
        {
            if (!WantsBody(registry, e))
                continue;

            const auto &tr = registry.get<Transform>(e);
            PoseSnapshot snap;
            snap.Position = tr.Position;
            snap.Rotation = tr.Rotation;
            m_Impl->Snapshot.emplace(e, snap);

            switch (MotionOf(registry, e))
            {
            case RigidbodyMotionType::Static:
                ++nStatic;
                break;
            case RigidbodyMotionType::Kinematic:
                ++nKinematic;
                break;
            case RigidbodyMotionType::Dynamic:
                ++nDynamic;
                break;
            }

            if (const auto *c = registry.try_get<BoxColliderComponent>(e))
            {
                if (c->IsTrigger)
                    ++nSensor;
            }
            else if (const auto *c = registry.try_get<CapsuleColliderComponent>(e))
            {
                if (c->IsTrigger)
                    ++nSensor;
            }
            else if (const auto *c = registry.try_get<SphereColliderComponent>(e))
            {
                if (c->IsTrigger)
                    ++nSensor;
            }
        }

        m_Impl->Simulating = true;
        m_Impl->Accumulator = 0.0f;
        m_Impl->LastStepMs = 0.0f;

        BINAX_LOG_INFO("PhysicsWorld: PLAY - {} static, {} kinematic, {} dynamic "
                       "({} triggers, will NOT block)",
                       nStatic, nKinematic, nDynamic, nSensor);

        if (nStatic + nKinematic + nDynamic == 0)
            BINAX_LOG_WARN("PhysicsWorld: no colliders found - add a Collider component "
                           "to your objects (Rigidbody is optional, collider-only = static)");
    }

    void PhysicsWorld::StopSimulation(entt::registry &registry)
    {
        if (!m_Impl || !m_Impl->Simulating)
            return;

        JPH::BodyInterface &bi = m_Impl->Physics.GetBodyInterface();
        for (auto &entry : m_Impl->Bodies)
        {
            bi.RemoveBody(entry.second.Id);
            bi.DestroyBody(entry.second.Id);
        }
        m_Impl->Bodies.clear();

        uint32_t restored = 0;
        for (const auto &[e, snap] : m_Impl->Snapshot)
        {
            if (!registry.valid(e) || !registry.all_of<Transform>(e))
                continue;
            auto &tr = registry.get<Transform>(e);
            tr.Position = snap.Position;
            tr.Rotation = snap.Rotation;
            registry.get_or_emplace<PrevTransform>(e).Valid = false;
            ++restored;
        }
        m_Impl->Snapshot.clear();

        m_Impl->Simulating = false;
        m_Impl->Accumulator = 0.0f;
        m_Impl->LastStepMs = 0.0f;

        BINAX_LOG_INFO("PhysicsWorld: STOP - scene restored ({} transforms)", restored);
    }

    void PhysicsWorld::Step(entt::registry &registry, float deltaTime)
    {
        if (!m_Impl || !m_Impl->Initialized || !m_Impl->Simulating)
            return;

        Impl &impl = *m_Impl;
        JPH::BodyInterface &bi = impl.Physics.GetBodyInterface();

        auto destroyRecord = [&](BodyRecord &rec)
        {
            bi.RemoveBody(rec.Id);
            bi.DestroyBody(rec.Id);
        };

        auto createBody = [&](entt::entity e) -> bool
        {
            bool isTrigger = false;
            JPH::ShapeRefC shape = PhysicsShapeFactory::BuildShape(registry, e, isTrigger);
            if (shape.GetPtr() == nullptr)
                return false;

            const auto &tr = registry.get<Transform>(e);
            const auto *rb = registry.try_get<RigidbodyComponent>(e);
            const RigidbodyMotionType motionKind = MotionOf(registry, e);

            JPH::EMotionType motion = JPH::EMotionType::Static;
            switch (motionKind)
            {
            case RigidbodyMotionType::Static:
                motion = JPH::EMotionType::Static;
                break;
            case RigidbodyMotionType::Kinematic:
                motion = JPH::EMotionType::Kinematic;
                break;
            case RigidbodyMotionType::Dynamic:
                motion = JPH::EMotionType::Dynamic;
                break;
            }

            const JPH::ObjectLayer layer =
                (motion == JPH::EMotionType::Static)
                    ? PhysicsLayers::Layers::NON_MOVING
                    : PhysicsLayers::Layers::MOVING;

            JPH::BodyCreationSettings bcs(
                shape,
                PhysicsConvert::ToJolt(tr.Position),
                PhysicsConvert::ToJolt(tr.Rotation),
                motion,
                layer);

            bcs.mIsSensor = isTrigger;
            bcs.mUserData = static_cast<uint64_t>(entt::to_integral(e));
            bcs.mCollideKinematicVsNonDynamic = (motion == JPH::EMotionType::Kinematic);
            if (motion == JPH::EMotionType::Dynamic)
            {
                bcs.mOverrideMassProperties =
                    JPH::EOverrideMassProperties::CalculateInertia;
                bcs.mMassPropertiesOverride.mMass =
                    std::max(rb ? rb->Mass : 1.0f, 0.001f);
                bcs.mLinearDamping = std::max(rb ? rb->LinearDamping : 0.05f, 0.0f);
                bcs.mAngularDamping = std::max(rb ? rb->AngularDamping : 0.05f, 0.0f);
                bcs.mGravityFactor = (!rb || rb->UseGravity) ? 1.0f : 0.0f;

                
                bcs.mMotionQuality = JPH::EMotionQuality::LinearCast;

                uint32_t allowed = static_cast<uint32_t>(JPH::EAllowedDOFs::All);
                if (rb)
                {
                    if (rb->LockPositionX)
                        allowed &= ~static_cast<uint32_t>(JPH::EAllowedDOFs::TranslationX);
                    if (rb->LockPositionY)
                        allowed &= ~static_cast<uint32_t>(JPH::EAllowedDOFs::TranslationY);
                    if (rb->LockPositionZ)
                        allowed &= ~static_cast<uint32_t>(JPH::EAllowedDOFs::TranslationZ);
                    if (rb->LockRotationX)
                        allowed &= ~static_cast<uint32_t>(JPH::EAllowedDOFs::RotationX);
                    if (rb->LockRotationY)
                        allowed &= ~static_cast<uint32_t>(JPH::EAllowedDOFs::RotationY);
                    if (rb->LockRotationZ)
                        allowed &= ~static_cast<uint32_t>(JPH::EAllowedDOFs::RotationZ);
                }
                bcs.mAllowedDOFs = static_cast<JPH::EAllowedDOFs>(allowed);
            }

            const JPH::BodyID id = bi.CreateAndAddBody(bcs, JPH::EActivation::Activate);
            if (id.IsInvalid())
            {
                BINAX_LOG_ERROR("PhysicsWorld: failed to create body for entity {}",
                                static_cast<uint32_t>(e));
                return false;
            }

            BodyRecord rec;
            rec.Id = id;
            rec.Signature = ComputeSignature(registry, e);
            rec.LastPos = tr.Position;
            rec.LastRot = tr.Rotation;
            rec.Motion = motionKind;
            impl.Bodies[e] = rec;

            registry.get_or_emplace<PrevTransform>(e).Valid = false;
            return true;
        };

        for (auto it = impl.Bodies.begin(); it != impl.Bodies.end();)
        {
            const entt::entity e = it->first;

            if (!WantsBody(registry, e))
            {
                destroyRecord(it->second);
                it = impl.Bodies.erase(it);
                continue;
            }

            if (ComputeSignature(registry, e) != it->second.Signature)
            {
                destroyRecord(it->second);
                it = impl.Bodies.erase(it);
                continue;
            }

            ++it;
        }

        auto view = registry.view<Transform>();
        for (const entt::entity e : view)
        {
            if (impl.Bodies.find(e) != impl.Bodies.end())
                continue;
            if (!WantsBody(registry, e))
                continue;
            createBody(e);
        }

        for (auto &entry : impl.Bodies)
        {
            const entt::entity e = entry.first;
            BodyRecord &rec = entry.second;
            auto &tr = registry.get<Transform>(e);

            if (rec.Motion == RigidbodyMotionType::Kinematic)
                continue;
            if (!PoseChangedExternally(tr, rec))
                continue;

            const JPH::EActivation activation =
                (rec.Motion == RigidbodyMotionType::Dynamic)
                    ? JPH::EActivation::Activate
                    : JPH::EActivation::DontActivate;

            bi.SetPositionAndRotation(rec.Id,
                                      PhysicsConvert::ToJolt(tr.Position),
                                      PhysicsConvert::ToJolt(tr.Rotation),
                                      activation);

            if (rec.Motion == RigidbodyMotionType::Dynamic)
            {
                bi.SetLinearVelocity(rec.Id, JPH::Vec3::sZero());
                bi.SetAngularVelocity(rec.Id, JPH::Vec3::sZero());
                registry.get_or_emplace<PrevTransform>(e).Valid = false;
            }

            rec.LastPos = tr.Position;
            rec.LastRot = tr.Rotation;
        }

        impl.Accumulator += std::min(deltaTime, kMaxFrameDelta);

        const auto timeBegin = std::chrono::steady_clock::now();
        int steps = 0;
        while (impl.Accumulator >= kFixedDt && steps < kMaxSubSteps)
        {
            for (auto &entry : impl.Bodies)
            {
                BodyRecord &rec = entry.second;
                if (rec.Motion != RigidbodyMotionType::Kinematic)
                    continue;
                const auto &tr = registry.get<Transform>(entry.first);
                bi.MoveKinematic(rec.Id,
                                 PhysicsConvert::ToJolt(tr.Position),
                                 PhysicsConvert::ToJolt(tr.Rotation),
                                 kFixedDt);
                rec.LastPos = tr.Position;
                rec.LastRot = tr.Rotation;
            }

            impl.Physics.Update(kFixedDt, 1,
                                impl.TempAllocator.get(), impl.JobSystem.get());
            impl.Accumulator -= kFixedDt;
            ++steps;
        }
        if (steps >= kMaxSubSteps)
            impl.Accumulator = 0.0f;

        const auto timeEnd = std::chrono::steady_clock::now();
        impl.LastStepMs = std::chrono::duration<float, std::milli>(timeEnd - timeBegin).count();

        for (auto &entry : impl.Bodies)
        {
            BodyRecord &rec = entry.second;
            if (rec.Motion != RigidbodyMotionType::Dynamic)
                continue;
            auto &tr = registry.get<Transform>(entry.first);
            tr.Position = PhysicsConvert::ToGlm(JPH::Vec3(bi.GetPosition(rec.Id)));
            tr.Rotation = PhysicsConvert::ToGlm(bi.GetRotation(rec.Id));
            rec.LastPos = tr.Position;
            rec.LastRot = tr.Rotation;
        }
    }
}