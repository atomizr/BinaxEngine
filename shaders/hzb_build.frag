#version 460 core

// Hierarchical Z-buffer construction.
// Level 0 copies the previous frame's G-Buffer depth; every next level stores
// the maximum (farthest visible) depth of its 2x2 source texels.
in  vec2 v_UV;
out vec4 FragColor;

uniform sampler2D u_SrcTexture;
uniform vec2      u_SrcSize;
uniform int       u_IsDepthCopy;

void main()
{
    ivec2 p = ivec2(gl_FragCoord.xy);
    float d;

    if (u_IsDepthCopy != 0)
    {
        d = texelFetch(u_SrcTexture, p, 0).r;
    }
    else
    {
        ivec2 srcSize = ivec2(u_SrcSize);
        ivec2 maxCoord = srcSize - 1;
        ivec2 base = p * 2;

        float d00 = texelFetch(u_SrcTexture, min(base,                  maxCoord), 0).r;
        float d10 = texelFetch(u_SrcTexture, min(base + ivec2(1, 0),    maxCoord), 0).r;
        float d01 = texelFetch(u_SrcTexture, min(base + ivec2(0, 1),    maxCoord), 0).r;
        float d11 = texelFetch(u_SrcTexture, min(base + ivec2(1, 1),    maxCoord), 0).r;
        d = max(max(d00, d10), max(d01, d11));
    }

    FragColor = vec4(d, 0.0, 0.0, 1.0);
}
