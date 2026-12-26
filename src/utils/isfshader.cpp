/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <utils/isfshader.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>

using json = nlohmann::json;

namespace cplay::isf {

namespace {

// Thrown while parsing; becomes ParseResult::error.
struct ParseError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// ---- GLSL ------------------------------------------------------------------

constexpr std::string_view Vertex = R"(#version 330 core
// From the part of the texture that is drawn to the picture in it, which can be flipped or turned.
uniform mat2 cplay_uvMatrix = mat2(1.0);
uniform vec2 cplay_uvOffset = vec2(0.0);
out vec2 cplay_uv;
void main() {
    vec2 ndc = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    cplay_uv = cplay_uvMatrix * (ndc * 0.5 + 0.5) + cplay_uvOffset;
    gl_Position = vec4(ndc, 0.0, 1.0);
}
)";

// Placed before the source of the file. Names the file can use are the ones ISF defines, plus
// cplay_direction, cplay_directionAt(), cplay_uvAt(), cplay_flat, cplay_sound and cplay_beat. They are macros
// where a value depends on the pixel, so that the source may also use them to initialize its own
// global variables.
constexpr std::string_view Prologue = R"(#define CPLAY 1
layout(location = 0) out vec4 cplay_outColor;
in vec2 cplay_uv;
uniform int PASSINDEX;
uniform int FRAMEINDEX;
uniform float TIME;
uniform float TIMEDELTA;
uniform vec2 RENDERSIZE;
uniform vec4 DATE;
uniform int cplay_gridMode;    // BaseLayer::GridMode the picture is shown with
uniform float cplay_halfFov;   // dome: angle from the zenith to the edge of the image circle, in radians
uniform vec4 cplay_sound;      // level, bass, mid and treble of the sound the master plays, 0..1
uniform float cplay_beat;      // 1 on a beat, then falling to 0
vec4 cplay_fragColor = vec4(0.0, 0.0, 0.0, 1.0);

// As an effect on another layer (see ShaderLayer::applyTo()): its picture, in one eye of its texture.
uniform int cplay_effect = 0;  // 0: no effect, 1: changes the picture, 2: draws over it
uniform float cplay_strength = 1.0;
uniform sampler2D cplay_image;
uniform vec2 cplay_imageSize = vec2(1.0);        // pixels
uniform mat2 cplay_imageMatrix = mat2(1.0);      // from the picture to the texture
uniform vec2 cplay_imageOffset = vec2(0.0);
uniform vec2 cplay_layerSize;                    // pixels of the whole texture
uniform vec4 cplay_region = vec4(1.0, 1.0, 0.0, 0.0); // from the picture to the grid, when it is cropped
uniform mat3 cplay_rotation = mat3(1.0);         // of a cropped fisheye picture

// Direction from the dome centre to where the picture shows uv: +y the zenith, -z the front,
// +x to the right, before the layer is rotated. A flat picture is a 90 degree wide view ahead.
vec3 cplay_directionAt(vec2 uv) {
    const float PI = 3.14159265358979;
    if (cplay_gridMode == 2) { // dome master, the front at the bottom
        vec2 c = (uv * cplay_region.xy + cplay_region.zw) * 2.0 - 1.0;
        float rho = length(c);
        float polar = min(rho * cplay_halfFov, PI);
        vec2 side = rho > 0.0 ? c * (sin(polar) / rho) : vec2(0.0);
        return cplay_rotation * vec3(side.x, cos(polar), side.y);
    }
    if (cplay_gridMode == 3) { // equirectangular, the front in the middle
        uv = uv * cplay_region.xy + cplay_region.zw;
        float az = (uv.x * 2.0 - 1.0) * PI;
        float el = (uv.y - 0.5) * PI;
        return vec3(cos(el) * sin(az), sin(el), -cos(el) * cos(az));
    }
    if (cplay_gridMode == 4) { // equi-angular cubemap, the inverse of xyz_to_eac() in layersrenderer.cpp
        vec2 pad = 2.0 / cplay_layerSize;
        float column = clamp((uv.x - pad.x) / (1.0 - 2.0 * pad.x) * 3.0, 0.0, 2.9999);
        int face = int(column) + (uv.y < 0.5 ? 0 : 3);
        vec2 f = vec2(fract(column), (uv.y - (uv.y < 0.5 ? 0.0 : 0.5) - pad.y) / (0.5 - 2.0 * pad.y));
        f = tan((clamp(f, 0.0, 1.0) - 0.5) * (PI * 0.5));
        vec3 n;
        if (face == 0)      n = vec3(-1.0, -f.y, f.x);  // left
        else if (face == 1) n = vec3(f.x, -f.y, 1.0);   // front
        else if (face == 2) n = vec3(1.0, -f.y, -f.x);  // right
        else if (face == 3) n = vec3(f.y, 1.0, -f.x);   // down, turned
        else if (face == 4) n = vec3(f.y, -f.x, -1.0);  // back, turned
        else                n = vec3(f.y, -1.0, f.x);   // up, turned
        n = normalize(n);
        return vec3(-n.y, n.x, n.z);
    }
    return normalize(vec3(uv * 2.0 - 1.0, -1.0) * vec3(1.0, RENDERSIZE.y / RENDERSIZE.x, 1.0));
}

// The other way: where the picture shows a direction.
vec2 cplay_uvAt(vec3 direction) {
    const float PI = 3.14159265358979;
    vec3 d = normalize(direction);
    if (cplay_gridMode == 2) {
        d = d * cplay_rotation; // turned back
        float side = length(d.xz);
        float rho = atan(side, d.y) / cplay_halfFov;
        vec2 uv = (side > 0.0 ? d.xz * (rho / side) : vec2(0.0)) * 0.5 + 0.5;
        return (uv - cplay_region.zw) / cplay_region.xy;
    }
    if (cplay_gridMode == 3) {
        vec2 uv = vec2(atan(d.x, -d.z) / (2.0 * PI), asin(clamp(d.y, -1.0, 1.0)) / PI) + 0.5;
        return (uv - cplay_region.zw) / cplay_region.xy;
    }
    if (cplay_gridMode == 4) {
        vec3 n = vec3(d.y, -d.x, d.z);
        vec3 a = abs(n);
        int face;
        vec2 f;
        if (a.z >= a.x && a.z >= a.y) {
            face = n.z > 0.0 ? 1 : 4;
            f = (n.z > 0.0 ? vec2(n.x, -n.y) : vec2(-n.y, n.x)) / a.z;
        } else if (a.x >= a.y) {
            face = n.x < 0.0 ? 0 : 2;
            f = (n.x < 0.0 ? vec2(n.z, -n.y) : vec2(-n.z, -n.y)) / a.x;
        } else {
            face = n.y > 0.0 ? 3 : 5;
            f = (n.y > 0.0 ? vec2(-n.z, n.x) : vec2(n.z, n.x)) / a.y;
        }
        f = atan(f) * (2.0 / PI) + 0.5;
        vec2 pad = 2.0 / cplay_layerSize;
        return vec2((f.x + float(face % 3)) * (1.0 - 2.0 * pad.x) / 3.0 + pad.x,
                    f.y * (0.5 - 2.0 * pad.y) + pad.y + (face > 2 ? 0.5 : 0.0));
    }
    vec2 p = d.xy / max(-d.z, 0.001);
    return vec2(p.x, p.y * RENDERSIZE.x / RENDERSIZE.y) * 0.5 + 0.5;
}

// The picture of the layer. Positions outside it give its edge, or the other side of a sphere.
vec2 cplay_textureCoord(vec2 uv) {
    if (cplay_gridMode == 3 && cplay_region == vec4(1.0, 1.0, 0.0, 0.0))
        uv.x = fract(uv.x);
    vec2 edge = 0.5 / cplay_imageSize;
    return cplay_imageMatrix * clamp(uv, edge, 1.0 - edge) + cplay_imageOffset;
}
vec4 cplay_texture(sampler2D image, vec2 uv) { return texture(image, cplay_textureCoord(uv)); }
vec4 cplay_texture(sampler2D image, vec2 uv, float bias) { return texture(image, cplay_textureCoord(uv)); }
vec4 cplay_textureLod(sampler2D image, vec2 uv, float lod) { return textureLod(image, cplay_textureCoord(uv), 0.0); }

vec4 cplay_applyEffect(vec4 color) {
    vec4 image = cplay_texture(cplay_image, cplay_uv);
    if (cplay_effect == 2) // a picture of its own fills the shape of the layer
        color = vec4(mix(image.rgb, color.rgb, color.a), image.a);
    float alpha = mix(image.a, color.a, cplay_strength);
    vec3 rgb = mix(image.rgb * image.a, color.rgb * color.a, cplay_strength);
    return vec4(alpha > 0.0 ? rgb / alpha : color.rgb, alpha);
}

#define cplay_direction cplay_directionAt(cplay_uv)
#define cplay_flat (cplay_gridMode < 2)
#define cplay_fragCoord vec4(cplay_uv * RENDERSIZE, 0.0, 1.0)
#define isf_FragNormCoord cplay_uv
#define vv_FragNormCoord cplay_uv
#define IMG_NORM_PIXEL(image, coord) cplay_texture(image, coord)
#define IMG_PIXEL(image, coord) cplay_texture(image, (coord) / cplay_imageSize)
#define IMG_THIS_NORM_PIXEL(image) cplay_texture(image, cplay_uv)
#define IMG_THIS_PIXEL(image) cplay_texture(image, cplay_uv)
#define IMG_SIZE(image) cplay_imageSize
// The same for the inputs that are sound, see buildFragment().
#define cplay_sound_IMG_NORM_PIXEL(image, coord) texture(image, coord)
#define cplay_sound_IMG_PIXEL(image, coord) texture(image, (coord) / vec2(textureSize(image, 0)))
#define cplay_sound_IMG_THIS_NORM_PIXEL(image) texture(image, cplay_uv)
#define cplay_sound_IMG_THIS_PIXEL(image) texture(image, cplay_uv)
#define cplay_sound_IMG_SIZE(image) vec2(textureSize(image, 0))
)";

// Placed after the source of the file, whose main() is renamed. {} is the variable holding the
// colour. Other hosts store it in 8 bits, so keep it within 0..1 here too, and never let a
// division by zero in a shader spread through filtering and blending.
constexpr std::string_view Epilogue = R"(
void main() {{
    cplay_userMain();
    vec4 color = {};
    if (any(isnan(color)) || any(isinf(color)))
        color = vec4(0.0, 0.0, 0.0, 1.0);
    color = clamp(color, 0.0, 1.0);
    cplay_outColor = cplay_effect == 0 ? color : cplay_applyEffect(color);
}}
)";

// ---- Source ----------------------------------------------------------------

struct Token {
    enum Kind { Identifier, Number, Symbol, Space, Comment } kind;
    std::string text;
};

bool isIdentifierStart(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}

bool isIdentifierPart(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

std::vector<Token> tokenize(std::string_view source) {
    std::vector<Token> tokens;
    size_t i = 0;
    const auto take = [&](Token::Kind kind, size_t end) {
        tokens.push_back({kind, std::string(source.substr(i, end - i))});
        i = end;
    };
    while (i < source.size()) {
        const char c = source[i];
        if (source.substr(i, 2) == "//") {
            const size_t end = source.find('\n', i);
            take(Token::Comment, end == std::string_view::npos ? source.size() : end);
        } else if (source.substr(i, 2) == "/*") {
            const size_t end = source.find("*/", i + 2);
            take(Token::Comment, end == std::string_view::npos ? source.size() : end + 2);
        } else if (std::isspace(static_cast<unsigned char>(c))) {
            size_t end = i + 1;
            while (end < source.size() && std::isspace(static_cast<unsigned char>(source[end])))
                ++end;
            take(Token::Space, end);
        } else if (isIdentifierStart(c)) {
            size_t end = i + 1;
            while (end < source.size() && isIdentifierPart(source[end]))
                ++end;
            take(Token::Identifier, end);
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t end = i + 1;
            while (end < source.size() && (isIdentifierPart(source[end]) || source[end] == '.'))
                ++end;
            take(Token::Number, end);
        } else {
            take(Token::Symbol, i + 1);
        }
    }
    return tokens;
}

// The next token that is not a space or comment, or tokens.size().
size_t nextToken(const std::vector<Token> &tokens, size_t i) {
    for (++i; i < tokens.size(); ++i) {
        if (tokens[i].kind != Token::Space && tokens[i].kind != Token::Comment)
            break;
    }
    return i;
}

// Blanks out [from, to), keeping the line breaks so that line numbers stay right.
void blank(std::vector<Token> &tokens, size_t from, size_t to) {
    for (size_t i = from; i < to && i < tokens.size(); ++i) {
        std::erase_if(tokens[i].text, [](char c) { return c != '\n'; });
        tokens[i].kind = Token::Space;
    }
}

// The first argument of the call whose name is tokens[i], when it is a plain name.
std::string_view firstArgument(const std::vector<Token> &tokens, size_t i) {
    const size_t open = nextToken(tokens, i);
    if (open >= tokens.size() || tokens[open].text != "(")
        return {};
    const size_t name = nextToken(tokens, open);
    return name < tokens.size() && tokens[name].kind == Token::Identifier ? std::string_view(tokens[name].text)
                                                                         : std::string_view();
}

// Completes shader with the fragment shader for the source of a file: GLSL that a core profile
// accepts, with the inputs declared and the names ISF defines available.
void buildFragment(std::string_view source, Shader &shader) {
    std::vector<Token> tokens = tokenize(source);
    const auto isSound = [&shader](std::string_view name) {
        return std::ranges::find(shader.waveforms, name) != shader.waveforms.end()
               || std::ranges::find(shader.spectra, name) != shader.spectra.end();
    };

    int version = 330;
    std::string extensions;
    std::string result = "cplay_fragColor";
    bool hasMain = false;
    bool hasShadertoyMain = false;
    int depth = 0; // inside (), [] or {}
    bool lineStart = true;

    for (size_t i = 0; i < tokens.size(); ++i) {
        Token &token = tokens[i];
        if (token.kind == Token::Space || token.kind == Token::Comment) {
            lineStart |= token.text.find('\n') != std::string::npos;
            continue;
        }
        const bool directive = lineStart && token.text == "#";
        lineStart = false;

        if (directive) {
            // #version and #extension have to come first, before what C-Play adds.
            const size_t name = nextToken(tokens, i);
            if (name < tokens.size() && (tokens[name].text == "version" || tokens[name].text == "extension")) {
                size_t end = name;
                std::string line = "#";
                while (end < tokens.size() && tokens[end].text.find('\n') == std::string::npos) {
                    if (tokens[end].kind != Token::Comment)
                        line += tokens[end].text;
                    ++end;
                }
                if (tokens[name].text == "extension") {
                    extensions += line + "\n";
                } else {
                    const size_t number = nextToken(tokens, name);
                    if (number < end)
                        version = std::clamp(std::atoi(tokens[number].text.c_str()), 330, 460);
                    // The version of OpenGL ES, whose shaders are close enough to try.
                    if (line.find("es") != std::string::npos)
                        version = 330;
                }
                blank(tokens, i, end);
            }
            continue;
        }

        if (token.kind == Token::Symbol) {
            if (token.text == "{" || token.text == "(" || token.text == "[")
                ++depth;
            else if (token.text == "}" || token.text == ")" || token.text == "]")
                --depth;
            continue;
        }
        if (token.kind != Token::Identifier)
            continue;

        if (token.text.starts_with("texture2D"))
            token.text.erase(7, 2); // texture2D, texture2DLod, ... -> texture, textureLod, ...

        if (token.text == "gl_FragColor") {
            token.text = "cplay_fragColor";
        } else if (token.text == "gl_FragCoord") {
            token.text = "cplay_fragCoord";
        } else if (token.text == "texture" || token.text == "textureLod") {
            // The picture can be flipped, or one half of a stereoscopic one.
            if (!shader.image.empty() && firstArgument(tokens, i) == shader.image)
                token.text.insert(0, "cplay_");
        } else if (token.text.starts_with("IMG_")) {
            if (isSound(firstArgument(tokens, i)))
                token.text.insert(0, "cplay_sound_");
        } else if (token.text == "cplay_sound" || token.text == "cplay_beat") {
            shader.readsLevels = true;
        } else if (token.text == "cplay_direction" || token.text == "cplay_directionAt" || token.text == "cplay_uvAt") {
            shader.usesDirection = true;
        } else if (token.text == "main") {
            const size_t next = nextToken(tokens, i);
            if (next < tokens.size() && tokens[next].text == "(") {
                token.text = "cplay_userMain";
                hasMain = true;
            }
        } else if (token.text == "mainImage") {
            hasShadertoyMain = true;
        } else if (depth == 0 && token.text == "varying") {
            throw ParseError("it needs a vertex shader file (.vs), which is not supported");
        } else if (depth == 0 && token.text == "layout") {
            // layout(location = 0) out vec4 name; - drop the layout, the rest is handled below
            size_t end = nextToken(tokens, i);
            while (end < tokens.size() && tokens[end].text != ")")
                ++end;
            const size_t next = end < tokens.size() ? nextToken(tokens, end) : end;
            if (next < tokens.size() && tokens[next].text == "out") {
                blank(tokens, i, end + 1);
                i = end;
            }
        } else if (depth == 0 && token.text == "out") {
            // out vec4 name; - newer GLSL's own output becomes a plain variable
            size_t name = nextToken(tokens, i);
            if (name < tokens.size() && tokens[name].text.ends_with("p")) // highp, mediump, lowp
                name = nextToken(tokens, name);
            if (name < tokens.size() && tokens[name].text == "vec4")
                name = nextToken(tokens, name);
            if (name < tokens.size() && tokens[name].kind == Token::Identifier && tokens[name].text != "vec4") {
                result = tokens[name].text;
                blank(tokens, i, i + 1);
            }
        }
    }

    if (!hasMain) {
        if (hasShadertoyMain)
            throw ParseError("it is written for Shadertoy (mainImage) and has to be converted to ISF first");
        throw ParseError("it has no main() function");
    }

    std::string out = std::format("#version {} core\n", version);
    out += extensions;
    out += Prologue;
    if (!shader.image.empty())
        out += std::format("uniform sampler2D {};\n", shader.image);
    for (const std::vector<std::string> *names : {&shader.waveforms, &shader.spectra}) {
        for (const std::string &name : *names)
            out += std::format("uniform sampler2D {};\n", name);
    }
    for (const Input &input : shader.inputs) {
        const char *type = "float";
        switch (input.type) {
        case InputType::Float: type = "float"; break;
        case InputType::Bool:
        case InputType::Event: type = "bool"; break;
        case InputType::Long: type = "int"; break;
        case InputType::Color: type = "vec4"; break;
        case InputType::Point2D: type = "vec2"; break;
        }
        out += std::format("uniform {} {};\n", type, input.name);
        if (input.type == InputType::Event)
            out += std::format("uniform float cplay_since_{};\n", input.name);
    }
    out += "#line 1\n";
    for (const Token &token : tokens)
        out += token.text;
    out += std::vformat(Epilogue, std::make_format_args(result));
    shader.fragment = std::move(out);
}

// ---- Header ----------------------------------------------------------------

// The JSON of the first comment that holds a JSON object, or nothing.
std::optional<std::string_view> findHeader(std::string_view source) {
    size_t pos = 0;
    while ((pos = source.find("/*", pos)) != std::string_view::npos) {
        const size_t end = source.find("*/", pos + 2);
        if (end == std::string_view::npos)
            return std::nullopt;
        const std::string_view comment = source.substr(pos + 2, end - pos - 2);
        const size_t first = comment.find_first_not_of(" \t\r\n");
        if (first != std::string_view::npos && comment[first] == '{')
            return comment;
        pos = end + 2;
    }
    return std::nullopt;
}

std::string text(const json &object, const char *key) {
    const auto it = object.find(key);
    if (it == object.end())
        return {};
    if (it->is_string())
        return it->get<std::string>();
    return it->is_number() ? it->dump() : std::string();
}

// Files in the wild also write numbers as strings, and booleans as numbers.
std::optional<float> number(const json &value) {
    if (value.is_boolean())
        return value.get<bool>() ? 1.f : 0.f;
    if (value.is_number())
        return value.get<float>();
    if (value.is_string()) {
        const std::string &s = value.get_ref<const std::string &>();
        if (s == "true" || s == "TRUE")
            return 1.f;
        if (s == "false" || s == "FALSE")
            return 0.f;
        float parsed = 0.f;
        const auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), parsed);
        if (error == std::errc() && end == s.data() + s.size())
            return parsed;
    }
    return std::nullopt;
}

// Reads the number or array of numbers under key into value. False when there is none.
bool readValue(const json &object, const char *key, Value &value) {
    const auto it = object.find(key);
    if (it == object.end())
        return false;
    if (it->is_array()) {
        for (size_t i = 0; i < std::min(it->size(), value.size()); ++i)
            value[i] = number((*it)[i]).value_or(value[i]);
        return !it->empty();
    }
    const std::optional<float> single = number(*it);
    if (single)
        value[0] = *single;
    return single.has_value();
}

InputType inputType(const std::string &type, const std::string &name) {
    if (type == "float") return InputType::Float;
    if (type == "bool") return InputType::Bool;
    if (type == "long") return InputType::Long;
    if (type == "color") return InputType::Color;
    if (type == "point2D") return InputType::Point2D;
    if (type == "event") return InputType::Event;
    throw ParseError(std::format("the parameter \"{}\" has the unknown type \"{}\"", name, type));
}

std::string readName(const json &object) {
    if (!object.is_object())
        throw ParseError("a parameter in INPUTS is not an object");
    const std::string name = text(object, "NAME");
    // The name goes into the source as is.
    if (name.empty() || !isIdentifierStart(name[0]) || !std::ranges::all_of(name, isIdentifierPart)
        || name.starts_with("gl_") || name.starts_with("cplay_"))
        throw ParseError(std::format("\"{}\" cannot be used as a parameter name", name));
    return name;
}

Input readInput(const json &object, const std::string &name) {
    Input input;
    input.name = name;
    input.type = inputType(text(object, "TYPE"), name);

    input.label = text(object, "LABEL");
    if (input.label.empty())
        input.label = input.name;

    switch (input.type) {
    case InputType::Float:
    case InputType::Long:
        input.minimum = {0.f};
        input.maximum = {1.f};
        break;
    case InputType::Color:
        input.maximum = {1.f, 1.f, 1.f, 1.f};
        input.defaultValue = {1.f, 1.f, 1.f, 1.f};
        break;
    case InputType::Bool:
        input.maximum = {1.f};
        break;
    case InputType::Point2D:
        input.maximum = {1.f, 1.f};
        break;
    case InputType::Event:
        input.defaultValue = {0.f, -1.f};
        return input;
    }

    if (input.type != InputType::Color && input.type != InputType::Bool) {
        const bool hasMin = readValue(object, "MIN", input.minimum);
        const bool hasMax = readValue(object, "MAX", input.maximum);
        input.hasRange = hasMin && hasMax;
        for (size_t i = 0; i < input.minimum.size(); ++i) {
            if (input.minimum[i] > input.maximum[i])
                std::swap(input.minimum[i], input.maximum[i]);
        }
    }

    if (input.type == InputType::Long) {
        if (const auto values = object.find("VALUES"); values != object.end() && values->is_array()) {
            for (const json &value : *values) {
                if (const auto v = number(value))
                    input.values.push_back(static_cast<int>(std::lround(*v)));
            }
        }
        if (const auto labels = object.find("LABELS"); labels != object.end() && labels->is_array()) {
            for (const json &label : *labels)
                input.labels.push_back(label.is_string() ? label.get<std::string>() : label.dump());
        }
        // Labels alone number the choices from 0.
        if (input.values.empty()) {
            for (size_t i = 0; i < input.labels.size(); ++i)
                input.values.push_back(static_cast<int>(i));
        }
        for (size_t i = input.labels.size(); i < input.values.size(); ++i)
            input.labels.push_back(std::to_string(input.values[i]));
        input.labels.resize(input.values.size());
        if (!input.values.empty())
            input.defaultValue[0] = static_cast<float>(input.values.front());
    }

    readValue(object, "DEFAULT", input.defaultValue);
    // A default outside the range widens it: the author's own picture has to be reachable.
    if (input.type == InputType::Float || (input.type == InputType::Long && input.values.empty())
        || (input.type == InputType::Point2D && input.hasRange)) {
        for (int i = 0; i < input.components(); ++i) {
            input.minimum[i] = std::min(input.minimum[i], input.defaultValue[i]);
            input.maximum[i] = std::max(input.maximum[i], input.defaultValue[i]);
        }
    }
    input.defaultValue = input.clamped(input.defaultValue);
    return input;
}

void readHeader(std::string_view header, Shader &shader) {
    json root;
    try {
        root = json::parse(header);
    } catch (const json::exception &e) {
        // "[json.exception.parse_error.101] parse error at line 3, column 5: ..."
        std::string reason = e.what();
        if (const size_t bracket = reason.find("] "); bracket != std::string::npos)
            reason.erase(0, bracket + 2);
        throw ParseError("the ISF description at its top is not valid JSON: " + reason);
    }

    shader.description = text(root, "DESCRIPTION");
    shader.credit = text(root, "CREDIT");
    if (const auto categories = root.find("CATEGORIES"); categories != root.end() && categories->is_array()) {
        for (const json &category : *categories) {
            if (category.is_string() && !category.get_ref<const std::string &>().empty())
                shader.categories.push_back(category.get<std::string>());
        }
    }

    const auto filled = [&](const char *key) {
        const auto it = root.find(key);
        return it != root.end() && !it->empty();
    };
    if (filled("IMPORTED"))
        throw ParseError("it loads image files (IMPORTED), which is not supported");
    bool severalPasses = filled("PERSISTENT_BUFFERS");
    if (const auto passes = root.find("PASSES"); passes != root.end() && passes->is_array()) {
        severalPasses |= passes->size() > 1;
        for (const json &pass : *passes)
            severalPasses |= pass.is_object() && pass.contains("TARGET");
    }
    if (severalPasses)
        throw ParseError("it draws in several passes or keeps earlier frames (PASSES), which is not supported");

    const auto inputs = root.find("INPUTS");
    if (inputs == root.end() || !inputs->is_array())
        return;
    std::set<std::string> names = {"PASSINDEX", "FRAMEINDEX", "TIME", "TIMEDELTA", "RENDERSIZE", "DATE",
                                   "isf_FragNormCoord", "vv_FragNormCoord", "CPLAY", "main"};
    for (const json &object : *inputs) {
        const std::string name = readName(object);
        if (!names.insert(name).second)
            throw ParseError(std::format("the parameter name \"{}\" is used twice or reserved", name));
        const std::string type = text(object, "TYPE");
        if (type == "image") {
            if (!shader.image.empty())
                throw ParseError("it needs several pictures, and an effect gets one: that of the layer it is used on");
            shader.image = name;
        } else if (type == "audio") {
            shader.waveforms.push_back(name);
        } else if (type == "audioFFT") {
            shader.spectra.push_back(name);
        } else {
            shader.inputs.push_back(readInput(object, name));
        }
    }
}

} // namespace

int Input::components() const {
    switch (type) {
    case InputType::Color: return 4;
    case InputType::Point2D:
    case InputType::Event: return 2;
    default: return 1;
    }
}

Value Input::clamped(Value value) const {
    for (float &v : value) {
        if (!std::isfinite(v))
            v = 0.f;
    }
    switch (type) {
    case InputType::Float:
        value[0] = std::clamp(value[0], minimum[0], maximum[0]);
        break;
    case InputType::Bool:
        value[0] = value[0] != 0.f ? 1.f : 0.f;
        break;
    case InputType::Long:
        value[0] = std::round(value[0]);
        if (values.empty())
            value[0] = std::clamp(value[0], minimum[0], maximum[0]);
        else if (std::ranges::find(values, static_cast<int>(value[0])) == values.end())
            value[0] = static_cast<float>(values.front());
        break;
    case InputType::Color:
        for (float &v : value)
            v = std::clamp(v, 0.f, 1.f);
        break;
    case InputType::Point2D:
        for (int i = 0; hasRange && i < 2; ++i)
            value[i] = std::clamp(value[i], minimum[i], maximum[i]);
        break;
    case InputType::Event:
        break;
    }
    return value;
}

const Input *Shader::input(std::string_view name) const {
    const auto it = std::ranges::find(inputs, name, &Input::name);
    return it == inputs.end() ? nullptr : &*it;
}

float Shader::loop() const {
    const Input *loop = input(LoopInput);
    return loop && loop->type == InputType::Float ? std::max(loop->defaultValue[0], 0.f) : 0.f;
}

double Shader::loopedTime(double seconds, const std::vector<Value> &values) const {
    const Input *loop = input(LoopInput);
    const size_t index = loop ? static_cast<size_t>(loop - inputs.data()) : values.size();
    if (index >= values.size() || loop->type != InputType::Float || !(values[index][0] > 0.f))
        return seconds;
    return std::fmod(seconds, static_cast<double>(values[index][0]));
}

ParseResult parse(std::string_view source) {
    try {
        if (source.find_first_not_of(" \t\r\n") == std::string_view::npos)
            throw ParseError("it is empty");
        auto shader = std::make_shared<Shader>();
        if (const auto header = findHeader(source))
            readHeader(*header, *shader);
        buildFragment(source, *shader);
        return {std::move(shader), {}};
    } catch (const ParseError &e) {
        return {nullptr, e.what()};
    } catch (const json::exception &e) {
        return {nullptr, std::string("its ISF description cannot be read: ") + e.what()};
    }
}

std::string_view vertexSource() {
    return Vertex;
}

std::string describeErrors(std::string_view log) {
    // NVIDIA: 0(12) : error C1503: undefined variable "x"
    // AMD, Intel: ERROR: 0:12: 'x' : undeclared identifier
    // Mesa: 0:12(5): error: `x' undeclared
    static const std::regex nvidia(R"(^\s*\d+\((\d+)\)\s*:\s*(?:fatal )?error\s*(?:C\d+)?\s*:\s*(.+)$)");
    static const std::regex amd(R"(^\s*ERROR:\s*\d+:(\d+):\s*(.+)$)");
    static const std::regex mesa(R"(^\s*\d+:(\d+)\(\d+\):\s*(?:preprocessor )?error:\s*(.+)$)");

    std::string first;
    std::string fallback;
    int errors = 0;
    size_t pos = 0;
    while (pos < log.size()) {
        const size_t end = std::min(log.find('\n', pos), log.size());
        std::string line(log.substr(pos, end - pos));
        pos = end + 1;
        while (!line.empty() && (std::isspace(static_cast<unsigned char>(line.back())) || line.back() == '\0'))
            line.pop_back();
        if (line.empty())
            continue;
        std::smatch match;
        if (std::regex_match(line, match, nvidia) || std::regex_match(line, match, amd)
            || std::regex_match(line, match, mesa)) {
            if (errors++ == 0)
                first = std::format("line {}: {}", match[1].str(), match[2].str());
        } else if (fallback.empty()) {
            fallback = line;
        }
    }
    if (errors == 0)
        return fallback.empty() ? "the graphics driver gave no reason" : fallback;
    return errors == 1 ? first : std::format("{} (and {} more)", first, errors - 1);
}

} // namespace cplay::isf
