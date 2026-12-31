// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "loopdistance.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <optional>
#include <utility>

namespace cplay::sync {

// On a rejoin mpv can draw picture zero and report a playback restart before
// it even starts the initial seek. Only publish a texture drawn after that
// seek finishes. Continue rendering throughout so the decoder can progress.
class RejoinPicture {
    using Clock = std::chrono::steady_clock;
    enum class Phase { Ready, Loading, AwaitSeek, Seeking };
    std::atomic<Phase> m_phase = Phase::Ready;
    Clock::time_point m_deadline{};

public:
    // Render thread. Bound the wait from the first draw in case the source
    // cannot seek or mpv coalesces a seek to its current position.
    void load(bool joining) {
        m_deadline = {};
        m_phase = joining ? Phase::Loading : Phase::Ready;
    }
    bool canPublish(Clock::time_point now = Clock::now()) {
        if (m_phase == Phase::Ready)
            return true;
        if (m_deadline == Clock::time_point{})
            m_deadline = now + std::chrono::seconds(1);
        return now >= m_deadline;
    }

    // mpv event thread.
    void requested(double target) {
        Phase expected = Phase::Loading;
        m_phase.compare_exchange_strong(expected, target > 0. ? Phase::AwaitSeek : Phase::Ready);
    }
    void seek() {
        Phase expected = Phase::AwaitSeek;
        m_phase.compare_exchange_strong(expected, Phase::Seeking);
    }
    void restart() {
        Phase expected = Phase::Seeking;
        m_phase.compare_exchange_strong(expected, Phase::Ready);
    }
};

// A node that opens a file while the master already plays it is late by the time that opening,
// seeking and decoding take. This seeks once more, to a time a little ahead of the master, and
// waits there with the picture ready until the master arrives.
class CatchUp {
public:
    enum class Action {
        None, // Follow the master as usual.
        Seek, // Pause, and seek to target().
        Wait, // Hold the current picture.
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
        // Where the media (or its loop) starts and ends. The end is 0 when unknown.
        double start = 0.;
        double end = 0.;
        double now = 0.; // Of any clock.
        // How far the other nodes are ahead of the master, if they have told. Only for alignment,
        // never for measuring master progress.
        std::optional<double> nodesLead = std::nullopt;
        bool pastEnd = false; // A looping file is shorter here than on the master.
        bool sound = false;   // The master plays with sound.
        bool fileLoop = false; // Both players can wrap at their own file end.

        double reference() const { return master + nodesLead.value_or(0.); }
    };

    void start() { *this = CatchUp(); m_active = true; }
    void cancel() { m_active = m_waiting = false; }
    bool active() const { return m_active; }
    // The player is held paused at target().
    bool waiting() const { return m_waiting; }
    double target() const { return m_target; }

    // Called for every frame that is drawn.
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
        // A shorter looping copy has no more pictures to show this turn. Prepare
        // its first picture now, instead of playing into the next turn and then
        // seeking backwards when the master finally restarts.
        const bool finishing = m_deferred && m_deferred->finishing;
        if (s.pastEnd && progressing(s, speed)) {
            m_deferred->finishing = true;
            if (finishing && m_waiting)
                return Action::Wait;
            // Let the decoder show its last picture and wrap naturally.
            if (!m_waiting && s.position >= s.end - std::max(EndMargin, s.frame))
                return Action::None;
            m_target = s.start;
            m_waiting = true;
            return s.position < s.start + s.frame / 2. ? Action::Wait : Action::Seek;
        }
        if (finishing && m_waiting) {
            if (!s.pastEnd && !startsAgain(s, speed))
                return Action::Wait;
            cancel();
            return Action::Play;
        }
        // Both decoders may wrap between two draws, even skipping the only
        // sample past our end. A last picture can be just one draw behind.
        // mpv reports the natural wrap as a seek too. Only a seek issued
        // here (m_waiting) needs to wait for the decoder to finish.
        if ((finishing || s.fileLoop) && !m_waiting && wrapped(s)
            && std::abs(loopLead(s.master, s.position, s.start, s.end))
                <= std::max(MaxLate * speed, s.frame) + EndRounding) {
            cancel();
            return Action::None;
        }
        if (finishing)
            m_deferred->finishing = false;
        watchMaster(s, speed);
        if (!m_waiting)
            return seekAhead(s);

        if (std::abs(m_target - s.reference()) > m_lead * speed + 0.5) {
            // The master sought or looped.
            m_attempts = 0;
            return seekAhead(s);
        }
        // The target can be between two pictures: then the player waits with the second.
        const bool ready = !s.seeking && std::abs(s.position - m_target) <= std::max(Tolerance, s.frame);
        const double late = s.now * speed + m_start - (ready ? s.position : m_target);
        if (late < 0.)
            return Action::Wait;
        if ((ready && late <= MaxLate * speed) || m_attempts >= MaxAttempts) {
            cancel();
            return Action::Play;
        }
        // The master passed by. Allow more time if the picture was not ready.
        if (!ready)
            m_lead = std::min(m_lead * 2., MaxLead);
        return seekAhead(s);
    }

private:
    // Finds the time to start. The master's position moves in steps of a picture. A player that
    // starts shows the picture it waits with for its full duration, and the next one is seen a
    // drawn frame later. So on average, the master has to be half a picture and a drawn frame
    // before the target. Measured: this gives the same picture as on the nodes that play already.
    void watchMaster(const State& s, double speed) {
        if (m_now > 0.)
            m_drawTime += (std::min(s.now - m_now, 0.1) - m_drawTime) / Smooth;
        m_now = s.now;
        const double offset = s.reference() - s.now * speed;
        // Far off at first, and when the master seeks.
        if (std::abs(offset - m_offset) > 2. * s.frame + 0.1)
            m_offset = offset;
        m_offset += (offset - m_offset) / Smooth;
        m_start = m_offset + s.frame / 2. + m_drawTime * speed;
    }

    // Only a new high on the master's own clock extends the deadline. The
    // measured lead of the other nodes can fluctuate even on a stalled frame.
    bool progressing(const State& s, double speed) {
        if (!m_deferred || s.master > m_deferred->furthest) {
            const double remaining = std::max(0., s.end - s.master);
            const double grace = std::max(EndMargin, s.frame + MaxLate);
            if (!m_deferred)
                m_deferred.emplace();
            m_deferred->furthest = s.master;
            m_deferred->until = s.now + (remaining + grace) / speed;
        }
        return s.now < m_deferred->until;
    }

    // Whether a node that holds its first picture goes on, now that the master has restarted.
    // Nodes that LoopWait holds there do so with the master's second picture. They are more than
    // a picture behind it then. The others have not waited, unless the master has sound: then it
    // stays on its first picture until the audio output has started.
    bool startsAgain(const State& s, double speed) {
        if (!std::exchange(m_deferred->restarted, true))
            m_deferred->until = s.now + std::max(Patience, 2. * s.frame) / speed;
        const bool othersPlay = !s.sound && s.nodesLead && *s.nodesLead > -s.frame;
        return othersPlay || s.master - s.start >= secondPicture(s.frame) || s.now >= m_deferred->until;
    }

    bool wrapped(const State& s) const {
        return m_deferred && m_deferred->furthest - s.master > (s.end - s.start) / 2.;
    }

    Action seekAhead(const State& s) {
        const double speed = std::max(s.speed, 0.1);
        const double lead = m_lead * speed;
        if (s.end > 0. && s.reference() + lead > s.end - EndMargin) {
            // Play on until the next turn. Frame spacing or the other nodes' lead can
            // put even its first sample past the deadline. Then follow normally.
            const bool release = m_waiting;
            m_waiting = false;
            m_active = s.start + MinRoom + lead <= s.end - EndMargin
                && !wrapped(s) && progressing(s, speed);
            return release ? Action::Play : Action::None;
        }
        m_deferred.reset();
        ++m_attempts;
        m_target = s.reference() + lead;
        m_waiting = true;
        return Action::Seek;
    }

    // Drawn frames to average over.
    static constexpr double Smooth = 16.;
    // Later than this, it is better to try again.
    static constexpr double MaxLate = 0.1;
    static constexpr double Tolerance = 0.25;
    static constexpr double EndMargin = 0.5;
    // How long a restarted master may stay on its first picture.
    static constexpr double Patience = 1.;
    // A loop has to be this much longer, or the master may never be seen early enough in it.
    static constexpr double MinRoom = 0.1;
    static constexpr double MaxLead = 8.;
    static constexpr int MaxAttempts = 4;

    struct Deferred {
        double furthest;
        double until;
        bool finishing = false; // The master plays pictures that are missing here.
        bool restarted = false; // It has, and this node still holds its first picture.
    };
    std::optional<Deferred> m_deferred;
    bool m_active = false;
    bool m_waiting = false;
    double m_lead = 1.;
    double m_target = 0.;
    int m_attempts = 0;
    double m_now = 0.;
    double m_drawTime = 1. / 60.;
    double m_offset = 0.; // The master's time minus the clock, on average.
    double m_start = 0.;  // When a player waiting at 0 has to start.
};

} // namespace cplay::sync
