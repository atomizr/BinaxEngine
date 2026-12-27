#version 460 core

// Cone-mesh volumetric light shaft for Spot Lights.
// The engine rasterises a generated cone proxy; this shader reconstructs the
// view ray, clips it analytically to the cone (and scene depth) and integrates
// single-scattering only inside that bounded cone segment.

out vec4 FragColor;

uniform sampler2D      u_DepthTexture;
uniform sampler2DArray u_SpotMap;
uniform mat4           u_SpotMatrices[4];
uniform int            u_SpotCount;
uniform sampler2DArray u_CsmMap;
uniform int            u_CsmCount;
uniform mat4           u_CsmMatrices[4];
uniform float          u_CsmSplits[4];

uniform vec3  u_CameraPosition;
uniform mat4  u_InvViewProj;
uniform mat4  u_ViewMatrix;
uniform vec2  u_Resolution;
uniform float u_Time;

uniform vec3  u_Apex;
uniform vec3  u_Axis;
uniform float u_TanOuter;
uniform float u_TanInner;
uniform vec3  u_LightColor;
uniform float u_LightIntensity;

uniform vec3  u_Tint;
uniform vec3  u_EdgeTint;
uniform float u_ColorGradientPower;
uniform float u_Intensity;
uniform float u_Scattering;
uniform float u_Extinction;
uniform float u_Anisotropy;
uniform float u_DualLobeWeight;
uniform float u_AmbientFloor;
uniform float u_ConeEdgeSoftness;
uniform float u_FresnelEdgeFade;
uniform float u_ApexFade;
uniform float u_MaxDistance;
uniform float u_StartOffset;
uniform float u_DistanceFadeStart;
uniform float u_DepthSoftness;
uniform float u_HeightFalloff;
uniform float u_BaseHeight;

uniform int   u_NoiseEnabled;
uniform float u_NoiseScale;
uniform float u_NoiseStrength;
uniform int   u_NoiseOctaves;
uniform vec3  u_NoiseWind;
uniform float u_NoiseContrast;

uniform int   u_StepCount;
uniform int   u_JitterMode;
uniform int   u_MaxCascade;
uniform float u_ShadowBias;

uniform int   u_SpotShadowSlot;
uniform int   u_SpotShadowMode;
uniform float u_SpotShadowStrength;
uniform float u_SpotBiasMultiplier;

const float PI = 3.14159265359;

float Hash31(vec3 p)
{
    p = fract(p * 0.3183099 + vec3(0.1, 0.2, 0.3));
    p *= 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float Noise3D(vec3 p)
{
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);

    float n000 = Hash31(i + vec3(0.0, 0.0, 0.0));
    float n100 = Hash31(i + vec3(1.0, 0.0, 0.0));
    float n010 = Hash31(i + vec3(0.0, 1.0, 0.0));
    float n110 = Hash31(i + vec3(1.0, 1.0, 0.0));
    float n001 = Hash31(i + vec3(0.0, 0.0, 1.0));
    float n101 = Hash31(i + vec3(1.0, 0.0, 1.0));
    float n011 = Hash31(i + vec3(0.0, 1.0, 1.0));
    float n111 = Hash31(i + vec3(1.0, 1.0, 1.0));

    float nx00 = mix(n000, n100, f.x);
    float nx10 = mix(n010, n110, f.x);
    float nx01 = mix(n001, n101, f.x);
    float nx11 = mix(n011, n111, f.x);

    float nxy0 = mix(nx00, nx10, f.y);
    float nxy1 = mix(nx01, nx11, f.y);

    return mix(nxy0, nxy1, f.z);
}

float Fbm(vec3 p, int octaves)
{
    float sum  = 0.0;
    float amp  = 0.5;
    float norm = 0.0;
    for (int i = 0; i < octaves; ++i)
    {
        sum  += amp * Noise3D(p);
        norm += amp;
        p = p * 2.02 + vec3(17.1, 3.7, 9.3);
        amp *= 0.5;
    }
    return sum / max(norm, 1e-5);
}

float HenyeyGreenstein(float cosTheta, float g)
{
    float g2 = g * g;
    float denom = max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4);
    return (1.0 - g2) / (4.0 * PI * pow(denom, 1.5));
}

// Optional occlusion of the participating medium by the sun shadow cascades.
float SampleSunShadow(vec3 p)
{
    if (u_CsmCount <= 0 || u_MaxCascade <= 0) return 1.0;

    float viewZ = -(u_ViewMatrix * vec4(p, 1.0)).z;
    int cascade = u_CsmCount - 1;
    for (int i = 0; i < u_CsmCount; ++i)
    {
        if (viewZ < u_CsmSplits[i]) { cascade = i; break; }
    }
    cascade = min(cascade, min(u_MaxCascade - 1, u_CsmCount - 1));

    vec4 lsPos = u_CsmMatrices[cascade] * vec4(p, 1.0);
    vec3 proj = lsPos.xyz / lsPos.w * 0.5 + 0.5;
    if (proj.z > 1.0 ||
        proj.x < 0.0 || proj.x > 1.0 ||
        proj.y < 0.0 || proj.y > 1.0)
        return 1.0;

    float d = texture(u_CsmMap, vec3(proj.xy, float(cascade))).r;
    return (proj.z - u_ShadowBias > d) ? 0.0 : 1.0;
}

// Occlusion of the shaft volume by the spot light's own shadow map.
float SampleSpotShadow(vec3 p)
{
    if (u_SpotShadowMode == 0 || u_SpotShadowSlot < 0 ||
        u_SpotShadowSlot >= u_SpotCount)
        return 1.0;

    vec4 lsPos = u_SpotMatrices[u_SpotShadowSlot] * vec4(p, 1.0);
    if (lsPos.w <= 1e-5) return 1.0;
    vec3 proj = lsPos.xyz / lsPos.w * 0.5 + 0.5;
    if (proj.z > 1.0 ||
        proj.x < 0.0 || proj.x > 1.0 ||
        proj.y < 0.0 || proj.y > 1.0)
        return 1.0;

    float d = texture(u_SpotMap, vec3(proj.xy, float(u_SpotShadowSlot))).r;
    float bias = u_ShadowBias * u_SpotBiasMultiplier;
    float lit = (proj.z - bias > d) ? 0.0 : 1.0;
    return mix(1.0, lit, clamp(u_SpotShadowStrength, 0.0, 1.0));
}

void main()
{
    vec2 uv = gl_FragCoord.xy / u_Resolution;
    vec2 ndc = uv * 2.0 - 1.0;

    vec3 ro = u_CameraPosition;
    vec4 farClip = u_InvViewProj * vec4(ndc, 1.0, 1.0);
    vec3 rd = normalize(farClip.xyz / farClip.w - ro);

    // Scene distance along the ray (for soft intersection with geometry).
    float sceneT = 1e30;
    float rawDepth = texture(u_DepthTexture, uv).r;
    if (rawDepth < 0.999999)
    {
        vec4 sceneClip = u_InvViewProj * vec4(ndc, rawDepth * 2.0 - 1.0, 1.0);
        vec3 scenePos = sceneClip.xyz / sceneClip.w;
        sceneT = length(scenePos - ro);
    }

    // ---- Analytic ray / finite cone clipping -----------------------------
    vec3 oc = ro - u_Apex;
    float dz = dot(rd, u_Axis);
    float z0 = dot(oc, u_Axis);
    vec3 perpO = oc - u_Axis * z0;
    vec3 perpV = rd - u_Axis * dz;
    float tan2 = u_TanOuter * u_TanOuter;
    float qa = dot(perpV, perpV) - tan2 * dz * dz;
    float qb = 2.0 * (dot(perpO, perpV) - tan2 * z0 * dz);
    float qc = dot(perpO, perpO) - tan2 * z0 * z0;

    float zLo = max(u_StartOffset, 0.0);
    float zHi = u_MaxDistance;
    float tMin = 0.0;
    float tMax = sceneT;
    if (abs(dz) > 1e-7)
    {
        float ta = (zLo - z0) / dz;
        float tb = (zHi - z0) / dz;
        tMin = max(tMin, min(ta, tb));
        tMax = min(tMax, max(ta, tb));
    }
    else if (z0 < zLo || z0 > zHi)
    {
        FragColor = vec4(0.0);
        return;
    }
    if (tMax <= tMin)
    {
        FragColor = vec4(0.0);
        return;
    }

    bool  hasSegment = false;
    float sEnter = 0.0;
    float sExit  = 0.0;

    if (abs(qa) < 1e-7)
    {
        if (abs(qb) < 1e-9)
        {
            if (qc > 0.0) { FragColor = vec4(0.0); return; }
            sEnter = tMin; sExit = tMax; hasSegment = true;
        }
        else
        {
            float r = -qc / qb;
            if (qb > 0.0) { sEnter = tMin; sExit = min(tMax, r); }
            else          { sEnter = max(tMin, r); sExit = tMax; }
            hasSegment = sExit > sEnter;
        }
    }
    else
    {
        float disc = qb * qb - 4.0 * qa * qc;
        if (disc <= 0.0)
        {
            if (qa > 0.0) { FragColor = vec4(0.0); return; }
            sEnter = tMin; sExit = tMax; hasSegment = true;
        }
        else
        {
            float sq = sqrt(disc);
            float r1 = (-qb - sq) / (2.0 * qa);
            float r2 = (-qb + sq) / (2.0 * qa);
            if (qa > 0.0)
            {
                sEnter = max(tMin, r1);
                sExit  = min(tMax, r2);
                hasSegment = sExit > sEnter;
            }
            else
            {
                float e1 = tMin, x1 = min(tMax, r1);
                float e2 = max(tMin, r2), x2 = tMax;
                float l1 = max(0.0, x1 - e1);
                float l2 = max(0.0, x2 - e2);
                if (l1 >= l2 && l1 > 0.0)      { sEnter = e1; sExit = x1; hasSegment = true; }
                else if (l2 > 0.0)             { sEnter = e2; sExit = x2; hasSegment = true; }
            }
        }
    }

    if (!hasSegment || sExit <= sEnter)
    {
        FragColor = vec4(0.0);
        return;
    }

    // ---- Per-pixel view-dependent fades ----------------------------------
    float depthFade = 1.0;
    if (rawDepth < 0.999999)
        depthFade = clamp((sceneT - sEnter) / max(u_DepthSoftness, 1e-4), 0.0, 1.0);

    vec3 exitP = ro + rd * sExit;
    vec3 qExit = exitP - u_Apex;
    float zE = dot(qExit, u_Axis);
    vec3 radE = qExit - u_Axis * zE;
    float rE = length(radE);
    vec3 nExit;
    if (zE >= u_MaxDistance - 1e-3 * max(u_MaxDistance, 1.0))
        nExit = u_Axis;
    else if (rE > 1e-5)
        nExit = normalize(radE / rE - u_Axis * u_TanOuter);
    else
        nExit = u_Axis;
    float fresnel = pow(clamp(abs(dot(nExit, rd)), 0.0, 1.0), max(u_FresnelEdgeFade, 0.0));

    // Dual-lobe Henyey-Greenstein phase + isotropic ambient floor.
    float cosTheta = dot(u_Axis, -rd);
    float g1 = u_Anisotropy;
    float g2 = -u_Anisotropy * 0.5;
    float phase = mix(HenyeyGreenstein(cosTheta, g1),
                      HenyeyGreenstein(cosTheta, g2),
                      clamp(u_DualLobeWeight, 0.0, 1.0)) + max(u_AmbientFloor, 0.0);

    // ---- Bounded in-cone integration -------------------------------------
    int   steps  = clamp(u_StepCount, 4, 64);
    float segLen = sExit - sEnter;
    float dt     = segLen / float(steps);

    float jitter = 0.5;
    if (u_JitterMode == 1)
    {
        jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy,
                                             vec2(0.06711056, 0.00583715))));
    }

    float innerRatio = clamp(u_TanInner / max(u_TanOuter, 1e-5), 0.0, 1.0);
    float edgeStart  = mix(innerRatio, 1.0, 1.0 - u_ConeEdgeSoftness);
    float apexEnd    = u_StartOffset + max(u_ApexFade, 1e-4) * u_MaxDistance;
    float fadeStart  = min(u_DistanceFadeStart, 0.999) * u_MaxDistance;
    float sigmaS     = max(u_Scattering, 0.0);
    float sigmaE     = max(u_Extinction, 0.0);

    float transmittance = 1.0;
    vec3  accum = vec3(0.0);

    for (int i = 0; i < steps; ++i)
    {
        float t = sEnter + (float(i) + jitter) * dt;
        vec3  p = ro + rd * t;

        vec3  q = p - u_Apex;
        float z = dot(q, u_Axis);
        if (z <= 1e-4) continue;

        vec3  rad = q - u_Axis * z;
        float rr  = length(rad);
        float s   = rr / max(z * u_TanOuter, 1e-5);
        if (s >= 1.0) continue;

        float profile = 1.0 - smoothstep(edgeStart, 1.0, s);
        if (profile <= 1e-4) continue;

        float heightDensity = exp(-u_HeightFalloff * max(p.y - u_BaseHeight, 0.0));

        float noiseMul = 1.0;
        if (u_NoiseEnabled == 1)
        {
            vec3 np = p * u_NoiseScale + u_NoiseWind * u_Time;
            float n = Fbm(np, clamp(u_NoiseOctaves, 1, 6));
            n = clamp((n - 0.5) * u_NoiseContrast + 0.5, 0.0, 1.0);
            noiseMul = max(mix(1.0, n * 2.0, u_NoiseStrength), 0.0);
        }

        float fadeIn  = smoothstep(u_StartOffset, max(apexEnd, u_StartOffset + 1e-4), z);
        float fadeOut = 1.0 - smoothstep(fadeStart, u_MaxDistance, z);
        float density = profile * heightDensity * noiseMul * fadeIn * fadeOut;
        if (density <= 1e-5) continue;

        float shadow = 1.0;
        if (u_CsmCount > 0 && u_MaxCascade > 0)
            shadow *= SampleSunShadow(p);
        if (u_SpotShadowMode != 0 && u_SpotShadowSlot >= 0)
            shadow *= SampleSpotShadow(p);

        float sigmaSt = sigmaS * density;
        float sigmaEt = sigmaE * density;
        float sigmaTt = sigmaSt + sigmaEt;
        float stepTrans = exp(-sigmaTt * dt);
        float energy = (sigmaTt > 1e-6)
                           ? (sigmaSt / sigmaTt) * (1.0 - stepTrans)
                           : 0.0;

        float edgeMix = pow(clamp(s, 0.0, 1.0), max(u_ColorGradientPower, 0.01));
        vec3  tint    = mix(u_Tint, u_EdgeTint, edgeMix);

        accum += transmittance * tint * (phase * shadow) * energy;
        transmittance *= stepTrans;
        if (transmittance < 0.005) break;
    }

    accum *= u_LightColor * u_LightIntensity * u_Intensity * fresnel * depthFade;
    FragColor = vec4(max(accum, vec3(0.0)), 1.0);
}
