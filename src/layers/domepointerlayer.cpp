// SPDX-License-Identifier: GPL-3.0-or-later

#include "domepointerlayer.h"
#include <QImage>
#include <sgct/opengl.h>

DomePointerLayer::~DomePointerLayer() {
    if (renderData.texId)
        glDeleteTextures(1, &renderData.texId);
}

bool DomePointerLayer::refresh() {
    using namespace DomePointer;
    auto mark = State::instance().current();
    if (mark.mode == Mode::Off)
        return false;
    if (mark == m_mark)
        return true;

    const auto image = paint(mark);
    if (image.isNull())
        return false;
    const auto bounds = image.rect().translated(image.offset());

    // Only upload the changed patch while pointing. Multiple eyes, viewports
    // and stationary pointer heartbeats reuse the same texture.
    auto &tex = renderData.texId;
    if (!tex) {
        renderData.gridMode = GridMode::Dome;
        renderData.flipY = true;
        renderData.alpha = 1.f;
        renderData.width = renderData.height = Size;
        glCreateTextures(GL_TEXTURE_2D, 1, &tex);
        glTextureStorage2D(tex, 1, GL_RGBA8, Size, Size);
        glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glClearTexImage(tex, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    } else if (!bounds.contains(m_bounds)) {
        glClearTexSubImage(tex, 0, m_bounds.x(), m_bounds.y(), 0, m_bounds.width(), m_bounds.height(), 1,
                           GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    }
    GLint buffer = 0, rowLength = 0, alignment = 0;
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &buffer);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTextureSubImage2D(tex, 0, bounds.x(), bounds.y(), bounds.width(), bounds.height(),
                        GL_RGBA, GL_UNSIGNED_BYTE, image.constBits());
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
    m_mark = std::move(mark);
    m_bounds = bounds;
    return ready();
}
