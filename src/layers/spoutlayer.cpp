/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sundén <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "spoutlayer.h"
#include <utils/streampathresolver.h>
#include <utils/texturesubdivision.h>
#include <utils/textencoding.h>
#include <fmt/core.h>
#include <sgct/opengl.h>
#include <sgct/sgct.h>

SpoutFinder* SpoutFinder::_instance = nullptr;

SpoutFinder::SpoutFinder() {
	m_spoutlibrary = GetSpout();
	if (!m_spoutlibrary) {
		sgct::Log::Error("SpoutLayer Error: Spout library load failed.\n");
	}
}

SpoutFinder::~SpoutFinder() {
	if (m_spoutlibrary) {
		// Release the library on exit
		m_spoutlibrary->Release();
	}
	_instance = nullptr;
}

void SpoutFinder::destroy() {
	if (_instance) {
		delete _instance;
		_instance = nullptr;
	}
}

SpoutFinder& SpoutFinder::instance() {
	if (!_instance) {
		_instance = new SpoutFinder();
	}
	return *_instance;
}

int SpoutFinder::senderCount() {
	if (!m_spoutlibrary)
		return 0;
	return m_spoutlibrary->GetSenderCount();
}

std::vector<std::string> SpoutFinder::getSendersList() {
	std::vector<std::string> sendersList;
	if (!m_spoutlibrary)
		return sendersList;
	int nSenders = m_spoutlibrary->GetSenderCount();
	if (nSenders > 0) {
		char SenderName[256];
		for (int i = 0; i < nSenders; i++) {
			m_spoutlibrary->GetSender(i, SenderName);
			// C-Play keeps names as UTF-8. A sender that wrote its name in the ANSI code page
			// (Windows-1252, for example) is listed with its name read in that code page.
			sendersList.push_back(TextEncoding::decode(QByteArray(SenderName)).toStdString());
		}
	}
	return sendersList;
}

bool SpoutFinder::senderExists(std::string senderName) {
	if (!m_spoutlibrary)
		return false;
	return m_spoutlibrary->FindSenderName(senderName.c_str());
}

std::string SpoutFinder::getSpoutVersionString() {
	if (!m_spoutlibrary)
		return std::string();
	return m_spoutlibrary->GetSDKversion();
}

SpoutLayer::SpoutLayer() {
    setType(BaseLayer::LayerType::SPOUT);
    enableTextureSubdivision();

	m_receiver = GetSpout();
	if (!m_receiver) {
		sgct::Log::Error("SpoutLayer Error: Spout library load failed.\n");
	}
}

SpoutLayer::~SpoutLayer() {
   cleanup();
}

void SpoutLayer::cleanup() {
	if (m_receiver) {
     if (m_receiveTexId > 0) {
			glDeleteTextures(1, &m_receiveTexId);
			m_receiveTexId = 0;
		}
		m_subdivision->releaseGL();
		renderData.texId = 0;
		renderData.width = 0;
		renderData.height = 0;
		m_hasFrame = false;
		// Release the receiver
		m_receiver->ReleaseReceiver();
		// Release the library on exit
		m_receiver->Release();
       m_receiver = nullptr;
	}
}

void SpoutLayer::initialize() {
    m_hasInitialized = true;

	if (!m_receiver)
		return;

	// Set as active
	resolveSender();
}

void SpoutLayer::update(bool updateRendering) {
    resolveSender();
    if (updateMasterPlaceholder()) return;
	if (!senderAvailable()) {
		return;
	}

	// Nodes: a preloaded (not yet visible) layer also receives until a frame is in the
	// texture, since the node render loop stops updating a ready layer until it fades up.
	if (updateRendering || (!isMaster() && !m_hasFrame)) {
		updateFrame();
	}
}

bool SpoutLayer::resolveSender() {
    bool placeholder = false;
    std::string sender;
    if (!targetNode().empty()) {
        placeholder = isMaster();
        if (captureTargetIsLocal()) sender = filepath();
    } else if (!StreamPathResolver::spoutInstance().resolve(filepath(), isMaster(), sender, &placeholder, !existOnMasterOnly()))
        sender = filepath();
    setMasterPlaceholder(placeholder);
    if (sender != m_resolvedSender) {
        m_hasFrame = false;
        if (m_receiver) {
            m_receiver->ReleaseReceiver();
            if (!sender.empty()) m_receiver->SetReceiverName(sender.c_str());
        }
        m_resolvedSender = sender;
    }
    return !sender.empty();
}

void SpoutLayer::updateFrame() {
    resolveSender();
    if (updateMasterPlaceholder()) return;
	// Let's recieve image or audio
	if (m_receiver && senderAvailable()) {
		unsigned int width = m_receiver->GetSenderWidth();
		unsigned int height = m_receiver->GetSenderHeight();
		// If IsUpdated() returns true, the sender size has changed
		// and the receiving texture or pixel buffer must be re-sized.
		if (m_receiver->IsUpdated()
			|| width != (unsigned int)renderData.width
			|| height != (unsigned int)renderData.height) {
			width = m_receiver->GetSenderWidth();
			height = m_receiver->GetSenderHeight();

			// Check for changed sender dimensions
			if (width != (unsigned int)renderData.width || height != (unsigned int)renderData.height) {
				if (m_receiveTexId > 0)
					glDeleteTextures(1, &m_receiveTexId);

				GenerateTexture(m_receiveTexId, width, height);

				renderData.texId = m_receiveTexId;
				renderData.width = (int)width;
				renderData.height = (int)height;
			}
		}

		// Receive texture. A QR control frame is shown as the last clean frame instead,
		// so the receive texture is kept apart from the one shown.
		if (m_receiver->ReceiveTexture(m_receiveTexId, GL_TEXTURE_2D, true)) {
			publishTextureFence();
			m_hasFrame = true;
			renderData.texId = m_subdivision->filterControlFrame(m_receiveTexId, renderData.width, renderData.height);
			m_subdivision->updateSubLayers(renderData.texId, renderData.width, renderData.height);
		}
	}
}

bool SpoutLayer::ready() const {
    if (masterPlaceholderEnabled())
        return masterPlaceholderReady();
    // A node is ready once a frame is in the texture (see update()).
    return senderAvailable() && (isMaster() || m_hasFrame);
}

bool SpoutLayer::senderAvailable() const {
	if (!captureTargetIsLocal() || !m_receiver || m_resolvedSender.empty())
		return false;

	if(m_receiver->IsConnected())
        return true;

	if (m_receiver->FindSenderName(m_resolvedSender.c_str()))
		return true;

    return false;
}

void SpoutLayer::encodeTypeAlways(std::vector<std::byte>& data) {
    m_subdivision->encodeAlways(data);
}

void SpoutLayer::decodeTypeAlways(const std::vector<std::byte>& data, unsigned int& pos) {
    m_subdivision->decodeAlways(data, pos);
}

void SpoutLayer::encodeTypeProperties(std::vector<std::byte>& data) {
    m_subdivision->encodeProperties(data);
}

void SpoutLayer::decodeTypeProperties(const std::vector<std::byte>& data, unsigned int& pos) {
    m_subdivision->decodeProperties(data, pos);
}

void SpoutLayer::GenerateTexture(unsigned int& id, int width, int height) {
    glGenTextures(1, &id);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    glBindTexture(GL_TEXTURE_2D, id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    // Disable mipmaps
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

bool SpoutLayer::hasTexture() const {
    if (masterPlaceholderEnabled())
        return masterPlaceholderReady();
    return captureTargetIsLocal();
}

void SpoutLayer::encodeTypeCore(std::vector<std::byte>& data) {
    sgct::serializeObject(data, targetNode());
}

void SpoutLayer::decodeTypeCore(const std::vector<std::byte>& data, unsigned int& pos) {
    std::string target;
    sgct::deserializeObject(data, pos, target);
    setTargetNode(target);
}

bool SpoutLayer::captureOk() const {
    return captureTargetIsLocal() && m_receiver && m_receiver->IsConnected() && renderData.texId != 0;
}
