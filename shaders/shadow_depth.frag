#version 460 core

flat in uint v_RenderSide;

void main()
{
    if ((v_RenderSide == 0u && !gl_FrontFacing) ||
        (v_RenderSide == 1u &&  gl_FrontFacing))
        discard;
}
