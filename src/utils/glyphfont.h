/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GLYPHFONT_H
#define GLYPHFONT_H

#include <glm/glm.hpp>
#include <mutex>
#include <string>
#include <unordered_map>

// Forward declaration of FreeType's FT_Face
struct FT_FaceRec_;

// Draws text with a font file at one size, through FreeType. A character becomes a texture, with
// a thin dark outline around the letter, the first time it is used.
//
// The fonts are shared by all text layers and kept until C-Play closes, so a slide change does not
// have to draw the letters again. On the master, windows with their own OpenGL contexts (which
// share textures) can draw text at the same time: hold mutex() while using a font.
class GlyphFont {
public:
    static std::mutex& mutex();

    // The font in the file at a size in points, or nullptr (logged) if it cannot be opened.
    static GlyphFont* get(const std::string& path, int size);

    // The Unicode code points of a UTF-8 text, one for each glyph to draw. Invalid bytes become
    // U+FFFD. A letter followed by a combining accent, as macOS writes it, becomes the accented
    // letter that fonts have a glyph for.
    static std::u32string toCodePoints(const std::string& utf8);

    GlyphFont(FT_FaceRec_* face, int size);
    GlyphFont(const GlyphFont&) = delete;
    GlyphFont& operator=(const GlyphFont&) = delete;

    float height() const { return m_height; }

    // The functions below need a current OpenGL context. Characters the font lacks take no space.
    float lineWidth(const std::u32string& line);

    // Draws into the bound framebuffer, with the start of the baseline at pos. The caller enables
    // blending. Leaves no program and no vertex array bound.
    void drawLine(const std::u32string& line, glm::vec2 pos, const glm::mat4& projection, const glm::vec4& color);

private:
    struct Glyph {
        unsigned int texture = 0; // 0 for blank characters and those the font lacks
        float advance = 0.f;
        glm::vec2 pos{0.f};
        glm::vec2 size{0.f};
    };

    const Glyph& glyph(char32_t c);
    Glyph createGlyph(char32_t c) const;

    FT_FaceRec_* m_face;
    float m_height;
    std::unordered_map<char32_t, Glyph> m_glyphs;
};

#endif // GLYPHFONT_H
