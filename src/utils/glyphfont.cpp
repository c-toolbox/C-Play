/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "glyphfont.h"
#include <sgct/log.h>
#include <sgct/opengl.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H
#include FT_STROKER_H
#include <QString>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace {

// Never destroyed: no OpenGL context is current when static objects are.
struct Shared {
    std::mutex mutex;
    FT_Library library = nullptr;
    std::map<std::pair<std::string, int>, std::unique_ptr<GlyphFont>> fonts;
    bool programCreated = false;
    GLuint program = 0;
    GLint mvpLoc = -1;
    GLint colorLoc = -1;
};

Shared& shared() {
    static Shared* s = new Shared;
    return *s;
}

// A quad from 0 to 1. The first row of the texture is the top of the glyph.
constexpr const char* Vert = R"(#version 460 core
uniform mat4 mvp;
out vec2 texCoords;
void main() {
    vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    texCoords = vec2(p.x, 1.0 - p.y);
    gl_Position = mvp * vec4(p, 0.0, 1.0);
}
)";

// Red: how much of the pixel is letter. Green: how much is letter or outline.
constexpr const char* Frag = R"(#version 460 core
in vec2 texCoords;
out vec4 outColor;
uniform vec4 color;
layout(binding = 0) uniform sampler2D tex;
const vec4 OutlineColor = vec4(0.0, 0.0, 0.0, 0.9);
void main() {
    vec2 t = texture(tex, texCoords).rg;
    outColor = mix(OutlineColor, color, t.r) * vec4(1.0, 1.0, 1.0, t.g);
}
)";

// Own program: adding one to SGCT's ShaderManager would move the programs the layers are drawn with.
void createProgram(Shared& s) {
    s.programCreated = true;
    const GLuint program = glCreateProgram();
    for (const auto& [type, source] : { std::pair(GL_VERTEX_SHADER, Vert), std::pair(GL_FRAGMENT_SHADER, Frag) }) {
        const GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        glAttachShader(program, shader);
        glDeleteShader(shader); // freed with the program
    }
    glLinkProgram(program);
    GLint ok = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) {
        char log[1024] = "";
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        sgct::Log::Error(std::format("Text: could not create the shader: {}", log));
        glDeleteProgram(program);
        return;
    }
    s.program = program;
    s.mvpLoc = glGetUniformLocation(program, "mvp");
    s.colorLoc = glGetUniformLocation(program, "color");
}

// The coverage of a pixel, 0 outside the bitmap.
unsigned char coverage(const FT_Bitmap& bitmap, int x, int y) {
    if (x < 0 || y < 0 || x >= static_cast<int>(bitmap.width) || y >= static_cast<int>(bitmap.rows))
        return 0;
    return bitmap.buffer[y * bitmap.pitch + x];
}

struct GlyphDeleter {
    void operator()(FT_Glyph glyph) const { FT_Done_Glyph(glyph); }
};
using GlyphPtr = std::unique_ptr<FT_GlyphRec_, GlyphDeleter>;

// The glyph loaded in the face as a grayscale bitmap, or its outline of one pixel to each side.
GlyphPtr renderGlyph(FT_Library library, FT_Face face, bool outline) {
    FT_Glyph glyph = nullptr;
    if (FT_Get_Glyph(face->glyph, &glyph))
        return nullptr;
    if (outline) {
        FT_Stroker stroker = nullptr;
        if (!FT_Stroker_New(library, &stroker)) {
            FT_Stroker_Set(stroker, 64, FT_STROKER_LINECAP_ROUND, FT_STROKER_LINEJOIN_ROUND, 0);
            FT_Glyph_Stroke(&glyph, stroker, 1);
            FT_Stroker_Done(stroker);
        }
    }
    const FT_Error error = FT_Glyph_To_Bitmap(&glyph, FT_RENDER_MODE_NORMAL, nullptr, 1);
    GlyphPtr result(glyph);
    if (error || reinterpret_cast<FT_BitmapGlyph>(glyph)->bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)
        return nullptr;
    return result;
}

} // namespace

std::mutex& GlyphFont::mutex() {
    return shared().mutex;
}

GlyphFont* GlyphFont::get(const std::string& path, int size) {
    Shared& s = shared();
    const auto key = std::pair(path, size);
    if (const auto it = s.fonts.find(key); it != s.fonts.end())
        return it->second.get();

    if (!s.library && FT_Init_FreeType(&s.library)) {
        s.library = nullptr;
        sgct::Log::Error("Text: could not start FreeType");
        return nullptr;
    }
    FT_Face face = nullptr;
    if (FT_New_Face(s.library, path.c_str(), 0, &face)) {
        sgct::Log::Error(std::format("Text: could not open the font file {}", path));
        return nullptr;
    }
    if (FT_Set_Char_Size(face, size * 64, size * 64, 96, 96)) {
        sgct::Log::Error(std::format("Text: could not use size {} of the font file {}", size, path));
        FT_Done_Face(face);
        return nullptr;
    }
    return s.fonts.emplace(key, std::make_unique<GlyphFont>(face, size)).first->second.get();
}

std::u32string GlyphFont::toCodePoints(const std::string& utf8) {
    return QString::fromStdString(utf8).normalized(QString::NormalizationForm_C).toStdU32String();
}

GlyphFont::GlyphFont(FT_FaceRec_* face, int size)
    : m_face(face), m_height(static_cast<float>(size)) {
}

const GlyphFont::Glyph& GlyphFont::glyph(char32_t c) {
    const auto it = m_glyphs.find(c);
    return it != m_glyphs.end() ? it->second : m_glyphs.emplace(c, createGlyph(c)).first->second;
}

GlyphFont::Glyph GlyphFont::createGlyph(char32_t c) const {
    Glyph result;
    const FT_UInt index = FT_Get_Char_Index(m_face, c);
    // Without the small pictures some fonts have for small sizes: they have one bit per pixel.
    if (index == 0 || FT_Load_Glyph(m_face, index, FT_LOAD_FORCE_AUTOHINT | FT_LOAD_NO_BITMAP)) {
        sgct::Log::Error(std::format("Text: the font {} has no character U+{:04X}",
                                     m_face->family_name ? m_face->family_name : "", static_cast<uint32_t>(c)));
        return result;
    }
    const GlyphPtr letter = renderGlyph(shared().library, m_face, false);
    const GlyphPtr outline = renderGlyph(shared().library, m_face, true);
    if (!letter || !outline) {
        sgct::Log::Error(std::format("Text: could not draw the character U+{:04X}", static_cast<uint32_t>(c)));
        return result;
    }

    const auto* letterGlyph = reinterpret_cast<FT_BitmapGlyph>(letter.get());
    const FT_Bitmap& inner = letterGlyph->bitmap;
    const FT_Bitmap& outer = reinterpret_cast<FT_BitmapGlyph>(outline.get())->bitmap;
    const int width = static_cast<int>(outer.width);
    const int height = static_cast<int>(outer.rows);
    result.advance = static_cast<float>(m_face->glyph->advance.x / 64);
    result.pos = glm::vec2(letterGlyph->left, letterGlyph->top - static_cast<int>(inner.rows));
    result.size = glm::vec2(width, height);
    if (width == 0 || height == 0)
        return result; // a space

    const int dx = (width - static_cast<int>(inner.width)) / 2;
    const int dy = (height - static_cast<int>(inner.rows)) / 2;
    std::vector<unsigned char> pixels;
    pixels.reserve(2 * static_cast<size_t>(width) * static_cast<size_t>(height));
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            const unsigned char fill = coverage(inner, x - dx, y - dy);
            pixels.push_back(fill);
            pixels.push_back(std::max(fill, coverage(outer, x, y)));
        }
    }

    GLint alignment = 4;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glCreateTextures(GL_TEXTURE_2D, 1, &result.texture);
    glTextureStorage2D(result.texture, 1, GL_RG8, width, height);
    glTextureSubImage2D(result.texture, 0, 0, 0, width, height, GL_RG, GL_UNSIGNED_BYTE, pixels.data());
    glTextureParameteri(result.texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(result.texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(result.texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTextureParameteri(result.texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    return result;
}

float GlyphFont::lineWidth(const std::u32string& line) {
    float width = 0.f;
    for (size_t i = 0; i < line.size(); i++) {
        const Glyph& g = glyph(line[i]);
        // The last letter ends where it is drawn, not where a next one would start.
        width += i + 1 < line.size() ? g.advance : g.size.x;
    }
    return width;
}

void GlyphFont::drawLine(const std::u32string& line, glm::vec2 pos, const glm::mat4& projection, const glm::vec4& color) {
    Shared& s = shared();
    if (!s.programCreated)
        createProgram(s);
    if (s.program == 0)
        return;

    // The quad needs no vertex data, but a vertex array has to be bound. It is made here because
    // contexts do not share vertex arrays.
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(s.program);
    glUniform4fv(s.colorLoc, 1, glm::value_ptr(color));
    for (const char32_t c : line) {
        const Glyph& g = glyph(c);
        if (g.texture != 0) {
            const glm::mat4 mvp = glm::scale(glm::translate(projection, glm::vec3(pos + g.pos, 0.f)), glm::vec3(g.size, 1.f));
            glUniformMatrix4fv(s.mvpLoc, 1, GL_FALSE, glm::value_ptr(mvp));
            glBindTextureUnit(0, g.texture);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
        pos.x += g.advance;
    }
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
}
