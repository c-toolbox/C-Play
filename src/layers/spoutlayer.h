/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sundén <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SPOUTLAYER_H
#define SPOUTLAYER_H

#include <layers/baselayer.h>
#include <SpoutLibrary/SpoutLibrary.h>

class SpoutFinder {
public:
    SpoutFinder();
    ~SpoutFinder();
    static SpoutFinder& instance();
    static void destroy();

    int senderCount();
    std::vector<std::string> getSendersList();
    bool senderExists(std::string senderName);

    std::string getSpoutVersionString();

private:
    SPOUTLIBRARY* m_spoutlibrary;
    static SpoutFinder* _instance;
};

class SpoutLayer : public BaseLayer {
public:
    SpoutLayer();
    ~SpoutLayer();

    void cleanup() override;
    void initialize();
    void update(bool updateRendering = true);
    void updateFrame();
    bool ready() const;
    bool hasTexture() const override;
    bool captureOk() const;

    void encodeTypeCore(std::vector<std::byte>& data) override;
    void decodeTypeCore(const std::vector<std::byte>& data, unsigned int& pos) override;

    // Layer operations (QR / division), see TextureSubdivision.
    void encodeTypeAlways(std::vector<std::byte>& data) override;
    void decodeTypeAlways(const std::vector<std::byte>& data, unsigned int& pos) override;
    void encodeTypeProperties(std::vector<std::byte>& data) override;
    void decodeTypeProperties(const std::vector<std::byte>& data, unsigned int& pos) override;

private:
    bool resolveSender();
    // The resolved sender exists (or is connected) - ready() without the node's first-frame wait.
    bool senderAvailable() const;
    std::string m_resolvedSender;
    // A frame of the current sender was received. Nodes report ready only then (see update()).
    bool m_hasFrame = false;
    void GenerateTexture(unsigned int& id, int width, int height);

    SPOUTLIBRARY* m_receiver;
    // Receives the sender's frames; renderData.texId is the texture shown.
    unsigned int m_receiveTexId = 0;
};

#endif // SPOUTLAYER_H