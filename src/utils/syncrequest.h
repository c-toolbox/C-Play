// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>

namespace cplay::sync {

// One full send plus the configured repeats. Claim a send BEFORE reading
// the model so changes published during encoding remain pending next frame.
class SyncRequest {
public:
    void request(int repeats = 0) {
        remaining = repeats > 0 ? 1u + static_cast<unsigned>(repeats) : 1u;
    }

    void clear() { remaining = 0; }
    bool pending() const { return remaining.load() != 0; }

    bool consume() {
        unsigned count = remaining.load();
        while (count != 0) {
            if (remaining.compare_exchange_weak(count, count - 1))
                return true;
        }
        return false;
    }

private:
    std::atomic_uint remaining{0};
};

} // namespace cplay::sync
