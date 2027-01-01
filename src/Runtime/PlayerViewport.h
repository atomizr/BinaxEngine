#pragma once

#include <cstdint>
#include <glm/glm.hpp>

namespace Binax
{
// The player renders into one off-screen LDR target and blits it directly to
// the swap chain.  No docks or editor panels are involved.
class PlayerViewport
{
public:
    PlayerViewport(uint32_t width, uint32_t height);
    ~PlayerViewport();

    void Resize(uint32_t width, uint32_t height);
    uint32_t GetFBO() const { return m_FBO; }
    glm::vec2 GetSize() const
    {
        return glm::vec2(static_cast<float>(m_Width), static_cast<float>(m_Height));
    }
    float GetAspect() const
    {
        return m_Height > 0 ? static_cast<float>(m_Width) /
                                  static_cast<float>(m_Height)
                            : 1.0f;
    }

private:
    uint32_t m_FBO = 0;
    uint32_t m_TextureID = 0;
    uint32_t m_RBO = 0;
    uint32_t m_Width = 0;
    uint32_t m_Height = 0;
};
} // namespace Binax
