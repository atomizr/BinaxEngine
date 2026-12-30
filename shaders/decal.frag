#version 460 core
#extension GL_ARB_bindless_texture : require

// Box-projected deferred decal. Reads the copied G-buffer and writes the
// blended normal / albedo / material back into the real G-buffer.

in vec2 v_UV;

layout(location = 1) out vec4 g_NormalA;
layout(location = 2) out vec4 g_Albedo_AO;
layout(location = 3) out vec4 g_Material;

uniform sampler2D u_PositionTexture;
uniform sampler2D u_NormalTexture;
uniform sampler2D u_AlbedoTexture;
uniform sampler2D u_MaterialTexture;

uniform mat4 u_Model;
uniform mat4 u_InvModel;
uniform vec4 u_DecalColor;        // rgb tint, a opacity
uniform vec4 u_DecalParams;       // x roughness, y metallic, z normal strength, w edge fade
uniform uint u_DecalAlbedoLo;
uniform uint u_DecalAlbedoHi;
uniform uint u_DecalNormalLo;
uniform uint u_DecalNormalHi;

void main()
{
    vec3 worldPos = texture(u_PositionTexture, v_UV).rgb;
    vec4 normalA  = texture(u_NormalTexture, v_UV);
    vec4 albedoAO = texture(u_AlbedoTexture, v_UV);
    vec4 mat      = texture(u_MaterialTexture, v_UV);

    // Sky, cleared pixels and unlit materials are not decal receivers.
    if (dot(worldPos, worldPos) < 1e-10 ||
        dot(normalA.rgb, normalA.rgb) < 1e-6 || normalA.a > 0.5)
        discard;

    vec3 local = (u_InvModel * vec4(worldPos, 1.0)).xyz;
    if (any(greaterThan(abs(local), vec3(0.5))))
        discard;

    vec3 edgeDist = vec3(0.5) - abs(local);
    float edge = min(min(edgeDist.x, edgeDist.y), edgeDist.z);
    float fade = smoothstep(0.0, max(u_DecalParams.w, 0.0001), edge);
    if (fade <= 0.0)
        discard;

    vec2 uv = vec2(local.x + 0.5, 0.5 - local.y);

    bool hasAlbedo = (u_DecalAlbedoLo != 0u || u_DecalAlbedoHi != 0u);
    vec4 decalTex = vec4(1.0);
    if (hasAlbedo)
        decalTex = texture(sampler2D(uvec2(u_DecalAlbedoLo, u_DecalAlbedoHi)), uv);

    vec3 decalColor = decalTex.rgb * u_DecalColor.rgb;
    float alpha = clamp(decalTex.a * u_DecalColor.a * fade, 0.0, 1.0);
    if (alpha <= 0.0)
        discard;

    vec3 N = normalize(normalA.rgb);

    bool hasNormal = (u_DecalNormalLo != 0u || u_DecalNormalHi != 0u);
    if (hasNormal)
    {
        vec3 n = texture(sampler2D(uvec2(u_DecalNormalLo, u_DecalNormalHi)), uv).rgb * 2.0 - 1.0;
        n.xy *= max(u_DecalParams.z, 0.0);
        n = normalize(n);

        // The decal's local +Z is the projector axis; X/Y span the decal face.
        mat3 rot = mat3(u_Model);
        vec3 tangent   = normalize(rot[0]);
        vec3 bitangent = normalize(rot[1]);
        vec3 projN     = normalize(rot[2]);
        vec3 decalN = normalize(tangent * n.x + bitangent * n.y + projN * n.z);
        N = normalize(mix(N, decalN, alpha));
    }

    g_NormalA   = vec4(N, normalA.a);
    g_Albedo_AO = vec4(mix(albedoAO.rgb, decalColor, alpha), albedoAO.a);
    g_Material  = vec4(mix(mat.r, clamp(u_DecalParams.y, 0.0, 1.0), alpha),
                       mix(mat.g, clamp(u_DecalParams.x, 0.04, 1.0), alpha),
                       mat.b,
                       mat.a);
}
