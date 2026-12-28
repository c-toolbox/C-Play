/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PIXELBUFFERCOPY_H
#define PIXELBUFFERCOPY_H

#include <cstddef>
#include <memory>

/**
 * Brings the pixels of a large picture to the graphics card without holding up the drawing: they
 * are copied into a mapped pixel buffer on another thread, and the texture is then filled from
 * that buffer by the graphics card.
 */
class PixelBufferCopy {
public:
    PixelBufferCopy() = default;
    ~PixelBufferCopy() { cancel(); }
    PixelBufferCopy(const PixelBufferCopy &) = delete;
    PixelBufferCopy &operator=(const PixelBufferCopy &) = delete;

    // Render thread. Copies size bytes from pixels, which owner keeps alive. False when there is
    // no buffer to be had.
    bool start(const void *pixels, std::size_t size, std::shared_ptr<const void> owner);
    bool started() const { return m_copy != nullptr; }
    bool copied() const;
    // Render thread, once copied: binds the buffer, so that the pixels are at offset 0 for
    // glTexImage2D. False when the driver lost the contents. finish() follows in both cases.
    bool bind();
    void finish();
    // Any thread. The buffer is deleted by deleteCancelled(), when nothing writes to it any more.
    void cancel();

    static void deleteCancelled(); // render thread

private:
    struct Copy;
    std::shared_ptr<Copy> m_copy;
};

#endif // PIXELBUFFERCOPY_H
