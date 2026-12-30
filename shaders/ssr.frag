#version 460 core

// Screen-space reflections. Reads the opaque HDR scene copy and the G-buffer,
// marches the specular reflection ray in view space against the depth buffer
// and adds the intersection colour back into the HDR target.

in  vec2 v_UV;
out vec4 FragColor;

uniform sampler2D u_SceneColor;
uniform sampler2D u_PositionTexture;
uniform sampler2D u_NormalTexture;
uniform sampler2D u_MaterialTexture;

uniform vec3  u_CameraPosition;
uniform mat4  u_ViewMatrix;
uniform mat4  u_ProjectionMatrix;
uniform mat4  u_ViewProj;
uniform vec2  u_Resolution;
uniform int   u_SSRSteps;
uniform float u_SSRMaxDistance;
uniform float u_SSRThickness;
uniform float u_SSRIntensity;
uniform float u_SSRMaxRoughness;

float SSR_Dither(vec2 p)
{
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

vec2 SSR_ProjectView(vec3 viewPos)
{
    vec4 clip = u_ProjectionMatrix * vec4(viewPos, 1.0);
    return clip.xy / max(abs(clip.w), 1e-5) * 0.5 + 0.5;
}

float SSR_SceneViewZ(vec2 uv)
{
    vec3 world = texture(u_PositionTexture, uv).rgb;
    return -(u_ViewMatrix * vec4(world, 1.0)).z;
}

bool SSR_IsHit(vec3 viewPos, vec3 viewDir, float t, float maxThickness,
               out vec2 hitUV)
{
    vec3 p = viewPos + viewDir * t;
    if (p.z >= -0.01) return false;

    vec2 uv = SSR_ProjectView(p);
    if (uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0)
        return false;

    vec4 sampleNormal = texture(u_NormalTexture, uv);
    if (dot(sampleNormal.rgb, sampleNormal.rgb) < 1e-4)
        return false;

    float sampleZ = SSR_SceneViewZ(uv);
    float rayZ = -p.z;
    float depthDiff = rayZ - sampleZ;
    if (depthDiff <= 0.0 || depthDiff >= maxThickness)
        return false;

    hitUV = uv;
    return true;
}

void main()
{
    vec3 sceneColor = texture(u_SceneColor, v_UV).rgb;

    vec3 worldPos = texture(u_PositionTexture, v_UV).rgb;
    vec4 normalA  = texture(u_NormalTexture, v_UV);
    vec4 mat      = texture(u_MaterialTexture, v_UV);

    bool valid = dot(normalA.rgb, normalA.rgb) > 1e-4 && normalA.a < 0.5 &&
                 dot(worldPos, worldPos) > 1e-10;
    bool enabled = mat.a >= 0.0 && mat.g <= u_SSRMaxRoughness &&
                   u_SSRSteps > 0 && u_SSRIntensity > 0.0;

    if (!valid || !enabled)
    {
        FragColor = vec4(sceneColor, 1.0);
        return;
    }

    vec3 N = normalize(normalA.rgb);
    vec3 V = normalize(u_CameraPosition - worldPos);
    vec3 R = reflect(-V, N);
    if (dot(R, N) <= 0.0) R = N;

    const float roughness = clamp(mat.g, 0.04, 1.0);
    const float metallic  = clamp(mat.r, 0.0, 1.0);
    const float skyReflWeight = clamp(mat.a, 0.0, 1.0);

    vec3 viewPos = (u_ViewMatrix * vec4(worldPos, 1.0)).xyz;
    vec3 viewDir = normalize((u_ViewMatrix * vec4(R, 0.0)).xyz);
    if (viewDir.z > 0.0) viewDir.z = -viewDir.z;

    // Offset the ray origin slightly along the normal to avoid self-hits.
    float originBias = max(u_SSRThickness * 0.02, 0.002);
    viewPos += (u_ViewMatrix * vec4(N, 0.0)).xyz * originBias;

    const float maxDist = max(u_SSRMaxDistance, 0.01);
    const float stepLen = maxDist / float(u_SSRSteps);
    const float jitter = SSR_Dither(gl_FragCoord.xy);

    bool  hit = false;
    vec3  hitInfo = vec3(0.0);
    float prevT = 0.0;

    for (int i = 0; i < u_SSRSteps; ++i)
    {
        float t = (float(i) + jitter) * stepLen;
        vec2 uv;
        if (SSR_IsHit(viewPos, viewDir, t, u_SSRThickness, uv))
        {
            // Binary refinement between the last miss and this hit.
            float lo = prevT;
            float hi = t;
            for (int r = 0; r < 4; ++r)
            {
                float mid = 0.5 * (lo + hi);
                vec2 muv;
                if (SSR_IsHit(viewPos, viewDir, mid, u_SSRThickness, muv))
                    hi = mid;
                else
                    lo = mid;
            }
            float tHit = 0.5 * (lo + hi);
            vec2 finalUV;
            if (SSR_IsHit(viewPos, viewDir, tHit, u_SSRThickness * 1.5,
                          finalUV))
            {
                hit = true;
                hitInfo = vec3(finalUV, tHit);
                break;
            }
        }
        prevT = t;
    }

    if (!hit)
    {
        FragColor = vec4(sceneColor, 1.0);
        return;
    }

    vec2 hitUV = clamp(hitInfo.xy, vec2(0.0), vec2(1.0));
    float tHit = hitInfo.z;

    // Small roughness-dependent blur: a few taps around the hit.
    vec3 reflection = texture(u_SceneColor, hitUV).rgb;
    if (roughness > 0.08)
    {
        vec2 texel = 1.0 / max(u_Resolution, vec2(1.0));
        float radius = roughness * 5.0;
        vec2 o = texel * radius;
        vec3 taps = reflection;
        taps += texture(u_SceneColor, clamp(hitUV + vec2( o.x,  o.y), 0.0, 1.0)).rgb;
        taps += texture(u_SceneColor, clamp(hitUV + vec2(-o.x,  o.y), 0.0, 1.0)).rgb;
        taps += texture(u_SceneColor, clamp(hitUV + vec2( o.x, -o.y), 0.0, 1.0)).rgb;
        taps += texture(u_SceneColor, clamp(hitUV + vec2(-o.x, -o.y), 0.0, 1.0)).rgb;
        reflection = taps * 0.2;
    }
    if (any(isnan(reflection)) || any(isinf(reflection)))
        reflection = vec3(0.0);

    // Fade the reflection out near the screen border and at the ray end.
    vec2 border = smoothstep(vec2(0.0), vec2(0.12), hitUV) *
                  (1.0 - smoothstep(vec2(0.88), vec2(1.0), hitUV));
    float edgeFade = border.x * border.y;
    float distFade = 1.0 - smoothstep(maxDist * 0.75, maxDist, tHit);

    float NdotV = clamp(dot(N, V), 0.0, 1.0);
    vec3 F0 = mix(vec3(0.04), vec3(1.0), metallic);
    vec3 fresnel = F0 + (1.0 - F0) * pow(1.0 - NdotV, 5.0);

    float roughWeight = 1.0 - smoothstep(u_SSRMaxRoughness * 0.5,
                                         u_SSRMaxRoughness, roughness);
    float weight = u_SSRIntensity * edgeFade * distFade * roughWeight *
                   skyReflWeight;

    vec3 result = sceneColor + reflection * fresnel * weight;
    FragColor = vec4(result, 1.0);
}
