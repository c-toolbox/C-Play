/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FRAMESYNCCONTROLLER_H
#define FRAMESYNCCONTROLLER_H

#include <optional>

// Ports the decision logic from the "mpv-udp-framesync" Lua script (mpv-sync.lua)
// into C++ as a reusable, dependency-free helper.
//
// With the default zero seek threshold, the master uses continuousSpeed()
// on the group's timing error and sends a common rate through SGCT.
// A positive threshold lets each node use decide() independently, including
// a hard seek for large errors.
//
// This class is deliberately free of Qt/sgct dependencies so it can be used
// from both MpvObject (Qt/QML thread) and MpvLayer (SGCT render thread) and
// be unit-tested in isolation.
class FrameSyncController {
public:
    // What action should be taken by the slave player for the current tick.
    enum class Action {
        None,        // In sync: reset to base speed, no correction needed.
        SpeedAdjust, // Progressively adjust playback speed to catch up / slow down.
        HardSeek     // Difference too large: seek to target position.
    };

    // Result of one decision step.
    struct Decision {
        Action action = Action::None;
        double speed = 1.0;      // Target speed (only valid when action == SpeedAdjust/None).
        double seekTarget = 0.0; // Absolute seek target in seconds (only when action == HardSeek).
    };

    FrameSyncController() = default;

    // All tunables mirror the Lua script's --script-opts options.
    void setSeekThreshold(double v) { m_seekThreshold = v; }
    void setSpeedAdjustThreshold(double v) { m_speedAdjustThreshold = v; }
    void setMaxSpeedAdjust(double v) { m_maxSpeedAdjust = v; }
    void setInitialOffset(double v) { m_initialOffset = v; }

    // Configure all tunables in one call.
    void configure(double seekThreshold, double speedAdjustThreshold,
                   double maxSpeedAdjust, double initialOffset) {
        m_seekThreshold = seekThreshold;
        m_speedAdjustThreshold = speedAdjustThreshold;
        m_maxSpeedAdjust = maxSpeedAdjust;
        m_initialOffset = initialOffset;
    }

    double seekThreshold() const { return m_seekThreshold; }
    double speedAdjustThreshold() const { return m_speedAdjustThreshold; }
    double maxSpeedAdjust() const { return m_maxSpeedAdjust; }
    double initialOffset() const { return m_initialOffset; }

    // Compute the correction decision for a slave at `slavePos` whose target is
    // the master position `masterPos` (+ manual initialOffset). `baseSpeed` is the
    // unmodified playback speed set by the master.
    Decision decide(double masterPos, double slavePos, double baseSpeed,
                    double loopStart = 0., double loopEnd = 0.);

    // Signed error in media seconds, positive when the node is behind.
    static double continuousSpeed(double error, double baseSpeed, double deadBand, double maxAdjust);

private:
    double m_seekThreshold = 0.0;          // zero disables drift seeks
    double m_speedAdjustThreshold = 0.025; // below this = "in sync"
    double m_maxSpeedAdjust = 0.03;        // max speed change (fraction)
    double m_initialOffset = 0.0;          // manual offset in seconds
};

// Align sampling windows to the shared media clock. A free-running master
// can repeat or skip a frame between two renders of a genlocked cluster.
class FrameSyncWindow {
public:
    void reset() { m_count = 0; }
    // No result means keep the previous rate until the window closes.
    std::optional<double> sample(double master, double node, double now, double baseSpeed,
                                 double interval, double offset, double start, double end);

private:
    int m_count = 0;
    double m_sum = 0., m_low = 0., m_high = 0.;
    double m_master = 0., m_node = 0., m_masterAt = 0., m_nodeAt = 0.;
    double m_boundary = 0., m_speed = 0., m_offset = 0.;
};

#endif // FRAMESYNCCONTROLLER_H
