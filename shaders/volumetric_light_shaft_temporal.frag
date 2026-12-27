#version 460 core

// Temporal reprojection + neighbourhood clamp for the half-res shaft buffer.
in  vec2 v_UV;
out vec4 FragColor;

uniform sampler2D u_CurrentTexture;
uniform sampler2D u_HistoryTexture;
uniform sampler2D u_DepthTexture;

uniform mat4  u_CurrentInvViewProj;
uniform mat4  u_PrevViewProj;
uniform mat4  u_ViewMatrix;
uniform vec3  u_CameraPosition;

uniform int   u_HistoryValid;
uniform float u_TemporalBlend;
uniform float u_NeighborhoodClamp;
uniform vec2  u_TexelSize;

void main()
{
    vec3 current = texture(u_CurrentTexture, v_UV).rgb;
    vec3 result  = current;

    if (u_HistoryValid != 0 && u_TemporalBlend > 0.0)
    {
        float depth = texture(u_DepthTexture, v_UV).r;
        vec2 prevUV = vec2(0.0);
        bool valid  = false;

        if (depth >= 0.999999)
        {
            // Sky: reproject the view direction (translation ignored).
            vec4 farClip = u_CurrentInvViewProj * vec4(v_UV * 2.0 - 1.0, 1.0, 1.0);
            vec3 dir = normalize(farClip.xyz / farClip.w - u_CameraPosition);
            vec4 prevClip = u_PrevViewProj * vec4(dir, 0.0);
            if (prevClip.w > 1e-5)
            {
                prevUV = prevClip.xy / prevClip.w * 0.5 + 0.5;
                valid  = true;
            }
        }
        else
        {
            vec4 worldClip = u_CurrentInvViewProj *
                             vec4(v_UV * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
            vec3 worldPos = worldClip.xyz / worldClip.w;
            vec4 prevClip = u_PrevViewProj * vec4(worldPos, 1.0);
            if (prevClip.w > 1e-5)
            {
                prevUV = prevClip.xy / prevClip.w * 0.5 + 0.5;
                valid  = true;
            }

            if (valid)
            {
                float prevDepth = texture(u_DepthTexture, prevUV).r;
                if (prevDepth >= 0.999999)
                {
                    valid = false;
                }
                else
                {
                    vec4 prevWorldClip = u_CurrentInvViewProj *
                                         vec4(prevUV * 2.0 - 1.0, prevDepth * 2.0 - 1.0, 1.0);
                    vec3 prevWorld = prevWorldClip.xyz / prevWorldClip.w;
                    float zCur  = -(u_ViewMatrix * vec4(worldPos, 1.0)).z;
                    float zPrev = -(u_ViewMatrix * vec4(prevWorld, 1.0)).z;
                    if (abs(zPrev - zCur) > max(0.05, 0.1 * abs(zCur)))
                        valid = false;
                }
            }
        }

        if (valid &&
            all(greaterThanEqual(prevUV, vec2(0.0))) &&
            all(lessThanEqual(prevUV, vec2(1.0))))
        {
            vec3 hist = texture(u_HistoryTexture, prevUV).rgb;

            // 3x3 neighbourhood statistics of the current frame.
            vec3 m1 = vec3(0.0);
            vec3 m2 = vec3(0.0);
            for (int y = -1; y <= 1; ++y)
            {
                for (int x = -1; x <= 1; ++x)
                {
                    vec3 c = texture(u_CurrentTexture,
                                     v_UV + vec2(x, y) * u_TexelSize).rgb;
                    m1 += c;
                    m2 += c * c;
                }
            }
            m1 /= 9.0;
            m2 /= 9.0;

            vec3 sigma = sqrt(max(m2 - m1 * m1, vec3(0.0)));
            vec3 lo = m1 - u_NeighborhoodClamp * sigma;
            vec3 hi = m1 + u_NeighborhoodClamp * sigma;
            lo = min(lo, current);
            hi = max(hi, current);

            hist = clamp(hist, lo, hi);
            float blend = clamp(u_TemporalBlend, 0.0, 0.98);
            result = mix(current, hist, blend);
        }
    }

    FragColor = vec4(max(result, vec3(0.0)), 1.0);
}
