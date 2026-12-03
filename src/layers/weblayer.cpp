/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "weblayer.h"
#include "webframeexchange.h"
#include "webpagerenderer.h"

#include <sgct/opengl.h>
#include <sgct/log.h>
#include <sgct/shareddata.h>

#include <QCoreApplication>
#include <QMetaObject>
#include <QUrl>

#include <algorithm>
#include <format>

struct WebRendererHolder {
    WebPageRenderer *renderer = nullptr;
};

namespace {
// Runs fn on the GUI thread, where the web renderer lives.
template <typename Fn>
bool postToGui(Fn &&fn) {
    QCoreApplication *app = QCoreApplication::instance();
    if (!app)
        return false;
    return QMetaObject::invokeMethod(app, std::forward<Fn>(fn), Qt::QueuedConnection);
}

QUrl urlFromPath(const std::string &path) {
    // Accepts full URLs, host names without a scheme and local files.
    return QUrl::fromUserInput(QString::fromStdString(path), QString(), QUrl::AssumeLocalFile);
}
} // namespace

WebLayer::WebLayer()
    : m_holder(std::make_shared<WebRendererHolder>()) {
    setType(BaseLayer::LayerType::WEB);
}

WebLayer::~WebLayer() {
    cleanup();
}

void WebLayer::cleanup() {
    stopRenderer();
    releaseOwnTexture();
    BaseLayer::cleanup();
}

void WebLayer::initialize() {
    m_hasInitialized = true;
}

void WebLayer::update(bool updateRendering) {
    const std::string url = filepath();
    const int width = m_pageWidth.load();
    const int height = m_pageHeight.load();
    const int fps = m_maxFps.load();

    if (url.empty()) {
        if (m_rendererStarted)
            stopRenderer();
        return;
    }

    if (!m_rendererStarted || width != m_appliedWidth || height != m_appliedHeight) {
        // A new size needs new textures: start over with a new renderer.
        stopRenderer();
        m_appliedUrl = url;
        m_appliedWidth = width;
        m_appliedHeight = height;
        m_appliedMaxFps = fps;
        startRenderer();
    } else {
        auto holder = m_holder;
        if (url != m_appliedUrl) {
            m_appliedUrl = url;
            const QUrl qurl = urlFromPath(url);
            postToGui([holder, qurl]() {
                if (holder->renderer)
                    holder->renderer->setUrl(qurl);
            });
        }
        if (fps != m_appliedMaxFps) {
            m_appliedMaxFps = fps;
            postToGui([holder, fps]() {
                if (holder->renderer)
                    holder->renderer->setMaxFps(fps);
            });
        }
        if (m_reloadRequested.exchange(false)) {
            postToGui([holder]() {
                if (holder->renderer)
                    holder->renderer->reload();
            });
        }
    }

    if (m_exchange) {
        m_exchange->lastDemandMs = WebFrameExchange::nowMs();
        m_loadState = m_exchange->loadState.load();
        m_loadProgress = m_exchange->loadProgress.load();
    }

    // The first frame is taken even while the layer is hidden, so it is ready to fade in.
    if (updateRendering || !m_hasFrame.load())
        updateFrame();
}

void WebLayer::updateFrame() {
    copyNewestFrame();
}

void WebLayer::startRenderer() {
    auto exchange = std::make_shared<WebFrameExchange>();
    exchange->lastDemandMs = WebFrameExchange::nowMs();
    m_exchange = exchange;
    m_rendererStarted = true;

    auto holder = m_holder;
    const QUrl url = urlFromPath(m_appliedUrl);
    const QSize size(m_appliedWidth, m_appliedHeight);
    const int fps = m_appliedMaxFps;
    // A node renders the page itself (Node stream off). Its layers render with the GLFW context
    // current here, which the renderer has to share its frames with. Only the master plays sound.
    const bool node = !isMaster();
    const WebNativeGLContext shareWith = node ? WebPageRenderer::currentNativeContext() : WebNativeGLContext{};
    if (node && !shareWith.valid()) {
        sgct::Log::Error("WebLayer: no OpenGL context on the node to render the web page with.");
        exchange->loadState = -1;
        return;
    }
    const bool posted = postToGui([holder, exchange, url, size, fps, node, shareWith]() {
        delete holder->renderer;
        holder->renderer = nullptr;
        auto *renderer = new WebPageRenderer(exchange, size, fps);
        renderer->setAudioMuted(node);
        if (!WebPageRenderer::isAvailable() || !renderer->initialize(url, shareWith)) {
            delete renderer;
            exchange->loadState = -1;
            return;
        }
        holder->renderer = renderer;
    });
    if (!posted) {
        sgct::Log::Error("WebLayer: no application to render the web page in.");
        exchange->loadState = -1;
    }
}

void WebLayer::stopRenderer() {
    m_rendererStarted = false;
    m_exchange.reset();
    m_hasFrame = false;
    auto holder = m_holder;
    postToGui([holder]() {
        delete holder->renderer;
        holder->renderer = nullptr;
    });
}

void WebLayer::copyNewestFrame() {
    std::shared_ptr<WebFrameExchange> exchange = m_exchange;
    if (!exchange)
        return;

    int index = -1;
    GLsync fence = nullptr;
    GLuint source = 0;
    int width = 0;
    int height = 0;
    {
        std::lock_guard<std::mutex> lock(exchange->mutex);
        if (exchange->rendererGone || !exchange->fresh || exchange->ready < 0)
            return;
        index = exchange->ready;
        exchange->reading = index;
        exchange->fresh = false;
        fence = static_cast<GLsync>(exchange->readyFence[index]);
        exchange->readyFence[index] = nullptr;
        source = exchange->textures[index];
        width = exchange->width;
        height = exchange->height;
    }

    if (width != renderData.width || height != renderData.height || m_texture == 0) {
        releaseOwnTexture();
        glGenTextures(1, &m_texture);
        glBindTexture(GL_TEXTURE_2D, m_texture);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
        renderData.width = width;
        renderData.height = height;
    }

    // Waits on the GPU (not here) for the renderer's frame, copies it, and leaves a fence the
    // renderer waits on before it draws into that buffer again.
    if (fence) {
        glWaitSync(fence, 0, GL_TIMEOUT_IGNORED);
        glDeleteSync(fence);
    }
    glCopyImageSubData(source, GL_TEXTURE_2D, 0, 0, 0, 0,
                       m_texture, GL_TEXTURE_2D, 0, 0, 0, 0,
                       width, height, 1);
    GLsync release = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();

    {
        std::lock_guard<std::mutex> lock(exchange->mutex);
        exchange->reading = -1;
        if (exchange->rendererGone) {
            glDeleteSync(release);
        } else {
            if (exchange->releaseFence[index])
                glDeleteSync(static_cast<GLsync>(exchange->releaseFence[index]));
            exchange->releaseFence[index] = release;
        }
    }

    renderData.texId = m_texture;
    m_hasFrame = true;
    publishTextureFence();
}

void WebLayer::releaseOwnTexture() {
    if (m_texture != 0) {
        glDeleteTextures(1, &m_texture);
        m_texture = 0;
    }
    renderData.texId = 0;
    renderData.width = 0;
    renderData.height = 0;
    m_hasFrame = false;
}

bool WebLayer::ready() const {
    return m_hasFrame.load() || m_loadState.load() == 1;
}

bool WebLayer::hasTexture() const {
    return m_hasFrame.load();
}

int WebLayer::pageWidth() const {
    return m_pageWidth.load();
}

int WebLayer::pageHeight() const {
    return m_pageHeight.load();
}

void WebLayer::setPageSize(int width, int height) {
    width = std::clamp(width, 16, kMaxSize);
    height = std::clamp(height, 16, kMaxSize);
    if (width == m_pageWidth.load() && height == m_pageHeight.load())
        return;
    m_pageWidth = width;
    m_pageHeight = height;
    setNeedSync();
}

int WebLayer::maxFps() const {
    return m_maxFps.load();
}

void WebLayer::setMaxFps(int fps) {
    fps = std::clamp(fps, 1, 240);
    if (fps == m_maxFps.load())
        return;
    m_maxFps = fps;
    setNeedSync();
}

void WebLayer::reload() {
    m_reloadRequested = true;
    // Nodes that render the page themselves reload too.
    ++m_reloadCount;
    setNeedSync();
}

void WebLayer::sendMouse(int kind, double x, double y, int button, int buttons, int modifiers) {
    auto holder = m_holder;
    postToGui([holder, kind, x, y, button, buttons, modifiers]() {
        if (holder->renderer)
            holder->renderer->sendMouse(kind, QPointF(x, y), button, buttons, modifiers);
    });
}

void WebLayer::sendWheel(double x, double y, int angleDx, int angleDy, int pixelDx, int pixelDy, int buttons, int modifiers) {
    auto holder = m_holder;
    postToGui([holder, x, y, angleDx, angleDy, pixelDx, pixelDy, buttons, modifiers]() {
        if (holder->renderer)
            holder->renderer->sendWheel(QPointF(x, y), QPoint(angleDx, angleDy), QPoint(pixelDx, pixelDy), buttons, modifiers);
    });
}

void WebLayer::sendKey(bool press, int key, int modifiers, const QString &text, bool autoRepeat) {
    auto holder = m_holder;
    postToGui([holder, press, key, modifiers, text, autoRepeat]() {
        if (holder->renderer)
            holder->renderer->sendKey(press, key, modifiers, text, autoRepeat);
    });
}

void WebLayer::setInputFocus(bool focus) {
    auto holder = m_holder;
    postToGui([holder, focus]() {
        if (holder->renderer)
            holder->renderer->setInputFocus(focus);
    });
}

int WebLayer::loadState() const {
    return m_loadState.load();
}

int WebLayer::loadProgress() const {
    return m_loadProgress.load();
}

void WebLayer::encodeTypeProperties(std::vector<std::byte>& data) {
    sgct::serializeObject(data, m_pageWidth.load());
    sgct::serializeObject(data, m_pageHeight.load());
    sgct::serializeObject(data, m_maxFps.load());
    sgct::serializeObject(data, m_reloadCount.load());
}

void WebLayer::decodeTypeProperties(const std::vector<std::byte>& data, unsigned int& pos) {
    int width = kDefaultSize;
    int height = kDefaultSize;
    int fps = kDefaultMaxFps;
    int reloadCount = 0;
    sgct::deserializeObject(data, pos, width);
    sgct::deserializeObject(data, pos, height);
    sgct::deserializeObject(data, pos, fps);
    sgct::deserializeObject(data, pos, reloadCount);
    // The first count received is the starting point, not a reload.
    if (m_syncedReloadCount >= 0 && reloadCount != m_syncedReloadCount)
        m_reloadRequested = true;
    m_syncedReloadCount = reloadCount;
    m_pageWidth = std::clamp(width, 16, kMaxSize);
    m_pageHeight = std::clamp(height, 16, kMaxSize);
    m_maxFps = std::clamp(fps, 1, 240);
}
