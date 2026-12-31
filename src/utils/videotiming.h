// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cmath>

namespace cplay::sync {

// Metadata already available at load. A nominal rate cannot prove a decoded frame count.
struct VideoTiming {
    double seconds = 0.;
    double fps = 0.;

    bool known() const { return seconds > 0. && std::isfinite(seconds); }

    bool differsFrom(const VideoTiming& other) const {
        if (!known() || !other.known())
            return false;
        // Ignore floating point noise below the resolution of mpv's timestamps.
        return std::abs(seconds - other.seconds) >= 1e-6
            || (fps > 0. && other.fps > 0. && std::abs(fps - other.fps) >= 1e-6);
    }
};

} // namespace cplay::sync
