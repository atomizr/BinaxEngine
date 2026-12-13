#pragma once
#include <Jolt/Jolt.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Binax::PhysicsConvert
{
    inline JPH::Vec3 ToJolt(const glm::vec3& v)
    {
        return JPH::Vec3(v.x, v.y, v.z);
    }

    inline glm::vec3 ToGlm(const JPH::Vec3& v)
    {
        return glm::vec3(v.GetX(), v.GetY(), v.GetZ());
    }

    inline JPH::Quat ToJolt(const glm::quat& q)
    {
        return JPH::Quat(q.x, q.y, q.z, q.w);
    }

    inline glm::quat ToGlm(const JPH::Quat& q)
    {
        return glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ());
    }
}