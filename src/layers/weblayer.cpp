/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "weblayer.h"
#include "webframeexchange.h"
#include "webpagerenderer.h"

#include <sgct/clustermanager.h>
#include <sgct/opengl.h>
#include <sgct/log.h>
#include <sgct/shareddata.h>

#include <QCoreApplication>
#include <QMetaObject>
#include <QUrl>

#include <QString>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <format>

struct WebRendererHolder {
    WebPageRenderer *renderer = nullptr;
    uint64_t layerId = 0;
    // The newest shared state and page start moment handed to this machine's page, for a
    // renderer started later.
    QString pageState;
    double pageStartMs = 0;
    WebLayer::UnusedKeyHandler unusedKey;
    // A slide step key waiting for the page's answer (offerSlideStep()).
    int stepKey = 0;
    uint64_t stepOfferId = 0;
    std::function<void(bool used)> stepDone;
};

struct WebPageStateBox {
    std::mutex mutex;
    std::string json;
    // 0 until the master's page shares a state.
    uint32_t seq = 0;
    int64_t changedMs = 0;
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

// Input is resent to the nodes for this long, so a node that missed a frame's data still gets it.
constexpr int64_t kInputResendMs = 500;
// At most this many events are kept (a fast mouse produces a few hundred per second).
constexpr size_t kMaxQueuedInput = 256;

// A shared state (or timing report) is sent to the nodes when it changed, and again once a second
// for a node whose layer is created later.
constexpr int64_t kStateResendMs = 1000;
// Pages get a clock sample this often.
constexpr int64_t kClockIntervalUs = 100'000;

int64_t steadyUs() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

int64_t systemUs() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// A state box in the sync data: its seq, then its JSON when it changed since it was last sent
// or a second has passed.
void encodeStateBox(std::vector<std::byte> &data, WebPageStateBox &box, uint32_t &sentSeq, int64_t &sentMs) {
    uint32_t seq = 0;
    bool full = false;
    std::string json;
    {
        std::lock_guard<std::mutex> lock(box.mutex);
        const int64_t now = WebFrameExchange::nowMs();
        seq = box.seq;
        full = seq != 0 && (seq != sentSeq || now - sentMs >= kStateResendMs);
        if (full) {
            json = box.json;
            sentSeq = seq;
            sentMs = now;
        }
    }
    sgct::serializeObject(data, seq);
    sgct::serializeObject(data, full);
    if (full)
        sgct::serializeObject(data, json);
}

// False when the box was not sent in full this frame.
bool decodeStateBox(const std::vector<std::byte> &data, unsigned int &pos, uint32_t &seq, std::string &json) {
    bool full = false;
    sgct::deserializeObject(data, pos, seq);
    sgct::deserializeObject(data, pos, full);
    if (full)
        sgct::deserializeObject(data, pos, json);
    return full;
}

// Microseconds since the first call (the master's presentation time base).
int64_t sinceStartUs(int64_t steady) {
    static const int64_t origin = steadyUs();
    return steady - origin;
}

// Set and called on the GUI thread only.
WebLayer::PageSlideStepHandler &pageSlideStepHandler() {
    static WebLayer::PageSlideStepHandler handler;
    return handler;
}

std::atomic<uint64_t> s_nextWebLayerId{1};

QUrl urlFromPath(const std::string &path) {
    // Accepts full URLs, host names without a scheme and local files.
    return QUrl::fromUserInput(QString::fromStdString(path), QString(), QUrl::AssumeLocalFile);
}
} // namespace

WebLayer::WebLayer()
    : m_holder(std::make_shared<WebRendererHolder>())
    , m_webLayerId(s_nextWebLayerId++)
    , m_pageState(std::make_shared<WebPageStateBox>())
    , m_timingReport(std::make_shared<WebPageStateBox>()) {
    m_holder->layerId = m_webLayerId;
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

    if (isMaster()) {
        // A shared state belongs to the page it came from.
        if (url != m_stateUrl) {
            if (!m_stateUrl.empty()) {
                std::lock_guard<std::mutex> lock(m_pageState->mutex);
                m_pageState->json.clear();
                ++m_pageState->seq;
                m_pageState->changedMs = WebFrameExchange::nowMs();
            }
            m_stateUrl = url;
        }
        // The master's page gets the clock and states from here, the nodes' pages from the sync
        // data (decodeTypeAlways()), in the same frame.
        const int64_t now = steadyUs();
        const int64_t masterUs = sinceStartUs(now);
        sendClockToPage(masterUs, now, systemUs() - masterUs);
        uint32_t seq = 0;
        std::string json;
        {
            std::lock_guard<std::mutex> lock(m_pageState->mutex);
            seq = m_pageState->seq;
            if (seq != m_deliveredStateSeq)
                json = m_pageState->json;
        }
        deliverPageState(seq, json);
    }

    if (!m_rendererStarted || width != m_appliedWidth || height != m_appliedHeight) {
        // A new size needs new textures: start over with a new renderer.
        stopRenderer();
        m_appliedUrl = url;
        m_appliedWidth = width;
        m_appliedHeight = height;
        m_appliedMaxFps = fps;
        if (isMaster())
            resetPageStart();
        startRenderer();
    } else {
        auto holder = m_holder;
        if (url != m_appliedUrl) {
            m_appliedUrl = url;
            if (isMaster())
                resetPageStart();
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
            if (isMaster())
                resetPageStart();
            postToGui([holder]() {
                if (holder->renderer)
                    holder->renderer->reload();
            });
        }
        // Turning the timing sync on or off changes the script the page gets: it reloads.
        const bool timing = pageTimingSyncActive();
        if (timing != m_appliedTimingSync) {
            m_appliedTimingSync = timing;
            if (isMaster())
                resetPageStart();
            postToGui([holder, timing]() {
                if (holder->renderer)
                    holder->renderer->setTimingSync(timing);
            });
        }
    }

    if (m_exchange) {
        m_exchange->lastDemandMs = WebFrameExchange::nowMs();
        m_loadState = m_exchange->loadState.load();
        m_loadProgress = m_exchange->loadProgress.load();
    }

    // The page start moment: chosen on the master, synced to the nodes (decodeTypeAlways()).
    if (isMaster())
        updatePageStart();
    const int64_t pageStartUs = m_pageStartUs.load();
    if (pageStartUs != m_deliveredPageStartUs) {
        m_deliveredPageStartUs = pageStartUs;
        auto holder = m_holder;
        const double pageStartMs = static_cast<double>(pageStartUs) / 1000.0;
        postToGui([holder, pageStartMs]() {
            holder->pageStartMs = pageStartMs;
            if (holder->renderer)
                holder->renderer->setPageStart(pageStartMs);
        });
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
    auto stateBox = m_pageState;
    auto timingBox = m_timingReport;
    const bool timing = pageTimingSyncActive();
    m_appliedTimingSync = timing;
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
    const bool posted = postToGui([holder, stateBox, timingBox, timing, exchange, url, size, fps, node, shareWith]() {
        delete holder->renderer;
        holder->renderer = nullptr;
        auto *renderer = new WebPageRenderer(exchange, size, fps);
        renderer->setAudioMuted(node);
        renderer->setIsMaster(!node);
        renderer->setPageState(holder->pageState);
        renderer->setTimingSync(timing);
        renderer->setPageStart(holder->pageStartMs);
        if (!WebPageRenderer::isAvailable() || !renderer->initialize(url, shareWith)) {
            delete renderer;
            exchange->loadState = -1;
            return;
        }
        holder->renderer = renderer;
        std::weak_ptr<WebRendererHolder> weakHolder = holder;
        QObject::connect(renderer, &WebPageRenderer::keyUnused, renderer,
                         [weakHolder](int key, int modifiers, const QString &text, bool autoRepeat) {
                             auto h = weakHolder.lock();
                             if (!h)
                                 return;
                             // The answer to a slide step offer is not interaction input.
                             if (h->stepDone && key == h->stepKey) {
                                 auto done = std::move(h->stepDone);
                                 h->stepDone = nullptr;
                                 h->stepKey = 0;
                                 done(false);
                                 return;
                             }
                             if (h->unusedKey)
                                 h->unusedKey(key, modifiers, text, autoRepeat);
                         });
        // window.cplay.next()/previous(): only the master's page steps the presentation (a node's
        // copy of the page runs the same script and would step it again).
        if (!node) {
            QObject::connect(renderer, &WebPageRenderer::pageSlideStepRequested, renderer, [weakHolder](bool forward) {
                auto h = weakHolder.lock();
                const auto &handler = pageSlideStepHandler();
                if (h && handler)
                    handler(h->layerId, forward);
            });
            // window.cplay.sync(): sent to the nodes and handed back to every page (update()).
            std::weak_ptr<WebPageStateBox> weakState = stateBox;
            QObject::connect(renderer, &WebPageRenderer::pageStateShared, renderer, [weakState](const QString &json) {
                auto box = weakState.lock();
                if (!box)
                    return;
                std::lock_guard<std::mutex> lock(box->mutex);
                box->json = json.toStdString();
                ++box->seq;
                box->changedMs = WebFrameExchange::nowMs();
            });
            // Timing sync: the master's page reports its media, animation and scroll positions.
            std::weak_ptr<WebPageStateBox> weakTiming = timingBox;
            QObject::connect(renderer, &WebPageRenderer::pageTimingReported, renderer, [weakTiming](const QString &json) {
                auto box = weakTiming.lock();
                if (!box)
                    return;
                std::lock_guard<std::mutex> lock(box->mutex);
                box->json = json.toStdString();
                ++box->seq;
                box->changedMs = WebFrameExchange::nowMs();
            });
        }
    });
    if (!posted) {
        sgct::Log::Error("WebLayer: no application to render the web page in.");
        exchange->loadState = -1;
    }
}

int64_t WebLayer::masterTimeUs() {
    return sinceStartUs(steadyUs());
}

void WebLayer::sendClockToPage(int64_t masterUs, int64_t capturedSteadyUs, int64_t wallOffsetUs) {
    if (capturedSteadyUs - m_clockSentUs < kClockIntervalUs)
        return;
    m_clockSentUs = capturedSteadyUs;
    auto holder = m_holder;
    postToGui([holder, masterUs, capturedSteadyUs, wallOffsetUs]() {
        // The time it took to get here counts: the sample is the master's time now.
        if (holder->renderer)
            holder->renderer->sendClock(static_cast<double>(masterUs + (steadyUs() - capturedSteadyUs)) / 1000.0,
                                        static_cast<double>(wallOffsetUs) / 1000.0);
    });
}

void WebLayer::deliverTimingReport(uint32_t seq, const std::string &json) {
    if (seq == m_deliveredTimingSeq)
        return;
    m_deliveredTimingSeq = seq;
    auto holder = m_holder;
    const QString report = QString::fromStdString(json);
    postToGui([holder, report]() {
        if (holder->renderer)
            holder->renderer->setTimingReport(report);
    });
}

void WebLayer::resetPageStart() {
    m_pageStartUs = 0;
    m_pageStartWaiting = true;
    m_pageStartSawLoading = false;
}

void WebLayer::updatePageStart() {
    if (!m_pageStartWaiting)
        return;
    // Once the master's page has loaded (after it was seen loading): the pages start a moment
    // later, so the nodes' copies, which load at about the same time, are ready too.
    const int state = m_exchange ? m_exchange->loadState.load() : 0;
    if (state == 0) {
        m_pageStartSawLoading = true;
    } else if (state == 1 && m_pageStartSawLoading) {
        m_pageStartUs = masterTimeUs() + kPageStartDelayMs * 1000;
        m_pageStartWaiting = false;
    }
}

bool WebLayer::syncPageTiming() const {
    return m_syncPageTiming.load();
}

void WebLayer::setSyncPageTiming(bool sync) {
    if (m_syncPageTiming.exchange(sync) != sync && isMaster())
        setNeedSync();
}

bool WebLayer::pageTimingSyncActive() const {
    return m_syncPageTiming.load() && !nodeStreamOutputEnabled() && sgct::ClusterManager::instance().numberOfNodes() > 1;
}

void WebLayer::deliverPageState(uint32_t seq, const std::string &json) {
    if (seq == m_deliveredStateSeq)
        return;
    m_deliveredStateSeq = seq;
    auto holder = m_holder;
    const QString state = QString::fromStdString(json);
    postToGui([holder, state]() {
        holder->pageState = state;
        if (holder->renderer)
            holder->renderer->setPageState(state);
    });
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
    InputEvent event;
    event.type = InputEvent::Mouse;
    event.x = static_cast<float>(x);
    event.y = static_cast<float>(y);
    event.v[0] = kind;
    event.v[1] = button;
    event.v[2] = buttons;
    event.v[3] = modifiers;
    queueInput(std::move(event));
}

void WebLayer::sendWheel(double x, double y, int angleDx, int angleDy, int pixelDx, int pixelDy, int buttons, int modifiers) {
    InputEvent event;
    event.type = InputEvent::Wheel;
    event.x = static_cast<float>(x);
    event.y = static_cast<float>(y);
    event.v[0] = angleDx;
    event.v[1] = angleDy;
    event.v[2] = pixelDx;
    event.v[3] = pixelDy;
    event.v[4] = buttons;
    event.v[5] = modifiers;
    queueInput(std::move(event));
}

void WebLayer::sendKey(bool press, int key, int modifiers, const QString &text, bool autoRepeat) {
    InputEvent event;
    event.type = InputEvent::Key;
    event.v[0] = press ? 1 : 0;
    event.v[1] = key;
    event.v[2] = modifiers;
    event.v[3] = autoRepeat ? 1 : 0;
    event.text = text.toStdString();
    queueInput(std::move(event));
}

void WebLayer::setInputFocus(bool focus) {
    InputEvent event;
    event.type = InputEvent::Focus;
    event.v[0] = focus ? 1 : 0;
    queueInput(std::move(event));
}

void WebLayer::setPageSlideStepHandler(PageSlideStepHandler handler) {
    pageSlideStepHandler() = std::move(handler);
}

uint64_t WebLayer::webLayerId() const {
    return m_webLayerId;
}

void WebLayer::setUnusedKeyHandler(UnusedKeyHandler handler) {
    // The holder is only used on the GUI thread, which this is called on.
    m_holder->unusedKey = std::move(handler);
}

int WebLayer::slideStepKeys() const {
    return m_slideStepKeys.load();
}

void WebLayer::setSlideStepKeys(int keys) {
    m_slideStepKeys = std::clamp(keys, static_cast<int>(SlideStepOff), static_cast<int>(SlideStepUpDown));
}

int WebLayer::slideStepKey(int keys, bool forward) {
    switch (keys) {
    case SlideStepLeftRight: return forward ? Qt::Key_Right : Qt::Key_Left;
    case SlideStepPageUpDown: return forward ? Qt::Key_PageDown : Qt::Key_PageUp;
    case SlideStepUpDown: return forward ? Qt::Key_Down : Qt::Key_Up;
    default: return 0;
    }
}

bool WebLayer::takesSlideSteps() const {
    return isMaster() && m_slideStepKeys.load() != SlideStepOff && m_loadState.load() == 1;
}

void WebLayer::offerSlideStep(bool forward, std::function<void(bool used)> done) {
    const int key = slideStepKey(m_slideStepKeys.load(), forward);
    if (key == 0 || !m_holder->renderer) {
        if (done)
            done(false);
        return;
    }
    // A newer offer replaces one still waiting (its done is not called).
    const uint64_t id = ++m_holder->stepOfferId;
    m_holder->stepKey = key;
    m_holder->stepDone = std::move(done);
    // Through the input queue: nodes that render the page themselves step with it.
    sendKey(true, key, 0, QString(), false);
    sendKey(false, key, 0, QString(), false);
    std::weak_ptr<WebRendererHolder> weakHolder = m_holder;
    QTimer::singleShot(kKeyUsedAfterMs, QCoreApplication::instance(), [weakHolder, id]() {
        auto h = weakHolder.lock();
        if (!h || h->stepOfferId != id || !h->stepDone)
            return;
        auto pending = std::move(h->stepDone);
        h->stepDone = nullptr;
        h->stepKey = 0;
        pending(true);
    });
}

void WebLayer::queueInput(InputEvent event) {
    // Only the master's input is sent on; it is queued whether or not any node renders the page
    // (with Node stream on, the nodes show the master's frames and never decode it).
    if (isMaster()) {
        const int64_t now = WebFrameExchange::nowMs();
        event.timeMs = now;
        std::lock_guard<std::mutex> lock(m_inputMutex);
        event.seq = ++m_inputSeq;
        m_inputEvents.push_back(event);
        while (m_inputEvents.size() > kMaxQueuedInput
               || (!m_inputEvents.empty() && now - m_inputEvents.front().timeMs > kInputResendMs))
            m_inputEvents.pop_front();
    }
    applyInput(event);
}

void WebLayer::applyInput(const InputEvent &event) {
    auto holder = m_holder;
    postToGui([holder, event]() {
        WebPageRenderer *renderer = holder->renderer;
        if (!renderer)
            return;
        const QPointF pos(event.x, event.y);
        switch (event.type) {
        case InputEvent::Mouse:
            renderer->sendMouse(event.v[0], pos, event.v[1], event.v[2], event.v[3]);
            break;
        case InputEvent::Wheel:
            renderer->sendWheel(pos, QPoint(event.v[0], event.v[1]), QPoint(event.v[2], event.v[3]), event.v[4], event.v[5]);
            break;
        case InputEvent::Key:
            renderer->sendKey(event.v[0] != 0, event.v[1], event.v[2], QString::fromStdString(event.text), event.v[3] != 0);
            break;
        case InputEvent::Focus:
            renderer->setInputFocus(event.v[0] != 0);
            break;
        default:
            break;
        }
    });
}

void WebLayer::encodeTypeAlways(std::vector<std::byte>& data) {
    std::vector<InputEvent> events;
    {
        std::lock_guard<std::mutex> lock(m_inputMutex);
        const int64_t now = WebFrameExchange::nowMs();
        while (!m_inputEvents.empty() && now - m_inputEvents.front().timeMs > kInputResendMs)
            m_inputEvents.pop_front();
        events.assign(m_inputEvents.begin(), m_inputEvents.end());
        // Lets a node skip the input from before it got the layer, also when none is queued.
        sgct::serializeObject(data, m_inputSeq);
    }
    sgct::serializeObject(data, static_cast<uint32_t>(events.size()));
    for (const InputEvent &event : events) {
        sgct::serializeObject(data, event.seq);
        sgct::serializeObject(data, event.type);
        sgct::serializeObject(data, event.x);
        sgct::serializeObject(data, event.y);
        for (int32_t value : event.v)
            sgct::serializeObject(data, value);
        sgct::serializeObject(data, event.text);
    }

    // window.cplay: the master's time for this frame (and its wall clock offset), the shared
    // state, the page start moment and the master page's timing report.
    const int64_t masterUs = masterTimeUs();
    sgct::serializeObject(data, masterUs);
    sgct::serializeObject(data, systemUs() - masterUs);
    encodeStateBox(data, *m_pageState, m_stateSentSeq, m_stateSentMs);
    sgct::serializeObject(data, m_pageStartUs.load());
    encodeStateBox(data, *m_timingReport, m_timingSentSeq, m_timingSentMs);
}

void WebLayer::decodeTypeAlways(const std::vector<std::byte>& data, unsigned int& pos) {
    uint32_t latestSeq = 0;
    uint32_t count = 0;
    sgct::deserializeObject(data, pos, latestSeq);
    sgct::deserializeObject(data, pos, count);
    // The first sync only sets where the replay starts: input from before is not replayed.
    const bool replay = m_lastAppliedInput >= 0;
    for (uint32_t i = 0; i < count; ++i) {
        InputEvent event;
        sgct::deserializeObject(data, pos, event.seq);
        sgct::deserializeObject(data, pos, event.type);
        sgct::deserializeObject(data, pos, event.x);
        sgct::deserializeObject(data, pos, event.y);
        for (int32_t &value : event.v)
            sgct::deserializeObject(data, pos, value);
        sgct::deserializeObject(data, pos, event.text);
        if (replay && static_cast<int64_t>(event.seq) > m_lastAppliedInput && !isMaster()) {
            applyInput(event);
            m_lastAppliedInput = event.seq;
        }
    }
    if (!replay || static_cast<int64_t>(latestSeq) < m_lastAppliedInput)
        m_lastAppliedInput = latestSeq; // first sync, or the master's layer was recreated

    int64_t masterUs = 0;
    int64_t wallOffsetUs = 0;
    int64_t pageStartUs = 0;
    uint32_t stateSeq = 0;
    uint32_t timingSeq = 0;
    std::string stateJson;
    std::string timingJson;
    sgct::deserializeObject(data, pos, masterUs);
    sgct::deserializeObject(data, pos, wallOffsetUs);
    const bool stateFull = decodeStateBox(data, pos, stateSeq, stateJson);
    sgct::deserializeObject(data, pos, pageStartUs);
    const bool timingFull = decodeStateBox(data, pos, timingSeq, timingJson);
    if (!isMaster()) {
        sendClockToPage(masterUs, steadyUs(), wallOffsetUs);
        if (stateFull)
            deliverPageState(stateSeq, stateJson);
        m_pageStartUs = pageStartUs; // handed to the page in update()
        if (timingFull)
            deliverTimingReport(timingSeq, timingJson);
    }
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
    sgct::serializeObject(data, m_syncPageTiming.load());
}

void WebLayer::decodeTypeProperties(const std::vector<std::byte>& data, unsigned int& pos) {
    int width = kDefaultSize;
    int height = kDefaultSize;
    int fps = kDefaultMaxFps;
    int reloadCount = 0;
    bool syncTiming = true;
    sgct::deserializeObject(data, pos, width);
    sgct::deserializeObject(data, pos, height);
    sgct::deserializeObject(data, pos, fps);
    sgct::deserializeObject(data, pos, reloadCount);
    sgct::deserializeObject(data, pos, syncTiming);
    m_syncPageTiming = syncTiming;
    // The first count received is the starting point, not a reload.
    if (m_syncedReloadCount >= 0 && reloadCount != m_syncedReloadCount)
        m_reloadRequested = true;
    m_syncedReloadCount = reloadCount;
    m_pageWidth = std::clamp(width, 16, kMaxSize);
    m_pageHeight = std::clamp(height, 16, kMaxSize);
    m_maxFps = std::clamp(fps, 1, 240);
}
