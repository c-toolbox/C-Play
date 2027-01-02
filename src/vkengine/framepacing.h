// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>

namespace cplay::vkengine {

inline constexpr double earlyAllowance = 0.001;

// Two consecutive frames can become due on one render tick after the previous
// tick narrowly missed the first one. Present them in order if the newer one
// has only just become due. Never wait for a frame or change the media clock.
inline bool keepEarlierFrame(double clock, double previousPoll, double period,
                             double earlierPts, double newerPts) {
    const double step = clock - previousPoll;
    // At half the source rate or slower, the next poll needs to catch up.
    // A single late poll can still show both frames on consecutive ticks.
    if (previousPoll < 0.0 || step <= 0.0 || step + earlyAllowance >= 2.0 * period)
        return false;

    // A long tick can be followed by a short one. Allow its excess time
    // for this poll only, up to half a frame. A sustained backlog still
    // expires against the normal limit on the next regular tick.
    const double tolerance = std::min(0.005, period * 0.25);
    const double grace = std::clamp(step - period, tolerance, 2.0 * tolerance);
    return clock - newerPts <= grace && clock - earlierPts <= period + grace &&
        newerPts - earlierPts >= period - tolerance;
}

} // namespace cplay::vkengine
