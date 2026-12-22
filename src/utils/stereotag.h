/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef STEREOTAG_H
#define STEREOTAG_H

#include <client.h>

#include <cstdint>
#include <cstring>
#include <optional>
#include <string_view>

// The stereoscopic 3D tag of a media file (StereoMode in Matroska/WebM; newer mpv versions also
// read the tag of MP4 files), as mpv reports it in video-params/stereo-in.
namespace StereoTag {

struct Tag {
    // The BaseLayer::StereoMode that shows the file: 1 side-by-side, 2 top-bottom, or -1 when
    // the file has no tag or one of a layout C-Play has no mode for.
    int stereoMode = -1;
    // The right eye is stored first: in the left or the top half.
    bool rightEyeFirst = false;
    // Both eyes share each frame, in any layout.
    bool packed = false;
};

inline Tag fromName(std::string_view name) {
    if (name == "sbs2l")
        return {1, false, true};
    if (name == "sbs2r")
        return {1, true, true};
    if (name == "ab2l")
        return {2, false, true};
    if (name == "ab2r")
        return {2, true, true};
    // Checkerboard, row and column interleaved.
    if (name == "checkr" || name == "checkl" || name == "irr" || name == "irl" || name == "icr" || name == "icl")
        return {-1, false, true};
    return {};
}

// The tag of the file mpv shows now, or nothing while it has no video.
inline std::optional<Tag> read(mpv_handle *mpv) {
    int64_t width = 0;
    if (mpv_get_property(mpv, "video-params/w", MPV_FORMAT_INT64, &width) < 0 || width <= 0)
        return std::nullopt;
    char *name = mpv_get_property_string(mpv, "video-params/stereo-in");
    const Tag tag = name ? fromName(name) : Tag{};
    mpv_free(name);
    return tag;
}

// Reduces the size of a frame to that of one eye.
inline void toEyeSize(int stereoMode, int &width, int &height) {
    if (stereoMode == 1)
        width /= 2;
    else if (stereoMode == 2)
        height /= 2;
}

// Makes an mpv player draw packed frames over its whole render target. One per player.
//
// The display size of a tagged Matroska file is that of one eye, but mpv takes it for the whole
// frame: 4096x2048 with two 2048x2048 eyes is squeezed to a square, with black bars beside it.
// Neither eye is then where the stereo modes look for it. C-Play renders to a target of the
// frame's own size, so turning keepaspect off puts every pixel in its place.
class FrameFit {
public:
    void apply(mpv_handle *mpv, const Tag &tag) {
        if (tag.packed) {
            char *current = mpv_get_property_string(mpv, "keepaspect");
            const bool isOff = current && std::strcmp(current, "no") == 0;
            mpv_free(current);
            if (!isOff && mpv_set_property_string(mpv, "keepaspect", "no") >= 0)
                m_turnedOff = true;
        } else if (m_turnedOff) {
            mpv_set_property_string(mpv, "keepaspect", "yes");
            m_turnedOff = false;
        }
    }

private:
    // Only undo our own change: an mpv configuration file can turn it off as well.
    bool m_turnedOff = false;
};

} // namespace StereoTag

#endif // STEREOTAG_H
