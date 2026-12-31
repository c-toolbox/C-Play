// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "loopdistance.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace cplay::sync {

// With sound, the master holds the first pictures of a loop until its audio output has started
// again. A node that only plays the picture does not, and would get further ahead with every
// turn. This makes it wait for the master after a restart, so that it never has to seek back.
// Without sound, too, a master can need a little longer than a node. That only adds up slowly,
// and the node waits once it is ahead.
class LoopWait {
public:
    // Times in seconds on the media's timeline.
    struct State {
        double lead = 0.;     // How far the node is ahead, see loopLead().
        double position = 0.; // The node's, from where the loop starts.
        double master = 0.;   // The master's, from where the loop starts.
        double length = 0.;   // Of the loop.
        double frame = 1. / 30.; // Duration of a video frame.
        double speed = 1.;
        double now = 0.; // Of any clock.
        bool sound = true; // The master plays the loop with sound.
        bool pastEnd = false; // The master is still playing frames missing from this copy.
        double masterLength = 0.; // Whole-file loop, when known.
    };

    // Whether a node with this lead stays ahead, instead of seeking back to the master. After a
    // restart it waits there, and shortly before one it soon will. In between, a lead that is
    // too small to wait for stays. It can look two frames larger, as the master's position moves
    // in steps of a frame and comes late.
    static bool applies(double lead, double position, double length, double frame, bool sound) {
        if (lead <= 0. || position < -SeekTolerance)
            return false;
        const double most = mostLead(frame, sound);
        if (position < Window)
            return lead <= most;
        return lead < (position > length - Window ? std::min(Window, most) : seenLead(frame));
    }

    void cancel() { *this = LoopWait(); }
    // The player is held paused.
    bool waiting() const { return m_waiting; }

    // Called for every frame that is drawn. Returns waiting().
    bool step(const State& s) {
        const double speed = std::max(s.speed, 0.1);
        watchMaster(s, speed);
        const bool wrapped = std::exchange(m_position, s.position) - s.position > s.length / 2.;
        if (wrapped)
            m_waited = false; // A new turn.
        // A single missing picture can pass between updates. A delayed report
        // of frame zero alone is insufficient evidence of a shorter copy.
        m_shorter |= s.pastEnd || (wrapped && s.masterLength > s.length + EndRounding);
        if (!s.pastEnd)
            m_tail = 0.;
        // Positions move in steps of a frame and can come late, so one lead alone is not exact.
        m_lead += (s.lead - m_lead) / (s.sound ? 4. : 8.);

        // A master that was late the last time is waited for with the first picture, where it
        // is seen least. All nodes count the same drawn frames, and go on with the same one.
        // Without sound, a late first picture (e.g. of a hardware decoder) is late on the nodes too.
        const double first = secondPicture(s.frame);
        const double minLead = smallLead(s.frame);
        const bool restarted = s.sound && m_drawn < m_hold && s.position < first && s.lead > -minLead
            && s.lead <= MaxLead;
        if (!m_waiting) {
            // Once the master is past our end, a wrapped picture is definitely ahead.
            const bool ahead = (s.pastEnd || (m_shorter && wrapped) || m_lead > minLead)
                && s.lead > 0. && s.lead <= mostLead(s.frame, s.sound)
                && s.position >= -SeekTolerance && s.position < Window;
            const bool bothFirst = m_shorter && !s.sound && s.position < first && s.master < first;
            if (m_waited || !(restarted || ahead || bothFirst))
                return false;
            m_waiting = true;
            m_first = restarted;
            m_giveUp = s.now + std::max(s.lead, 0.) / speed + Patience;
            return true;
        }
        // The master can play several seconds beyond the local end. Extend
        // the timeout only when it advances through those missing pictures.
        if (s.pastEnd && s.master > m_tail) {
            m_tail = s.master;
            m_giveUp = std::max(m_giveUp, s.now + Patience);
        }
        // For a shorter copy, wait for real progress. The previous restart
        // can be faster than this one, leading to a second pause mid-turn.
        const bool started = s.master >= first || (!s.sound && !m_shorter && m_drawn > std::max(1, m_hold));
        const bool there = m_first ? !restarted : s.lead < s.frame / 2. && started;
        if (there || s.lead > MaxLead || s.now > m_giveUp) {
            m_waiting = false;
            m_waited = !there || m_shorter;
        }
        return m_waiting;
    }

private:
    // A smaller lead stays until the next restart: nodes that act on it differently would
    // show different pictures.
    static double smallLead(double frame) { return std::max(frame * 1.5, 0.06); }
    // What such a lead can look like at most, see applies().
    static double seenLead(double frame) { return smallLead(frame) + 2. * frame; }
    // The largest lead to wait for. Without sound, it is small. A larger one has another reason.
    static double mostLead(double frame, bool sound) {
        return sound ? MaxLead : std::max(MaxSilentLead, seenLead(frame));
    }

    // Measures how late the master is once it has started again.
    void watchMaster(const State& s, double speed) {
        const double before = std::exchange(m_master, s.master);
        if (s.master < before && s.master < Started && before > s.length - Window) {
            m_drawn = 1;
            m_since = s.now;
        } else if (m_drawn > 0 && s.master < Started) {
            ++m_drawn;
        } else if (m_drawn > 0) {
            const double late = s.now - m_since - s.master / speed;
            const double drawTime = (s.now - m_since) / m_drawn;
            // One less, as a player that was paused needs a moment to go on.
            m_hold = late < Restart ? 0 : static_cast<int>(std::lround(late / drawTime)) - 1;
            m_drawn = 0;
        }
    }

    // The time after a restart in which the node waits, and before the end from which the
    // master restarts. Anything else is a seek.
    static constexpr double Window = 0.5;
    static constexpr double MaxLead = 3.;
    static constexpr double MaxSilentLead = 0.25;
    // Where the master plays at its normal pace again.
    static constexpr double Started = 0.15;
    // A restart without sound is not later than this.
    static constexpr double Restart = 0.045;
    // How much longer than expected the master may need, before the node plays on without it.
    static constexpr double Patience = 1.;

    bool m_waiting = false;
    bool m_first = false; // waiting with the first picture
    bool m_waited = false;
    bool m_shorter = false;
    double m_tail = 0.;
    double m_giveUp = 0.;
    double m_position = 0.;
    double m_lead = 0.;
    double m_master = 0.;
    double m_since = 0.; // The master's restart.
    int m_drawn = 0;     // Drawn frames since then, until it has started.
    int m_hold = 0;      // For how many of them a node holds the first picture.
};

} // namespace cplay::sync
