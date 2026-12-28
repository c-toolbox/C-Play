/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MAINVIDEOCLOCK_H
#define MAINVIDEOCLOCK_H

#include <atomic>
#include <chrono>
#include <mutex>

struct mpv_handle;

// Where the master's main video is, for the data sent to the nodes every frame.
//
// The GUI thread reads the position from the player and stores it for the nodes. While it is busy
// (a presentation is loading, a system dialog is open) the stored position stands still, and the
// nodes would be taken back to it. This follows the player on a connection of its own, which the
// sending thread reads without waiting for mpv or the GUI thread, and steps in until the GUI
// thread is back.
class MainVideoClock {
public:
    static MainVideoClock &instance();

    // GUI thread: the player to follow from now on. nullptr before that player is destroyed.
    void follow(mpv_handle *player);

    // Any thread: a position was just stored for the nodes.
    void positionStored();

    // Sending thread, every frame: the position to send in place of the stored one.
    double positionToSend(double stored);

private:
    using Clock = std::chrono::steady_clock;

    std::mutex m_mutex;
    mpv_handle *m_client = nullptr;
    Clock::time_point m_lastCheck{};
    Clock::time_point m_readAt{};
    double m_position = 0.;
    std::atomic<Clock::time_point> m_storedAt{};
};

#endif // MAINVIDEOCLOCK_H
