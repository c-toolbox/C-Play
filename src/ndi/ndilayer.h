/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NDILAYER_H
#define NDILAYER_H

#include <layers/baselayer.h>
#include <sgct/opengl.h>
#include <ndi/ofxNDI/ofxNDIreceive.h>
#include <portaudio.h>
#include <memory>
#include <mutex>
#include <ndi/ndigpuconversion.h>

class ofxNDIreceive;

class NdiFinder {
public:
    NdiFinder();
    ~NdiFinder();
    static void destroy();
    static NdiFinder& instance();

    int findSenders();
    std::vector<std::string> getSendersList();
    bool senderExists(std::string senderName);

    std::string getNDIVersionString();

private:
    ofxNDIreceive m_NDIreceiver;
    std::mutex m_mutex; // the GUI and render threads both use the finder
    static NdiFinder* _instance;
    static std::mutex s_instanceMutex;
};

class NdiLayer : public BaseLayer {
public:
    NdiLayer();
    ~NdiLayer();

    void cleanup() override;
    void initialize();
    void update(bool updateRendering = true);
    void updateFrame();
    bool ready() const;
    bool hasTexture() const override;

    void start();
    void stop();

    bool hasAudio() const;
    bool isAudioEnabled() const;
    void enableAudio(bool enabled = true);
    void updateAudioOutput();
    // The audio level is reported from the PortAudio callback (or the Pa_WriteStream path),
    // so a meter in the LayerView can show live levels while the image renders.
    bool hasAudioLevels() const override { return true; }
    void setVolume(int v, bool storeLevel = true);
    void setVolumeMute(bool v);

    // Access for the file-scope PortAudio callback (it is not a member function).
    ofxNDIreceive* receiver() { return &NDIreceiver; }

    void encodeTypeAlways(std::vector<std::byte>& data);
    void decodeTypeAlways(const std::vector<std::byte>& data, unsigned int& pos);

    void encodeTypeProperties(std::vector<std::byte>& data);
    void decodeTypeProperties(const std::vector<std::byte>& data, unsigned int& pos);

    // Encodes the type sections of a layer that receives a node stream over NDI,
    // matching decodeTypeAlways()/decodeTypeProperties(). The master calls this when
    // it streams a layer to the nodes in NDI mode, so the nodes create an NdiLayer
    // with sensible defaults (the source name itself travels in the filepath field).
    static void encodeNodeDefaultsForNodes(std::vector<std::byte>& data, bool full);

private:
    // Master with receiveOnNodesOnly(): releases the receiver and shows the placeholder.
    // Returns true while the placeholder replaces the source. Caller holds m_updateMutex.
    bool updateNodesOnlyPlaceholder();
    // Closes the audio stream and the NDI receiver; update() reopens them. Caller holds m_updateMutex.
    void releaseReceiver();

    bool ReceiveData(bool updateRendering);
    bool OpenReceiver();
    bool StartAudioStream();
    PaDeviceIndex GetChosenApplicationAudioDevice();

    bool GetPixelData(GLuint TextureID, unsigned int width, unsigned int height);
    bool LoadTexturePixels(GLuint TextureID, unsigned int width, unsigned int height, unsigned char *data, int GLformat, unsigned int stride);
    void GenerateTexture(unsigned int &id, int width, int height);

    ofxNDIreceive NDIreceiver;
    NdiGpuConversion m_gpuConversion;
    bool m_gpuConversionEnabled = false;
    bool m_receiveFormatConfigured = false;

    PaStreamParameters m_audioOutputParameters{paNoDevice};
    PaStream* m_audioStream = nullptr;
    PaError m_audioError = paNoError;
    bool m_portAudioInitialized = false;
    bool m_audioStreamOpen = false;
    bool m_audioStreamStarted = false;
    bool m_recevieAudio = false;
    bool m_recevieAudioThroughCallback = true;

    GLuint m_pbo[3] = {0, 0, 0}; // PBOs used for asynchronous pixel load
    int PboIndex = 0;         // Index used for asynchronous pixel load
    int NextPboIndex = 0;
    bool m_hasCapturedImage = false;
    // Node: the frame synchronizer runs and a frame was uploaded (see update()).
    bool m_nodeWarmedUp = false;
    // Diagnostics of the node warm-up: when it started, the last stage logged (1 sender found,
    // 2 receiver open, 3 first image, 4 warmed up), and whether "shown before warmed up" was logged.
    int64_t m_warmUpStartMs = 0;
    int m_warmUpStage = 0;
    bool m_loggedShownCold = false;
    void logWarmUpStage(int stage, const char *what);
    bool m_isReady = false;
    bool m_isAudioEnabled = false;
    bool m_typePropertiesDecoded = false;
    int m_volume_Dec = 100;
    bool m_volumeMute = false;
    bool m_volumeMute_Dec = false;

    // Conversion buffer for YUV formats
    unsigned char* m_conversionBuffer = nullptr;
    size_t m_conversionBufferSize = 0;
    NDIlib_FourCC_video_type_e m_lastVideoFormat = NDIlib_FourCC_type_BGRA;
};

#endif // NDILAYER_H