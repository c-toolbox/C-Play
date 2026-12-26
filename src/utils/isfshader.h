/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ISFSHADER_H
#define ISFSHADER_H

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Reads ISF files (Interactive Shader Format, https://isf.video): a GLSL fragment shader with
// its parameters described as JSON in a comment at the top. ISF is written in older GLSL, so
// the source is adapted to the core profile. No OpenGL here: ShaderLayer compiles the result.
namespace cplay::isf {

enum class InputType {
    Float,
    Bool,
    Long,    // one of a list of integers, or an integer in a range
    Color,   // RGBA, 0..1
    Point2D,
    Event    // a button: true for one frame
};

using Value = std::array<float, 4>;

struct Input {
    std::string name;  // the GLSL uniform
    std::string label; // for the user interface, the name unless the file has a label
    InputType type = InputType::Float;
    Value defaultValue{};
    Value minimum{};
    Value maximum{};
    // Point2D: the file gives a range. Without one the point is in pixels of the picture.
    bool hasRange = false;
    // Long with a list of choices.
    std::vector<int> values;
    std::vector<std::string> labels;

    // How many numbers of a Value the type uses.
    int components() const;
    // value within what the input accepts.
    Value clamped(Value value) const;
};

struct Shader {
    std::string description;
    std::string credit;
    std::vector<std::string> categories;
    std::vector<Input> inputs;
    // Name of the input that is the picture of another layer. Empty: the shader draws a picture of
    // its own.
    std::string image;
    // Names of the inputs that are the sound: its waveform and its spectrum.
    std::vector<std::string> waveforms;
    std::vector<std::string> spectra;
    bool readsLevels = false; // cplay_sound or cplay_beat
    // Draws from the direction of a pixel, so it suits a dome. Others draw a flat picture.
    bool usesDirection = false;
    // The parameter with the length of a loop in seconds, after which the picture repeats. TIME starts
    // over with it, so that it is as exact after a day as it is at first.
    static constexpr std::string_view LoopInput = "loopSeconds";
    // Complete GLSL fragment shader. Line numbers in its compile errors are those of the file.
    std::string fragment;

    const Input *input(std::string_view name) const;
    // Seconds, by default. 0: it does not say that it loops.
    float loop() const;
    // TIME for a time since the start, with these values of the inputs.
    double loopedTime(double seconds, const std::vector<Value> &values) const;
    bool usesSound() const { return readsLevels || !waveforms.empty() || !spectra.empty(); }
};

struct ParseResult {
    std::shared_ptr<const Shader> shader; // null when the file cannot be used
    std::string error;                    // why, for the user
};

// source is the content of the file, as UTF-8. A file without an ISF header is read as a
// plain fragment shader without parameters.
ParseResult parse(std::string_view source);

// Vertex shader of a triangle covering the target, drawn as three vertices without buffers.
std::string_view vertexSource();

// What a driver's compile or link log says is wrong, with the line in the file: the first
// error and how many more there are.
std::string describeErrors(std::string_view log);

} // namespace cplay::isf

#endif // ISFSHADER_H
