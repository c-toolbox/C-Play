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
out vec2 cplay_uv;
void main() {
    vec2 ndc = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    cplay_uv = ndc * 0.5 + 0.5;
    gl_Position = vec4(ndc, 0.0, 1.0);
}
)";

// Placed before the source of the file. Names the file can use are the ones ISF defines, plus
// cplay_direction. They are macros where a value depends on the pixel, so that the source may
// also use them to initialize its own global variables.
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
vec4 cplay_fragColor = vec4(0.0, 0.0, 0.0, 1.0);

// Direction from the dome centre to where the picture shows uv: +y the zenith, -z the front,
// +x to the right, before the layer is rotated. A flat picture is a 90 degree wide view ahead.
vec3 cplay_directionAt(vec2 uv) {
    const float PI = 3.14159265358979;
    if (cplay_gridMode == 2) { // dome master, the front at the bottom
        vec2 c = uv * 2.0 - 1.0;
        float rho = length(c);
        float polar = min(rho * cplay_halfFov, PI);
        vec2 side = rho > 0.0 ? c * (sin(polar) / rho) : vec2(0.0);
        return vec3(side.x, cos(polar), side.y);
    }
    if (cplay_gridMode == 3) { // equirectangular, the front in the middle
        float az = (uv.x * 2.0 - 1.0) * PI;
        float el = (uv.y - 0.5) * PI;
        return vec3(cos(el) * sin(az), sin(el), -cos(el) * cos(az));
    }
    if (cplay_gridMode == 4) { // equi-angular cubemap, the inverse of xyz_to_eac() in layersrenderer.cpp
        vec2 pad = 2.0 / RENDERSIZE;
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

#define cplay_direction cplay_directionAt(cplay_uv)
#define cplay_fragCoord vec4(cplay_uv * RENDERSIZE, 0.0, 1.0)
#define isf_FragNormCoord cplay_uv
#define vv_FragNormCoord cplay_uv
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
    cplay_outColor = clamp(color, 0.0, 1.0);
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

// The fragment shader for the source of a file: GLSL that a core profile accepts, with the
// inputs declared and the names ISF defines available.
std::string buildFragment(std::string_view source, const std::vector<Input> &inputs) {
    std::vector<Token> tokens = tokenize(source);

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

        if (token.text == "gl_FragColor") {
            token.text = "cplay_fragColor";
        } else if (token.text == "gl_FragCoord") {
            token.text = "cplay_fragCoord";
        } else if (token.text.starts_with("texture2D")) {
            token.text.erase(7, 2); // texture2D, texture2DLod, ... -> texture, textureLod, ...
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
    for (const Input &input : inputs) {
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
    return out;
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
    if (type == "image")
        throw ParseError(std::format("it needs an image or video (\"{}\"), which is not supported", name));
    if (type == "audio" || type == "audioFFT")
        throw ParseError(std::format("it needs sound (\"{}\"), which is not supported", name));
    throw ParseError(std::format("the parameter \"{}\" has the unknown type \"{}\"", name, type));
}

Input readInput(const json &object) {
    if (!object.is_object())
        throw ParseError("a parameter in INPUTS is not an object");
    Input input;
    input.name = text(object, "NAME");
    input.type = inputType(text(object, "TYPE"), input.name);

    // The name goes into the source as is.
    if (input.name.empty() || !isIdentifierStart(input.name[0])
        || !std::ranges::all_of(input.name, isIdentifierPart)
        || input.name.starts_with("gl_") || input.name.starts_with("cplay_"))
        throw ParseError(std::format("\"{}\" cannot be used as a parameter name", input.name));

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
        Input input = readInput(object);
        if (!names.insert(input.name).second)
            throw ParseError(std::format("the parameter name \"{}\" is used twice or reserved", input.name));
        shader.inputs.push_back(std::move(input));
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

ParseResult parse(std::string_view source) {
    try {
        if (source.find_first_not_of(" \t\r\n") == std::string_view::npos)
            throw ParseError("it is empty");
        auto shader = std::make_shared<Shader>();
        if (const auto header = findHeader(source))
            readHeader(*header, *shader);
        shader->fragment = buildFragment(source, shader->inputs);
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
