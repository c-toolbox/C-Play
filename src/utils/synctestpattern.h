/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SYNCTESTPATTERN_H
#define SYNCTESTPATTERN_H

#include <sgct/sgct.h>
#include <cstdint>
#include <unordered_map>

// Sync test pattern drawn by the nodes themselves, from the frame number the master syncs,
// with no video decoding: it shows whether the nodes render and present the same frame at
// the same time. It matches the layout of the generated test videos (tools/sync-test):
// eighteen meridian lines sweeping in azimuth (twelve one way, six the other) and three
// rings rising to the zenith, all moving a fixed step per frame; vertical frame ladders
// (0 at the top to 9 at the bottom) every 10 degrees at 15-28 degrees elevation; odd-frame
// patches at 45 degrees; color checks at 9 and 56 degrees; and the frame number at 33
// degrees and at the zenith.
//
// By default the pattern covers the dome, computed per pixel from the viewing direction
// (the same mapping as dome video), so it continues across projector seams. With a
// background image, the pattern is instead rendered into a texture of the image's size and
// layout (renderTexture()), which the layer renderer shows as it shows the image: on the
// dome, the sphere or the plane, with the image's stereo mode and placement. On a plane or
// flat image, elevation runs over the height (0 at the bottom, 90 at the top) in square
// units, and the large frame number is at the top centre.
//
// Planar viewports also show this node's id, the eye and the late frames counted on this node.
class SyncTestPattern {
public:
    enum Mode { Off = 0, PatternOnly = 1, OverContent = 2 };

    // Degrees the sweeping lines and the rising rings move per frame.
    static constexpr float SweepDegreesPerFrame = 0.5f;
    static constexpr float RiseDegreesPerFrame = 0.25f;
    // Largest texture side rendered for a background image (larger images are scaled down).
    static constexpr int MaxTextureSize = 8192;

    // The image the pattern takes its layout from: BaseLayer grid and stereo modes, and size.
    struct Surface {
        int gridMode = 0;
        int stereoMode = 0;
        int width = 0;
        int height = 0;
        float domeFov = 180.f;
        bool operator==(const Surface &) const = default;
    };
    // Grid modes renderTexture() supports: flat (None), Plane, Dome and Sphere_EQR.
    static bool supportsGridMode(int gridMode);

    // All of these require the window's OpenGL context to be current (SGCT's draw callback).

    // The pattern over the whole viewport, on the dome tilted by domeTiltDegrees, with the
    // node label.
    void draw(const sgct::RenderData &data, Mode mode, uint32_t frame, float domeTiltDegrees,
              int nodeId, uint32_t lateFrames);

    // Renders the pattern into a texture laid out as the surface, once for each frame,
    // mode and surface (the texture is shared by the windows). Returns the texture, or 0,
    // with its size (the surface's, scaled down to MaxTextureSize).
    unsigned int renderTexture(const sgct::Window &window, const Surface &surface, Mode mode, uint32_t frame,
                               int &width, int &height);

    // Only the node label, for the pattern rendered with renderTexture().
    void drawLabel(const sgct::RenderData &data, int nodeId, uint32_t lateFrames);

private:
    bool initialize();
    unsigned int vao(const sgct::Window &window);
    void setLabelUniforms(const sgct::RenderData &data, int nodeId, uint32_t lateFrames);

    bool initialized = false;
    bool failed = false;
    // A program of its own, not one in SGCT's ShaderManager: adding a program there after
    // startup reallocates its list and leaves the layer renderer's program pointers dangling,
    // which stops all video from rendering.
    unsigned int program = 0;
    int targetLoc = -1;
    int invMvpLoc = -1;
    int frameLoc = -1;
    int modeLoc = -1;
    int viewportLoc = -1;
    int showLabelLoc = -1;
    int nodeIdLoc = -1;
    int eyeLoc = -1;
    int lateFramesLoc = -1;
    int texGridLoc = -1;
    int texSizeLoc = -1;
    int texStereoLoc = -1;
    int domeFovLoc = -1;

    // Vertex array objects and framebuffers are not shared between OpenGL contexts: one per
    // window. The texture is shared.
    std::unordered_map<const sgct::Window *, unsigned int> vaos;
    std::unordered_map<const sgct::Window *, unsigned int> fbos;
    unsigned int texture = 0;
    int textureWidth = 0;
    int textureHeight = 0;
    // What the texture holds, so it is rendered once per frame.
    bool textureValid = false;
    Surface textureSurface;
    Mode textureMode = Off;
    uint32_t textureFrame = 0;
};

#endif // SYNCTESTPATTERN_H
