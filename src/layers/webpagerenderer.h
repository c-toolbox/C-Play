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
class QOffscreenSurface;
class QOpenGLContext;
class QQmlEngine;
class QQuickItem;
class QQuickRenderControl;
class QQuickWindow;
class QTimer;
class WebPageRenderer;

// What a page reaches as window.cplay (through Qt WebChannel). Only its invokables are callable
// from the page; they ask C-Play to step to the next/previous slide.
class WebPageBridge : public QObject {
    Q_OBJECT
public:
    explicit WebPageBridge(WebPageRenderer *renderer);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();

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
// WebFrameExchange. Lives on, and must only be used from, the GUI thread; it renders with its
// own OpenGL context that shares objects with Qt's global share context (master), or with the
// given native context (nodes, where the layers render with GLFW's context).
class WebPageRenderer : public QObject {
    Q_OBJECT
public:
    WebPageRenderer(std::shared_ptr<WebFrameExchange> exchange, QSize pixelSize, int maxFps, QObject *parent = nullptr);
    ~WebPageRenderer() override;

    // Creates the OpenGL context, the textures and the web view. False when anything failed.
    bool initialize(const QUrl &url, const WebNativeGLContext &shareWith = {});

    void setUrl(const QUrl &url);
    void reload();
    void setMaxFps(int fps);
    void setAudioMuted(bool muted);

    // Input for the page (interacting through the layer preview). Positions are normalized to
    // the page, 0..1 from its top left corner. kind: 0 press, 1 release, 2 move.
    void sendMouse(int kind, QPointF pos, int button, int buttons, int modifiers);
    void sendWheel(QPointF pos, QPoint angleDelta, QPoint pixelDelta, int buttons, int modifiers);
    void sendKey(bool press, int key, int modifiers, const QString &text, bool autoRepeat);
    // Gives the page keyboard focus (and a focused look), or takes it away.
    void setInputFocus(bool focus);

    static bool isAvailable();
    // The native OpenGL context current on this thread (to share with), if any.
    static WebNativeGLContext currentNativeContext();

Q_SIGNALS:
    // A key press the page did not use (no focused field or key handler took it), a few
    // milliseconds after sendKey(). Releases are not reported: they all come back.
    void keyUnused(int key, int modifiers, const QString &text, bool autoRepeat);
    // The page called window.cplay.next() (forward) or window.cplay.previous().
    void pageSlideStepRequested(bool forward);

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

    QOpenGLContext *m_context = nullptr;
    // Wraps the native context m_context shares with (nodes); not owned natively.
    QOpenGLContext *m_adoptedShare = nullptr;
    bool m_audioMuted = false;
    bool m_inputFocus = false;
    // Timestamps of the input events (Chromium counts double clicks with them).
    QElapsedTimer m_inputClock;
    QOffscreenSurface *m_surface = nullptr;
    QQuickRenderControl *m_renderControl = nullptr;
    QQuickWindow *m_window = nullptr;
    QQmlEngine *m_engine = nullptr;
    QQuickItem *m_view = nullptr;
    WebPageBridge *m_bridge = nullptr;
    QTimer *m_timer = nullptr;

    unsigned int m_renderTexture = 0;
    bool m_dirty = true;
    bool m_initialized = false;
    int m_lastLoggedLoadState = -2;
    bool m_sawLoading = false;
    // glCopyImageSubData (OpenGL 4.3), resolved from m_context.
    void *m_copyImageSubData = nullptr;
};

#endif // WEBPAGERENDERER_H
