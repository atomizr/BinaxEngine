#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>

// Shared world-space -> viewport projection for editor debug overlays.
//
// Editor gizmos are drawn with ImGui, not with OpenGL, so the GL near-plane
// clip never sees them.  A segment with one endpoint behind the camera used to
// be rejected as a whole even when it crossed the near plane.  Clip in
// homogeneous clip space first, exactly like the OpenGL clipping stage:
//     -w <= x,y,z <= w,  with the OpenGL near condition z + w >= 0.
namespace Binax::EditorGizmoProjection
{
inline bool ProjectPoint(const glm::mat4& viewProj, const glm::vec3& point,
                         const glm::vec2& origin, const glm::vec2& size,
                         float ndcLimit, glm::vec2& out)
{
    const glm::vec4 clip = viewProj * glm::vec4(point, 1.0f);
    if (!std::isfinite(clip.w) || clip.w <= 1e-6f)
        return false;

    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    if (!std::isfinite(ndc.x) || !std::isfinite(ndc.y) ||
        ndc.x < -ndcLimit || ndc.x > ndcLimit ||
        ndc.y < -ndcLimit || ndc.y > ndcLimit)
    {
        return false;
    }

    out.x = origin.x + (ndc.x * 0.5f + 0.5f) * size.x;
    out.y = origin.y + (-ndc.y * 0.5f + 0.5f) * size.y;
    return true;
}

// Clips a world-space segment against the six OpenGL clip planes.  On return
// clipA/clipB are the clipped homogeneous endpoints (w > 0).  Returns false
// when the whole segment is outside the view volume.
inline bool ClipSegment(const glm::mat4& viewProj, const glm::vec3& a,
                        const glm::vec3& b, glm::vec4& clipA, glm::vec4& clipB)
{
    clipA = viewProj * glm::vec4(a, 1.0f);
    clipB = viewProj * glm::vec4(b, 1.0f);
    if (!std::isfinite(clipA.w) || !std::isfinite(clipB.w))
        return false;

    // Left/right, bottom/top, far and finally near (z + w >= 0).
    const glm::vec4 planes[6] = {
        { 1.0f,  0.0f,  0.0f, 1.0f}, // x + w >= 0
        {-1.0f,  0.0f,  0.0f, 1.0f}, // w - x >= 0
        { 0.0f,  1.0f,  0.0f, 1.0f}, // y + w >= 0
        { 0.0f, -1.0f,  0.0f, 1.0f}, // w - y >= 0
        { 0.0f,  0.0f, -1.0f, 1.0f}, // w - z >= 0
        { 0.0f,  0.0f,  1.0f, 1.0f}, // z + w >= 0  (near plane)
    };

    for (const glm::vec4& plane : planes)
    {
        const float da = glm::dot(plane, clipA);
        const float db = glm::dot(plane, clipB);
        if (da < 0.0f && db < 0.0f)
            return false;

        if (da < 0.0f)
        {
            const float t = da / (da - db);
            clipA = glm::mix(clipA, clipB, t);
        }
        else if (db < 0.0f)
        {
            const float t = da / (da - db);
            clipB = glm::mix(clipA, clipB, t);
        }
    }

    return clipA.w > 1e-6f && clipB.w > 1e-6f;
}

inline void ClipToScreen(const glm::vec4& clip, const glm::vec2& origin,
                         const glm::vec2& size, glm::vec2& out)
{
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    out.x = origin.x + (ndc.x * 0.5f + 0.5f) * size.x;
    out.y = origin.y + (-ndc.y * 0.5f + 0.5f) * size.y;
}

// Projects the visible part of a 3D segment.  Unlike a per-endpoint test this
// keeps the part of a segment that crosses the near plane or a viewport edge.
inline bool ProjectSegment(const glm::mat4& viewProj, const glm::vec3& a,
                           const glm::vec3& b, const glm::vec2& origin,
                           const glm::vec2& size, glm::vec2& outA,
                           glm::vec2& outB)
{
    glm::vec4 clipA, clipB;
    if (!ClipSegment(viewProj, a, b, clipA, clipB))
        return false;
    ClipToScreen(clipA, origin, size, outA);
    ClipToScreen(clipB, origin, size, outB);
    return std::isfinite(outA.x) && std::isfinite(outA.y) &&
           std::isfinite(outB.x) && std::isfinite(outB.y);
}
} // namespace Binax::EditorGizmoProjection
