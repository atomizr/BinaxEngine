#pragma once
#include <glm/glm.hpp>
namespace Binax {
struct PlayerCameraComponent
{
float MouseSensitivity = 0.10f;
float PitchMin         = -89.0f;
float PitchMax         =  89.0f;
bool  InvertY          = false;
bool  FreeFly          = true;
float MoveSpeed        = 4.0f;
float SprintMultiplier = 2.0f;
float VerticalSpeed    = 3.0f;
float     Yaw          = 0.0f;
float     Pitch        = 0.0f;
bool      Initialized  = false;
bool      HasPrevMouse = false;
glm::vec2 PrevMouse{0.0f};
};
}