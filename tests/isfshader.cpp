// SPDX-License-Identifier: GPL-3.0-or-later

#include "utils/isfshader.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {
using namespace cplay::isf;

void check(bool ok, const std::string &message) {
    if (!ok)
        throw std::runtime_error(message);
}

bool contains(const std::string &text, const std::string &part) {
    return text.find(part) != std::string::npos;
}

std::shared_ptr<const Shader> parsed(const std::string &source) {
    const ParseResult result = parse(source);
    check(result.shader != nullptr, "could not parse: " + result.error);
    return result.shader;
}

void checkError(const std::string &source, const std::string &part) {
    const ParseResult result = parse(source);
    check(!result.shader && contains(result.error, part), "expected \"" + part + "\", got \"" + result.error + "\"");
}

std::string withInputs(const std::string &inputs, const std::string &body = "void main() { gl_FragColor = vec4(1.0); }") {
    return "/*{ \"INPUTS\": [" + inputs + "] }*/\n" + body;
}

// The line the compiler gives to the first occurrence of text, following #line.
int lineOf(const std::string &fragment, const std::string &text) {
    const std::string marker = "#line 1\n";
    const size_t start = fragment.find(marker) + marker.size();
    const size_t pos = fragment.find(text, start);
    check(pos != std::string::npos, "not in the source: " + text);
    int line = 1;
    for (size_t i = start; i < pos; ++i)
        line += fragment[i] == '\n';
    return line;
}

void testCategories() {
    const auto shader = parsed("/*{ \"CATEGORIES\": [\"Generator\", 3, \"\", \"Space\"] }*/\nvoid main() { gl_FragColor = vec4(cplay_direction, 1.0); }");
    check(shader->categories == std::vector<std::string>{"Generator", "Space"}, "categories");
    check(shader->usesDirection, "drawn from the direction");
    const auto flat = parsed("/*{ \"CATEGORIES\": \"Space\" }*/\n// cplay_direction\nvoid main() { gl_FragColor = vec4(isf_FragNormCoord, 0.0, 1.0); }");
    check(flat->categories.empty() && !flat->usesDirection, "a flat picture");
}

void testInputs() {
    const auto shader = parsed(R"(/* A licence comes first. */
/*{
    "DESCRIPTION": "Test", "CREDIT": "Me", "ISFVSN": "2",
    "INPUTS": [
        { "NAME": "speed", "TYPE": "float", "MIN": 0.5, "MAX": 4, "DEFAULT": 2 },
        { "NAME": "on", "TYPE": "bool", "DEFAULT": 1.0 },
        { "NAME": "mode", "LABEL": "Style", "TYPE": "long", "VALUES": [0, 2, 5], "LABELS": ["A", "B", "C"], "DEFAULT": 2 },
        { "NAME": "tint", "TYPE": "color", "DEFAULT": [1.0, 0.5, 0.25] },
        { "NAME": "spot", "TYPE": "point2D", "MIN": [0, 0], "MAX": [1, 1], "DEFAULT": [0.5, 0.25] },
        { "NAME": "pixel", "TYPE": "point2D", "DEFAULT": [300, 200] },
        { "NAME": "hit", "TYPE": "event" }
    ]
}*/
void main() { gl_FragColor = tint; }
)");
    check(shader->description == "Test" && shader->credit == "Me", "description");
    check(shader->inputs.size() == 7, "number of inputs");

    const Input &speed = shader->inputs[0];
    check(speed.type == InputType::Float && speed.minimum[0] == 0.5f && speed.maximum[0] == 4.f
          && speed.defaultValue[0] == 2.f && speed.label == "speed", "float input");
    check(speed.clamped({9.f})[0] == 4.f && speed.clamped({NAN})[0] == 0.5f, "float range");
    check(shader->inputs[1].defaultValue[0] == 1.f, "bool written as a number");

    const Input &mode = shader->inputs[2];
    check(mode.label == "Style" && mode.values.size() == 3 && mode.labels[1] == "B" && mode.defaultValue[0] == 2.f, "long input");
    check(mode.clamped({5.f})[0] == 5.f && mode.clamped({3.f})[0] == 0.f, "a value that is no choice");

    const Input &tint = shader->inputs[3];
    check(tint.components() == 4 && tint.defaultValue == Value({1.f, 0.5f, 0.25f, 1.f}), "colour without alpha");
    check(shader->inputs[4].hasRange && shader->inputs[4].clamped({2.f, -1.f}) == Value({1.f, 0.f}), "point in a range");
    check(!shader->inputs[5].hasRange && shader->inputs[5].clamped({900.f, 10.f})[0] == 900.f, "point in pixels");
    check(shader->inputs[6].type == InputType::Event && shader->inputs[6].defaultValue[1] < 0.f, "event never triggered");
    check(shader->input("tint") == &tint && !shader->input("nope"), "lookup by name");

    for (const char *declaration : {"uniform float speed;", "uniform bool on;", "uniform int mode;", "uniform vec4 tint;",
                                    "uniform vec2 spot;", "uniform bool hit;", "uniform float cplay_since_hit;"})
        check(contains(shader->fragment, declaration), std::string("missing ") + declaration);
}

void testInputDefaults() {
    const auto shader = parsed(withInputs(R"(
        { "NAME": "a", "TYPE": "float" },
        { "NAME": "b", "TYPE": "float", "MIN": 0, "MAX": 1, "DEFAULT": 3 },
        { "NAME": "c", "TYPE": "long", "LABELS": ["x", "y"] },
        { "NAME": "d", "TYPE": "long", "MIN": 2, "MAX": 6, "DEFAULT": 4 },
        { "NAME": "e", "TYPE": "float", "MIN": "1", "MAX": "5", "DEFAULT": "2.5" })"));
    check(shader->inputs[0].minimum[0] == 0.f && shader->inputs[0].maximum[0] == 1.f, "range of a float without one");
    check(shader->inputs[1].maximum[0] == 3.f && shader->inputs[1].defaultValue[0] == 3.f, "default outside the range");
    check(shader->inputs[2].values == std::vector<int>({0, 1}), "labels without values");
    check(shader->inputs[3].clamped({9.f})[0] == 6.f && shader->inputs[3].defaultValue[0] == 4.f, "long in a range");
    check(shader->inputs[4].minimum[0] == 1.f && shader->inputs[4].defaultValue[0] == 2.5f, "numbers written as text");
}

void testSource() {
    // Line numbers have to be those of the file, whatever is moved or removed.
    const auto shader = parsed("/*{\n \"INPUTS\": []\n}*/\n"
                               "#version 120\n"
                               "#extension GL_ARB_gpu_shader5 : enable\n"
                               "// gl_FragColor in a comment\n"
                               "vec2 p = gl_FragCoord.xy / RENDERSIZE;\n"
                               "void main(void)\n"
                               "{ gl_FragColor = texture2D(foo, p); }");
    const std::string &f = shader->fragment;
    check(f.starts_with("#version 330 core\n#extension GL_ARB_gpu_shader5 : enable\n"), "version and extensions come first");
    check(f.find("#version", 1) == std::string::npos, "the version of the file is left");
    check(contains(f, "// gl_FragColor in a comment"), "a comment changed");
    check(contains(f, "vec2 p = cplay_fragCoord.xy / RENDERSIZE;"), "gl_FragCoord");
    check(contains(f, "cplay_fragColor = texture(foo, p);"), "gl_FragColor and texture2D");
    check(contains(f, "void cplay_userMain(void)"), "main() is not renamed");
    check(contains(f, "vec4 color = cplay_fragColor;"), "colour of an ISF shader");
    check(lineOf(f, "vec2 p") == 7 && lineOf(f, "void cplay_userMain") == 8, "line numbers");

    // Newer GLSL with its own output, and a function with an out parameter that has to stay.
    const auto modern = parsed("#version 450 core\n"
                               "layout(location = 0) out vec4 picture;\n"
                               "void split(in vec2 a, out vec4 b) { b = a.xyxy; }\n"
                               "void main() { split(isf_FragNormCoord, picture); }\n");
    check(modern->fragment.starts_with("#version 450 core\n"), "newer version is kept");
    check(contains(modern->fragment, "vec4 color = picture;"), "own output");
    check(!contains(modern->fragment, "out vec4 picture"), "own output is still an output");
    check(contains(modern->fragment, "out vec4 b)"), "out parameter");
    check(lineOf(modern->fragment, "vec4 picture") == 2, "line of the output");

    check(parsed("void main() { gl_FragColor = vec4(1.0); }")->inputs.empty(), "plain fragment shader");
}

// A picture to change is not a parameter, and is always read through cplay_texture().
void testPicture() {
    const auto shader = parsed(withInputs(R"({ "NAME": "inputImage", "TYPE": "image" }, { "NAME": "amount", "TYPE": "float" })",
        "uniform sampler2D other;\n"
        "void main() {\n"
        "    vec4 a = IMG_THIS_PIXEL(inputImage) + IMG_NORM_PIXEL(inputImage, vec2(0.5));\n"
        "    a += texture2D(inputImage, vec2(0.1)) + texture( inputImage, vec2(0.2));\n"
        "    a += texture2D(other, vec2(0.3));\n"
        "    gl_FragColor = a * amount;\n"
        "}"));
    check(shader->image == "inputImage" && !shader->usesSound(), "picture input");
    check(shader->inputs.size() == 1 && shader->inputs[0].name == "amount", "the picture is not a parameter");
    const std::string &code = shader->fragment;
    check(contains(code, "uniform sampler2D inputImage"), "declaration of the picture");
    check(contains(code, "cplay_texture(inputImage, vec2(0.1))") && contains(code, "cplay_texture( inputImage, vec2(0.2))"), "texture() of the picture");
    check(contains(code, " texture(other, vec2(0.3))"), "texture() of something else");
    check(parsed(withInputs(""))->image.empty(), "no picture");
}

void testSound() {
    const auto shader = parsed(withInputs(R"({ "NAME": "wave", "TYPE": "audio" }, { "NAME": "bars", "TYPE": "audioFFT", "MAX": 64 })",
        "void main() { gl_FragColor = IMG_NORM_PIXEL(wave, vec2(0.5)) + IMG_NORM_PIXEL(bars, vec2(0.1)) + texture2D(bars, vec2(0.2)); }"));
    check(shader->inputs.empty() && shader->image.empty(), "sound is not a parameter");
    check(shader->waveforms == std::vector<std::string>{"wave"} && shader->spectra == std::vector<std::string>{"bars"}, "sound inputs");
    check(shader->usesSound() && !shader->readsLevels, "uses the sound");
    check(contains(shader->fragment, "cplay_sound_IMG_NORM_PIXEL(wave") && contains(shader->fragment, " texture(bars, vec2(0.2))"), "reading the sound");

    check(parsed("void main() { gl_FragColor = vec4(cplay_beat); }")->readsLevels, "reads the beat");
    check(parsed("void main() { gl_FragColor = cplay_sound; }")->usesSound(), "reads the levels");
    check(!parsed("void main() { gl_FragColor = vec4(1.0); } // cplay_beat")->usesSound(), "a comment about the beat");
}

void testLoop() {
    const auto shader = parsed(withInputs("{ \"NAME\": \"a\", \"TYPE\": \"float\" }, { \"NAME\": \"loopSeconds\", \"TYPE\": \"float\", \"MIN\": 10, \"MAX\": 900, \"DEFAULT\": 60 }"));
    const auto value = [](float x) { return std::vector<Value>{Value{}, Value{x}}; };
    check(shader->loop() == 60.f, "length of the loop");
    check(shader->loopedTime(59.5, value(60.f)) == 59.5 && shader->loopedTime(60.0, value(60.f)) == 0.0, "time in the first loop");
    // A week later it is still exact to far less than a frame.
    check(std::abs(shader->loopedTime(7 * 86400.0 + 12.345, value(60.f)) - 12.345) < 1e-6, "time after a week");
    check(shader->loopedTime(75.0, value(0.f)) == 75.0 && shader->loopedTime(75.0, {}) == 75.0, "no length");
    const auto endless = parsed(withInputs("{ \"NAME\": \"loopSeconds\", \"TYPE\": \"long\", \"DEFAULT\": 5 }"));
    check(endless->loop() == 0.f && endless->loopedTime(75.0, {Value{5.f}}) == 75.0, "not a length");
}

void testUnsupported() {
    checkError("", "empty");
    checkError("/*{ \"INPUTS\": [ }*/ void main() {}", "not valid JSON");
    checkError(withInputs("{ \"NAME\": \"a\", \"TYPE\": \"image\" }, { \"NAME\": \"b\", \"TYPE\": \"image\" }"), "several pictures");
    checkError(withInputs("{ \"NAME\": \"x\", \"TYPE\": \"cube\" }"), "unknown type");
    checkError(withInputs("{ \"NAME\": \"a b\", \"TYPE\": \"float\" }"), "parameter name");
    checkError(withInputs("{ \"NAME\": \"x; } void y() {\", \"TYPE\": \"float\" }"), "parameter name");
    checkError(withInputs("{ \"NAME\": \"TIME\", \"TYPE\": \"float\" }"), "reserved");
    checkError(withInputs("{ \"NAME\": \"a\", \"TYPE\": \"float\" }, { \"NAME\": \"a\", \"TYPE\": \"bool\" }"), "twice");
    checkError(withInputs("7"), "not an object");
    checkError("/*{ \"PASSES\": [ { \"TARGET\": \"last\", \"PERSISTENT\": true }, {} ] }*/ void main() {}", "PASSES");
    checkError("/*{ \"IMPORTED\": { \"noise\": { \"PATH\": \"n.png\" } } }*/ void main() {}", "IMPORTED");
    checkError("varying vec2 left_coord;\nvoid main() {}", "vertex shader");
    checkError("void mainImage(out vec4 c, in vec2 p) { c = vec4(1.0); }", "Shadertoy");
    checkError("float f() { return 1.0; }", "main()");
    check(parse("/*{ \"PASSES\": [ {} ] }*/ void main() {}").shader != nullptr, "a single pass");
}

void testErrors() {
    check(describeErrors("0(12) : error C1503: undefined variable \"foo\"\n0(14) : error C0000: syntax error\n")
          == "line 12: undefined variable \"foo\" (and 1 more)", "NVIDIA");
    check(describeErrors("0(3) : warning C7050: maybe\n0(9) : error C1503: undefined variable \"x\"\n")
          == "line 9: undefined variable \"x\"", "NVIDIA after a warning");
    check(describeErrors("ERROR: 0:7: 'foo' : undeclared identifier\r\n") == "line 7: 'foo' : undeclared identifier", "AMD");
    check(describeErrors("0:5(12): error: `foo' undeclared\n") == "line 5: `foo' undeclared", "Mesa");
    check(describeErrors("Link failed\n") == "Link failed", "a log without a line");
    check(!describeErrors("").empty(), "an empty log");
}

// The shaders that come with C-Play: readable, labelled, and drawn from the direction so that
// they have no seams on a dome. The name says what a shader is for.
void testLibrary(const std::filesystem::path &folder) {
    int count = 0;
    int loops = 0;
    for (const auto &entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() != ".fs")
            continue;
        ++count;
        const std::string name = entry.path().filename().string();
        std::ifstream file(entry.path(), std::ios::binary);
        const std::string source{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        const ParseResult result = parse(source);
        check(result.shader != nullptr, name + ": " + result.error);
        check(!result.shader->description.empty() && result.shader->credit == "C-Play", name + ": description or credit");
        check(result.shader->image.empty() != name.starts_with("effect_"), name + ": is or is not an effect");
        check(contains(source, "#ifdef CPLAY") && contains(source, "cplay_direction"), name + ": not drawn from the direction");
        check(result.shader->usesSound() || !name.starts_with("sound_"), name + ": does not use the sound");
        check(result.shader->usesDirection && !result.shader->categories.empty(), name + ": no categories, or not for a dome");
        check(std::filesystem::exists(folder / "previews" / (entry.path().stem().string() + ".jpg")), name + ": no picture in previews");
        check(!result.shader->inputs.empty(), name + ": no parameters");
        // What moves by itself repeats without a seam. Tools stand still or step on, and sound follows
        // something that has a time of its own. So do most effects, but some move by themselves, as rain does.
        const auto isTool = [](const std::string &category) { return category == "Test pattern" || category == "Overlay"; };
        const bool moves = !result.shader->usesSound() && std::ranges::none_of(result.shader->categories, isTool);
        const bool repeats = result.shader->loop() > 0.f;
        check(repeats == moves || (!result.shader->image.empty() && !repeats), name + ": should " + (moves ? "" : "not ") + "have a loop");
        loops += repeats;
        for (const Input &input : result.shader->inputs) {
            check(input.label != input.name, name + ": no label for " + input.name);
            check(input.clamped(input.defaultValue) == input.defaultValue, name + ": default out of range for " + input.name);
            check(input.values.size() == input.labels.size(), name + ": choices of " + input.name);
        }
    }
    check(count > 0, "no shaders in " + folder.string());
    for (const auto &entry : std::filesystem::directory_iterator(folder / "previews"))
        check(std::filesystem::exists(folder / (entry.path().stem().string() + ".fs")), "a picture without a shader: " + entry.path().string());
    std::cout << count << " shaders in the library, " << loops << " of them loop\n";
}
} // namespace

int main(int argc, char **argv) {
    try {
        testCategories();
        testInputs();
        testInputDefaults();
        testSource();
        testPicture();
        testSound();
        testLoop();
        testUnsupported();
        testErrors();
        if (argc > 1)
            testLibrary(argv[1]);
        std::cout << "All ISF shader tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
