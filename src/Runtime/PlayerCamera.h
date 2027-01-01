#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Binax
{
// Camera state used by the standalone player.  It deliberately has no input
// handling, gizmos, selection or other editor concerns; the player only feeds
// it the active scene camera each frame.
class PlayerCamera
{
public:
    PlayerCamera(float aspectRatio, float fov = 45.0f,
                 float nearPlane = 0.1f, float farPlane = 100.0f);

    void OnResize(float aspectRatio) { m_AspectRatio = aspectRatio; }
    void RefreshMatrices() { UpdateMatrices(); }

    const glm::mat4& GetViewMatrix() const { return m_ViewMatrix; }
    const glm::mat4& GetProjectionMatrix() const { return m_ProjectionMatrix; }
    const glm::vec3& GetPosition() const { return m_Position; }
    const glm::quat& GetOrientation() const { return m_Orientation; }
    float GetFOV() const { return m_FOV; }
    float GetNearPlane() const { return m_NearPlane; }
    float GetFarPlane() const { return m_FarPlane; }

    void SetPosition(const glm::vec3& position) { m_Position = position; }
    void SetOrientation(const glm::quat& orientation) { m_Orientation = orientation; }
    void SetFOV(float fov) { m_FOV = fov; }
    void SetNearFar(float nearPlane, float farPlane)
    {
        m_NearPlane = nearPlane;
        m_FarPlane = farPlane;
    }

private:
    void UpdateMatrices();

    glm::vec3 m_Position{0.0f, 0.0f, 3.0f};
    glm::quat m_Orientation{1.0f, 0.0f, 0.0f, 0.0f};
    float m_FOV = 45.0f;
    float m_NearPlane = 0.1f;
    float m_FarPlane = 100.0f;
    float m_AspectRatio = 1.0f;
    glm::mat4 m_ViewMatrix{1.0f};
    glm::mat4 m_ProjectionMatrix{1.0f};
};
} // namespace Binax
