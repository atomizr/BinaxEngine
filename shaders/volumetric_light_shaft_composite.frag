#version 460 core

// Depth-aware bilateral upsample of the (possibly reduced resolution) shaft
// buffer, blended additively into the HDR target before TAA / tonemapping.
in  vec2 v_UV;
out vec4 FragColor;

uniform sampler2D u_ShaftTexture;
uniform sampler2D u_PositionTexture;
uniform mat4  u_ViewMatrix;
uniform vec2  u_ShaftSize;
uniform float u_DepthSigma;

void main()
{
    vec2 texel  = 1.0 / u_ShaftSize;
    vec2 scaled = v_UV * u_ShaftSize - 0.5;
    vec2 baseUV = (floor(scaled) + 0.5) / u_ShaftSize;
    vec2 fracUV = fract(scaled);

    vec2 uvs[4] = vec2[4](
        baseUV,
        baseUV + vec2(texel.x, 0.0),
        baseUV + vec2(0.0, texel.y),
        baseUV + texel
    );
    float bilinW[4] = float[4](
        (1.0 - fracUV.x) * (1.0 - fracUV.y),
        fracUV.x * (1.0 - fracUV.y),
        (1.0 - fracUV.x) * fracUV.y,
        fracUV.x * fracUV.y
    );

    float centerViewZ = -(u_ViewMatrix *
                          vec4(texture(u_PositionTexture, v_UV).rgb, 1.0)).z;
    float sigma  = max(u_DepthSigma, 1e-4);
    float inv2s2 = 1.0 / (2.0 * sigma * sigma);

    vec3  sum  = vec3(0.0);
    float wsum = 0.0;

    for (int i = 0; i < 4; ++i)
    {
        vec3 sampleWorld = texture(u_PositionTexture, uvs[i]).rgb;
        float sampleViewZ = -(u_ViewMatrix * vec4(sampleWorld, 1.0)).z;
        float dz = sampleViewZ - centerViewZ;
        float w  = bilinW[i] * exp(-dz * dz * inv2s2);
        sum  += texture(u_ShaftTexture, uvs[i]).rgb * w;
        wsum += w;
    }

    if (wsum < 1e-6)
    {
        FragColor = vec4(0.0);
        return;
    }

    FragColor = vec4(max(sum / wsum, vec3(0.0)), 1.0);
}
