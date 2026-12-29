/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef WEBPAGERENDERER_H
#define WEBPAGERENDERER_H

#include <QElapsedTimer>
#include <QObject>
#include <QPointF>
#include <QSize>
#include <QUrl>
#include <memory>

struct WebFrameExchange;
class QQuickItem;
class QQuickRenderControl;
class QQuickWindow;
class QTimer;
class WebPageRenderer;

// What the window.cplay script talks to (through Qt WebChannel). The page reaches its
// invokables and signals; window.cplay wraps them (see kBridgeScriptAfter).
class WebPageBridge : public QObject {
    Q_OBJECT
public:
    explicit WebPageBridge(WebPageRenderer *renderer);
    // Step C-Play to the next/previous slide.
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    // Shares the page's state (JSON) with every machine's copy of the page.
    Q_INVOKABLE void sync(const QString &json);
    // The newest shared state (JSON), empty when there is none.
    Q_INVOKABLE QString currentState() const;
    // Timing sync: the master's page reports its media, animation and scroll positions (JSON).
    Q_INVOKABLE void reportTiming(const QString &json);
    // Timing sync: the pages' time 0 in master time (ms), 0 while it is not known.
    Q_INVOKABLE double currentPageStart() const;

Q_SIGNALS:
    // The master's presentation time in milliseconds at the moment of sending, and the master's
    // wall clock minus it.
    void clock(double masterMs, double wallOffsetMs);
    // A new shared state (JSON).
    void stateReceived(const QString &json);
    // Timing sync: a new page start moment, and the master page's newest timing report.
    void pageStart(double masterMs);
    void timingReport(const QString &json);

private:
    WebPageRenderer *m_renderer;
};

// A native OpenGL context of another library (the GLFW/SGCT context of a node), which the web
// renderer's context is made to share objects with. All null when there is none.
struct WebNativeGLContext {
    void *context = nullptr;
    void *window = nullptr;  // HWND of the context's window (WGL)
    void *display = nullptr; // EGLDisplay (EGL)
    int api = 0;             // 0 none, 1 WGL, 2 GLX, 3 EGL
    bool valid() const { return context != nullptr; }
};

// Renders a web page offscreen with Qt WebEngine (a WebEngineView in a QQuickWindow driven by a
// QQuickRenderControl) into OpenGL textures that are handed to a WebLayer through a
// WebFrameExchange. Lives on, and must only be used from, the GUI thread; all pages render with
// one OpenGL context that shares objects with Qt's global share context (master), or with the
// given native context (nodes, where the layers render with GLFW's context).
class WebPageRenderer : public QObject {
    Q_OBJECT
public:
    WebPageRenderer(std::shared_ptr<WebFrameExchange> exchange, QSize pixelSize, int maxFps, QObject *parent = nullptr);
    ~WebPageRenderer() override;

    // Creates the textures and the web view. False when anything failed.
    bool initialize(const QUrl &url, const WebNativeGLContext &shareWith = {});

    void setUrl(const QUrl &url);
    void reload();
    void setMaxFps(int fps);
    void setAudioMuted(bool muted);
    // Whether the page runs on the master (window.cplay.isMaster). Before initialize().
    void setIsMaster(bool master);

    // The shared clock and state of window.cplay (see WebLayer).
    void sendClock(double masterMs, double wallOffsetMs);
    void setPageState(const QString &json);
    QString pageState() const;

    // Timing sync for pages that do not use window.cplay (see WebLayer::syncPageTiming()): the
    // page's clock follows the shared clock from the page start moment, and so on. Changing it
    // reloads the page.
    void setTimingSync(bool sync);
    void setPageStart(double masterMs);
    double pageStart() const;
    void setTimingReport(const QString &json);
    // Shared states are at most this long (JSON characters).
    static constexpr int kMaxPageStateLength = 65536;

    // Input for the page (interacting through the layer preview). Positions are normalized to
    // the page, 0..1 from its top left corner. kind: 0 press, 1 release, 2 move.
    void sendMouse(int kind, QPointF pos, int button, int buttons, int modifiers);
    void sendWheel(QPointF pos, QPoint angleDelta, QPoint pixelDelta, int buttons, int modifiers);
    void sendKey(bool press, int key, int modifiers, const QString &text, bool autoRepeat);
    // Gives the page keyboard focus (and a focused look), or takes it away.
    void setInputFocus(bool focus);

    // The page's console messages (and uncaught errors), into C-Play's log (from the view).
    Q_INVOKABLE void logConsoleMessage(int level, const QString &message, int line, const QString &source);
    // The browser process of the page ended (from the view), so the page is gone. It is loaded
    // again after a moment, and the last picture stays until then.
    Q_INVOKABLE void pageProcessEnded(int status, int exitCode);
    // The page has loaded or failed to load (from the view).
    Q_INVOKABLE void pageLoadEnded();

    // Starts the browser and what all pages share, which takes about half a second, so that
    // the first page does not hold up the thread. Runs the application's events meanwhile.
    static void prepare(const WebNativeGLContext &shareWith);
    // At the end of the program, while the GUI application still exists.
    static void releaseShared();

    static bool isAvailable();
    // The native OpenGL context current on this thread (to share with), if any.
    static WebNativeGLContext currentNativeContext();

Q_SIGNALS:
    // A key press the page did not use (no focused field or key handler took it), a few
    // milliseconds after sendKey(). Releases are not reported: they all come back.
    void keyUnused(int key, int modifiers, const QString &text, bool autoRepeat);
    // The page called window.cplay.next() (forward) or window.cplay.previous().
    void pageSlideStepRequested(bool forward);
    // The page called window.cplay.sync(state): the state as JSON.
    void pageStateShared(const QString &json);
    // Timing sync, master: the page's media, animation and scroll positions (JSON).
    void pageTimingReported(const QString &json);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void scheduleRender();
    void renderFrame();
    void updateLoadState();
    void releaseGL();
    void markWindowVisible();
    QPointF toPage(QPointF pos) const;

    std::shared_ptr<WebFrameExchange> m_exchange;
    QSize m_pixelSize;
    int m_maxFps = 60;

    // The OpenGL context, the QML engine and more: one for all pages.
    struct Shared;
    static std::shared_ptr<Shared> shared(const WebNativeGLContext &shareWith);
    static std::shared_ptr<Shared> s_shared;
    std::shared_ptr<Shared> m_shared;
    bool m_audioMuted = false;
    bool m_inputFocus = false;
    // Timestamps of the input events (Chromium counts double clicks with them).
    QElapsedTimer m_inputClock;
    QQuickRenderControl *m_renderControl = nullptr;
    QQuickWindow *m_window = nullptr;
    QQuickItem *m_view = nullptr;
    WebPageBridge *m_bridge = nullptr;
    bool m_isMaster = true;
    QString m_pageState;
    bool m_timingSync = false;
    double m_pageStart = 0;
    QTimer *m_timer = nullptr;
    QTimer *m_reloadTimer = nullptr; // runs from the end of the page's process until the reload
    int m_reloadDelayMs = 0;
    QElapsedTimer m_sinceProcessEnd;
    bool m_pageGone = false; // until the page has loaded again

    unsigned int m_renderTexture = 0;
    bool m_dirty = true;
    bool m_initialized = false;
    int m_lastLoggedLoadState = -2;
    bool m_sawLoading = false;
};

#endif // WEBPAGERENDERER_H
