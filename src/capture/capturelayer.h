/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CAPTURELAYER_H
#define CAPTURELAYER_H

#include <layers/baselayer.h>
#include <utils/sharedvalue.h>
#include <capture/capturebackend.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>

// Shows a capture card input read directly through the vendor SDK (see CaptureBackend), with GPU
// direct transfer on professional GPUs.
//
// The file path holds the default source (CaptureSource::toString()). A layer created from a
// predefined setup also carries its title as preset key, which each machine resolves against its
// local data/predefined-captures.json - so the master and the nodes may capture different inputs,
// or only some machines capture at all. Layers showing the same input share one capture.
class CaptureLayer : public BaseLayer {
public:
    CaptureLayer();
    ~CaptureLayer();

    void cleanup() override;
    void releaseGraphics() override;
    void initialize() override;
    void update(bool updateRendering = true) override;
    void updateFrame() override;
    bool ready() const override;
    bool hasTexture() const override;
    unsigned int textureInternalFormat() const override;

    std::string presetKey() const;
    void setPresetKey(const std::string& key);

    // Role (nodes.json id or IP) of the only node that captures; empty = every machine resolves its
    // own source. When set, the file path is used verbatim on that node, the master shows its
    // placeholder and the other machines capture nothing.
    std::string targetNode() const override;
    void setTargetNode(const std::string& role) override;

    // Short human readable state, e.g. "1920x1080, NVIDIA GPUDirect for Video".
    std::string statusText() const;
    // Source this machine captures (CaptureSource::toString()), empty when it captures nothing.
    std::string sourceText() const;

    // True while frames of a live signal are captured on this machine (render thread).
    bool captureOk() const;

    void encodeTypeCore(std::vector<std::byte>& data) override;
    void decodeTypeCore(const std::vector<std::byte>& data, unsigned int& pos) override;
    void encodeTypeAlways(std::vector<std::byte>& data) override;
    void decodeTypeAlways(const std::vector<std::byte>& data, unsigned int& pos) override;
    void encodeTypeProperties(std::vector<std::byte>& data) override;
    void decodeTypeProperties(const std::vector<std::byte>& data, unsigned int& pos) override;

    // Audio plays on the machines whose resolved source has audio=true (see CapturePresets). With
    // audio to master (BaseLayer::audioToMaster()), the target node sends it to the master instead.
    bool hasAudio() const override;
    // Like the other live PortAudio layers, the meter (and the spatial audio toggle) is always
    // offered; it stays at zero while the source plays no audio.
    bool hasAudioLevels() const override { return true; }
    bool isAudioEnabled() const override;
    void enableAudio(bool enabled = true) override;
    void updateAudioOutput() override;
    void setVolume(int v, bool storeLevel = true) override;
    void setVolumeMute(bool v) override;

    // Render thread: closes captures that were released on another thread.
    static void processPendingGLCleanup();

private:
    CaptureSource resolveSource() const;
    void updateCapture();
    // Frame size the target node reported for this layer's source.
    bool nodeCaptureSize(int& width, int& height) const;
    void masterPlaceholderSize(int& width, int& height) const override;

    SharedValue<std::string> m_presetKey;
    mutable std::mutex m_targetMutex;
    std::string m_targetNode;
    mutable std::mutex m_backendMutex; // m_backend is swapped on the render thread, read by statusText()
    std::shared_ptr<CaptureBackend> m_backend;
    std::string m_backendKey;
    std::atomic<bool> m_isAudioEnabled{false};
    std::atomic<bool> m_sourceHasAudio{false};
    std::atomic<bool> m_volumeMute{false};
    uint64_t m_notedFrameCount = 0; // audio to master: last frame reported to the sender (render thread)
};

#endif // CAPTURELAYER_H
