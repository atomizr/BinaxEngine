#version 460 core

out vec4 FragColor;

uniform vec3  u_WireColor;
uniform float u_Opacity;

void main()
{
    FragColor = vec4(u_WireColor * u_Opacity, 1.0);
}