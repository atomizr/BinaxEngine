#pragma once

#include "Renderer/MeshLibrary.h"
#include <string>

namespace Binax {

struct MeshComponent
{
    MeshHandle  MeshId     = kInvalidMesh;
    
    
    std::string SourcePath;
};

}