#version 460 core
#extension GL_ARB_bindless_texture : require

in vec2  v_Corner;
in vec2  v_TexCoord;
in float v_Life;
in float v_ViewDepth;
flat in uint v_EmitterIndex;

out vec4 FragColor;

struct ParticleEmitterGPU {
    mat4 Model;
    vec4 ShapeParams;
    vec4 ShapeExtents;
    vec4 Direction;
    vec4 LifeSpeed;
    vec4 GravityDrag;
    vec4 Turbulence;
    vec4 ColorStart;
    vec4 ColorMid;
    vec4 ColorEnd;
    vec4 SizeCurve;
    vec4 RotationParams;
    vec4 Collision;
    vec4 Misc;
    uvec4 Flags;
    uvec4 Range;
    uvec4 Texture;
    uvec4 Identity;
};

layout(std430, binding = 10) readonly buffer Emitters {
    ParticleEmitterGPU emitters[];
};

uniform sampler2D u_SceneDepth;
uniform vec2      u_Resolution;
uniform float     u_Near;
uniform float     u_Far;

float LinearizeDepth(float depth)
{
    const float z = depth * 2.0 - 1.0;
    return (2.0 * u_Near * u_Far) /
           (u_Far + u_Near - z * (u_Far - u_Near));
}

void main()
{
    ParticleEmitterGPU e = emitters[v_EmitterIndex];
    const float midPoint = clamp(e.SizeCurve.w, 0.001, 0.999);
    vec4 color;
    if (v_Life < midPoint)
        color = mix(e.ColorStart, e.ColorMid, v_Life / midPoint);
    else
        color = mix(e.ColorMid, e.ColorEnd,
                    (v_Life - midPoint) / (1.0 - midPoint));

    vec3 rgb = color.rgb;
    float shapeAlpha = 1.0;
    const uvec2 textureHandle = uvec2(e.Texture.xy);
    if (textureHandle != uvec2(0u, 0u))
    {
        const vec4 texel = texture(sampler2D(textureHandle), v_TexCoord);
        rgb *= texel.rgb;
        shapeAlpha = texel.a;
    }
    else
    {
        const float radius = length(v_Corner);
        if (radius > 1.0)
            discard;
        const float softness = clamp(e.Misc.w, 0.01, 1.0);
        shapeAlpha = smoothstep(1.0, 1.0 - softness, radius);
    }

    float alpha = color.a * shapeAlpha * max(e.Misc.x, 0.0);
    if (e.Flags.z != 0u)
    {
        const vec2 screenUV = gl_FragCoord.xy / max(u_Resolution, vec2(1.0));
        const float sceneDepth = LinearizeDepth(texture(u_SceneDepth, screenUV).r);
        const float soft = clamp((sceneDepth - v_ViewDepth) /
                                 max(e.Misc.y, 0.0001), 0.0, 1.0);
        alpha *= soft;
    }
    if (alpha <= 0.0001)
        discard;

    // Both modes use ONE, ONE_MINUS_SRC_ALPHA: premultiplied alpha for normal
    // blending, or alpha = 0 for additive blending.
    if (e.Flags.y == 1u)
        FragColor = vec4(rgb * alpha, 0.0);
    else
        FragColor = vec4(rgb * alpha, alpha);
}
