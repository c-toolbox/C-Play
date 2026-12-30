/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CPLAY_MASKGLSL_H
#define CPLAY_MASKGLSL_H

#include "layeranimstate.h"
#include "posteffects.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>

// Mesh vertices are already in clip space here. Recover the same dome direction
// for every projector, independent of texture coordinates, crop and stereo eye.
// The fisheye preview calls this before its nonlinear projection.
#define CPLAY_SPATIAL_VERTEX_GLSL R"(
uniform int maskType;
uniform mat4 spatialFromClip;
uniform mat4 spatialMotion;
out vec4 spatialPosition;

vec4 cplaySpatialVertex(vec4 position) {
    spatialPosition = vec4(0.0);
    if (maskType == 6)
        return spatialMotion * position;
    if (maskType >= 5)
        spatialPosition = vec4((spatialFromClip * position).xyz, 1.0);
    return position;
}
)"

// Animated transition masks shared by all textured fragment shaders. A macro so it can be
// concatenated with the surrounding raw string literals at compile time.
#define CPLAY_MASK_GLSL R"(
in vec4 spatialPosition;
uniform int maskType;
uniform float maskProgress;
uniform float maskFeather;
uniform float maskAngle;
uniform vec2 maskCenter;
uniform float maskAspect;
uniform bool maskInvert;

float cplayMaskHash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float cplaySpatialNoise(vec3 n) {
    // Sample a 3D lattice so the pattern wraps at the longitude seam and poles.
    vec3 p = n * 68.0;
    vec3 cell = floor(p);
    vec3 w = smoothstep(vec3(0.0), vec3(1.0), fract(p));
    float noise = 0.0;
    for (int i = 0; i < 8; ++i) {
        vec3 corner = vec3(i & 1, (i >> 1) & 1, (i >> 2) & 1);
        vec3 q = cell + corner;
        vec3 weight = mix(1.0 - w, w, corner);
        noise += cplayMaskHash(q.xy + q.z * vec2(37.0, 113.0)) * weight.x * weight.y * weight.z;
    }
    return noise;
}

float cplaySpatialThreshold() {
    const float PI = 3.14159265358979;
    vec3 n = spatialPosition.xyz;
    if (spatialPosition.w == 0.0) {
        // A flat layer uses a virtual cap covering the viewport.
        vec2 p = n.xy;
        n = vec3(p.x, 1.0 - max(abs(p.x), abs(p.y)), -p.y);
    }
    n /= max(length(n), 1e-6);
    vec2 d = vec2(cos(maskAngle), sin(maskAngle));
    vec2 horizon = vec2(n.x, -n.z);
    float along = dot(horizon, d);
    float across = dot(horizon, vec2(-d.y, d.x));
    if (maskType == 5) // spherical wipe
        return acos(clamp(along, -1.0, 1.0)) / PI;
    if (maskType == 8) // wave wipe
        return 0.5 - 0.5 * along + 0.09 * sin(13.0 * across) * (1.0 - along * along);
    if (maskType == 9) // spherical iris, centered halfway up the dome
        return acos(clamp((along + n.y) * 0.70710678, -1.0, 1.0)) / PI;
    if (maskType == 10)
        return cplaySpatialNoise(n);
    // Concentrate the radial sweep on the dome, keeping the lower hemisphere
    // continuous for spherical content that extends below the horizon.
    float r = acos(clamp(n.y, -1.0, 1.0)) / PI;
    r = min(1.8 * r, 0.8 + 0.2 * r);
    if (maskType == 11 && dot(horizon, horizon) > 1e-10)
        r += 0.6 * r * (1.0 - r) * sin(3.0 * atan(across, along) + 10.0 * r);
    return r;
}

float cplayMask(vec2 uv) {
    if (maskType == 0 || maskType == 6)
        return 1.0;
    const float PI = 3.14159265358979;
    float f = max(maskFeather, 0.0001);
    float v = 0.0;
    if (maskType == 1) {
        vec2 d = vec2(cos(maskAngle), sin(maskAngle));
        float lo = min(0.0, d.x) + min(0.0, d.y);
        float hi = max(0.0, d.x) + max(0.0, d.y);
        v = (dot(uv, d) - lo) / max(hi - lo, 0.0001);
    }
    else if (maskType == 2) {
        vec2 s = vec2(maskAspect, 1.0);
        float maxD = max(max(length((vec2(0.0, 0.0) - maskCenter) * s), length((vec2(1.0, 0.0) - maskCenter) * s)),
                         max(length((vec2(0.0, 1.0) - maskCenter) * s), length((vec2(1.0, 1.0) - maskCenter) * s)));
        v = length((uv - maskCenter) * s) / max(maxD, 0.0001);
    }
    else if (maskType == 3) {
        vec2 q = (uv - maskCenter) * vec2(maskAspect, 1.0);
        v = fract((atan(q.x, q.y) - maskAngle) / (2.0 * PI) + 1.0);
    }
    else if (maskType == 4) {
        v = cplayMaskHash(floor(uv * vec2(512.0 * maskAspect, 512.0)));
    }
    else {
        v = cplaySpatialThreshold();
    }
    float t = clamp(maskProgress, 0.0, 1.0) * (1.0 + f);
    float m = 1.0 - smoothstep(t - f, t, v);
    return maskInvert ? 1.0 - m : m;
}
)"

namespace cplay::anim {

// Conjugate the dome rotation into the coordinate space used by the vertex shader.
inline glm::mat4 spatialRotation(const LayerAnimState &a, const glm::mat4 &toClip) {
    const glm::vec3 axis(std::sin(a.maskAngle), -std::cos(a.maskAngle), 0.f);
    return glm::rotate(toClip, glm::radians(90.f * (1.f - a.maskProgress)), axis) * glm::inverse(toClip);
}

// Transform for the flat (screen quad) render path, in normalized device coordinates.
inline glm::mat4 flatQuadMatrix(const LayerAnimState &a, bool active, float viewportAspect,
                               const glm::vec4 &screenRect = glm::vec4(0.f, 0.f, 1.f, 1.f)) {
    glm::mat4 m(1.f);
    if (active) {
        const float aspect = viewportAspect > 0.f && std::isfinite(viewportAspect) ? viewportAspect : 1.f;
        m = glm::translate(m, glm::vec3(a.move * 2.f, 0.f));
        float spin = a.spin;
        if (a.maskType == static_cast<int>(MaskType::DomeRotation))
            spin += 90.f * (1.f - a.maskProgress) * (std::cos(a.maskAngle) + std::sin(a.maskAngle) > 0.f ? -1.f : 1.f);
        if (spin != 0.f) {
            m = glm::scale(m, glm::vec3(1.f / aspect, 1.f, 1.f));
            m = glm::rotate(m, glm::radians(spin), glm::vec3(0.f, 0.f, 1.f));
            m = glm::scale(m, glm::vec3(aspect, 1.f, 1.f));
        }
        m = glm::scale(m, glm::vec3(a.scale, a.scale, 1.f));
    }
    // Map the full NDC quad into the cell's destination rectangle. Animation then
    // transforms the resulting layout in window coordinates.
    m = glm::translate(m, glm::vec3(2.f * screenRect.x + screenRect.z - 1.f,
                                  2.f * screenRect.y + screenRect.w - 1.f, 0.f));
    m = glm::scale(m, glm::vec3(screenRect.z, screenRect.w, 1.f));
    return m;
}

struct MaskUniformLocations {
    int type = -1;
    int progress = -1;
    int feather = -1;
    int angle = -1;
    int center = -1;
    int aspect = -1;
    int invert = -1;
    int quadMatrix = -1;
    int fromClip = -1;
    int motion = -1;
    int postFlags = -1;
    int postParams = -1;

    template <typename LocateFn>
    void locate(LocateFn &&fn) {
        type = fn("maskType");
        progress = fn("maskProgress");
        feather = fn("maskFeather");
        angle = fn("maskAngle");
        center = fn("maskCenter");
        aspect = fn("maskAspect");
        invert = fn("maskInvert");
        quadMatrix = fn("quadMatrix");
        fromClip = fn("spatialFromClip");
        motion = fn("spatialMotion");
        postFlags = fn("postFlags");
        postParams = fn("postParams");
    }

    // Setter must provide set1i(loc, int), set1f(loc, float), set2f(loc, float, float) and
    // set4fv(loc, count, const float *) and setMatrix(loc, const glm::mat4 &).
    template <typename Setter>
    void apply(Setter &&s, const LayerAnimState &a, float aspectRatio, const PostEffects &fx,
               const glm::mat4 &toClip = glm::mat4(1.f)) const {
        // Only the post effects shader variant has these uniforms.
        if (postFlags >= 0) {
            s.set1i(postFlags, static_cast<int>(fx.enabled));
            const auto params = fx.packParams();
            s.set4fv(postParams, PostEffects::ParamCount, &params[0].x);
        }
        s.set1i(type, a.maskType);
        if (a.maskType == 0)
            return;
        s.set1f(progress, a.maskProgress);
        s.set1f(feather, a.maskFeather);
        s.set1f(angle, a.maskAngle);
        s.set2f(center, a.maskCenter.x, a.maskCenter.y);
        s.set1f(aspect, aspectRatio > 0.f && std::isfinite(aspectRatio) ? aspectRatio : 1.f);
        s.set1i(invert, a.maskInvert);
        if (a.hasSpatialEffect() && fromClip >= 0) {
            if (a.maskType == static_cast<int>(MaskType::DomeRotation))
                s.setMatrix(motion, spatialRotation(a, toClip));
            else
                s.setMatrix(fromClip, glm::inverse(toClip));
        }
    }
};

}

#endif // CPLAY_MASKGLSL_H
