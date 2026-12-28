/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OUTPUTSTREAM_H
#define OUTPUTSTREAM_H

#include <portaudio.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace cplay::audio {

// Plays the sound of a layer on the output device of the audio settings.
//
// Looking for a sound device, opening and closing it can take seconds, and writing to it waits
// until it has played. All of that happens on a thread of its own, so nothing here holds up the
// thread that draws; only shutdown() waits. A device that cannot be opened is tried again every
// few seconds.
class OutputStream {
public:
    struct Source {
        int channels = 0;
        double sampleRate = 0.;
        unsigned long framesPerBuffer = paFramesPerBufferUnspecified;
        bool mixToOutput = false; // to the speakers of the settings, else the channels as they are
        bool operator==(const Source &) const = default;
    };

    // The callback delivers the sound; without one it comes from write(). The callback can use
    // this object as long as it runs.
    OutputStream(std::string name, PaSampleFormat format, PaStreamCallback *callback = nullptr, void *userData = nullptr);
    ~OutputStream();
    OutputStream(const OutputStream &) = delete;
    OutputStream &operator=(const OutputStream &) = delete;

    // Asks for the output; it plays as soon as it is open. Can be called for every piece of sound.
    // Returns true when it was not asked for before.
    bool open(const Source &source);
    // Pauses or continues an output that was asked for.
    void setPlaying(bool playing);
    bool isPaused() const;
    // The audio settings may have changed: opens it anew if they lead to another output.
    void refresh(const Source &source);
    void close();
    // Closes the output and waits until that is done. Can be opened again afterwards.
    void shutdown();

    bool isOpen() const { return m_open; }
    // Channels of the open output. Safe in the callback.
    int channels() const { return m_channels; }

    // Without a callback: plays interleaved samples with channels() channels. When the device is
    // slower than the source, the oldest sound is dropped.
    void write(std::vector<float> samples, int channels);

private:
    struct Block {
        std::vector<float> samples;
        int channels = 0;
    };

    void run();
    bool openStream(const Source &source);
    void closeStream();
    bool outputChanged(const Source &source) const;
    void fail(const std::string &text);

    const std::string m_name;
    const PaSampleFormat m_format;
    PaStreamCallback *const m_callback;
    void *const m_userData;

    std::atomic_bool m_open = false;
    std::atomic_int m_channels = 0;

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    std::thread m_thread;
    std::optional<Source> m_source; // what was asked for; nothing: closed
    std::deque<Block> m_blocks;
    bool m_playing = true;
    bool m_refresh = false;
    bool m_changed = false; // something for the thread to look at
    bool m_quit = false;

    // Only used by the thread.
    PaStream *m_stream = nullptr;
    PaDeviceIndex m_device = paNoDevice;
    bool m_started = false;
    bool m_paInitialized = false;
    std::string m_lastError;
};

} // namespace cplay::audio

#endif // OUTPUTSTREAM_H
