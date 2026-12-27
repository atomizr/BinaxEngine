#version 460 core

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

struct ParticleGPU {
    vec4 PositionAge;
    vec4 VelocityLife;
    vec4 Misc;
    uvec4 Meta;
};

layout(std430, binding = 10) readonly buffer Emitters {
    ParticleEmitterGPU emitters[];
};
layout(std430, binding = 11) readonly buffer Particles {
    ParticleGPU particles[];
};
layout(std430, binding = 12) readonly buffer VisibleParticles {
    uint visibleIndices[];
};

uniform mat4 u_View;
uniform mat4 u_Projection;

out vec2  v_Corner;
out vec2  v_TexCoord;
out float v_Life;
out float v_ViewDepth;
flat out uint v_EmitterIndex;

float SizeAt(ParticleEmitterGPU e, float t)
{
    if (t < e.SizeCurve.w)
    {
        const float k = clamp(t / max(e.SizeCurve.w, 0.001), 0.0, 1.0);
        return mix(e.SizeCurve.x, e.SizeCurve.y, k);
    }
    const float k = clamp((t - e.SizeCurve.w) /
                          max(1.0 - e.SizeCurve.w, 0.001), 0.0, 1.0);
    return mix(e.SizeCurve.y, e.SizeCurve.z, k);
}

void main()
{
    const uint particleIndex = visibleIndices[gl_InstanceID];
    ParticleGPU p = particles[particleIndex];
    ParticleEmitterGPU e = emitters[p.Meta.x];

    v_Corner = vec2(
        (gl_VertexID == 1 || gl_VertexID == 2 || gl_VertexID == 4) ? 1.0 : -1.0,
        (gl_VertexID == 2 || gl_VertexID == 4 || gl_VertexID == 5) ? 1.0 : -1.0);
    v_TexCoord = v_Corner * 0.5 + 0.5;
    v_EmitterIndex = p.Meta.x;
    v_Life = clamp(p.PositionAge.w / max(p.VelocityLife.w, 0.0001), 0.0, 1.0);

    const float size = SizeAt(e, v_Life);
    if (size <= 0.00001 || p.VelocityLife.w <= 0.0)
    {
        v_ViewDepth = 0.0;
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    const bool localSpace = e.Flags.x != 0u;
    const vec3 center = localSpace
        ? (e.Model * vec4(p.PositionAge.xyz, 1.0)).xyz
        : p.PositionAge.xyz;

    const vec3 cameraRight = normalize(vec3(u_View[0][0], u_View[1][0], u_View[2][0]));
    const vec3 cameraUp = normalize(vec3(u_View[0][1], u_View[1][1], u_View[2][1]));
    const float angle = p.Misc.x + p.Misc.y * p.PositionAge.w;
    const float cs = cos(angle);
    const float sn = sin(angle);
    const vec2 rotated = vec2(v_Corner.x * cs - v_Corner.y * sn,
                              v_Corner.x * sn + v_Corner.y * cs);
    const vec3 worldPos = center +
        (cameraRight * rotated.x + cameraUp * rotated.y) * (size * 0.5);

    v_ViewDepth = -(u_View * vec4(worldPos, 1.0)).z;
    gl_Position = u_Projection * u_View * vec4(worldPos, 1.0);
}
