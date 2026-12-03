/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "streamsettings.h"
#include "ndisender.h"

#include <layers/baselayer.h>
#include <layersrendererqtitem.h>
#include <mpvobject.h>

#ifdef NDI_SUPPORT
#include <ndi/ofxNDI/ofxNDIutils.h>
#include <cstring>
#include <utility>
#include <sgct/log.h>
#include <QSysInfo>
#include <format>
#endif

NdiSender::NdiSender() {}

NdiSender::~NdiSender() {
    // OpenGL resources cannot be released here since there is no guarantee of
    // a current context. cleanupGL() must have been called before.
    releaseSender();
    delete[] m_previousFrameBuffer;
    delete[] m_frameBuffer;
    m_frameBuffer = nullptr;
    m_frameBufferSize = 0;
}

bool NdiSender::isSupported() {
#ifdef NDI_SUPPORT
    return true;
#else
    return false;
#endif
}

NdiSenderSource NdiSender::sourceFromMpvObject(MpvObject *mpv) {
    NdiSenderSource source;
    if (!mpv)
        return source;

    source.name = "MpvObject";
    source.textureId = [mpv]() -> unsigned int { return mpv->fboTextureId(); };
    source.width = [mpv]() -> int { return mpv->fboWidth(); };
    source.height = [mpv]() -> int { return mpv->fboHeight(); };
    // The mpv FBO is already stored in the orientation NDI expects.
    source.invertY = []() -> bool { return false; };
    return source;
}

NdiSenderSource NdiSender::sourceFromLayer(BaseLayer *layer) {    NdiSenderSource source;
    if (!layer)
        return source;

    source.name = layer->title();
    source.textureId = [layer]() -> unsigned int {
        return layer->hasTexture() ? layer->textureId() : 0u;
    };
    source.width = [layer]() -> int { return layer->width(); };
    source.height = [layer]() -> int { return layer->height(); };
    // Layer textures are bottom-up, but a layer that is already flagged flipY
    // stores its rows the other way around, so the two cancel out.
    source.invertY = [layer]() -> bool { return !layer->flipY(); };
    return source;
}

NdiSenderSource NdiSender::sourceFromLayersRenderer(LayersRendererQtItem *renderer) {
    NdiSenderSource source;
    if (!renderer)
        return source;

    source.name = "3D view";
    source.textureId = [renderer]() -> unsigned int { return renderer->ndiTextureId(); };
    source.width = [renderer]() -> int { return renderer->ndiWidth(); };
    source.height = [renderer]() -> int { return renderer->ndiHeight(); };
    // The capture FBO is rendered with the OpenGL bottom-up convention, NDI expects top-down.
    source.invertY = []() -> bool { return true; };
    return source;
}

void NdiSender::setSource(const NdiSenderSource &source) {
    m_source = source;
    // Force the sender to be re-created with the new source resolution.
    m_width = 0;
    m_height = 0;
    m_framesCaptured = 0;
}

const NdiSenderSource &NdiSender::source() const {
    return m_source;
}

bool NdiSender::start(const std::string &senderName) {
    if (!isSupported())
        return false;

    // The source must be in place before the render thread observes m_enabled.
#ifdef NDI_SUPPORT
    m_gpuConversionRequested = StreamSettings::ndiOutputGpuConversion();
#endif
    m_senderName = senderName;
    m_enabled = true;
    return true;
}

void NdiSender::stop() {
    // Only flag the intent here. The NDI sender and the OpenGL resources are
    // torn down in cleanupGL(), which must run on the render thread.
    m_enabled = false;
}

bool NdiSender::isEnabled() const {
    return m_enabled;
}

bool NdiSender::isSending() const {
    return m_enabled && m_senderCreated;
}

const std::string &NdiSender::senderName() const {
    return m_senderName;
}

const std::string &NdiSender::ndiName() const {
    return m_ndiName;
}
int NdiSender::width() const {
    return m_width;
}

int NdiSender::height() const {
    return m_height;
}

#ifdef NDI_SUPPORT

bool NdiSender::createOrUpdateSender(int width, int height, bool gpuConversion) {
    if (width <= 0 || height <= 0)
        return false;

    if (m_senderCreated) {
        if (m_width == width && m_height == height && m_gpuConversionActive == gpuConversion)
            return true;

        // UpdateSender synchronizes any pending async frame before buffers change.
        m_sender.SetFormat(gpuConversion ? NDIlib_FourCC_video_type_UYVY
                                         : NDIlib_FourCC_video_type_RGBA);
        // Resolution or transfer format changed.
        if (!m_sender.UpdateSender(static_cast<unsigned int>(width),
                                   static_cast<unsigned int>(height))) {
            sgct::Log::Error(std::format("NdiSender Error: could not update sender to {}x{}", width, height));
            return false;
        }

        m_gpuConversionActive = gpuConversion;
        m_width = width;
        m_height = height;
        releasePbos();
        m_framesCaptured = 0;
        return true;
    }

    m_sender.SetFormat(gpuConversion ? NDIlib_FourCC_video_type_UYVY
                                     : NDIlib_FourCC_video_type_RGBA);
    // Alternate CPU buffers preserve the frame owned by an asynchronous send.
    m_sender.SetAsync(true);

    if (!m_sender.CreateSender(m_senderName.c_str(),
                               static_cast<unsigned int>(width),
                               static_cast<unsigned int>(height))) {
        sgct::Log::Error(std::format("NdiSender Error: could not create sender \"{}\"", m_senderName));
        return false;
    }

    m_senderCreated = true;
    m_gpuConversionActive = gpuConversion;
    m_width = width;
    m_height = height;
    m_framesCaptured = 0;

    m_ndiName = m_sender.GetNDIname();
    if (m_ndiName.empty()) {
        // Mirrors how NDI itself composes the name the receivers see.
        m_ndiName = QSysInfo::machineHostName().toStdString() + " (" + m_senderName + ")";
    }

    sgct::Log::Info(std::format("NdiSender: sending \"{}\" at {}x{}", m_ndiName, width, height));

    return true;
}

void NdiSender::releaseSender() {
    if (m_senderCreated) {
        m_sender.ReleaseSender();
        m_senderCreated = false;
    }
    m_ndiName.clear();
    m_width = 0;
    m_height = 0;
}

void NdiSender::releasePbos() {
    if (m_pbo[0]) {
        glDeleteBuffers(3, m_pbo);
        m_pbo[0] = m_pbo[1] = m_pbo[2] = 0;
    }
    PboIndex = NextPboIndex = 0;
}

// Streaming texture pixel readback, the inverse of NdiLayer::LoadTexturePixels.
// The read into the PBO is asynchronous, the buffer mapped is the one filled a
// couple of frames earlier, so the GPU is never stalled.
unsigned char *NdiSender::readPixels(unsigned int textureId, int width, int height, bool invertY) {
    const int transferWidth = m_gpuConversionActive ? width / 2 : width;
    const size_t dataSize = static_cast<size_t>(transferWidth) * static_cast<size_t>(height) * 4;

    GLint packAlignment, packRowLength, packSkipRows, packSkipPixels, packBuffer, texture;
    glGetIntegerv(GL_PACK_ALIGNMENT, &packAlignment);
    glGetIntegerv(GL_PACK_ROW_LENGTH, &packRowLength);
    glGetIntegerv(GL_PACK_SKIP_ROWS, &packSkipRows);
    glGetIntegerv(GL_PACK_SKIP_PIXELS, &packSkipPixels);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);

    if (!m_pbo[0]) {
        glGenBuffers(3, m_pbo);
        PboIndex = NextPboIndex = 0;
        for (int i = 0; i < 3; i++) {
            glBindBuffer(GL_PIXEL_PACK_BUFFER, m_pbo[i]);
            glBufferData(GL_PIXEL_PACK_BUFFER, dataSize, 0, GL_STREAM_READ);
        }
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    }

    if (m_frameBufferSize != dataSize) {
        delete[] m_frameBuffer;
        delete[] m_previousFrameBuffer;
        m_frameBuffer = new unsigned char[dataSize];
        m_previousFrameBuffer = new unsigned char[dataSize];
        m_frameBufferSize = dataSize;
    }

    PboIndex = (PboIndex + 1) % 3;
    NextPboIndex = (PboIndex + 1) % 3;

    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);

    // Start an asynchronous read of the current texture into the current PBO.
    glBindBuffer(GL_PIXEL_PACK_BUFFER, m_pbo[PboIndex]);
    glBindTexture(GL_TEXTURE_2D, textureId);
    glGetTexImage(GL_TEXTURE_2D, 0, m_gpuConversionActive ? GL_RGBA_INTEGER : GL_RGBA, GL_UNSIGNED_BYTE, 0);
    glBindTexture(GL_TEXTURE_2D, 0);

    m_framesCaptured++;

    // The oldest PBO holds a completed transfer, map that one.
    glBindBuffer(GL_PIXEL_PACK_BUFFER, m_pbo[NextPboIndex]);
    unsigned char *pboMemory = static_cast<unsigned char *>(glMapBuffer(GL_PIXEL_PACK_BUFFER, GL_READ_ONLY));

    unsigned char *result = nullptr;
    if (pboMemory) {
        // The ring has to be filled before the trailing buffer holds a
        // complete frame, otherwise the first frames would be garbage.
        if (m_framesCaptured > 2) {
            // The flip is applied here, once. Both this copy and
            // ofxNDIsend::SendImage can invert, so SendImage is always called
            // with bInvert=false to avoid cancelling this one out.
            std::swap(m_frameBuffer, m_previousFrameBuffer);
            if (m_gpuConversionActive)
                std::memcpy(m_frameBuffer, pboMemory, dataSize); // shader already flipped
            else
                ofxNDIutils::CopyImage(pboMemory, m_frameBuffer, width, height, invertY);
            result = m_frameBuffer;
        }
        glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    }

    glBindBuffer(GL_PIXEL_PACK_BUFFER, packBuffer);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_PACK_ALIGNMENT, packAlignment);
    glPixelStorei(GL_PACK_ROW_LENGTH, packRowLength);
    glPixelStorei(GL_PACK_SKIP_ROWS, packSkipRows);
    glPixelStorei(GL_PACK_SKIP_PIXELS, packSkipPixels);

    return result;
}

bool NdiSender::captureAndSend() {
    if (!m_enabled || !m_source.valid())
        return false;

    const unsigned int textureId = m_source.textureId();
    const int width = m_source.width();
    const int height = m_source.height();

    if (textureId == 0 || width <= 0 || height <= 0)
        return false;

    // Textures read back with glGetTexImage are bottom-up. A source can opt out
    // when it already stores its rows top-down.
    const bool invertY = m_source.invertY ? m_source.invertY() : true;

    const GLuint packedTexture = m_gpuConversionRequested
        ? m_gpuConversion.pack(textureId, width, height, invertY) : 0;
    if (!createOrUpdateSender(width, height, packedTexture != 0))
        return false;

    unsigned char *pixels = readPixels(packedTexture ? packedTexture : textureId,
                                       width, height, invertY);
    if (!pixels)
        return false;

    // readPixels has already applied the vertical flip, so no second invert here.
    return m_sender.SendImage(pixels,
                              static_cast<unsigned int>(width),
                              static_cast<unsigned int>(height),
                              /*bSwapRB=*/false,
                              /*bInvert=*/false);
}

bool NdiSender::prepare() {
    if (!m_enabled || !m_source.valid() || m_senderCreated)
        return false;

    const int width = m_source.width();
    const int height = m_source.height();
    if (width <= 0 || height <= 0)
        return false;

    // The transfer format follows the request; the first frame switches it with UpdateSender
    // (which keeps the NDI sender and its receivers) if the GPU conversion is unavailable.
    return createOrUpdateSender(width, height, m_gpuConversionRequested);
}

void NdiSender::cleanupGL() {
    m_gpuConversion.cleanup();
    releasePbos();
    releaseSender();
    m_framesCaptured = 0;
}

#else // !NDI_SUPPORT

bool NdiSender::createOrUpdateSender(int, int, bool) {
    return false;
}

void NdiSender::releaseSender() {
    m_senderCreated = false;
    m_width = 0;
    m_height = 0;
}

void NdiSender::releasePbos() {
}

unsigned char *NdiSender::readPixels(unsigned int, int, int, bool) {
    return nullptr;
}

bool NdiSender::captureAndSend() {
    return false;
}

bool NdiSender::prepare() {
    return false;
}

void NdiSender::cleanupGL() {
}

#endif // NDI_SUPPORT
