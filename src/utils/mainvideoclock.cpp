/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "mainvideoclock.h"

#include <mpv/client.h>

#include <utility>

namespace {
// The GUI thread normally stores the position with every video frame.
constexpr auto kGuiThreadIsBusy = std::chrono::milliseconds(100);
// After a longer pause of the sending thread, the first position it gets can be an old one.
constexpr auto kRegularCheck = std::chrono::milliseconds(50);
}

MainVideoClock &MainVideoClock::instance() {
    static MainVideoClock clock;
    return clock;
}

void MainVideoClock::follow(mpv_handle *player) {
    mpv_handle *client = player ? mpv_create_client(player, "cplay-clock") : nullptr;
    if (client) {
        // Only the position. The queue of events is not read while nothing is sent.
        for (int id = MPV_EVENT_SHUTDOWN + 1; id <= MPV_EVENT_HOOK; ++id) {
            if (id != MPV_EVENT_PROPERTY_CHANGE)
                mpv_request_event(client, static_cast<mpv_event_id>(id), 0);
        }
        mpv_observe_property(client, 0, "time-pos", MPV_FORMAT_DOUBLE);
    }
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        std::swap(m_client, client);
        m_readAt = {};
    }
    if (client)
        mpv_destroy(client);
}

void MainVideoClock::positionStored() {
    m_storedAt = Clock::now();
}

double MainVideoClock::positionToSend(double stored) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    const auto now = Clock::now();
    const bool regular = now - std::exchange(m_lastCheck, now) < kRegularCheck;
    while (m_client) {
        const mpv_event *event = mpv_wait_event(m_client, 0);
        if (event->event_id == MPV_EVENT_NONE || event->event_id == MPV_EVENT_SHUTDOWN)
            break;
        if (event->event_id != MPV_EVENT_PROPERTY_CHANGE)
            continue;
        const auto *property = static_cast<const mpv_event_property *>(event->data);
        if (regular && property->format == MPV_FORMAT_DOUBLE) {
            m_position = *static_cast<const double *>(property->data);
            m_readAt = now;
        }
    }
    return m_readAt - m_storedAt.load() > kGuiThreadIsBusy ? m_position : stored;
}
