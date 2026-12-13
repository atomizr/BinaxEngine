#pragma once
#include <glm/glm.hpp>

namespace Binax
{
    
    
    
    
    struct CapsuleColliderComponent
    {
        float     Radius      = 0.5f;
        float     HalfHeight  = 0.5f;
        glm::vec3 Offset      = glm::vec3(0.0f);
        bool      IsTrigger   = false;
        float     Friction    = 0.5f;
        float     Restitution = 0.0f;
    };
}