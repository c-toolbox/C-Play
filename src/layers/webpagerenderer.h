/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef WEBPAGERENDERER_H
#define WEBPAGERENDERER_H

#include <QObject>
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

    static bool isAvailable();
    // The native OpenGL context current on this thread (to share with), if any.
    static WebNativeGLContext currentNativeContext();

private:
    void scheduleRender();
    void renderFrame();
    void updateLoadState();
    void releaseGL();
    void markWindowVisible();

    std::shared_ptr<WebFrameExchange> m_exchange;
    QSize m_pixelSize;
    int m_maxFps = 60;

    QOpenGLContext *m_context = nullptr;
    // Wraps the native context m_context shares with (nodes); not owned natively.
    QOpenGLContext *m_adoptedShare = nullptr;
    bool m_audioMuted = false;
    QOffscreenSurface *m_surface = nullptr;
    QQuickRenderControl *m_renderControl = nullptr;
    QQuickWindow *m_window = nullptr;
    QQmlEngine *m_engine = nullptr;
    QQuickItem *m_view = nullptr;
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
