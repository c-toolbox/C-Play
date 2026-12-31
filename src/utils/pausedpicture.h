// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cmath>

namespace cplay::sync {

// A node pauses a moment after the master, and can stop at the picture before or after the
// master's. This compares the two once the master stands still. All times are in seconds.
class PausedPicture {
public:
    // Called for every frame that is drawn while both are paused. Returns whether the node
    // has to seek to the position of the master.
    bool step(double master, double node, double now) {
        if (!same(master, m_master)) {
            m_master = master;
            m_since = now;
        }
        if (now - m_since < Still || same(node, master) || same(m_target, master))
            return false;
        m_target = master;
        return m_corrected = true;
    }

    // The master has sought, and this node with it.
    void sought(double target) {
        m_target = target;
        m_corrected = false;
    }

    void cancel() { *this = PausedPicture(); }
    // The last seek came from step().
    bool corrected() const { return m_corrected; }

private:
    // Even at 240 fps, two pictures are 4 ms apart.
    static bool same(double a, double b) { return std::abs(a - b) < 0.002; }

    // When it is told to seek again, the master can report its old position for another 0.3 s.
    static constexpr double Still = 0.5;

    double m_master = -1.;
    double m_since = 0.;
    double m_target = -1.; // Where the node has sought to. Its file may not have that picture.
    bool m_corrected = false;
};

} // namespace cplay::sync
