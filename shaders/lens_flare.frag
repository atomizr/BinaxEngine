#version 460 core

in  vec2 v_UV;
out vec4 FragColor;

uniform sampler2D u_SceneDepth;
uniform vec2  u_Resolution;
uniform float u_Aspect;
uniform int   u_FlareCount;

// xy = screen UV, z = light depth, w = size multiplier
uniform vec4 u_FlarePosSize[16];
// rgb = tint * light colour * intensity, a = occlusion strength (0..1)
uniform vec4 u_FlareColor[16];
// x = ghost intensity, y = halo intensity, z = ghost count, w = directional
uniform vec4 u_FlareParams[16];

const int kMaxGhosts = 8;

vec3 GhostTint(int index)
{
    if (index == 0) return vec3(1.00, 0.78, 0.52);
    if (index == 1) return vec3(0.55, 0.85, 1.00);
    if (index == 2) return vec3(1.00, 0.62, 0.84);
    if (index == 3) return vec3(0.62, 1.00, 0.72);
    if (index == 4) return vec3(1.00, 0.90, 0.55);
    if (index == 5) return vec3(0.62, 0.72, 1.00);
    if (index == 6) return vec3(0.95, 0.65, 1.00);
    return vec3(1.00, 0.74, 0.62);
}

// Five-tap depth test at the light's screen position.  A directional light is
// at infinity, so only pixels that still hold the cleared sky depth are visible.
float FlareVisibility(vec2 uv, float lightDepth, float radiusPx, float occlusion)
{
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0)
        return 0.0;

    const vec2 offsets[5] = vec2[5](
        vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(-1.0, 0.0),
        vec2(0.0, 1.0), vec2(0.0, -1.0));

    const vec2 texel = 1.0 / u_Resolution;
    float visible = 0.0;
    for (int i = 0; i < 5; ++i)
    {
        const vec2 tap = uv + offsets[i] * texel * radiusPx;
        const float sceneDepth = texture(u_SceneDepth, clamp(tap, vec2(0.0), vec2(1.0))).r;
        float tapVisible;
        if (lightDepth > 0.9999)
            tapVisible = smoothstep(0.9999, 1.0, sceneDepth);
        else
            tapVisible = smoothstep(lightDepth - 0.0020, lightDepth + 0.0010, sceneDepth);
        visible += tapVisible;
    }
    visible *= 0.2;
    return mix(1.0, visible, clamp(occlusion, 0.0, 1.0));
}

void main()
{
    vec3 flare = vec3(0.0);
    const float pixel = 1.5 / u_Resolution.y;
    const vec2 screenCenter = vec2(0.5);

    for (int i = 0; i < 16; ++i)
    {
        if (i >= u_FlareCount)
            break;

        const vec4 posSize   = u_FlarePosSize[i];
        const vec4 color     = u_FlareColor[i];
        const vec4 params    = u_FlareParams[i];
        const vec2 source    = posSize.xy;
        const float size     = max(posSize.w, 0.05);
        const bool directional = params.w > 0.5;
        const float baseRadius = (directional ? 0.060 : 0.024) * size;

        const float visibility = FlareVisibility(posSize.xy, posSize.z,
                                                 baseRadius * u_Resolution.y * 0.35,
                                                 color.a);
        if (visibility <= 0.0001)
            continue;

        const vec2 delta = (v_UV - source) * vec2(u_Aspect, 1.0);
        const float radius = length(delta);
        const float halo = max(params.y, 0.0);
        const float ghost = max(params.x, 0.0);
        const float ghostCount = clamp(params.z, 0.0, 8.0);

        // Bright core and a crisp-but-antialiased edge.
        const float core = exp(-radius * radius /
                               max(2.0 * baseRadius * baseRadius * 0.30, 1e-8));
        const float coreDisc = 1.0 -
            smoothstep(max(baseRadius * 0.70 - pixel, 0.0),
                       baseRadius * 1.05 + pixel, radius);
        flare += color.rgb * (core * 0.78 + coreDisc * 0.30) * visibility;

        if (halo > 0.0)
        {
            const float ringRadius = baseRadius * 1.75;
            const float ring = exp(-pow((radius - ringRadius) /
                                       (baseRadius * 0.18 + pixel), 2.0));
            const float outerRing = exp(-pow((radius - ringRadius * 1.85) /
                                            (baseRadius * 0.26 + pixel), 2.0));
            const float glow = exp(-radius / max(baseRadius * 1.45, 1e-4)) * 0.14;
            const float streak =
                exp(-abs(delta.y) / (baseRadius * 0.045 + pixel)) *
                exp(-abs(delta.x) / (baseRadius * 4.5));
            flare += color.rgb * (ring * 0.34 + outerRing * 0.11 +
                                   glow + streak * 0.30) * halo * visibility;
        }

        // Secondary aperture ghosts along the light -> screen-centre axis.
        // Values extrapolate past the centre to the opposite side of the image.
        for (int j = 0; j < kMaxGhosts; ++j)
        {
            if (float(j) >= ghostCount)
                break;
            const float seed = fract(sin(float(j + 1) * 12.9898) * 43758.5453);
            const float t = 0.30 + 0.28 * float(j);
            const vec2 ghostCenter = mix(source, screenCenter, t);
            const float ghostRadius = baseRadius * mix(0.55, 1.50, seed);
            const vec2 gd = (v_UV - ghostCenter) * vec2(u_Aspect, 1.0);
            const float gr = length(gd);
            const float ghostDisc = 1.0 -
                smoothstep(max(ghostRadius - pixel, 0.0),
                           ghostRadius + pixel, gr);
            const float ghostRim = exp(-pow((gr - ghostRadius * 0.82) /
                                            (ghostRadius * 0.14 + pixel), 2.0));
            const float amount = ghost * (0.16 / (1.0 + 0.35 * float(j)));
            flare += color.rgb * GhostTint(j) * (ghostDisc * 0.55 +
                                                 ghostRim * 0.25) *
                     amount * visibility;
        }
    }

    FragColor = vec4(max(flare, vec3(0.0)), 1.0);
}
