#pragma once

#include <glm/glm.hpp>
#include <cstdint>

namespace Binax {

struct ReflectionProbeComponent
{
    glm::vec3 BoxExtents    = glm::vec3(5.0f);

    bool      Realtime      = false;
    bool      BoxProjection = true;
    bool      ReflectSkybox = true;
    uint32_t  Resolution    = 256;     

    uint32_t  ProbeIndex    = 0;
    bool      NeedsBake     = true;
};

}