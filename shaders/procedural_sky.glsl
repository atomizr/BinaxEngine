// Shared sky evaluation: cubemap skybox + analytic procedural sky.
// Included by lighting.frag, forward.frag and probe_skybox.frag.

uniform samplerCube u_EnvironmentMap;
uniform int   u_HasEnvironment;
uniform int   u_ProceduralSky;
uniform float u_SkyboxRotation;
uniform float u_SkyboxBrightness;

uniform vec3  u_SkySunDirection;
uniform vec3  u_SkyZenithColor;
uniform vec3  u_SkyHorizonColor;
uniform vec3  u_SkyGroundColor;
uniform vec3  u_SkySunColor;
uniform float u_SkySunSize;       // angular diameter, degrees
uniform float u_SkySunIntensity;
uniform float u_SkySunGlow;
uniform float u_SkyFalloff;
uniform float u_SkyCloudCoverage;
uniform float u_SkyCloudDensity;
uniform float u_SkyCloudScale;
uniform float u_SkyCloudSpeed;
uniform float u_SkyTime;

float SkyHash(vec2 p)
{
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453123);
}

float SkyNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = SkyHash(i);
    float b = SkyHash(i + vec2(1.0, 0.0));
    float c = SkyHash(i + vec2(0.0, 1.0));
    float d = SkyHash(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float SkyFbm(vec2 p)
{
    float sum = 0.0;
    float amp = 0.5;
    for (int i = 0; i < 4; ++i)
    {
        sum += amp * SkyNoise(p);
        p = p * 2.03 + vec2(17.1, 9.2);
        amp *= 0.5;
    }
    return sum / 0.9375;
}

vec3 EvaluateProceduralSky(vec3 dir)
{
    dir = normalize(dir);
    float h = dir.y;

    // Zenith -> horizon gradient.
    float horizonT = pow(clamp(1.0 - max(h, 0.0), 0.0, 1.0),
                         max(u_SkyFalloff, 0.05));
    vec3 sky = mix(u_SkyZenithColor, u_SkyHorizonColor, horizonT);

    vec3 sunDir = normalize(u_SkySunDirection);
    float sunAmount = max(dot(dir, sunDir), 0.0);

    // Broad sun glow plus warm haze on the sun side of the horizon.
    sky += u_SkySunColor * u_SkySunGlow
         * (pow(sunAmount, 8.0) * exp(-max(h, 0.0) * 5.0) * 0.35
            + pow(sunAmount, 128.0) * 0.6);

    // Sun disc.
    float cosRadius = cos(radians(clamp(u_SkySunSize, 0.01, 30.0) * 0.5));
    float disc = smoothstep(cosRadius,
                            cosRadius + (1.0 - cosRadius) * 0.35, sunAmount);
    sky += u_SkySunColor * u_SkySunIntensity * disc;

    // Below the horizon fade into the ground colour.
    if (h < 0.0)
    {
        float groundT = smoothstep(0.0, 0.18, -h);
        vec3 ground = mix(u_SkyHorizonColor * 0.55, u_SkyGroundColor, groundT);
        sky = mix(sky, ground, smoothstep(0.0, 0.06, -h));
    }

    // Animated cloud layer above the horizon.
    if (u_SkyCloudCoverage > 0.001 && h > 0.005)
    {
        vec2 cloudUV = dir.xz / (h + 0.12) * max(u_SkyCloudScale, 0.01);
        cloudUV += vec2(u_SkyTime * u_SkyCloudSpeed,
                        u_SkyTime * u_SkyCloudSpeed * 0.35);
        float n = SkyFbm(cloudUV);
        float coverage = clamp(u_SkyCloudCoverage, 0.0, 1.0);
        float cloud = smoothstep(1.0 - coverage,
                                 1.0 - coverage * 0.45, n);
        cloud *= u_SkyCloudDensity * smoothstep(0.0, 0.1, h);

        vec3 cloudColor = mix(u_SkyHorizonColor, vec3(1.0), 0.55);
        cloudColor += u_SkySunColor * pow(sunAmount, 6.0) * 0.35;
        cloudColor *= (1.0 - horizonT * 0.15);
        sky = mix(sky, cloudColor, clamp(cloud, 0.0, 1.0));
    }

    return sky;
}

vec3 SampleCubemapSky(vec3 dir)
{
    float c = cos(u_SkyboxRotation);
    float s = sin(u_SkyboxRotation);
    vec3 rotated = vec3(
        dir.x * c - dir.z * s,
        dir.y,
        dir.x * s + dir.z * c);
    return texture(u_EnvironmentMap, rotated).rgb;
}

vec3 SampleSky(vec3 dir)
{
    if (u_HasEnvironment == 0)
        return vec3(0.0);

    if (u_ProceduralSky == 1)
        return EvaluateProceduralSky(dir) * u_SkyboxBrightness;

    return SampleCubemapSky(dir) * u_SkyboxBrightness;
}
