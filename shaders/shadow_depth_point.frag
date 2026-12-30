#version 460 core

uniform vec3  u_LightPos;
uniform float u_Far;
flat in uint v_RenderSide;

void main()
{
    if ((v_RenderSide == 0u && !gl_FrontFacing) ||
        (v_RenderSide == 1u &&  gl_FrontFacing))
        discard;
}
