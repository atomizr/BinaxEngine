#pragma once
#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

namespace Binax {

class BonePaletteBuffer
{
public:
    static BonePaletteBuffer& Get();
    void Upload(const std::vector<glm::mat4>& bones);
    uint32_t GetSSBO() const     { return m_SSBO; }
    uint32_t GetCapacity() const { return m_Capacity; }
    uint32_t GetCount() const    { return m_Count; }
    void Clear();

private:
    BonePaletteBuffer() = default;
    uint32_t m_SSBO     = 0;
    uint32_t m_Capacity = 0;
    uint32_t m_Count    = 0;
};

}