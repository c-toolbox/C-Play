/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "framesynccontroller.h"
#include "loopdistance.h"

#include <cmath>
#include <algorithm>

FrameSyncController::Decision FrameSyncController::decide(double masterPos, double slavePos, double baseSpeed,
                                                          double loopStart, double loopEnd) {
    Decision decision;

    // The target position the slave should be at: master position + manual offset.
    const double targetPos = cplay::sync::loopTarget(masterPos, m_initialOffset, loopStart, loopEnd);
    const double timeDiff = -cplay::sync::loopLead(targetPos, slavePos, loopStart, loopEnd);

    if (m_seekThreshold == 0.) {
        decision.speed = continuousSpeed(timeDiff, baseSpeed, m_speedAdjustThreshold, m_maxSpeedAdjust);
        decision.action = decision.speed == baseSpeed ? Action::None : Action::SpeedAdjust;
        return decision;
    }

    // Large difference: hard seek to the target position.
    if (std::abs(timeDiff) > m_seekThreshold) {
        decision.action = Action::HardSeek;
        decision.seekTarget = targetPos;
        return decision;
    }

    // Close enough: return to base speed (in sync).
    if (std::abs(timeDiff) < m_speedAdjustThreshold) {
        decision.action = Action::None;
        decision.speed = baseSpeed;
        return decision;
    }

    // Progressive speed adjustment without oscillation (mirrors the Lua table):
    //   < 50ms   : ultra-fine,  max 5%
    //   < 200ms  : fine,        max 10%
    //   < 1s     : moderate,    max 32%
    //   otherwise: larger,      capped by maxSpeedAdjust
    const double absDiff = std::abs(timeDiff);
    double speedFactor;
    if (absDiff < 0.05) {
        speedFactor = absDiff * 1.0;
    } else if (absDiff < 0.2) {
        speedFactor = 0.05 + (absDiff - 0.05) * 0.5;
    } else if (absDiff < 1.0) {
        speedFactor = 0.125 + (absDiff - 0.2) * 0.25;
    } else {
        speedFactor = std::min(absDiff / 3.0, m_maxSpeedAdjust);
    }

    speedFactor = std::min(speedFactor, m_maxSpeedAdjust);

    double newSpeed;
    if (timeDiff > 0) {
        // Slave is behind: speed up.
        newSpeed = baseSpeed + speedFactor;
    } else {
        // Slave is ahead: slow down.
        newSpeed = baseSpeed - speedFactor;
    }

    // Clamp to reasonable values.
    newSpeed = std::max(0.5, std::min(2.0, newSpeed));

    decision.action = Action::SpeedAdjust;
    decision.speed = newSpeed;
    return decision;
}

double FrameSyncController::continuousSpeed(double error, double baseSpeed, double deadBand, double maxAdjust) {
    if (std::abs(error) < deadBand || baseSpeed <= 0.)
        return baseSpeed;
    // Aim to remove the error over one second. Quantize to half-percent
    // steps to avoid sending tiny rate changes to the decoder.
    const double limit = std::clamp(maxAdjust, 0., .99);
    const double change = std::round(error / baseSpeed * 200.) / 200.;
    return baseSpeed * (1. + std::clamp(change, -limit, limit));
}

std::optional<double> FrameSyncWindow::sample(double master, double node, double now, double baseSpeed,
                                               double interval, double offset, double start, double end) {
    const double width = interval * baseSpeed;
    if (width <= 0.) {
        reset();
        return 0.;
    }
    std::optional<double> error;
    // A restart, a stall on either clock or a new target invalidates the
    // previous correction. Do not keep accelerating a stalled decoder.
    const bool stalled = m_count && (now - m_masterAt > .25 || now - m_nodeAt > .25);
    // Keep the last pair until both clocks have advanced. Restarting a
    // partial window while one is stuck can otherwise issue a new speedup.
    if (stalled && (master == m_master || node == m_node))
        return 0.;
    if (m_count && (stalled || master < m_master || master >= m_boundary + width
                    || baseSpeed != m_speed || offset != m_offset)) {
        reset();
        error = 0.;
    }
    if (m_count && master >= m_boundary) {
        // Drop one extreme at either end (a late render or a single stale PTS).
        error = m_count >= 5 ? (m_sum - m_low - m_high) / (m_count - 2) : 0.;
        reset();
    }
    const double target = cplay::sync::loopTarget(master, offset, start, end);
    const double diff = -cplay::sync::loopLead(target, node, start, end);
    if (!m_count || master != m_master)
        m_masterAt = now;
    if (!m_count || node != m_node)
        m_nodeAt = now;
    m_master = master;
    m_node = node;
    if (!m_count) {
        m_boundary = (std::floor(master / width) + 1.) * width;
        m_speed = baseSpeed;
        m_offset = offset;
        m_low = m_high = diff;
        m_sum = 0.;
    }
    m_low = std::min(m_low, diff);
    m_high = std::max(m_high, diff);
    m_sum += diff;
    ++m_count;
    return error;
}
