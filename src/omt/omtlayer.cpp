/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sund�n <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "omtlayer.h"
#include "audiosettings.h"
#include <sgct/sgct.h>
#include <utils/texturesubdivision.h>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <utility>
#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

// ============================================================
// OmtFinder
// ============================================================
OmtFinder* OmtFinder::_instance = nullptr;

OmtFinder::OmtFinder() {
}

OmtFinder::~OmtFinder() {
}

void OmtFinder::destroy() {
    if (_instance) {
        delete _instance;
        _instance = nullptr;
    }
}

bool OmtFinder::checkVideoDecoderAvailable() {
#if defined(_WIN32)
    const char* libName = "libvmx.dll";
    // Kept loaded; libomt resolves the same module later.
    const bool available = LoadLibraryA(libName) != nullptr;
#elif defined(__APPLE__)
    const char* libName = "libvmx.dylib";
    const bool available = dlopen(libName, RTLD_NOW) != nullptr;
#else
    const char* libName = "libvmx.so";
    const bool available = dlopen(libName, RTLD_NOW) != nullptr;
#endif
    if (!available) {
        sgct::Log::Error(std::string("OMT Error: ") + libName
            + " not found. OMT layers will receive audio but no video frames.");
    }
    return available;
}

static std::mutex s_omtFinderInstanceMutex;

OmtFinder& OmtFinder::instance() {
    std::lock_guard<std::mutex> lock(s_omtFinderInstanceMutex);
    if (!_instance) {
        _instance = new OmtFinder();
    }
    return *_instance;
}

std::vector<std::string> OmtFinder::getSendersList() {
    std::lock_guard<std::mutex> lock(m_discoveryMutex);
    // senderExists() runs every render frame per OMT layer; re-query discovery at most
    // twice a second instead of on every call.
    const auto now = std::chrono::steady_clock::now();
    if (m_hasQueried && now - m_lastQuery < std::chrono::milliseconds(500)) {
        return m_cachedSenders;
    }
    std::vector<std::string> sendersList;
    int count = 0;
    char** addresses = omt_discovery_getaddresses(&count);
    if (addresses && count > 0) {
        for (int i = 0; i < count; i++) {
            if (addresses[i]) {
                sendersList.push_back(addresses[i]);
            }
        }
    }
    m_cachedSenders = sendersList;
    m_lastQuery = now;
    m_hasQueried = true;
    return sendersList;
}

bool OmtFinder::senderExists(const std::string& senderName) {
    std::vector<std::string> senders = getSendersList();
    for (const auto& s : senders) {
        if (s == senderName) {
            return true;
        }
    }
    return false;
}

std::string OmtFinder::getOMTVersionString() {
    return "1.0";
}

// ============================================================
// OmtLayer
// ============================================================
OmtLayer::OmtLayer() : m_audioOutput("OmtLayer", paFloat32) {
    setType(BaseLayer::LayerType::OMT);
    // OMT frames arrive top-down; stored presentations override this via "flipY".
    setFlipY(true);
    enableTextureSubdivision();
}

void OmtLayer::closeSlowParts() {
    m_audioOutput.shutdown();

    if (m_receiver) {
        omt_receive_destroy(m_receiver);
        m_receiver = nullptr;
    }
}

OmtLayer::~OmtLayer() {
    closeSlowParts();

    if (renderData.texId > 0) {
        glDeleteTextures(1, &renderData.texId);
    }
}

void OmtLayer::initialize() {
    m_hasInitialized = true;

    // Only receive audio on master
    m_receiveAudio = isAudioEnabled();
}

void OmtLayer::releaseReceiver() {
    m_audioOutput.close();
    if (m_receiver) {
        omt_receive_destroy(m_receiver);
        m_receiver = nullptr;
    }
    m_hasFrame = false;
}

bool OmtLayer::updateNodesOnlyPlaceholder() {
    const bool skip = masterSkipsReceive();
    setMasterPlaceholder(skip);
    if (!skip)
        return false;
    if (m_receiver)
        releaseReceiver();
    m_isReady = false;
    updateMasterPlaceholder();
    return true;
}

void OmtLayer::update(bool updateRendering) {
    if (m_typePropertiesDecoded) {
        m_typePropertiesDecoded = false;
        setVolume(m_volume_Dec);
        setVolumeMute(m_volumeMute_Dec);
    }

    // Only the nodes receive this source: the master shows a placeholder instead.
    if (updateNodesOnlyPlaceholder())
        return;

    // Check if sender exists
    if (!OmtFinder::instance().senderExists(filepath())) {
        m_isReady = false;
        if (m_receiver)
            releaseReceiver();
        m_hasFrame = false;
        return;
    }

    // Create receiver if needed � request both video and audio if audio is enabled
    if (!m_receiver) {
        OMTFrameType frameTypes = OMTFrameType_Video;
        if (m_receiveAudio) {
            frameTypes = static_cast<OMTFrameType>(OMTFrameType_Video | OMTFrameType_Audio);
        }
        m_receiver = omt_receive_create(
            filepath().c_str(),
            frameTypes,
            OMTPreferredVideoFormat_BGRA,
            OMTReceiveFlags_None
        );
        if (!m_receiver) {
            sgct::Log::Error("OmtLayer Error: Failed to create OMT receiver.\n");
            m_isReady = false;
            return;
        }
    }

    if (m_receiver) {
        m_isReady = true;
    }

    // Receive video frame. Nodes: a preloaded (not yet visible) layer also receives until a
    // frame is in the texture, since the node render loop stops updating a ready layer until
    // it fades up - the fade-up then shows video instead of setting up the texture first.
    if (updateRendering || (!isMaster() && !m_hasFrame)) {
        updateFrame();
    } else {
        receiveAudio();
    }
}

void OmtLayer::receiveAudio() {
    // Everything that arrived since the last frame, as sound can come in shorter pieces than the
    // picture is drawn.
    for (int i = 0; m_receiveAudio && m_receiver && i < 16; ++i) {
        OMTMediaFrame* audioFrame = omt_receive(m_receiver, OMTFrameType_Audio, 0);
        if (!audioFrame || audioFrame->Type != OMTFrameType_Audio)
            break;
        ProcessAudioFrame(audioFrame);
    }
}

void OmtLayer::updateFrame() {
    if (updateNodesOnlyPlaceholder() || !m_receiver) {
        return;
    }
    receiveAudio();

    OMTMediaFrame* frame = omt_receive(m_receiver, OMTFrameType_Video, 0);
    if (!frame || frame->Type != OMTFrameType_Video || !frame->Data || frame->DataLength <= 0) {
        return;
    }

    unsigned int width = static_cast<unsigned int>(frame->Width);
    unsigned int height = static_cast<unsigned int>(frame->Height);

    // Check for changed sender dimensions
    if (width != static_cast<unsigned int>(renderData.width) ||
        height != static_cast<unsigned int>(renderData.height)) {
        if (renderData.width > 0) {
            glDeleteTextures(1, &renderData.texId);
        }
        GenerateTexture(renderData.texId, width, height);
        renderData.width = static_cast<int>(width);
        renderData.height = static_cast<int>(height);
    }

    // QR control frames are never uploaded (two-phase scheme).
    if (m_subdivision->isControlFrame(static_cast<unsigned char*>(frame->Data), width, height, GL_BGRA))
        return;

    // Upload pixel data to texture
    glBindTexture(GL_TEXTURE_2D, renderData.texId);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height,
        GL_BGRA, GL_UNSIGNED_BYTE, frame->Data);
    publishTextureFence();
    m_hasFrame = true;

    m_subdivision->updateSubLayers(renderData.texId, renderData.width, renderData.height);
}

void OmtLayer::ProcessAudioFrame(OMTMediaFrame* frame) {
    if (!frame || !frame->Data || frame->DataLength <= 0)
        return;

    const int channels = frame->Channels;
    const int samplesPerChannel = frame->SamplesPerChannel;
    if (channels <= 0 || samplesPerChannel <= 0)
        return;

    if (!isAudioEnabled())
        return;
    if (!m_audioOutput.isOpen()) {
        m_audioSampleRate = frame->SampleRate;
        m_audioChannels = channels;
        if (m_audioOutput.open(audioSource()))
            setVolume(m_volume);
        return;
    }
    const int outChannels = m_audioOutput.channels();

    // OMT audio is planar 32-bit float: [ch0_sample0..ch0_sampleN][ch1_sample0..ch1_sampleN]...
    // PortAudio with paFloat32 expects interleaved float: [s0_ch0, s0_ch1, ..., s1_ch0, s1_ch1, ...]
    // We interleave and apply volume � no format conversion needed.
    const float* srcData = static_cast<const float*>(frame->Data);
    // Mute zeroes the per-frame volume so no audio is written to the PortAudio stream.
    const float vol = m_volumeMute ? 0.f : m_audioVolume;

    size_t totalSamples = static_cast<size_t>(samplesPerChannel) * static_cast<size_t>(outChannels);
    std::vector<float> samples(totalSamples);

    // Planar in, interleaved out: standard up/down mix or spatial mapping (shared with the
    // other PortAudio layers).
    m_audioMixer.process(srcData, channels, 1, static_cast<size_t>(samplesPerChannel),
                         samples.data(), outChannels, static_cast<size_t>(samplesPerChannel), vol);

    // Report the peak of this frame for the audio level meter in the LayerView, but only
    // while the meter is enabled so the per-sample scan stays out of the hot path.
    if (audioLevelsEnabled()) {
        float maxAbs = 0.f;
        for (size_t i = 0; i < totalSamples; ++i) {
            float v = samples[i];
            if (v < 0.f) v = -v;
            if (v > maxAbs) maxAbs = v;
        }
        reportAudioLevel(maxAbs);
    }

    m_audioOutput.write(std::move(samples), outChannels);
}

cplay::audio::OutputStream::Source OmtLayer::audioSource() const {
    return {.channels = m_audioChannels, .sampleRate = static_cast<double>(m_audioSampleRate), .mixToOutput = audioMixingEnabled()};
}

bool OmtLayer::ready() const {
    if (masterPlaceholderEnabled())
        return masterPlaceholderReady();
    // A node is ready once a frame is in the texture (see update()).
    return m_isReady && (isMaster() || m_hasFrame);
}

bool OmtLayer::hasTexture() const {
    return true;
}

void OmtLayer::start() {
    if (isAudioEnabled() && m_audioOutput.isPaused()) {
        setVolume(m_volume);
        m_audioOutput.setPlaying(true);
    }
}

void OmtLayer::stop() {
    if (isAudioEnabled())
        m_audioOutput.setPlaying(false);
}

bool OmtLayer::hasAudio() const {
    return (isAudioEnabled() || (isMaster() && AudioSettings::enableAudioOnNodes()));
}

bool OmtLayer::isAudioEnabled() const {
    return m_isAudioEnabled;
}

void OmtLayer::enableAudio(bool enabled) {
    m_isAudioEnabled = enabled;
}

void OmtLayer::updateAudioOutput() {
    if (isMaster()) {
        if (!m_isAudioEnabled && AudioSettings::enableAudioOnMaster()) {
            enableAudio(true);
        }
        else if (m_isAudioEnabled && !AudioSettings::enableAudioOnMaster()) {
            enableAudio(false);
        }
    }
    if (isAudioEnabled())
        m_audioOutput.refresh(audioSource());
    else
        m_audioOutput.close();
}

void OmtLayer::setVolume(int v, bool storeLevel) {
    if (storeLevel) {
        m_volume = v;
    }

    m_volume_Dec = v;
    m_audioVolume = static_cast<float>(v) / 100.0f;

    if (isMaster() && AudioSettings::enableAudioOnNodes())
        setNeedSync();
}

void OmtLayer::setVolumeMute(bool v) {
    if (m_volumeMute == v)
        return;

    m_volumeMute = v;
    m_volumeMute_Dec = v;

    if (isMaster() && AudioSettings::enableAudioOnNodes())
        setNeedSync();
}

// Helper to convert grid index to cols/rows
void OmtLayer::encodeTypeAlways(std::vector<std::byte>& data) {
    m_subdivision->encodeAlways(data);
}

void OmtLayer::decodeTypeAlways(const std::vector<std::byte>& data, unsigned int& pos) {
    m_subdivision->decodeAlways(data, pos);
}

void OmtLayer::encodeTypeProperties(std::vector<std::byte>& data) {
    sgct::serializeObject(data, m_volume_Dec);
    sgct::serializeObject(data, m_volumeMute_Dec);
    m_subdivision->encodeProperties(data);
}

void OmtLayer::decodeTypeProperties(const std::vector<std::byte>& data, unsigned int& pos) {
    sgct::deserializeObject(data, pos, m_volume_Dec);
    sgct::deserializeObject(data, pos, m_volumeMute_Dec);
    m_subdivision->decodeProperties(data, pos);

    m_typePropertiesDecoded = true;
}

void OmtLayer::GenerateTexture(unsigned int& id, int width, int height) {
    glGenTextures(1, &id);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    glBindTexture(GL_TEXTURE_2D, id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);

    // Disable mipmaps
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
