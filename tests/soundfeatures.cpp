// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio/soundfeatures.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace cplay::audio;

// A sample of a source at a time in seconds.
using Source = std::function<float(double)>;

struct Playing {
    Source source;
    int sampleRate = 48000;
};

struct Result {
    std::vector<SoundFrame> frames; // one for each step
    uint32_t beats = 0;             // after the first two seconds
    double seconds = 0.0;           // that they were counted in

    float mean(int band) const {
        float sum = 0.f;
        for (size_t i = frames.size() / 2; i < frames.size(); ++i)
            sum += frames[i].bands[static_cast<size_t>(band)];
        return sum / static_cast<float>(frames.size() - frames.size() / 2);
    }
};

void check(bool ok, const std::string &message) {
    if (!ok)
        throw std::runtime_error(message);
}

constexpr double Step = 0.01;

Result listen(const std::vector<Playing> &sources, double seconds) {
    SoundFeatures features;
    Result result;
    std::vector<float> window(SoundFeatures::WindowSize);
    uint32_t beatsBefore = 0;
    for (double time = Step; time < seconds; time += Step) {
        for (const Playing &playing : sources) {
            for (int i = 0; i < SoundFeatures::WindowSize; ++i) {
                const double at = time - static_cast<double>(SoundFeatures::WindowSize - i) / playing.sampleRate;
                window[static_cast<size_t>(i)] = at < 0.0 ? 0.f : playing.source(at);
            }
            features.add(window.data(), playing.sampleRate);
        }
        result.frames.push_back(features.finish(Step));
        if (time < 2.0)
            beatsBefore = result.frames.back().beats;
        for (const float band : result.frames.back().bands)
            check(std::isfinite(band) && band >= 0.f && band <= 1.f, "a band out of range");
    }
    result.beats = result.frames.back().beats - beatsBefore;
    result.seconds = seconds - 2.0;
    return result;
}

float tone(double time, double frequency) {
    return static_cast<float>(std::sin(2.0 * std::numbers::pi * frequency * time));
}

// Noise that is the same at the same time.
float noise(double time) {
    const auto n = static_cast<uint32_t>(std::llround(time * 48000.0));
    uint32_t x = n * 0x9E3779B1u;
    x = (x ^ (x >> 15)) * 0x85EBCA77u;
    x = (x ^ (x >> 13)) * 0xC2B2AE3Du;
    return static_cast<float>((x ^ (x >> 16)) / 2147483648.0 - 1.0);
}

Source kick(double perMinute) {
    return [perMinute](double time) {
        const double since = std::fmod(time, 60.0 / perMinute);
        return 0.8f * static_cast<float>(std::exp(-since * 18.0)) * tone(since, 55.0 + 60.0 * std::exp(-since * 40.0));
    };
}

void checkRate(const Result &result, double perMinute, const std::string &what) {
    const double expected = perMinute / 60.0 * result.seconds;
    check(std::abs(result.beats - expected) <= std::max(1.5, expected * 0.1),
          what + ": " + std::to_string(result.beats) + " beats instead of " + std::to_string(expected));
}

void testSilence() {
    const Result result = listen({{[](double) { return 0.f; }}}, 3.0);
    check(result.frames.back() == SoundFrame(), "silence");
    check(listen({}, 3.0).frames.back() == SoundFrame(), "nothing plays");
}

void testBeats() {
    for (const double perMinute : {90.0, 120.0, 150.0})
        checkRate(listen({{kick(perMinute)}}, 10.0), perMinute, "kick at " + std::to_string(perMinute));
    // Under a pad and some noise.
    const Source mixed = [beat = kick(120.0)](double time) {
        return beat(time) + 0.12f * (tone(time, 220.0) + tone(time, 277.2) + tone(time, 329.6)) + 0.02f * noise(time);
    };
    checkRate(listen({{mixed}}, 10.0), 120.0, "kick in music");
    // Only cymbals.
    const Source cymbals = [](double time) { return 0.3f * noise(time) * static_cast<float>(std::exp(-std::fmod(time, 0.5) * 30.0)); };
    checkRate(listen({{cymbals}}, 10.0), 120.0, "cymbals");

    const Result result = listen({{kick(120.0)}}, 6.0);
    float highest = 0.f, lowest = 1.f;
    for (size_t i = result.frames.size() / 2; i < result.frames.size(); ++i) {
        highest = std::max(highest, result.frames[i].bands[SoundFrame::Beat]);
        lowest = std::min(lowest, result.frames[i].bands[SoundFrame::Beat]);
    }
    check(highest > 0.9f && lowest < 0.1f, "the beat rises and falls");
}

void testNoBeats() {
    check(listen({{[](double time) { return 0.5f * tone(time, 440.0); }}}, 8.0).beats == 0, "beats in a tone");
    const uint32_t beats = listen({{[](double time) { return 0.3f * noise(time); }}}, 8.0).beats;
    check(beats <= 1, "beats in noise: " + std::to_string(beats));
}

void testBands() {
    const Result low = listen({{[](double time) { return 0.5f * tone(time, 80.0); }}}, 4.0);
    check(low.mean(SoundFrame::Bass) > 0.5f && low.mean(SoundFrame::Treble) < 0.1f, "a low tone is bass");
    const Result high = listen({{[](double time) { return 0.5f * tone(time, 6000.0); }}}, 4.0);
    check(high.mean(SoundFrame::Treble) > 0.5f && high.mean(SoundFrame::Bass) < 0.1f, "a high tone is treble");

    // 6 kHz is a quarter of the spectrum, and nothing else is in it.
    const auto &spectrum = high.frames.back().spectrum;
    const auto peak = std::ranges::max_element(spectrum) - spectrum.begin();
    check(std::abs(peak - SoundFrame::Points / 4) <= 2 && spectrum[peak] > 200, "peak of the spectrum at " + std::to_string(peak));
    check(spectrum[20] < 40 && spectrum[400] < 40, "the rest of the spectrum");
    const auto &waveform = high.frames.back().waveform;
    check(*std::ranges::max_element(waveform) > 160 && *std::ranges::min_element(waveform) < 96, "waveform");
}

// The volume does not matter, as long as it can be heard.
void testVolume() {
    const Source music = [beat = kick(120.0)](double time) {
        return beat(time) + 0.1f * tone(time, 440.0) + 0.1f * noise(time) * static_cast<float>(std::exp(-std::fmod(time + 0.25, 0.5) * 50.0));
    };
    const Result loud = listen({{music}}, 6.0);
    const Result quiet = listen({{[music](double time) { return 0.008f * music(time); }}}, 6.0);
    check(quiet.mean(SoundFrame::Treble) > 0.1f, "quiet treble");
    for (int band = 0; band < SoundFrame::BandCount; ++band)
        check(std::abs(loud.mean(band) - quiet.mean(band)) < 0.05f, "band " + std::to_string(band) + " depends on the volume");
    check(loud.beats == quiet.beats, "beats depend on the volume");
}

void testSampleRates() {
    const Result result = listen({{kick(120.0), 44100}, {[](double time) { return 0.3f * tone(time, 6000.0); }, 96000}}, 8.0);
    checkRate(result, 120.0, "two sources");
    check(result.mean(SoundFrame::Bass) > 0.1f && result.mean(SoundFrame::Treble) > 0.5f, "bands of two sources");
    const auto &spectrum = result.frames.back().spectrum;
    check(*std::max_element(spectrum.begin() + 120, spectrum.begin() + 136) > 150, "spectrum at 96 kHz");
}
} // namespace

int main() {
    int failed = 0;
    for (const auto &[name, test] : std::vector<std::pair<std::string, void (*)()>>{
             {"silence", testSilence}, {"beats", testBeats}, {"no beats", testNoBeats},
             {"bands", testBands}, {"volume", testVolume}, {"sample rates", testSampleRates}}) {
        try {
            test();
        } catch (const std::exception &error) {
            std::cerr << name << ": " << error.what() << '\n';
            ++failed;
        }
    }
    if (!failed)
        std::cout << "All sound tests passed\n";
    return failed ? 1 : 0;
}
