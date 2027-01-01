#include "Runtime/PlayerCamera.h"

#include <glm/gtc/matrix_transform.hpp>

namespace Binax
{
PlayerCamera::PlayerCamera(float aspectRatio, float fov, float nearPlane,
                           float farPlane)
    : m_FOV(fov), m_NearPlane(nearPlane), m_FarPlane(farPlane),
      m_AspectRatio(aspectRatio)
{
    UpdateMatrices();
}

void PlayerCamera::UpdateMatrices()
{
    const glm::quat normalized = glm::length(m_Orientation) > 1e-6f
        ? glm::normalize(m_Orientation)
        : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    m_ViewMatrix = glm::lookAt(
        m_Position,
        m_Position + normalized * glm::vec3(0.0f, 0.0f, -1.0f),
        normalized * glm::vec3(0.0f, 1.0f, 0.0f));
    m_ProjectionMatrix = glm::perspective(
        glm::radians(m_FOV), m_AspectRatio, m_NearPlane, m_FarPlane);
}
} // namespace Binax
