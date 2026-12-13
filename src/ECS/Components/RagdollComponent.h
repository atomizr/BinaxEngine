#pragma once
#include <string>

namespace Binax
{
struct RagdollComponent
{
bool  Enabled        = true;
bool  Active         = false;
float BlendInTime    = 0.15f;
float GetUpTime      = 0.8f;
float RadiusScale    = 0.25f;
float MinRadius      = 0.035f;
float TotalMass      = 65.0f;
float LinearDamping  = 0.10f;
float AngularDamping = 0.35f;
float Friction = 0.7f;
float JointLimitScale = 1.0f;
float JointFriction = 3.0f;
bool SelfCollision = true;
float CapsuleFill = 0.85f;
bool InheritVelocity = true;
float MaxInheritSpeed = 4.0f;
int MaxBodies = 16;
std::string BoneFilter;
};
}