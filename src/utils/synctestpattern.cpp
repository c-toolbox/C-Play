/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <utils/synctestpattern.h>

#include <sgct/opengl.h>
#include <sgct/viewport.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <format>
#include <string>
#include <string_view>

namespace {

// One triangle covering the viewport, without vertex buffers.
constexpr std::string_view Vert = R"(
#version 460 core
out vec2 ndc;
void main() {
    ndc = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    gl_Position = vec4(ndc, 0.0, 1.0);
}
)";

// Preceded by the version and the step constants (see buildFragmentShader()).
constexpr std::string_view FragBody = R"(
in vec2 ndc;
out vec4 outColor;

uniform int target;         // 0 = dome in the viewport, 1 = only the label, 2 = into a texture
uniform mat4 invMvp;        // target 0: dome coordinates -> clip space, inverted
uniform int texGrid;        // target 2: grid mode the texture is shown with (0/1 flat, 2 dome, 3 sphere)
uniform vec2 texSize;       // target 2: texture size in pixels
uniform int texStereo;      // target 2: stereo layout (0 mono, 1 side-by-side, 2 top-bottom, 3 top-bottom-flip)
uniform float domeFov;      // target 2, dome: degrees the dome image circle covers
uniform uint frame;
uniform int mode;           // 1 = pattern only, 2 = over the content
uniform vec4 viewportPx;    // x, y, width, height
uniform bool showLabel;
uniform int nodeId;
uniform int eye;            // 0 = mono, 1 = left, 2 = right
uniform uint lateFrames;

// Premultiplied colour and alpha, composited front to back with over().
vec3 P;
float A;
void over(vec3 c, float a) {
    P = c * a + P * (1.0 - a);
    A = a + A * (1.0 - a);
}

float wrapDeg(float x) { return mod(x + 180.0, 360.0) - 180.0; }

// Inside a centred box of the given half size, antialiased over aa.
float box(vec2 p, vec2 halfSize, float aa) {
    vec2 q = abs(p) - halfSize;
    return 1.0 - smoothstep(-aa, aa, max(q.x, q.y));
}

float segDist(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
    return length(pa - ba * h);
}

// Seven-segment glyph in the box (0,0)-(1,2). Bits: a=1 b=2 c=4 d=8 e=16 f=32 g=64.
float glyph(vec2 p, int mask, float aa) {
    if (mask == 0 || p.x < -0.2 || p.x > 1.2 || p.y < -0.2 || p.y > 2.2)
        return 0.0;
    const float L = 0.15, R = 0.85, B = 0.15, M = 1.0, T = 1.85;
    float d = 1e6;
    if ((mask & 1) != 0)  d = min(d, segDist(p, vec2(L, T), vec2(R, T)));
    if ((mask & 2) != 0)  d = min(d, segDist(p, vec2(R, T), vec2(R, M)));
    if ((mask & 4) != 0)  d = min(d, segDist(p, vec2(R, M), vec2(R, B)));
    if ((mask & 8) != 0)  d = min(d, segDist(p, vec2(L, B), vec2(R, B)));
    if ((mask & 16) != 0) d = min(d, segDist(p, vec2(L, B), vec2(L, M)));
    if ((mask & 32) != 0) d = min(d, segDist(p, vec2(L, M), vec2(L, T)));
    if ((mask & 64) != 0) d = min(d, segDist(p, vec2(L, M), vec2(R, M)));
    const float halfWidth = 0.1;
    return 1.0 - smoothstep(halfWidth - aa, halfWidth + aa, d);
}

const int DIGITS[10] = int[10](63, 6, 91, 79, 102, 109, 125, 7, 127, 111);
const int GLYPH_L = 56;
const int GLYPH_R = 80;
const float PITCH = 1.3;

// n-digit number with leading zeros, centred on p = 0, in units of half the digit height.
float number(vec2 p, uint value, int n, float aa) {
    float x = p.x + float(n) * PITCH * 0.5;
    int i = int(floor(x / PITCH));
    if (i < 0 || i >= n)
        return 0.0;
    uint v = value;
    for (int k = n - 1; k > i; k--)
        v /= 10u;
    uint digit = v % 10u;
    // A seven-segment 1 is drawn at the right edge: centre it, or 0012 reads as 00 12.
    float shift = digit == 1u ? 0.35 : 0.0;
    return glyph(vec2(x - float(i) * PITCH - 0.15 + shift, p.y + 1.0), DIGITS[digit], aa);
}

// Number with a dark backing box, for reading it over content.
void label(vec2 p, uint value, int n, float aa, vec3 c) {
    over(vec3(0.0), box(p, vec2(float(n) * PITCH * 0.5 + 0.3, 1.35), aa));
    over(c, number(p, value, n, aa));
}

// The surface the pattern is drawn on (see main()).
bool flatSurface = false; // azimuth and elevation are units of 1/90 of the height, without curvature
bool mirrorBelow = false; // a sphere: the elements above the horizon are mirrored below it
float azPeriod = 360.0;   // the azimuth range the moving lines wrap around

// Local tangent coordinates in degrees around (az0, el0).
vec2 tangent(float az, float el, float az0, float el0) {
    return vec2(wrapDeg(az - az0) * (flatSurface ? 1.0 : cos(radians(el))), el - el0);
}

// Line of the given width starting at d = 0, antialiased over aa.
float lineBand(float d, float width, float aa) {
    return smoothstep(-0.5 * aa, 0.5 * aa, d) * (1.0 - smoothstep(width - 0.5 * aa, width + 0.5 * aa, d));
}

// Color check centred on p = 0 (degrees): primaries and secondaries over a gray scale of
// 0, 20, 40, 60, 80 and 100 %, in cells of 1.5 degrees on a dark gray border.
const vec3 CHECK_COLORS[12] = vec3[12](
    vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, 1.0),
    vec3(0.0, 1.0, 1.0), vec3(1.0, 0.0, 1.0), vec3(1.0, 1.0, 0.0),
    vec3(0.0), vec3(0.2), vec3(0.4), vec3(0.6), vec3(0.8), vec3(1.0));
void colorCheck(vec2 p, float aa) {
    if (abs(p.x) > 5.0 || abs(p.y) > 2.0)
        return;
    over(vec3(0.24), box(p, vec2(4.65, 1.65), aa));
    int col = int(floor((p.x + 4.5) / 1.5));
    if (col < 0 || col > 5)
        return;
    int row = p.y > 0.0 ? 0 : 1;
    vec2 c = vec2(p.x + 4.5 - (float(col) + 0.5) * 1.5, p.y - (row == 0 ? 0.75 : -0.75));
    over(CHECK_COLORS[row * 6 + col], box(c, vec2(0.66), aa));
}

// The pattern at azimuth az and elevation el (degrees, or units on a flat surface), with px
// and pxAz the size of one pixel in elevation and azimuth. d is the viewing direction.
void pattern(float az, float el, float px, float pxAz, vec3 d) {
    // Grid: every 30 degrees in azimuth, every 15 in elevation, the horizon brighter.
    if (mode == 1) {
        float dAz = abs(wrapDeg(az - 30.0 * round(az / 30.0))) * (flatSurface ? 1.0 : max(cos(radians(el)), 1e-3));
        float dEl = abs(el - 15.0 * round(el / 15.0));
        float meridian = abs(el) < 82.0 ? 1.0 - smoothstep(0.5 * px, 1.5 * px, dAz) : 0.0;
        float parallel = 1.0 - smoothstep(0.5 * px, 1.5 * px, dEl);
        over(vec3(0.25), max(meridian, parallel));
        if (!flatSurface)
            over(vec3(0.55), 1.0 - smoothstep(1.0 * px, 2.0 * px, abs(el)));
    }

    // Below the horizon only on a sphere, mirrored: e is the height above or below the
    // horizon, s its side.
    float s = mirrorBelow && el < 0.0 ? -1.0 : 1.0;
    float e = el * s;
    if (e < -1.0)
        return;

    // Color checks here and there, under the moving lines.
    if (abs(e - 9.0) < 2.5)
        colorCheck(tangent(az, el, 15.0 + 30.0 * round((az - 15.0) / 30.0), 9.0 * s), px);
    if (abs(e - 56.0) < 2.5)
        colorCheck(tangent(az, el, 30.0 * round(az / 30.0), 56.0 * s), px);

    // Frame ladders every 10 degrees: ten cells from the top (0) to the bottom (9),
    // one lit per frame, so that the ladders on both sides of a blend zone can be
    // compared side by side. The lit cell is drawn again over the moving lines.
    float litCell = 0.0;
    if (abs(e - 21.5) < 7.0) {
        float az0 = 5.0 + 10.0 * round((az - 5.0) / 10.0);
        vec2 p = tangent(az, el, az0, 21.5 * s);
        over(vec3(0.0), box(p, vec2(0.75, 6.65), px));
        int cell = int(floor((6.5 - p.y) / 1.3));
        if (cell >= 0 && cell < 10) {
            vec2 c = vec2(p.x, p.y - (4.5 - float(cell)) * 1.3);
            float inside = box(c, vec2(0.5), px);
            bool lit = uint(cell) == frame % 10u;
            over(lit ? vec3(1.0) : vec3(0.18), inside);
            litCell = lit ? inside : 0.0;
        }
    }

    // Moving lines, one step per frame: a break where a line crosses a seam is the
    // number of frames between the projectors on each side, in steps. Twelve
    // meridian lines sweep towards increasing azimuth and six the other way (they
    // stop below the zenith, where they would all meet), and three rings rise from
    // the horizon to the zenith.
    const vec3 SWEEP_COLORS[4] = vec3[4](vec3(1.0, 0.25, 0.25), vec3(0.25, 1.0, 0.25),
                                         vec3(0.35, 0.55, 1.0), vec3(1.0, 0.9, 0.2));
    const vec3 REVERSE_COLORS[2] = vec3[2](vec3(1.0, 0.3, 1.0), vec3(0.3, 1.0, 1.0));
    if (e < 78.0) {
        uint sweepSteps = max(uint(round(azPeriod / SWEEP_DEG)), 1u);
        float sweep = float(frame % sweepSteps) * azPeriod / float(sweepSteps);
        float spacing = azPeriod / 12.0;
        float off = mod(az - sweep, azPeriod);
        float dF = mod(off + 0.5 * spacing, spacing) - 0.5 * spacing;
        over(SWEEP_COLORS[int(round(off / spacing)) % 4], lineBand(dF, SWEEP_DEG, pxAz));
        float offR = mod(az + sweep - 0.5 * spacing, azPeriod);
        float dR = mod(offR + spacing, 2.0 * spacing) - spacing;
        over(REVERSE_COLORS[int(round(offR / (2.0 * spacing))) % 2], lineBand(dR, SWEEP_DEG, pxAz));
    }
    float ring = float(frame % RISE_STEPS) * RISE_DEG;
    over(vec3(1.0), lineBand(mod(e - ring + 15.0, 30.0) - 15.0, RISE_DEG, px));

    over(vec3(1.0), litCell);

    // Frame numbers: one row, every 30 degrees.
    if (abs(e - 33.0) < 4.0) {
        float az0 = 15.0 + 30.0 * round((az - 15.0) / 30.0);
        label(tangent(az, el, az0, 33.0 * s) / 2.25, frame, 6, px / 2.25, vec3(1.0));
    }

    // Odd-frame patches: white on odd frames, black with a grey border on even ones.
    if (abs(e - 45.0) < 2.5) {
        float az0 = 30.0 * round(az / 30.0);
        vec2 p = tangent(az, el, az0, 45.0 * s);
        over(vec3(0.35), box(p, vec2(1.9), px));
        over((frame & 1u) == 1u ? vec3(1.0) : vec3(0.0), box(p, vec2(1.6), px));
    }

    // Large frame number: at the top centre of a flat surface, and at the zenith, upright
    // with the front at the bottom (as in a domemaster image), and at the nadir of a sphere,
    // upright with the front at the top.
    if (flatSurface) {
        if (el > 79.0)
            label(vec2(az - 0.5 * azPeriod, el - 84.5) / 3.0, frame, 6, px / 3.0, vec3(1.0));
    } else if (e > 70.0) {
        vec2 p = s > 0.0 ? vec2(degrees(atan(d.x, d.y)), degrees(atan(d.z, d.y)))
                         : vec2(degrees(atan(d.x, -d.y)), degrees(atan(-d.z, -d.y)));
        label(p / 3.0, frame, 6, px / 3.0, vec3(1.0));
    }
}

// Dome direction of an azimuth and elevation in degrees: zenith +y, front (azimuth 0) -z,
// azimuth increasing towards +x, as the dome and sphere meshes map video.
vec3 direction(float az, float el) {
    float a = radians(az), e = radians(el);
    return vec3(cos(e) * sin(a), sin(e), -cos(e) * cos(a));
}

void main() {
    P = vec3(0.0);
    A = mode == 1 ? 1.0 : 0.0;

    if (target == 2) {
        // Into a texture laid out like the background image: find this texel's eye and its
        // position in that eye's image (0-1, y up), as the layer shaders map the eyes.
        vec2 T = gl_FragCoord.xy / texSize;
        vec2 uv = T;
        vec2 eyePx = texSize;
        if (texStereo == 1) {
            uv.x = T.x < 0.5 ? 2.0 * T.x : 2.0 * T.x - 1.0;
            eyePx.x *= 0.5;
        } else if (texStereo == 2) {
            uv.y = T.y >= 0.5 ? 2.0 * T.y - 1.0 : 2.0 * T.y;
            eyePx.y *= 0.5;
        } else if (texStereo == 3) {
            uv = vec2(T.y, T.x < 0.5 ? 1.0 - 2.0 * T.x : 2.0 - 2.0 * T.x);
            eyePx = vec2(texSize.y, 0.5 * texSize.x);
        }

        float inside = 1.0;
        if (texGrid == 2 || texGrid == 3) {
            // Dome master (azimuth 0 at the bottom, 90 to the right, the image circle
            // covering domeFov) or equirectangular (azimuth 0 in the centre).
            float az, el;
            if (texGrid == 2) {
                vec2 c = uv - 0.5;
                float rho = 2.0 * length(c);
                inside = 1.0 - smoothstep(1.0 - 1.0 / eyePx.y, 1.0 + 1.0 / eyePx.y, rho);
                az = degrees(atan(c.x, -c.y));
                el = 90.0 - rho * 0.5 * domeFov;
            } else {
                az = uv.x * 360.0 - 180.0;
                el = uv.y * 180.0 - 90.0;
                mirrorBelow = true;
            }
            vec3 d = direction(az, el);
            float px = max(degrees(max(length(dFdx(d)), length(dFdy(d)))), 1e-4);
            el = degrees(asin(clamp(d.y, -1.0, 1.0)));
            az = mod(degrees(atan(d.x, -d.z)) + 360.0, 360.0);
            pattern(az, el, px, px / max(cos(radians(el)), 1e-3), d);
        } else {
            // A plane or a flat image: 90 units over the height, square pixels.
            flatSurface = true;
            azPeriod = 90.0 * eyePx.x / eyePx.y;
            float px = 90.0 / eyePx.y;
            pattern(uv.x * azPeriod, uv.y * 90.0, px, px, vec3(0.0, 1.0, 0.0));
        }

        // Straight alpha, as the layer shaders blend textures.
        A *= inside;
        P *= inside;
        outColor = A > 0.0 ? vec4(P / A, A) : vec4(0.0);
        return;
    }

    if (target == 0) {
        // Viewing direction of this pixel in dome coordinates, from the dome tilted as dome
        // video is.
        vec4 nearP = invMvp * vec4(ndc, -1.0, 1.0);
        vec4 farP = invMvp * vec4(ndc, 1.0, 1.0);
        vec3 d = normalize(farP.xyz / farP.w - nearP.xyz / nearP.w);
        float px = max(degrees(max(length(dFdx(d)), length(dFdy(d)))), 1e-4); // degrees per pixel
        float el = degrees(asin(clamp(d.y, -1.0, 1.0)));
        float az = mod(degrees(atan(d.x, -d.z)) + 360.0, 360.0);
        pattern(az, el, px, px / max(cos(radians(el)), 1e-3), d);
    } else {
        A = 0.0;
    }

    // This node's id, the eye, and the late frames counted on this node, in the centre of
    // planar viewports.
    if (showLabel) {
        vec2 q = gl_FragCoord.xy - viewportPx.xy - viewportPx.zw * 0.5;
        float unit = max(viewportPx.w * 0.025, 6.0);
        vec2 p = q / unit;
        float aa = 1.0 / unit;
        if (abs(p.x) < 6.0 && abs(p.y) < 4.0) {
            over(vec3(0.0), 0.85 * box(p, vec2(4.6, 3.2), aa));
            vec2 top = p - vec2(0.0, 1.5);
            over(vec3(0.4, 0.8, 1.0), number(top + vec2(0.65, 0.0), uint(max(nodeId, 0)), 2, aa));
            int eyeGlyph = eye == 1 ? GLYPH_L : (eye == 2 ? GLYPH_R : 0);
            over(vec3(0.4, 0.8, 1.0), glyph(vec2(top.x - 1.3 - 0.15 + 0.65, top.y + 1.0), eyeGlyph, aa));
            vec3 lateColor = lateFrames > 0u ? vec3(1.0, 0.55, 0.1) : vec3(0.3, 1.0, 0.4);
            over(lateColor, number(p + vec2(0.0, 1.5), lateFrames, 5, aa));
        }
    }

    outColor = vec4(P, A);
}
)";

std::string buildFragmentShader() {
    const uint32_t sweepSteps = static_cast<uint32_t>(360.f / SyncTestPattern::SweepDegreesPerFrame + 0.5f);
    const uint32_t riseSteps = static_cast<uint32_t>(90.f / SyncTestPattern::RiseDegreesPerFrame + 0.5f);
    return std::format("#version 460 core\n"
                       "const float SWEEP_DEG = {:.6f};\n"
                       "const uint SWEEP_STEPS = {}u;\n"
                       "const float RISE_DEG = {:.6f};\n"
                       "const uint RISE_STEPS = {}u;\n",
                       SyncTestPattern::SweepDegreesPerFrame, sweepSteps,
                       SyncTestPattern::RiseDegreesPerFrame, riseSteps) +
           std::string(FragBody);
}

// Compiles a shader, or returns 0 and logs why it failed.
GLuint compileShader(GLenum type, std::string_view source) {
    const GLuint shader = glCreateShader(type);
    const char *src = source.data();
    const GLint length = static_cast<GLint>(source.size());
    glShaderSource(shader, 1, &src, &length);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        GLint logLength = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLength);
        std::string log(static_cast<size_t>(std::max(logLength, 1)), '\0');
        glGetShaderInfoLog(shader, logLength, nullptr, log.data());
        sgct::Log::Error(std::format("Sync test pattern: could not compile the {} shader: {}",
                                     type == GL_VERTEX_SHADER ? "vertex" : "fragment", log));
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

} // namespace

bool SyncTestPattern::initialize() {
    initialized = true;
    const GLuint vert = compileShader(GL_VERTEX_SHADER, Vert);
    const std::string fragSource = buildFragmentShader();
    const GLuint frag = vert ? compileShader(GL_FRAGMENT_SHADER, fragSource) : 0;
    if (frag) {
        program = glCreateProgram();
        glAttachShader(program, vert);
        glAttachShader(program, frag);
        glLinkProgram(program);
        GLint ok = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (ok != GL_TRUE) {
            GLint logLength = 0;
            glGetProgramiv(program, GL_INFO_LOG_LENGTH, &logLength);
            std::string log(static_cast<size_t>(std::max(logLength, 1)), '\0');
            glGetProgramInfoLog(program, logLength, nullptr, log.data());
            sgct::Log::Error(std::format("Sync test pattern: could not link the shader: {}", log));
            glDeleteProgram(program);
            program = 0;
        }
    }
    if (vert)
        glDeleteShader(vert);
    if (frag)
        glDeleteShader(frag);
    if (program == 0) {
        failed = true;
        return false;
    }

    const unsigned int id = program;
    targetLoc = glGetUniformLocation(id, "target");
    invMvpLoc = glGetUniformLocation(id, "invMvp");
    frameLoc = glGetUniformLocation(id, "frame");
    modeLoc = glGetUniformLocation(id, "mode");
    viewportLoc = glGetUniformLocation(id, "viewportPx");
    showLabelLoc = glGetUniformLocation(id, "showLabel");
    nodeIdLoc = glGetUniformLocation(id, "nodeId");
    eyeLoc = glGetUniformLocation(id, "eye");
    lateFramesLoc = glGetUniformLocation(id, "lateFrames");
    texGridLoc = glGetUniformLocation(id, "texGrid");
    texSizeLoc = glGetUniformLocation(id, "texSize");
    texStereoLoc = glGetUniformLocation(id, "texStereo");
    domeFovLoc = glGetUniformLocation(id, "domeFov");
    return true;
}

bool SyncTestPattern::supportsGridMode(int gridMode) {
    return gridMode >= 0 && gridMode <= 3; // None, Plane, Dome, Sphere_EQR (not Sphere_EAC)
}

unsigned int SyncTestPattern::vao(const sgct::Window &window) {
    unsigned int &id = vaos[&window];
    if (id == 0)
        glGenVertexArrays(1, &id);
    return id;
}

void SyncTestPattern::setLabelUniforms(const sgct::RenderData &data, int nodeId, uint32_t lateFrames) {
    GLint viewport[4] = { 0, 0, 1, 1 };
    glGetIntegerv(GL_VIEWPORT, viewport);

    // The label is drawn in screen space, which only makes sense in a planar viewport, not
    // in the cube faces a fisheye or other non-linear projection is rendered through.
    const auto *planar = dynamic_cast<const sgct::Viewport *>(&data.viewport);
    const bool showLabel = planar && !planar->nonLinearProjection();

    int eye = 0;
    if (data.frustumMode == sgct::FrustumMode::StereoLeft)
        eye = 1;
    else if (data.frustumMode == sgct::FrustumMode::StereoRight)
        eye = 2;

    glUniform4f(viewportLoc, float(viewport[0]), float(viewport[1]), float(viewport[2]), float(viewport[3]));
    glUniform1i(showLabelLoc, showLabel ? 1 : 0);
    glUniform1i(nodeIdLoc, nodeId);
    glUniform1i(eyeLoc, eye);
    glUniform1ui(lateFramesLoc, lateFrames);
}

void SyncTestPattern::draw(const sgct::RenderData &data, Mode mode, uint32_t frame, float domeTiltDegrees,
                           int nodeId, uint32_t lateFrames) {
    if (mode == Off || failed)
        return;
    if (!initialized && !initialize())
        return;

    // The dome is tilted the same way as dome video (see LayersRenderer::renderLayer()).
    const glm::mat4 mvp = glm::make_mat4(data.modelViewProjectionMatrix.values.data());
    const glm::mat4 tilt = glm::rotate(glm::mat4(1.f), glm::radians(-domeTiltDegrees), glm::vec3(1.f, 0.f, 0.f));
    const glm::mat4 invMvp = glm::inverse(mvp * tilt);

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(program);
    glUniform1i(targetLoc, 0);
    glUniformMatrix4fv(invMvpLoc, 1, GL_FALSE, glm::value_ptr(invMvp));
    glUniform1ui(frameLoc, frame);
    glUniform1i(modeLoc, static_cast<int>(mode));
    setLabelUniforms(data, nodeId, lateFrames);

    glBindVertexArray(vao(data.window));
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);

    glDisable(GL_BLEND);
}

void SyncTestPattern::drawLabel(const sgct::RenderData &data, int nodeId, uint32_t lateFrames) {
    if (failed || (!initialized && !initialize()))
        return;
    const auto *planar = dynamic_cast<const sgct::Viewport *>(&data.viewport);
    if (!planar || planar->nonLinearProjection())
        return;

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(program);
    glUniform1i(targetLoc, 1);
    glUniform1i(modeLoc, static_cast<int>(OverContent));
    setLabelUniforms(data, nodeId, lateFrames);

    glBindVertexArray(vao(data.window));
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);

    glDisable(GL_BLEND);
}

unsigned int SyncTestPattern::renderTexture(const sgct::Window &window, const Surface &surface, Mode mode,
                                            uint32_t frame, int &width, int &height) {
    width = height = 0;
    if (mode == Off || failed || !supportsGridMode(surface.gridMode) || surface.width <= 0 || surface.height <= 0)
        return 0;
    if (!initialized && !initialize())
        return 0;

    // The image's size, scaled down to what is reasonable to render every frame.
    GLint maxSize = MaxTextureSize;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    const double scale = std::min(1.0, double(std::min<GLint>(maxSize, MaxTextureSize)) /
                                       double(std::max(surface.width, surface.height)));
    const int w = std::max(1, static_cast<int>(surface.width * scale + 0.5));
    const int h = std::max(1, static_cast<int>(surface.height * scale + 0.5));

    if (texture == 0 || w != textureWidth || h != textureHeight) {
        if (texture == 0)
            glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
        textureWidth = w;
        textureHeight = h;
        textureValid = false;
        sgct::Log::Info(std::format("Sync test pattern: rendering into {}x{} (grid mode {}, stereo mode {})",
                                    w, h, surface.gridMode, surface.stereoMode));
    }
    width = textureWidth;
    height = textureHeight;
    if (textureValid && textureSurface == surface && textureMode == mode && textureFrame == frame)
        return texture;

    // The framebuffer of this window's context, (re)attached to the texture.
    unsigned int &fbo = fbos[&window];
    if (fbo == 0)
        glGenFramebuffers(1, &fbo);

    GLint previousDraw = 0, previousRead = 0;
    GLint previousViewport[4] = { 0, 0, 1, 1 };
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousDraw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousRead);
    glGetIntegerv(GL_VIEWPORT, previousViewport);
    const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    const GLboolean blend = glIsEnabled(GL_BLEND);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (complete) {
        glViewport(0, 0, w, h);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);

        glUseProgram(program);
        glUniform1i(targetLoc, 2);
        glUniform1ui(frameLoc, frame);
        glUniform1i(modeLoc, static_cast<int>(mode));
        glUniform1i(showLabelLoc, 0);
        glUniform1i(texGridLoc, surface.gridMode);
        glUniform2f(texSizeLoc, float(w), float(h));
        glUniform1i(texStereoLoc, surface.stereoMode);
        glUniform1f(domeFovLoc, surface.domeFov);

        glBindVertexArray(vao(window));
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);
        glUseProgram(0);
    }

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(previousDraw));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previousRead));
    glViewport(previousViewport[0], previousViewport[1], previousViewport[2], previousViewport[3]);
    if (scissor)
        glEnable(GL_SCISSOR_TEST);
    if (blend)
        glEnable(GL_BLEND);
    else
        glDisable(GL_BLEND);

    if (!complete) {
        sgct::Log::Error("Sync test pattern: could not render into a texture (incomplete framebuffer)");
        failed = true;
        width = height = 0;
        return 0;
    }
    // Other windows' contexts sample the texture after this one rendered it.
    glFlush();

    textureValid = true;
    textureSurface = surface;
    textureMode = mode;
    textureFrame = frame;
    return texture;
}
