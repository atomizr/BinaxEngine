#version 460 core

in  vec2 v_UV;
out vec4 FragColor;

#include "procedural_sky.glsl"

uniform mat4  u_InvViewProj;
uniform vec3  u_ProbePos;

void main()
{
    if (u_HasEnvironment == 0)
    {
        FragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    vec4 clip  = vec4(v_UV * 2.0 - 1.0, 1.0, 1.0);
    vec4 world = u_InvViewProj * clip;
    vec3 dir   = normalize(world.xyz / world.w - u_ProbePos);

    FragColor = vec4(SampleSky(dir), 1.0);
}
