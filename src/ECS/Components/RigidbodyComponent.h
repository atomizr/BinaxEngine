#pragma once

namespace Binax
{
    enum class RigidbodyMotionType
    {
        Static,
        Kinematic,
        Dynamic
    };

    
    
    
    
    
    
    
    struct RigidbodyComponent
    {
        RigidbodyMotionType Motion = RigidbodyMotionType::Dynamic;

        float Mass           = 1.0f;
        float LinearDamping  = 0.05f;
        float AngularDamping = 0.05f;
        bool  UseGravity     = true;

        bool LockPositionX = false;
        bool LockPositionY = false;
        bool LockPositionZ = false;
        bool LockRotationX = false;
        bool LockRotationY = false;
        bool LockRotationZ = false;
    };
}