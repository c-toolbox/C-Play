// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>

namespace cplay::sync {
// Where a loop starts between two frames, mpv shows a frame from up to 5 ms before it.
inline constexpr double SeekTolerance = 0.006;

// Timestamp rounding can put the second picture a little early. Even at high
// frame rates it must remain distinct from the first picture at zero.
inline double secondPicture(double frame) {
    return std::max(frame / 2., frame - SeekTolerance);
}

// Containers round durations and timestamps, some to a millisecond. Even at 240 fps,
// the last picture of a file starts 4 ms before its end.
inline constexpr double EndRounding = 0.002;

// A shorter whole-file copy has no seek target during the master's remaining
// frames. Keep the wait clock on the last local picture until the master wraps.
// An explicit A/B section has common bounds and can require an out-of-range seek.
struct LoopReference {
    double position;
    bool pastEnd;
};

inline LoopReference loopReference(double master, double fileEnd, double frame) {
    if (fileEnd > 0. && master >= fileEnd - EndRounding)
        return { std::max(0., fileEnd - frame), true };
    return { master, false };
}

// How far a node is ahead of the master, negative when it is behind. A node
// may show the first frame while the latest master sample is still the last.
// Count across the boundary only inside a known loop.
inline double loopLead(double master, double node, double start, double end) {
    const double direct = node - master;
    const double length = end - start;
    if (length <= 0. || std::min(master, node) < start - SeekTolerance || std::max(master, node) > end + SeekTolerance)
        return direct;
    if (direct > length / 2.)
        return direct - length;
    return direct < -length / 2. ? direct + length : direct;
}

// Apply the user's frame-sync offset on the same timeline as the loop.
inline double loopTarget(double master, double offset, double start, double end) {
    const double target = master + offset;
    if (offset == 0. || (target >= start && target < end) || end <= start
        || master < start - SeekTolerance || master > end + SeekTolerance)
        return target;
    const double length = end - start;
    const double phase = std::fmod(target - start, length);
    return start + (phase < 0. ? phase + length : phase);
}

// A positive window also covers positions outside the loop. Zero disables the check.
inline bool nearRestart(double master, double start, double end, double time) {
    return time > 0. && (master < start + time || (end > start && master > end - time));
}
} // namespace cplay::sync
