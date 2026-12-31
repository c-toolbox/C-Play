// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "framesynccontroller.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

namespace cplay::sync {

// The master owns the rate. A new run invalidates feedback from before
// a load, seek, pause, rejoin or operator change.
struct GroupSpeed {
    uint32_t run = 0;
    double base = 1.;
    double rate = 1.;
};

struct DriftReport {
    int node;
    uint32_t run;
    double master;
    double error; // positive when behind the requested position
};

class GroupSpeedController {
public:
    const GroupSpeed& command() const { return m_command; }

    // Data transfer threads. A node has at most one vote in each decision.
    void receive(const DriftReport& report, double now) {
        if (!report.run || report.node < 0 || !std::isfinite(report.master) || !std::isfinite(report.error))
            return;
        const std::lock_guard lock(m_mutex);
        if (report.run != m_command.run)
            return;
        if (m_reports.empty())
            m_firstArrival = now;
        m_reports.insert_or_assign(report.node, report);
    }

    // Master render thread. Return true only when a new common command is due.
    bool update(bool enabled, bool restart, double now, double master, double base,
                double tolerance, double maxAdjust) {
        if (!enabled && !m_command.run)
            return false;
        if (!enabled || !m_command.run || restart || m_command.base != base) {
            const std::lock_guard lock(m_mutex);
            m_reports.clear();
            m_firstArrival = -1.;
            if (++m_generation == 0)
                ++m_generation;
            m_command = { enabled ? m_generation : 0u, base, base };
            m_lastFeedback = now;
            return true;
        }

        // Reports use the same video-time boundaries. Give peers 50 ms
        // to report without waiting in the render loop.
        const double first = m_firstArrival.load();
        if (first >= 0. && now >= first + .05) {
            std::map<int, DriftReport> reports;
            {
                const std::lock_guard lock(m_mutex);
                reports.swap(m_reports);
                m_firstArrival = -1.;
            }
            std::vector<double> errors;
            for (const auto& [node, report] : reports) {
                // Discard reports delayed in transit or from before a loop wrap.
                if (std::abs(master - report.master) <= .3 * base)
                    errors.push_back(report.error);
            }
            if (!errors.empty()) {
                m_lastFeedback = now;
                std::sort(errors.begin(), errors.end());
                const size_t mid = errors.size() / 2;
                const double a = errors[(errors.size() - 1) / 2], b = errors[mid];
                // A split vote (e.g. one of two decoders stalled) must not
                // drag the healthy nodes away from their current position.
                const double error = b - a > .1 || (a < 0. && b > 0.) ? 0. : (a + b) * .5;
                // Start outside the tolerance and stop halfway back in.
                // A borderline master timestamp should not toggle the rate.
                const double margin = m_command.rate == base ? tolerance : tolerance * .5;
                return setRate(FrameSyncController::continuousSpeed(error, base, margin, maxAdjust));
            }
        }
        return now - m_lastFeedback > 1. && setRate(base);
    }

private:
    bool setRate(double rate) {
        if (std::abs(m_command.rate - rate) < 1e-6)
            return false;
        m_command.rate = rate;
        return true;
    }

    GroupSpeed m_command;
    uint32_t m_generation = 0;
    double m_lastFeedback = 0.;
    std::mutex m_mutex;
    std::atomic<double> m_firstArrival{-1.};
    std::map<int, DriftReport> m_reports;
};

} // namespace cplay::sync
