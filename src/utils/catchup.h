// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cmath>

namespace cplay::sync {

// A node that opens a file while the master already plays it is late by the time that opening,
// seeking and decoding take. This seeks once more, to a time a little ahead of the master, and
// waits there with the picture ready until the master arrives.
class CatchUp {
public:
    enum class Action {
        None, // Follow the master as usual.
        Seek, // Pause, and seek to target().
        Wait, // Stay paused.
        Play  // The master is there, or the attempts are used up: play.
    };

    // Times in seconds on the media's timeline.
    struct State {
        double master = 0.;
        double position = 0.;
        bool seeking = false;
        bool masterPaused = false;
        double speed = 1.;
        // Duration of a video frame.
        double frame = 1. / 30.;
        // Where the media (or its loop) ends; 0 when unknown.
        double end = 0.;
    };

    void start() { *this = CatchUp(); m_active = true; }
    void cancel() { m_active = m_waiting = false; }
    bool active() const { return m_active; }
    // The player is held paused at target().
    bool waiting() const { return m_waiting; }
    double target() const { return m_target; }

    Action step(const State& s) {
        if (!m_active)
            return Action::None;
        if (s.masterPaused) {
            // Nothing to be late for. Show the master's frame if the player is somewhere else.
            const bool moved = m_waiting;
            cancel();
            m_target = s.master;
            return moved ? Action::Seek : Action::None;
        }
        const double speed = std::max(s.speed, 0.1);
        const double lead = m_lead * speed;
        if (!m_waiting)
            return seekAhead(s);

        const double left = m_target - s.master;
        if (std::abs(left) > lead + 0.5) {
            // The master sought or looped.
            m_attempts = 0;
            return seekAhead(s);
        }
        if (left > -StartDelay * s.frame)
            return Action::Wait;
        const bool ready = !s.seeking && std::abs(s.position - m_target) <= Tolerance;
        const bool late = left < -(StartDelay + 1.) * s.frame - MaxLate * speed;
        if ((ready && !late) || m_attempts >= MaxAttempts) {
            cancel();
            return Action::Play;
        }
        // The master passed by. Allow more time if the picture was not ready.
        if (!ready)
            m_lead = std::min(m_lead * 2., MaxLead);
        return seekAhead(s);
    }

private:
    Action seekAhead(const State& s) {
        const double lead = m_lead * std::max(s.speed, 0.1);
        if (s.end > 0. && s.master + lead > s.end - EndMargin) {
            // Too close to the end: play on, and continue once the media has looped.
            const bool release = m_waiting;
            m_waiting = false;
            return release ? Action::Play : Action::None;
        }
        ++m_attempts;
        m_target = s.master + lead;
        m_waiting = true;
        return Action::Seek;
    }

    // In frames. A player reports the frame it shows next, and one that starts goes on from the
    // target, which is on the screen already, at once. Measured: this gives the picture of the
    // nodes that play already, give or take a frame, as positions move in steps of a frame.
    static constexpr double StartDelay = 1.3;
    // Later than this, it is better to try again.
    static constexpr double MaxLate = 0.1;
    static constexpr double Tolerance = 0.25;
    static constexpr double EndMargin = 0.5;
    static constexpr double MaxLead = 8.;
    static constexpr int MaxAttempts = 4;

    bool m_active = false;
    bool m_waiting = false;
    double m_lead = 1.;
    double m_target = 0.;
    int m_attempts = 0;
};

} // namespace cplay::sync
