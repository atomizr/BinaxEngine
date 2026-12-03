#include "Renderer/BonePaletteBuffer.h"
#include <glad/glad.h>

namespace Binax {

BonePaletteBuffer& BonePaletteBuffer::Get()
{
    static BonePaletteBuffer instance;
    return instance;
}

void BonePaletteBuffer::Upload(const std::vector<glm::mat4>& bones)
{
    m_Count = (uint32_t)bones.size();
    const uint32_t needed = (m_Count == 0) ? 1u : m_Count;
    if (m_SSBO == 0)
        glGenBuffers(1, &m_SSBO);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_SSBO);
    if (needed > m_Capacity)
    {
        uint32_t cap = (m_Capacity == 0) ? 256u : m_Capacity;
        while (cap < needed) cap *= 2;
        m_Capacity = cap;
        glBufferData(GL_SHADER_STORAGE_BUFFER,
            (GLsizeiptr)(m_Capacity * sizeof(glm::mat4)),
            nullptr, GL_DYNAMIC_DRAW);
    }
    if (m_Count > 0)
    {
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
            (GLsizeiptr)(m_Count * sizeof(glm::mat4)), bones.data());
    }
    else
    {
        const glm::mat4 identity(1.0f);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(glm::mat4), &identity);
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}

void BonePaletteBuffer::Clear()
{
    m_Count = 0;
    m_Capacity = 0;
    if (m_SSBO) { glDeleteBuffers(1, &m_SSBO); m_SSBO = 0; }
}

}