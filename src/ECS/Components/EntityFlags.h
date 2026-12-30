#pragma once

namespace Binax {

struct EntityFlags
{
    bool Enabled = true;
    bool Static  = false;
    // Index into physics_layers.bxdata (0..31). The Jolt object layer of a
    // body is this value; changing it rebuilds the body.
    int  Layer   = 0;
};

}
