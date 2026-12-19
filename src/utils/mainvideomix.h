// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <utility>

namespace cplay::sync {

struct MainVideoMix {
    int prepareId = 0;
    int seekFromId = 0; // Reuse this paused deck when changing its start time.
    bool dirty = false;
    std::string loadedFile, nodeMediaMap, audioTrackFile;
    double position = 0;
    int audioId = -1;
    int takeId = 0;
    float progress = 1.f;

    // SGCT may decode several frames before a draw. Keep the payload until
    // consumed or superseded, and keep a take paired with its file load.
    void receive(MainVideoMix&& frame, bool newLoad) {
        if (!newLoad)
            frame.takeId = takeId;
        if (frame.dirty) {
            *this = std::move(frame);
            return;
        }
        if (prepareId != frame.prepareId)
            dirty = false;
        prepareId = frame.prepareId;
        takeId = frame.takeId;
        progress = frame.progress;
    }
};

} // namespace cplay::sync
