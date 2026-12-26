/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "audio/soundfeatures.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace cplay::audio {

namespace {

// Bass, mid and treble, in Hz.
constexpr float BandEdges[] = {20.f, 150.f, 2500.f, 16000.f};
constexpr float SpectrumEnd = 24000.f;
// The bands in which a beat is looked for are spaced evenly to the ear.
constexpr float FluxStart = 40.f;
constexpr float FluxEnd = 10000.f;

// Below this the whole sound counts as silence (-74 dB). Low, as the volume can be turned down.
constexpr float SilentLevel = 0.0002f;
// How long a loud part keeps what follows small.
constexpr double ReferenceSeconds = 6.0;
constexpr double ReleaseSeconds = 0.18;
constexpr double BeatSeconds = 0.16;
constexpr double ShortestBeat = 0.24; // 250 per minute

float falling(double seconds, double constant) {
    return static_cast<float>(std::exp(-seconds / constant));
}

} // namespace

SoundFeatures::SoundFeatures() {
    for (int i = 0; i < WindowSize; ++i)
        m_window[i] = 0.5f - 0.5f * std::cos(2.f * std::numbers::pi_v<float> * static_cast<float>(i) / WindowSize);
    for (int i = 0; i < WindowSize / 2; ++i) {
        const double angle = -2.0 * std::numbers::pi * i / WindowSize;
        m_cos[i] = static_cast<float>(std::cos(angle));
        m_sin[i] = static_cast<float>(std::sin(angle));
    }
}

void SoundFeatures::add(const float *samples, int sampleRate) {
    if (sampleRate <= 0)
        return;

    // Fourier transform, radix 2.
    for (int i = 0, j = 0; i < WindowSize; ++i) {
        const float sample = std::isfinite(samples[i]) ? samples[i] : 0.f;
        m_real[j] = sample * m_window[i];
        m_imag[j] = 0.f;
        int bit = WindowSize >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
    }
    for (int size = 2; size <= WindowSize; size *= 2) {
        const int half = size / 2;
        const int step = WindowSize / size;
        for (int start = 0; start < WindowSize; start += size) {
            for (int k = 0; k < half; ++k) {
                const float c = m_cos[k * step], s = m_sin[k * step];
                const int a = start + k, b = a + half;
                const float re = m_real[b] * c - m_imag[b] * s;
                const float im = m_real[b] * s + m_imag[b] * c;
                m_real[b] = m_real[a] - re;
                m_imag[b] = m_imag[a] - im;
                m_real[a] += re;
                m_imag[a] += im;
            }
        }
    }

    // The mean square of the window function is 3/8, and half of the power is in the mirrored part.
    constexpr double Scale = 2.0 / (0.375 * WindowSize * static_cast<double>(WindowSize));
    const float binWidth = static_cast<float>(sampleRate) / WindowSize;
    const float fluxScale = FluxBands / std::log(FluxEnd / FluxStart);
    for (int i = 1; i < WindowSize / 2; ++i) {
        const float frequency = static_cast<float>(i) * binWidth;
        const double power = Scale * (static_cast<double>(m_real[i]) * m_real[i] + static_cast<double>(m_imag[i]) * m_imag[i]);
        if (frequency >= BandEdges[0] && frequency < BandEdges[3]) {
            m_bandPower[SoundFrame::Level] += power;
            const int band = frequency < BandEdges[1] ? SoundFrame::Bass : frequency < BandEdges[2] ? SoundFrame::Mid : SoundFrame::Treble;
            m_bandPower[static_cast<size_t>(band)] += power;
        }
        if (frequency >= FluxStart && frequency < FluxEnd)
            m_fluxPower[static_cast<size_t>(std::log(frequency / FluxStart) * fluxScale)] += power;
        const int point = static_cast<int>(frequency / SpectrumEnd * SoundFrame::Points);
        if (point < SoundFrame::Points)
            m_spectrumPower[static_cast<size_t>(point)] += power;
    }

    // The same stretch of time for all sources: 21 ms.
    const float samplesPerPoint = static_cast<float>(sampleRate) * 0.0213f / SoundFrame::Points;
    const float first = static_cast<float>(WindowSize - 1) - samplesPerPoint * (SoundFrame::Points - 1);
    for (int i = 0; i < SoundFrame::Points; ++i) {
        const float position = std::max(0.f, first + samplesPerPoint * static_cast<float>(i));
        const int index = std::min(static_cast<int>(position), WindowSize - 2);
        const float sample = std::lerp(samples[index], samples[index + 1], position - static_cast<float>(index));
        if (std::isfinite(sample))
            m_waveform[static_cast<size_t>(i)] += sample;
    }
}

SoundFrame SoundFeatures::finish(double seconds) {
    seconds = std::clamp(seconds, 0.0, 1.0);
    m_time += seconds;
    SoundFrame frame;

    const float keep = falling(seconds, ReferenceSeconds);
    const float release = falling(seconds, ReleaseSeconds);
    const bool silent = m_bandPower[SoundFrame::Level] < static_cast<double>(SilentLevel) * SilentLevel;
    for (size_t i = 0; i < m_bandPower.size(); ++i) {
        const float level = static_cast<float>(std::sqrt(m_bandPower[i]));
        // A part with little in it, such as bass in speech, stays small.
        const float least = i == SoundFrame::Level ? SilentLevel : 0.1f * m_reference[SoundFrame::Level];
        m_reference[i] = std::max({level, least, m_reference[i] * keep});
        m_shown[i] = std::max(silent ? 0.f : level / m_reference[i], m_shown[i] * release);
        frame.bands[i] = m_shown[i] < 0.001f ? 0.f : m_shown[i];
    }

    // As the ear hears it: 60 dB from nothing to full.
    float strongest = SilentLevel * SilentLevel;
    for (double power : m_spectrumPower)
        strongest = std::max(strongest, static_cast<float>(power));
    m_spectrumReference = std::max(strongest, m_spectrumReference * keep);
    for (size_t i = 0; i < frame.spectrum.size(); ++i) {
        const double decibel = 10.0 * std::log10(m_spectrumPower[i] / m_spectrumReference + 1.0e-12);
        frame.spectrum[i] = static_cast<uint8_t>(std::lround(std::clamp(1.0 + decibel / 60.0, 0.0, 1.0) * 255.0));
    }

    float peak = 4.f * SilentLevel;
    for (float sample : m_waveform)
        peak = std::max(peak, std::abs(sample));
    m_waveformReference = std::max(peak, m_waveformReference * keep);
    for (size_t i = 0; i < frame.waveform.size(); ++i)
        frame.waveform[i] = static_cast<uint8_t>(std::lround(128.f + 127.f * std::clamp(m_waveform[i] / m_waveformReference, -1.f, 1.f)));

    findBeat(seconds);
    const float beat = falling(m_time - m_lastBeat, BeatSeconds);
    frame.bands[SoundFrame::Beat] = beat < 0.001f ? 0.f : beat;
    frame.beats = m_beats;

    m_bandPower.fill(0.0);
    m_fluxPower.fill(0.0);
    m_spectrumPower.fill(0.0);
    m_waveform.fill(0.f);
    return frame;
}

SoundFrame SoundFrame::example(double seconds) {
    SoundFrame frame;
    const double beats = std::max(0.0, seconds) * 2.0;
    const float t = static_cast<float>(std::fmod(std::max(0.0, seconds), 3600.0));
    const float hit = std::exp(-4.f * static_cast<float>(beats - std::floor(beats)));
    frame.beats = static_cast<uint32_t>(beats) + 1;
    frame.bands[Beat] = hit;
    frame.bands[Bass] = 0.2f + 0.7f * hit;
    frame.bands[Mid] = 0.5f + 0.3f * std::sin(1.3f * t);
    frame.bands[Treble] = 0.4f + 0.3f * std::sin(2.1f * t + 1.f);
    frame.bands[Level] = 0.45f + 0.35f * hit;
    for (int i = 0; i < Points; ++i) {
        const float x = static_cast<float>(i) / Points;
        const float wave = 0.5f * std::sin(25.f * x + 9.f * t) + 0.3f * std::sin(63.f * x - 5.f * t) + 0.2f * std::sin(141.f * x + 13.f * t);
        frame.waveform[static_cast<size_t>(i)] = static_cast<uint8_t>(std::lround(128.f + 110.f * frame.bands[Level] * wave));
        const float tones = 0.65f + 0.35f * std::sin(70.f * x + 2.f * t) * std::sin(23.f * x - 3.f * t);
        const float loudness = (x < 0.05f ? frame.bands[Bass] : frame.bands[Mid]) * std::exp(-2.5f * x) * tones;
        frame.spectrum[static_cast<size_t>(i)] = static_cast<uint8_t>(std::lround(255.f * std::clamp(loudness, 0.f, 1.f)));
    }
    return frame;
}

// A beat is a sudden rise in several bands at once, the low ones counting most, that stands out from
// the rises of the last second.
void SoundFeatures::findBeat(double seconds) {
    Onset now;
    now.time = m_time;
    const float reference = std::max(m_reference[SoundFrame::Level], 4.f * SilentLevel);
    for (size_t i = 0; i < m_fluxPower.size(); ++i)
        now.loudness[i] = std::log1p(50.f * static_cast<float>(std::sqrt(m_fluxPower[i])) / reference);

    while (!m_onsets.empty() && m_time - m_onsets.front().time > 1.0)
        m_onsets.pop_front();
    // Against the loudest of a while, as noise goes up and down all the time. The latest 25 ms are
    // left out: the window does not show a change faster.
    std::array<float, FluxBands> before{};
    bool hasBefore = false;
    for (auto it = m_onsets.rbegin(); it != m_onsets.rend() && m_time - it->time <= 0.15; ++it) {
        if (m_time - it->time < 0.024)
            continue;
        for (size_t i = 0; i < before.size(); ++i)
            before[i] = std::max(before[i], it->loudness[i]);
        hasBefore = true;
    }
    if (hasBefore) {
        for (size_t i = 0; i < before.size(); ++i) {
            const float weight = i < 6 ? 2.f : i < 12 ? 1.f : 0.5f;
            now.flux += weight * std::max(0.f, now.loudness[i] - before[i]);
        }
    }

    double mean = 0.0, square = 0.0;
    for (const Onset &onset : m_onsets) {
        mean += onset.flux;
        square += static_cast<double>(onset.flux) * onset.flux;
    }
    const double count = std::max<double>(1.0, static_cast<double>(m_onsets.size()));
    mean /= count;
    const double deviation = std::sqrt(std::max(0.0, square / count - mean * mean));

    m_strongestFlux = std::max(now.flux, m_strongestFlux * falling(seconds, 4.0));
    const bool standsOut = now.flux > 4.0 && now.flux > mean + 1.6 * deviation && now.flux > 0.45f * m_strongestFlux;
    if (standsOut && m_time - m_lastBeat >= ShortestBeat) {
        m_lastBeat = m_time;
        ++m_beats;
    }
    m_onsets.push_back(now);
}

} // namespace cplay::audio
