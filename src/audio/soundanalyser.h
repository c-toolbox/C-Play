/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CPLAY_SOUNDANALYSER_H
#define CPLAY_SOUNDANALYSER_H

#include "audio/soundfeatures.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace cplay::audio {

// The latest samples of something that plays, as one channel. Written by one real-time thread.
class SoundTap {
public:
    // Adds what an output plays. Costs nothing while no one listens.
    void write(const float *interleaved, int channels, std::size_t frames, int sampleRate);
    // The latest samples, oldest first. False when nothing has been written lately.
    bool read(std::array<float, SoundFeatures::WindowSize> &samples, int &sampleRate) const;

    static std::atomic_bool s_listening;

private:
    static constexpr std::size_t Size = 4 * SoundFeatures::WindowSize;
    std::array<std::atomic<float>, Size> m_samples{};
    std::atomic<std::size_t> m_written{0};
    std::atomic<int> m_sampleRate{0};
    std::atomic<int64_t> m_lastWriteMs{0};
};

// Listens to everything this machine plays with C-Play, for pictures that follow the sound. On
// Windows, the system records what the process and its child processes play. It does not see ASIO,
// exclusive WASAPI and JACK: SharedAudioOutput adds what it plays there (see addTap()), and what
// reaches the playback ports of JACK is read from there.
class SoundAnalyser {
public:
    static SoundAnalyser &instance();

    // Any thread. The first call starts to listen, which ends a few seconds after the last one.
    SoundFrame current();
    // Why there is no sound to follow, or empty.
    std::string problem() const;

    void addTap(std::shared_ptr<SoundTap> tap);

private:
    SoundAnalyser() = default;
    ~SoundAnalyser();

    void run();

    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::thread m_thread;
    bool m_running = false; // the thread has not decided to end
    bool m_stop = false;
    std::chrono::steady_clock::time_point m_lastUse;
    SoundFrame m_frame;
    uint32_t m_beats = 0; // counted by threads that have ended
    std::string m_problem;
    std::vector<std::weak_ptr<SoundTap>> m_taps;
};

} // namespace cplay::audio

#endif // CPLAY_SOUNDANALYSER_H
