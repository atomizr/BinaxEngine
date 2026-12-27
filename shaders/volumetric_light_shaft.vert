#version 460 core

// Unit cone proxy: apex at origin, axis -Z, radius = -z.
layout(location = 0) in vec3 a_Position;

uniform mat4  u_View;
uniform mat4  u_Projection;
uniform mat4  u_ShaftWorld;
uniform float u_MaxDistance;
uniform float u_TanOuter;

void main()
{
    vec3 local = vec3(a_Position.x * u_TanOuter * u_MaxDistance,
                      a_Position.y * u_TanOuter * u_MaxDistance,
                      a_Position.z * u_MaxDistance);
    gl_Position = u_Projection * u_View * (u_ShaftWorld * vec4(local, 1.0));
}
