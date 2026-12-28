/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "pixelbuffercopy.h"

#include <utils/backgroundtasks.h>

#include <sgct/opengl.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <utility>
#include <vector>

struct PixelBufferCopy::Copy {
    unsigned int buffer = 0;
    std::atomic_bool done = false;
};

namespace {
std::mutex cancelledMutex;
std::vector<std::pair<unsigned int, std::shared_ptr<const std::atomic_bool>>> cancelled;
} // namespace

bool PixelBufferCopy::start(const void *pixels, std::size_t size, std::shared_ptr<const void> owner) {
    cancel();
    deleteCancelled();
    auto copy = std::make_shared<Copy>();
    glGenBuffers(1, &copy->buffer);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, copy->buffer);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, static_cast<GLsizeiptr>(size), nullptr, GL_STREAM_DRAW);
    void *target = glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, static_cast<GLsizeiptr>(size),
                                    GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    if (!target) {
        glDeleteBuffers(1, &copy->buffer);
        return false;
    }
    m_copy = copy;
    runInBackground("picture copy", [copy = std::move(copy), owner = std::move(owner), pixels, target, size] {
        std::memcpy(target, pixels, size);
        copy->done = true;
    });
    return true;
}

bool PixelBufferCopy::copied() const {
    return m_copy && m_copy->done;
}

bool PixelBufferCopy::bind() {
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, m_copy->buffer);
    return glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER) == GL_TRUE;
}

void PixelBufferCopy::finish() {
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    // The driver keeps the storage until the texture has been filled from it.
    glDeleteBuffers(1, &m_copy->buffer);
    m_copy.reset();
}

void PixelBufferCopy::cancel() {
    if (!m_copy)
        return;
    const std::lock_guard<std::mutex> lock(cancelledMutex);
    cancelled.emplace_back(m_copy->buffer, std::shared_ptr<const std::atomic_bool>(m_copy, &m_copy->done));
    m_copy.reset();
}

void PixelBufferCopy::deleteCancelled() {
    const std::lock_guard<std::mutex> lock(cancelledMutex);
    std::erase_if(cancelled, [](const auto &entry) {
        if (!*entry.second)
            return false;
        glDeleteBuffers(1, &entry.first); // also unmaps it
        return true;
    });
}
