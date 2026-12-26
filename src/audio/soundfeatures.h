/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CPLAY_SOUNDFEATURES_H
#define CPLAY_SOUNDFEATURES_H

#include <array>
#include <cstdint>
#include <deque>

namespace cplay::audio {

// What a picture can follow in the sound, at one moment.
struct SoundFrame {
    enum Band { Level, Bass, Mid, Treble, Beat, BandCount };
    static constexpr int Points = 512;

    // 0..1 whatever the volume: the first four are relative to how loud it has been lately. Beat is
    // 1 on a beat and then falls to 0.
    std::array<float, BandCount> bands{};
    uint32_t beats = 0; // counts them
    std::array<uint8_t, Points> waveform{}; // the latest samples, oldest first; silence is 128
    std::array<uint8_t, Points> spectrum{}; // evenly from 0 to 24 kHz

    SoundFrame() { waveform.fill(128); }
    bool operator==(const SoundFrame &) const = default;

    // Made-up music with two beats per second, to show what follows the sound when none plays.
    static SoundFrame example(double seconds);
};

// Finds them in the sound. Every few milliseconds, call add() with the latest samples of each source
// that plays, and then finish().
class SoundFeatures {
public:
    static constexpr int WindowSize = 2048;

    SoundFeatures();
    // WindowSize samples, oldest first. The sources can have different sample rates.
    void add(const float *samples, int sampleRate);
    // seconds: since the previous call.
    SoundFrame finish(double seconds);

private:
    static constexpr int FluxBands = 24;

    struct Onset {
        double time = 0.0;
        std::array<float, FluxBands> loudness{};
        float flux = 0.f;
    };

    void findBeat(double seconds);

    std::array<float, WindowSize> m_window{};
    std::array<float, WindowSize> m_real{};
    std::array<float, WindowSize> m_imag{};
    std::array<float, WindowSize / 2> m_cos{};
    std::array<float, WindowSize / 2> m_sin{};

    // Sums over the sources, until finish(). Powers are mean squares.
    std::array<double, 4> m_bandPower{};
    std::array<double, FluxBands> m_fluxPower{};
    std::array<double, SoundFrame::Points> m_spectrumPower{};
    std::array<float, SoundFrame::Points> m_waveform{};

    std::array<float, 4> m_reference{}; // the loudest lately
    std::array<float, 4> m_shown{};
    float m_spectrumReference = 0.f;
    float m_waveformReference = 0.f;

    double m_time = 0.0;
    std::deque<Onset> m_onsets; // the last second
    float m_strongestFlux = 0.f;
    double m_lastBeat = -1.0e9;
    uint32_t m_beats = 0;
};

} // namespace cplay::audio

#endif // CPLAY_SOUNDFEATURES_H
