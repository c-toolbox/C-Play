/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "webpagerenderer.h"
#include "webframeexchange.h"

#include <QCoreApplication>
#include <QFile>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickGraphicsDevice>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QThread>
#include <QTimer>
#include <rhi/qrhi.h>
#include <QtGui/private/qwindow_p.h>
#include <QtGui/qopenglcontext_platform.h>

#ifdef Q_OS_WIN
#include <Windows.h>
#elif defined(Q_OS_LINUX)
#include <dlfcn.h>
#endif

#include <sgct/log.h>
#include <algorithm>
#include <format>

namespace {
// The page fills the whole layer texture. Scroll bars and focus rings make no sense on a dome,
// and media has to start without a click. cplayScript (set at creation) runs before the page's
// own scripts, in the top frame. The page's console messages go to C-Play's log (host).
constexpr const char *kViewQml = R"(
import QtQuick
import QtWebEngine

WebEngineView {
    property string cplayScript
    property var host
    onJavaScriptConsoleMessage: (level, message, lineNumber, sourceID) => {
        if (host)
            host.logConsoleMessage(level, message, lineNumber, sourceID);
    }
    onRenderProcessTerminated: (terminationStatus, exitCode) => {
        if (host)
            host.pageProcessEnded(terminationStatus, exitCode);
    }
    onLoadingChanged: (loadingInfo) => {
        if (host && loadingInfo.status !== WebEngineView.LoadStartedStatus)
            host.pageLoadEnded();
    }
    backgroundColor: "black"
    settings.showScrollBars: false
    settings.playbackRequiresUserGesture: false
    settings.focusOnNavigationEnabled: false
    userScripts.collection: cplayScript.length > 0 ? [{
        name: "cplay",
        sourceCode: cplayScript,
        injectionPoint: WebEngineScript.DocumentCreation,
        worldId: WebEngineScript.MainWorld,
        runsOnSubFrames: false
    }] : []
}
)";

// The name the bridge object is registered under in the page's web channel.
constexpr const char *kBridgeName = "cplayBridge";

// Defines window.cplay for the page:
//   cplay.isMaster          true on the master (and outside a cluster), false on nodes
//   cplay.ready             a promise, resolved once the shared clock is known (at most 2 s)
//   cplay.now()             the presentation time in ms, the same on every machine: use it
//                           instead of performance.now() so all nodes animate alike
//   cplay.next(), cplay.previous()   step C-Play's slide (master only)
//   cplay.sync(state)       master: shares a JSON value with every machine's copy of the page
//   cplay.onSync(fn)        fn(state) on every machine (master included) for each shared state,
//                           and right away with the newest one (also after a reload)
// With TIMING_SYNC (WebLayer::syncPageTiming()) it also syncs pages that do not use window.cplay:
// see the comment above pageTime() in the script.
// Qt's qwebchannel.js (from the Qt WebChannel library) is placed inside the function, so the
// page gets no other globals. Calls made before the channel is connected are kept and sent once
// it is.
constexpr const char *kBridgeScriptBefore = R"JS((function () {
'use strict';
var module = undefined;
)JS";
constexpr const char *kBridgeScriptAfter = R"JS(
var perfNow = performance.now.bind(performance);
var dateNow = Date.now;
var bridge = null, queue = [];
function call(name, arg) {
    if (bridge) { if (arg === undefined) bridge[name](); else bridge[name](arg); return; }
    if (queue.length < 64) queue.push([name, arg]);
}

// Shared clock: samples of the master's time arrive about 10 times a second, each a little
// late (delivery). The least late sample of the last few seconds gives the offset to the
// browser's own clock; now() never goes backwards.
var offsets = [], offset = null, wallOffset = null, lastNow = -Infinity, readyResolve = null;
var ready = new Promise(function (resolve) { readyResolve = resolve; });
function resolveReady() { if (readyResolve) { var r = readyResolve; readyResolve = null; r(); } }
// Without C-Play (no web channel after 2 s) the page goes on with its own clock. Connected, it
// waits for the clock: a layer whose slide is not shown gets no samples until it is.
setTimeout(function () { if (!bridge) resolveReady(); }, 2000);
function onClock(masterMs, wallOffsetMs) {
    offsets.push(masterMs - perfNow());
    if (offsets.length > 30) offsets.shift();
    offset = Math.max.apply(null, offsets);
    if (typeof wallOffsetMs === 'number') wallOffset = wallOffsetMs;
    resolveReady();
}
function now() {
    var t = perfNow() + (offset === null ? 0 : offset);
    if (t < lastNow) t = lastNow;
    lastNow = t;
    return t;
}

// Shared state.
var state = null, stateJson = '', handlers = [];
function onState(json) {
    if (!json || json === stateJson) return;
    var value;
    try { value = JSON.parse(json); } catch (e) { return; }
    stateJson = json;
    state = value;
    handlers.slice().forEach(function (fn) {
        try { fn(value); } catch (e) { console.error(e); }
    });
}
function sync(value) {
    var json = JSON.stringify(value === undefined ? null : value);
    if (json.length > 65536) { console.warn('cplay.sync: states over 64 KiB are not shared.'); return false; }
    if (IS_MASTER) call('sync', json);
    return true;
}
function onSync(fn) {
    if (typeof fn !== 'function') return;
    handlers.push(fn);
    if (stateJson) {
        var value = state;
        Promise.resolve().then(function () {
            try { fn(value); } catch (e) { console.error(e); }
        });
    }
}

// Timing sync for pages not written for C-Play (TIMING_SYNC, set by C-Play per layer).
// The page's clock (performance.now, requestAnimationFrame, Date.now) runs on the shared clock:
// it stands at 0 until the page start moment the master sets after its page loaded, so copies
// that loaded by then start together. Math.random is seeded from the URL. The master's page
// reports its media, animation and scroll positions twice a second; the nodes' pages follow.
var pageStartMs = 0;
function onPageStart(ms) { pageStartMs = ms > 0 ? ms : 0; }
var pageNow = 0;
function pageTime() {
    // Moves on by a microsecond per call while it stands, so a page waiting in a loop for time
    // to pass still gets out; never goes backwards.
    var t = pageNow + 0.001;
    if (pageStartMs > 0 && offset !== null) {
        var real = now() - pageStartMs;
        if (real > t) t = real;
    }
    pageNow = t;
    return t;
}
if (TIMING_SYNC) {
    try {
        Object.defineProperty(performance, 'now', { value: pageTime, configurable: true, writable: true });
    } catch (e) { console.warn('cplay: performance.now could not be synced.'); }
    Date.now = function () { return wallOffset === null ? dateNow() : Math.floor(now() + wallOffset); };
    var rafOriginal = window.requestAnimationFrame.bind(window);
    var frameStamp = -1, frameTime = 0;
    window.requestAnimationFrame = function (callback) {
        return rafOriginal(function (stamp) {
            if (stamp !== frameStamp) { frameStamp = stamp; frameTime = pageTime(); }
            callback(frameTime);
        });
    };
    var seed = 2166136261 | 0;
    var href = location.href.split('#')[0];
    for (var i = 0; i < href.length; i++) seed = Math.imul(seed ^ href.charCodeAt(i), 16777619);
    Math.random = function () {
        seed = (seed + 0x6D2B79F5) | 0;
        var t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
        t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
        return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    };
}
function animName(a) { return a.animationName || a.transitionProperty || a.id || ''; }
function mediaList() { return document.querySelectorAll('video, audio'); }
function animList() { return document.getAnimations ? document.getAnimations() : []; }
function reportTiming() {
    if (!bridge || offset === null || !document.documentElement) return;
    var media = [], anims = [];
    var els = mediaList();
    for (var i = 0; i < els.length && i < 64; i++) {
        var m = els[i];
        media.push([m.currentSrc || '', m.currentTime, m.paused ? 1 : 0, m.playbackRate]);
    }
    var list = animList();
    for (var j = 0; j < list.length && j < 256; j++) {
        var a = list[j];
        // Animations on scroll timelines have no time in ms (and follow the scroll position anyway).
        var time = typeof a.currentTime === 'number' ? a.currentTime : null;
        var playing = a.playState === 'running' ? 1 : (a.playState === 'paused' ? 0 : -1);
        anims.push([animName(a), time, playing, a.playbackRate]);
    }
    bridge.reportTiming(JSON.stringify({ at: now(), scroll: [window.scrollX, window.scrollY], media: media, anims: anims }));
}
var scrollReport = null;
function onScroll() {
    if (scrollReport === null) scrollReport = setTimeout(function () { scrollReport = null; reportTiming(); }, 100);
}
function applyTiming(json) {
    var s;
    try { s = JSON.parse(json); } catch (e) { return; }
    if (!s || offset === null) return;
    var elapsed = now() - s.at; // ms since the master measured
    if (s.scroll && (Math.abs(window.scrollX - s.scroll[0]) > 1 || Math.abs(window.scrollY - s.scroll[1]) > 1))
        window.scrollTo({ left: s.scroll[0], top: s.scroll[1], behavior: 'instant' });
    var els = mediaList();
    (s.media || []).forEach(function (r, i) {
        var m = els[i];
        if (!m || (m.currentSrc || '') !== r[0]) return;
        var rate = r[3];
        if (r[2] === 1) {
            if (!m.paused) m.pause();
            if (Math.abs(m.currentTime - r[1]) > 0.05) m.currentTime = r[1];
            if (m.playbackRate !== rate) m.playbackRate = rate;
            return;
        }
        if (m.paused) { var p = m.play(); if (p && p.catch) p.catch(function () {}); }
        var expected = r[1] + elapsed / 1000 * rate;
        var diff = m.currentTime - expected;
        // Far off: jump. Close: play a little faster or slower until in step (no audible jumps).
        if (Math.abs(diff) > 0.5) { m.currentTime = expected; m.playbackRate = rate; }
        else if (Math.abs(diff) > 0.02) m.playbackRate = rate * (1 - Math.max(-0.1, Math.min(0.1, diff)));
        else if (m.playbackRate !== rate) m.playbackRate = rate;
    });
    var list = animList();
    (s.anims || []).forEach(function (r, i) {
        var a = list[i];
        if (!a || animName(a) !== r[0] || r[1] === null || r[2] < 0) return;
        if (a.currentTime !== null && typeof a.currentTime !== 'number') return;
        var rate = r[3];
        if (a.playbackRate !== rate) a.playbackRate = rate;
        if (r[2] === 1 && a.playState === 'paused') a.play();
        if (r[2] === 0 && a.playState === 'running') a.pause();
        var expected = r[1] + (r[2] === 1 ? elapsed * rate : 0);
        if (a.currentTime === null || Math.abs(a.currentTime - expected) > 20) a.currentTime = expected;
    });
}

function connect() {
    if (typeof qt === 'undefined' || !qt.webChannelTransport) return;
    new QWebChannel(qt.webChannelTransport, function (channel) {
        bridge = channel.objects.cplayBridge || null;
        if (!bridge) return;
        bridge.clock.connect(onClock);
        bridge.stateReceived.connect(onState);
        bridge.currentState(onState);
        bridge.pageStart.connect(onPageStart);
        bridge.currentPageStart(onPageStart);
        if (TIMING_SYNC && IS_MASTER) {
            setInterval(reportTiming, 500);
            window.addEventListener('scroll', onScroll, { passive: true });
        }
        if (TIMING_SYNC && !IS_MASTER) bridge.timingReport.connect(applyTiming);
        var pending = queue; queue = [];
        pending.forEach(function (c) { call(c[0], c[1]); });
    });
}
Object.defineProperty(window, 'cplay', {
    value: Object.freeze({
        isMaster: IS_MASTER,
        ready: ready,
        now: now,
        next: function () { if (IS_MASTER) call('next'); },
        previous: function () { if (IS_MASTER) call('previous'); },
        sync: sync,
        onSync: onSync
    }),
    enumerable: false, configurable: false, writable: false
});
if (typeof qt !== 'undefined' && qt.webChannelTransport) connect();
else document.addEventListener('DOMContentLoaded', connect, { once: true });
})();
)JS";

QString bridgeScript(bool isMaster, bool timingSync) {
    QFile file(QStringLiteral(":/qtwebchannel/qwebchannel.js"));
    if (!file.open(QIODevice::ReadOnly)) {
        sgct::Log::Warning("WebLayer: qwebchannel.js was not found, pages get no window.cplay.");
        return {};
    }
    return QString::fromUtf8(kBridgeScriptBefore) + QString::fromUtf8(file.readAll()) +
           QStringLiteral("\nvar IS_MASTER = %1, TIMING_SYNC = %2;\n")
               .arg(isMaster ? QStringLiteral("true") : QStringLiteral("false"),
                    timingSync ? QStringLiteral("true") : QStringLiteral("false")) +
           QString::fromUtf8(kBridgeScriptAfter);
}

// Qt Quick gives keyboard focus to items of a window only while that window counts as focused:
// for an offscreen window, while the window it is shown in (renderWindow()) is the application's
// focus window, or no window has focus. The page is shown in C-Play's windows, so the focused one
// is reported, as QQuickWidget reports its own window. Without this the web view never gets
// active focus while C-Play has a focused window, and key events go nowhere.
class WebRenderControl : public QQuickRenderControl {
public:
    QWindow *renderWindow(QPoint *offset) override {
        if (offset)
            *offset = QPoint();
        return QGuiApplication::focusWindow();
    }
};

// Installed on the application while the page is handed a key. Qt Quick asks the application's
// shortcuts about every key it delivers that did not come from the system (a ShortcutOverride
// and a shortcut lookup through the focus window, which is C-Play's). C-Play's shortcuts must
// not run for the page's keys: a slide step key would step the slide and offer the key to the
// page again, without end. Accepting the ShortcutOverride tells Qt the key is taken.
class ShortcutGuard : public QObject {
public:
    bool eventFilter(QObject *, QEvent *event) override {
        if (event->type() == QEvent::ShortcutOverride) {
            event->accept();
            return true;
        }
        return event->type() == QEvent::Shortcut;
    }
};

// Frames are produced only while the layer asked for one within this time (it is shown).
constexpr int64_t kDemandTimeoutMs = 2000;

using CopyImageSubDataFn = void(QOPENGLF_APIENTRYP)(GLuint, GLenum, GLint, GLint, GLint, GLint, GLuint, GLenum,
                                                     GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei);

GLuint createTexture(QOpenGLExtraFunctions *f, const QSize &size) {
    GLuint id = 0;
    f->glGenTextures(1, &id);
    f->glBindTexture(GL_TEXTURE_2D, id);
    f->glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, size.width(), size.height());
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    f->glBindTexture(GL_TEXTURE_2D, 0);
    return id;
}
} // namespace

WebPageBridge::WebPageBridge(WebPageRenderer *renderer)
    : QObject(renderer)
    , m_renderer(renderer) {
}

void WebPageBridge::next() {
    Q_EMIT m_renderer->pageSlideStepRequested(true);
}

void WebPageBridge::previous() {
    Q_EMIT m_renderer->pageSlideStepRequested(false);
}

void WebPageBridge::sync(const QString &json) {
    if (json.size() <= WebPageRenderer::kMaxPageStateLength)
        Q_EMIT m_renderer->pageStateShared(json);
}

QString WebPageBridge::currentState() const {
    return m_renderer->pageState();
}

void WebPageBridge::reportTiming(const QString &json) {
    if (json.size() <= 4 * WebPageRenderer::kMaxPageStateLength)
        Q_EMIT m_renderer->pageTimingReported(json);
}

double WebPageBridge::currentPageStart() const {
    return m_renderer->pageStart();
}

// Making these takes about 0.1 s, so all pages use the same ones.
struct WebPageRenderer::Shared {
    // Wraps the native context that context shares with (nodes); not owned natively.
    std::unique_ptr<QOpenGLContext> adoptedShare;
    std::unique_ptr<QOffscreenSurface> surface;
    std::unique_ptr<QOpenGLContext> context;
    std::unique_ptr<QRhi> rhi;
    std::unique_ptr<QQmlEngine> engine;
    // glCopyImageSubData (OpenGL 4.3), resolved from context.
    void *copyImageSubData = nullptr;

    ~Shared() {
        engine.reset();
        if (rhi && context->makeCurrent(surface.get())) {
            rhi.reset();
            context->doneCurrent();
        }
    }
};

std::shared_ptr<WebPageRenderer::Shared> WebPageRenderer::s_shared;

WebPageRenderer::WebPageRenderer(std::shared_ptr<WebFrameExchange> exchange, QSize pixelSize, int maxFps, QObject *parent)
    : QObject(parent)
    , m_exchange(std::move(exchange))
    , m_pixelSize(pixelSize)
    , m_maxFps(std::clamp(maxFps, 1, 240)) {
    m_inputClock.start();
}

WebPageRenderer::~WebPageRenderer() {
    releaseGL();
}

bool WebPageRenderer::isAvailable() {
    // Qt Quick needs a GUI application (the master's, or the node's when built with the Web layer).
    auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    return app && QThread::currentThread() == app->thread();
}

WebNativeGLContext WebPageRenderer::currentNativeContext() {
    WebNativeGLContext native;
#ifdef Q_OS_WIN
    native.context = wglGetCurrentContext();
    if (native.context) {
        HDC dc = wglGetCurrentDC();
        native.window = dc ? WindowFromDC(dc) : nullptr;
        native.api = 1;
    }
#elif defined(Q_OS_LINUX)
    // Looked up at run time, so neither libGL nor libEGL has to be linked for this.
    using GetPtr = void *(*)();
    if (auto eglContext = reinterpret_cast<GetPtr>(dlsym(RTLD_DEFAULT, "eglGetCurrentContext"))) {
        native.context = eglContext();
        if (native.context) {
            auto eglDisplay = reinterpret_cast<GetPtr>(dlsym(RTLD_DEFAULT, "eglGetCurrentDisplay"));
            native.display = eglDisplay ? eglDisplay() : nullptr;
            native.api = 3;
            return native;
        }
    }
    if (auto glxContext = reinterpret_cast<GetPtr>(dlsym(RTLD_DEFAULT, "glXGetCurrentContext"))) {
        native.context = glxContext();
        if (native.context)
            native.api = 2;
    }
#endif
    return native;
}

namespace {
QOpenGLContext *adoptNativeContext(const WebNativeGLContext &native) {
    using namespace QNativeInterface;
#ifdef Q_OS_WIN
    if (native.api == 1)
        return QWGLContext::fromNative(static_cast<HGLRC>(native.context), static_cast<HWND>(native.window));
#endif
#if QT_CONFIG(xcb_glx_plugin)
    if (native.api == 2)
        return QGLXContext::fromNative(static_cast<GLXContext>(native.context));
#endif
#if QT_CONFIG(egl)
    if (native.api == 3)
        return QEGLContext::fromNative(native.context, native.display);
#endif
    Q_UNUSED(native);
    return nullptr;
}
} // namespace

std::shared_ptr<WebPageRenderer::Shared> WebPageRenderer::shared(const WebNativeGLContext &shareWith) {
    // Leaves the context current. After the context was lost, a new one is made.
    if (s_shared && !s_shared->rhi->isDeviceLost() && s_shared->context->makeCurrent(s_shared->surface.get()))
        return s_shared;
    s_shared.reset();

    auto made = std::make_shared<Shared>();
    QOpenGLContext *share = QOpenGLContext::globalShareContext();
    if (shareWith.valid()) {
        // A node: the layer copies the frames with the GLFW context, so share with that.
        made->adoptedShare.reset(adoptNativeContext(shareWith));
        if (!made->adoptedShare) {
            sgct::Log::Error("WebLayer: could not use the node's OpenGL context to share the web page with.");
            return nullptr;
        }
        share = made->adoptedShare.get();
    }
    if (!share) {
        sgct::Log::Error("WebLayer: no OpenGL context to share the web page with.");
        return nullptr;
    }
    made->context = std::make_unique<QOpenGLContext>();
    made->context->setShareContext(share);
    made->context->setFormat(share->format());
    if (!made->context->create()) {
        sgct::Log::Error("WebLayer: could not create the OpenGL context of the web renderer.");
        return nullptr;
    }
    made->surface = std::make_unique<QOffscreenSurface>();
    made->surface->setFormat(made->context->format());
    made->surface->create();
    if (!made->surface->isValid() || !made->context->makeCurrent(made->surface.get())) {
        sgct::Log::Error("WebLayer: could not make the web renderer's OpenGL context current.");
        return nullptr;
    }
    made->copyImageSubData = reinterpret_cast<void *>(made->context->getProcAddress("glCopyImageSubData"));
    if (!made->copyImageSubData) {
        sgct::Log::Error("WebLayer: glCopyImageSubData (OpenGL 4.3) is not available.");
        return nullptr;
    }
    QRhiGles2InitParams params;
    params.format = made->context->format();
    params.fallbackSurface = made->surface.get();
    QRhiGles2NativeHandles handles;
    handles.context = made->context.get();
    made->rhi.reset(QRhi::create(QRhi::OpenGLES2, &params, {}, &handles));
    if (!made->rhi) {
        sgct::Log::Error("WebLayer: Qt could not use the web renderer's OpenGL context.");
        return nullptr;
    }
    made->engine = std::make_unique<QQmlEngine>();
    s_shared = made;
    return made;
}

void WebPageRenderer::prepare(const WebNativeGLContext &shareWith) {
    // An empty page that is never shown, until its first picture: that one is slow as well.
    const auto exchange = std::make_shared<WebFrameExchange>();
    WebPageRenderer page(exchange, QSize(64, 64), 60);
    page.setAudioMuted(true);
    if (!page.initialize(QUrl(QStringLiteral("about:blank")), shareWith))
        return;
    QElapsedTimer time;
    time.start();
    while (time.elapsed() < 2000 && (exchange->loadState == 0 || exchange->frameCounter < 2)) {
        exchange->lastDemandMs = WebFrameExchange::nowMs();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
}

void WebPageRenderer::releaseShared() {
    s_shared.reset();
}

bool WebPageRenderer::initialize(const QUrl &url, const WebNativeGLContext &shareWith) {
    if (m_initialized)
        return true;
    if (!isAvailable()) {
        sgct::Log::Error("WebLayer: the web renderer needs the C-Play GUI thread and a shared OpenGL context.");
        return false;
    }
    if (m_pixelSize.isEmpty()) {
        sgct::Log::Error("WebLayer: invalid page size.");
        return false;
    }

    m_shared = shared(shareWith);
    if (!m_shared)
        return false;

    QOpenGLExtraFunctions *f = m_shared->context->extraFunctions();
    m_renderTexture = createTexture(f, m_pixelSize);
    {
        std::lock_guard<std::mutex> lock(m_exchange->mutex);
        for (unsigned int &tex : m_exchange->textures)
            tex = createTexture(f, m_pixelSize);
        m_exchange->width = m_pixelSize.width();
        m_exchange->height = m_pixelSize.height();
        m_exchange->rendererGone = false;
    }
    f->glFlush();

    m_renderControl = new WebRenderControl();
    m_window = new QQuickWindow(m_renderControl);
    m_window->setColor(Qt::black);
    m_window->setGraphicsDevice(QQuickGraphicsDevice::fromRhi(m_shared->rhi.get()));
    if (!m_renderControl->initialize()) {
        sgct::Log::Error("WebLayer: QQuickRenderControl could not be initialized.");
        releaseGL();
        return false;
    }

    // The page is laid out in device independent pixels, so the window gets the pixel size
    // divided by the screen's scale and is rendered at that scale into the full size texture.
    const qreal dpr = m_window->devicePixelRatio() > 0 ? m_window->devicePixelRatio() : 1.0;
    const QSize logicalSize(qMax(1, qRound(m_pixelSize.width() / dpr)), qMax(1, qRound(m_pixelSize.height() / dpr)));
    m_window->resize(logicalSize);
    QQuickRenderTarget target = QQuickRenderTarget::fromOpenGLTexture(m_renderTexture, m_pixelSize);
    target.setDevicePixelRatio(dpr);
    m_window->setRenderTarget(target);

    QQmlComponent component(m_shared->engine.get());
    component.setData(QByteArray(kViewQml), QUrl(QStringLiteral("qrc:/cplay/WebLayerView.qml")));
    const QString script = bridgeScript(m_isMaster, m_timingSync);
    QObject *object = component.createWithInitialProperties(
        {{QStringLiteral("cplayScript"), script}, {QStringLiteral("host"), QVariant::fromValue(static_cast<QObject *>(this))}});
    m_view = qobject_cast<QQuickItem *>(object);
    if (!m_view) {
        sgct::Log::Error(std::format("WebLayer: could not create the web view (is Qt WebEngine deployed?): {}",
                                     component.errorString().toStdString()));
        delete object;
        releaseGL();
        return false;
    }
    m_view->setParentItem(m_window->contentItem());
    // The web view hands key presses the page did not use back to its parent item.
    m_window->contentItem()->installEventFilter(this);
    m_view->setSize(logicalSize);
    // CSS pixels equal texture pixels: a 4096 px wide domemaster is a 4096 px wide page.
    m_view->setProperty("zoomFactor", 1.0 / dpr);
    m_view->setProperty("audioMuted", m_audioMuted);

    // window.cplay: the injected script talks to this object over the view's web channel.
    if (!script.isEmpty()) {
        QObject *channel = m_view->property("webChannel").value<QObject *>();
        m_bridge = new WebPageBridge(this);
        if (!channel || !QMetaObject::invokeMethod(channel, "registerObject", Q_ARG(QString, QString::fromUtf8(kBridgeName)),
                                                   Q_ARG(QObject *, m_bridge)))
            sgct::Log::Warning("WebLayer: no web channel for window.cplay.");
    }

    // Chromium stops producing frames for pages in hidden windows. This window is never
    // shown, so it is marked visible the same way QQuickWidget does for its offscreen window.
    markWindowVisible();

    connect(m_renderControl, &QQuickRenderControl::renderRequested, this, &WebPageRenderer::scheduleRender);
    connect(m_renderControl, &QQuickRenderControl::sceneChanged, this, &WebPageRenderer::scheduleRender);

    m_timer = new QTimer(this);
    m_timer->setTimerType(Qt::PreciseTimer);
    m_timer->setInterval(1000 / m_maxFps);
    connect(m_timer, &QTimer::timeout, this, &WebPageRenderer::renderFrame);
    m_timer->start();

    m_reloadTimer = new QTimer(this);
    m_reloadTimer->setSingleShot(true);
    connect(m_reloadTimer, &QTimer::timeout, this, &WebPageRenderer::reload);

    m_initialized = true;
    m_shared->context->doneCurrent();

    setUrl(url);
    sgct::Log::Info(std::format("WebLayer: rendering {} at {}x{} pixels (scale {}).", url.toString().toStdString(),
                                m_pixelSize.width(), m_pixelSize.height(), dpr));
    return true;
}

void WebPageRenderer::setUrl(const QUrl &url) {
    if (!m_view)
        return;
    m_exchange->loadState = 0;
    m_exchange->loadProgress = 0;
    m_lastLoggedLoadState = -2;
    m_sawLoading = false;
    m_reloadTimer->stop();
    m_pageGone = false;
    m_view->setProperty("url", url);
    scheduleRender();
}

void WebPageRenderer::reload() {
    if (m_view)
        QMetaObject::invokeMethod(m_view, "reload");
}

void WebPageRenderer::pageProcessEnded(int status, int exitCode) {
    if (!m_initialized)
        return;
    // A page that keeps crashing is tried less and less often.
    constexpr int kFirstDelayMs = 1000, kMaxDelayMs = 30000, kStableMs = 60000;
    const bool stable = !m_sinceProcessEnd.isValid() || m_sinceProcessEnd.elapsed() > m_reloadDelayMs + kStableMs;
    m_reloadDelayMs = stable ? kFirstDelayMs : std::min(2 * m_reloadDelayMs, kMaxDelayMs);
    m_sinceProcessEnd.start();
    sgct::Log::Warning(std::format("WebLayer: the browser process of {} ended (status {}, exit code {}), loading the page again in {} s.",
                                   m_view->property("url").toUrl().toString().toStdString(), status, exitCode, m_reloadDelayMs / 1000));
    m_pageGone = true;
    m_sawLoading = false;
    m_reloadTimer->start(m_reloadDelayMs);
}

void WebPageRenderer::pageLoadEnded() {
    if (!m_pageGone || m_reloadTimer->isActive())
        return;
    m_pageGone = false;
    m_sawLoading = true;
    scheduleRender();
}

void WebPageRenderer::setAudioMuted(bool muted) {
    m_audioMuted = muted;
    if (m_view)
        m_view->setProperty("audioMuted", muted);
}

void WebPageRenderer::logConsoleMessage(int level, const QString &message, int line, const QString &source) {
    const QString file = QUrl(source).fileName();
    const std::string text = std::format("WebLayer page: {}{}", message.toStdString(),
                                         file.isEmpty() ? std::string() : std::format(" ({}:{})", file.toStdString(), line));
    // QQuickWebEngineView::JavaScriptConsoleMessageLevel: 0 info, 1 warning, 2 error.
    if (level >= 2)
        sgct::Log::Error(text);
    else if (level == 1)
        sgct::Log::Warning(text);
    else
        sgct::Log::Info(text);
}

void WebPageRenderer::setIsMaster(bool master) {
    m_isMaster = master;
}

void WebPageRenderer::sendClock(double masterMs, double wallOffsetMs) {
    if (m_bridge)
        Q_EMIT m_bridge->clock(masterMs, wallOffsetMs);
}

void WebPageRenderer::setTimingSync(bool sync) {
    if (sync == m_timingSync)
        return;
    m_timingSync = sync;
    // Before initialize() the script is built with it; afterwards the page gets the new script
    // when it loads again.
    if (!m_view)
        return;
    const QString script = bridgeScript(m_isMaster, m_timingSync);
    if (!script.isEmpty()) {
        m_view->setProperty("cplayScript", script);
        reload();
    }
}

void WebPageRenderer::setPageStart(double masterMs) {
    m_pageStart = masterMs;
    if (m_bridge)
        Q_EMIT m_bridge->pageStart(masterMs);
}

double WebPageRenderer::pageStart() const {
    return m_pageStart;
}

void WebPageRenderer::setTimingReport(const QString &json) {
    if (m_bridge)
        Q_EMIT m_bridge->timingReport(json);
}

void WebPageRenderer::setPageState(const QString &json) {
    if (json == m_pageState)
        return;
    m_pageState = json;
    if (m_bridge && !json.isEmpty())
        Q_EMIT m_bridge->stateReceived(json);
}

QString WebPageRenderer::pageState() const {
    return m_pageState;
}

bool WebPageRenderer::eventFilter(QObject *watched, QEvent *event) {
    if (m_window && watched == m_window->contentItem()
        && (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease)) {
        if (event->type() == QEvent::KeyPress) {
            const auto *key = static_cast<QKeyEvent *>(event);
            Q_EMIT keyUnused(key->key(), key->modifiers().toInt(), key->text(), key->isAutoRepeat());
        }
        // Handled here: what happens with an unused key is decided by the layer (keyUnused).
        return true;
    }
    return QObject::eventFilter(watched, event);
}

QPointF WebPageRenderer::toPage(QPointF pos) const {
    // The window is laid out in device independent pixels (see initialize()).
    const QSize size = m_window ? m_window->size() : QSize();
    return QPointF(std::clamp(pos.x(), 0.0, 1.0) * size.width(), std::clamp(pos.y(), 0.0, 1.0) * size.height());
}

void WebPageRenderer::sendMouse(int kind, QPointF pos, int button, int buttons, int modifiers) {
    if (!m_initialized || !m_window)
        return;
    QEvent::Type type = QEvent::MouseMove;
    if (kind == 0)
        type = QEvent::MouseButtonPress;
    else if (kind == 1)
        type = QEvent::MouseButtonRelease;
    if (type == QEvent::MouseButtonPress && !m_inputFocus)
        setInputFocus(true);
    const QPointF local = toPage(pos);
    QMouseEvent event(type, local, local, local, type == QEvent::MouseMove ? Qt::NoButton : Qt::MouseButton(button),
                      Qt::MouseButtons(buttons), Qt::KeyboardModifiers(modifiers));
    event.setTimestamp(static_cast<quint64>(m_inputClock.elapsed()));
    QCoreApplication::sendEvent(m_window, &event);
    scheduleRender();
}

void WebPageRenderer::sendWheel(QPointF pos, QPoint angleDelta, QPoint pixelDelta, int buttons, int modifiers) {
    if (!m_initialized || !m_window)
        return;
    const QPointF local = toPage(pos);
    QWheelEvent event(local, local, pixelDelta, angleDelta, Qt::MouseButtons(buttons), Qt::KeyboardModifiers(modifiers),
                      Qt::NoScrollPhase, false);
    event.setTimestamp(static_cast<quint64>(m_inputClock.elapsed()));
    QCoreApplication::sendEvent(m_window, &event);
    scheduleRender();
}

void WebPageRenderer::sendKey(bool press, int key, int modifiers, const QString &text, bool autoRepeat) {
    if (!m_initialized || !m_window)
        return;
    if (!m_inputFocus)
        setInputFocus(true);
    QKeyEvent event(press ? QEvent::KeyPress : QEvent::KeyRelease, key, Qt::KeyboardModifiers(modifiers), text, autoRepeat);
    event.setTimestamp(static_cast<quint64>(m_inputClock.elapsed()));
    static ShortcutGuard guard;
    QCoreApplication::instance()->installEventFilter(&guard);
    QCoreApplication::sendEvent(m_window, &event);
    QCoreApplication::instance()->removeEventFilter(&guard);
    scheduleRender();
}

void WebPageRenderer::setInputFocus(bool focus) {
    if (!m_initialized || !m_window || !m_view || focus == m_inputFocus)
        return;
    m_inputFocus = focus;
    // The offscreen window never becomes the application's focus window, so it is told it got
    // (or lost) focus directly, as QQuickWidget does for its offscreen window. Keys then reach
    // the active focus item, the web view.
    QFocusEvent event(focus ? QEvent::FocusIn : QEvent::FocusOut, Qt::OtherFocusReason);
    QCoreApplication::sendEvent(m_window, &event);
    if (focus)
        m_view->forceActiveFocus(Qt::OtherFocusReason);
    scheduleRender();
}

void WebPageRenderer::setMaxFps(int fps) {
    m_maxFps = std::clamp(fps, 1, 240);
    if (m_timer)
        m_timer->setInterval(1000 / m_maxFps);
}

void WebPageRenderer::scheduleRender() {
    m_dirty = true;
}

void WebPageRenderer::updateLoadState() {
    if (!m_view)
        return;
    const bool loading = m_view->property("loading").toBool();
    const int progress = m_view->property("loadProgress").toInt();
    m_exchange->loadProgress = progress;
    // Before the load has started the view is neither loading nor done.
    m_sawLoading = m_sawLoading || loading;
    int state = 0;
    if (!loading && m_sawLoading)
        state = progress >= 100 ? 1 : -1;
    if (m_reloadTimer->isActive())
        state = -1;
    m_exchange->loadState = state;
    if (state != m_lastLoggedLoadState) {
        m_lastLoggedLoadState = state;
        const std::string url = m_view->property("url").toUrl().toString().toStdString();
        if (state == 1)
            sgct::Log::Info(std::format("WebLayer: loaded {}", url));
        else if (state == -1 && !m_pageGone)
            sgct::Log::Warning(std::format("WebLayer: failed to load {}", url));
    }
}

void WebPageRenderer::renderFrame() {
    if (!m_initialized)
        return;
    updateLoadState();

    if (WebFrameExchange::nowMs() - m_exchange->lastDemandMs.load() > kDemandTimeoutMs)
        return; // the layer is not shown
    if (!m_dirty || m_pageGone)
        return;
    m_dirty = false;

    if (!m_shared->context->makeCurrent(m_shared->surface.get()))
        return;

    m_renderControl->polishItems();
    m_renderControl->beginFrame();
    m_renderControl->sync();
    m_renderControl->render();
    m_renderControl->endFrame();

    QOpenGLExtraFunctions *f = m_shared->context->extraFunctions();

    int write = -1;
    void *release = nullptr;
    void *stale = nullptr;
    GLuint target = 0;
    {
        std::lock_guard<std::mutex> lock(m_exchange->mutex);
        for (int i = 0; i < WebFrameExchange::kBuffers; ++i) {
            if (i != m_exchange->ready && i != m_exchange->reading) {
                write = i;
                break;
            }
        }
        if (write >= 0) {
            release = m_exchange->releaseFence[write];
            m_exchange->releaseFence[write] = nullptr;
            stale = m_exchange->readyFence[write];
            m_exchange->readyFence[write] = nullptr;
            target = m_exchange->textures[write];
        }
    }
    if (write < 0) {
        m_shared->context->doneCurrent();
        return;
    }

    // The layer's last copy out of this buffer has to be done before it is overwritten.
    if (release) {
        f->glWaitSync(static_cast<GLsync>(release), 0, GL_TIMEOUT_IGNORED);
        f->glDeleteSync(static_cast<GLsync>(release));
    }
    if (stale)
        f->glDeleteSync(static_cast<GLsync>(stale));

    reinterpret_cast<CopyImageSubDataFn>(m_shared->copyImageSubData)(
        m_renderTexture, GL_TEXTURE_2D, 0, 0, 0, 0,
        target, GL_TEXTURE_2D, 0, 0, 0, 0,
        m_pixelSize.width(), m_pixelSize.height(), 1);

    GLsync fence = f->glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    // The flush makes the fence visible to the layer's context.
    f->glFlush();

    {
        std::lock_guard<std::mutex> lock(m_exchange->mutex);
        m_exchange->readyFence[write] = fence;
        m_exchange->ready = write;
        m_exchange->fresh = true;
        ++m_exchange->frameCounter;
    }
    m_shared->context->doneCurrent();
}

void WebPageRenderer::markWindowVisible() {
    if (!m_window)
        return;
    QWindowPrivate *d = QWindowPrivate::get(m_window);
    if (d->visible)
        return;
    d->visible = true;
    d->updateVisibility();
    Q_EMIT m_window->visibleChanged(true);
}

void WebPageRenderer::releaseGL() {
    m_initialized = false;
    if (m_timer)
        m_timer->stop();
    if (m_reloadTimer)
        m_reloadTimer->stop();

    // Same order as Qt's render control examples, with the context current for the scene graph.
    const bool current = m_shared && m_shared->surface->isValid() && m_shared->context->makeCurrent(m_shared->surface.get());

    if (m_window) {
        QWindowPrivate *d = QWindowPrivate::get(m_window);
        if (d->visible) {
            d->visible = false;
            d->updateVisibility();
        }
    }
    delete m_renderControl;
    m_renderControl = nullptr;
    delete m_view;
    m_view = nullptr;
    delete m_window;
    m_window = nullptr;

    if (current) {
        QOpenGLExtraFunctions *f = m_shared->context->extraFunctions();
        {
            std::lock_guard<std::mutex> lock(m_exchange->mutex);
            for (int i = 0; i < WebFrameExchange::kBuffers; ++i) {
                if (m_exchange->textures[i])
                    f->glDeleteTextures(1, &m_exchange->textures[i]);
                m_exchange->textures[i] = 0;
                if (m_exchange->readyFence[i])
                    f->glDeleteSync(static_cast<GLsync>(m_exchange->readyFence[i]));
                m_exchange->readyFence[i] = nullptr;
                if (m_exchange->releaseFence[i])
                    f->glDeleteSync(static_cast<GLsync>(m_exchange->releaseFence[i]));
                m_exchange->releaseFence[i] = nullptr;
            }
            m_exchange->ready = -1;
            m_exchange->fresh = false;
            m_exchange->rendererGone = true;
        }
        if (m_renderTexture)
            f->glDeleteTextures(1, &m_renderTexture);
        m_renderTexture = 0;
        m_shared->context->doneCurrent();
    } else {
        std::lock_guard<std::mutex> lock(m_exchange->mutex);
        m_exchange->rendererGone = true;
    }

    m_shared.reset();
}
