/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "application.h"
#include "buildinfo.h"
#include "cplayfiledialog.h"
#include "utils/multivideocomposer.h"
#include "configmodel.h"
#include "haction.h"
#include "layerqtitem.h"
#include "layers/baselayer.h"
#include "audio/jackaudioinput.h"
#include "layersrendererqtitem.h"
#include "mpvobject.h"
#include "utils/seekpreviewimageprovider.h"
#include "ndi/ndisendermodel.h"
#include "playercontroller.h"
#include "screensmodel.h"
#include "slidesmodel.h"
#include "slidesqtitem.h"
#include "telemetry/nodetelemetry.h"
#include "telemetry/nodeloaderverifier.h"
#include "telemetry/nodeshutdowncoordinator.h"
#include <capture/nodecaptureinventory.h>
#include "utils/autosave.h"
#include "utils/pathutils.h"
#include "utils/textencoding.h"
#include "utils/ytdlpresolver.h"

#ifdef JACK_SUPPORT
#include <jack/jack.h>
#endif
#include <QLayout>
#include <QScreen>
#include <algorithm>
#ifdef VULKAN_ENGINE_SUPPORT
#include <vkengine/vkengineloader.h>
#endif
#ifdef MDK_SUPPORT
#include <mdk/global.h>
#endif
#ifdef NDI_SUPPORT
#include <ndi/ndimodel.h>
#endif
#ifdef SPOUT_SUPPORT
#include <layers/spoutmodel.h>
#endif
#ifdef OMT_SUPPORT
#include <omt/omtmodel.h>
#endif
#ifdef PDF_SUPPORT
#include <cpp/poppler-version.h>
#endif
#ifdef SAIL_SUPPORT
#include <sail-common/config.h>
#endif
#ifdef SGCT_HAS_OPENXR
#include <openxr/openxr.h>
#endif
#include <layers/streammodel.h>
#include "httpclientmodel.h"
#ifdef CLUX_SUPPORT
#include <clux/cluxclient.h>
#endif
#include "wwsclientmodel.h"

#include "audiosettings.h"
#include "gridsettings.h"
#include "imagesettings.h"
#include "loggingsettings.h"
#include "locationsettings.h"
#include "mousesettings.h"
#include "playbacksettings.h"
#include "playlistsettings.h"
#include "presentationsettings.h"
#include "streamsettings.h"
#include "tcpcontrolsettings.h"
#include "tcp/tcpcontrolclient.h"
#include <QStandardPaths>
#include "subtitlesettings.h"
#include "userinterfacesettings.h"

#include "layersrendererqtitem.h"
#include "worker.h"
#include <sgct/sgct.h>
#include <sgct/version.h>
#include <sgct/networkmanager.h>
#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

#include <QApplication>
#include <QCoreApplication>
#include <QStandardPaths>
#include <QDir>
#include <QFontDatabase>
#include <QMap>
#include <QList>
#include <QString>
#include <QStringList>
#include <QPair>
#include <QDateTime>
#include <QFileInfo>
#include <QLocale>
#include <QGuiApplication>
#include <QClipboard>
#ifdef WEBRTC_SUPPORT
#include "webrtc/webrtchub.h"
#endif
#ifdef MOVIE_PREVIEW_SUPPORT
#include "webrtc/moviepreviewstreamer.h"
#endif
#include <QMimeDatabase>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#ifdef WEBVIEW_SUPPORT
#include <QtWebView/QtWebView>
#endif
#ifdef WEB_LAYER
#include <QtWebEngineQuick/qtwebenginequickglobal.h>
#endif
#include <QQuickView>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QStyle>
#include <QStyleFactory>
#include <QThread>
#include <QTreeWidget>
#include <QtGlobal>

#include <QTimer>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include <KActionCollection>
#include <KAboutApplicationDialog>
#include <KAboutData>
#include <KColorSchemeManager>
#include <KConfig>
#include <KConfigGroup>
#include <KFileMetaData/Properties>
#include <KI18n/KLocalizedString>
#include <KKeySequenceWidget>
#include <KShortcutsDialog>

bool ApplicationEventFilter::eventFilter(QObject* obj, QEvent* event)
{
    if (event->type() == QEvent::MouseMove
        || event->type() == QEvent::KeyPress
        || event->type() == QEvent::KeyRelease
        || event->type() == QEvent::FocusIn) {
        if (UserInterfaceSettings::idleModeOn()) {
            Q_EMIT applicationInteraction();
        }
    }
    return QObject::eventFilter(obj, event);
}

static QApplication *createApplication(int &argc, char **argv, const QString &applicationName) {
    Q_INIT_RESOURCE(images);

    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication::setOrganizationName(QStringLiteral("C-Play"));
    QApplication::setApplicationName(applicationName);
    QApplication::setOrganizationDomain(QStringLiteral("github.com/c-toolbox/C-Play"));
    QApplication::setApplicationDisplayName(QStringLiteral("C-Play"));
    QApplication::setApplicationVersion(Application::version());
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);

    QSurfaceFormat format;
    format.setVersion(4, 6);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);

    QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    QQuickStyle::setFallbackStyle(QStringLiteral("Fusion"));

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#else
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
#endif

#ifdef WEB_LAYER
    // The Web layer renders pages offscreen with Qt WebEngine; has to be set up before the application.
    QtWebEngineQuick::initialize();
#endif
#ifdef WEBVIEW_SUPPORT
    // The presenter view window (PresenterWebView.qml); has to be set up before the application.
    QtWebView::initialize();
#endif

    QApplication *app = new QApplication(argc, argv);
    app->setWindowIcon(QIcon(QStringLiteral(":/C_play_transparent.png")));
    return app;
}

Application::Application(int &argc, char **argv, const QString &applicationName)
    : m_app(createApplication(argc, argv, applicationName)), 
    m_appEventFilter{ std::make_unique<ApplicationEventFilter>() },
    m_fontDatabase(new QFontDatabase()),
    m_screensModel(new ScreensModel(this)),
    m_slidesModel(new SlidesModel(this)), 
    m_collection(new KActionCollection(this))
{
    // Publish the singleton as early as possible: queued events (e.g. mpv track
    // updates delivered while windows are created during construction) may call
    // Application::instance() before create() has finished assigning _instance,
    // which would throw std::logic_error and abort the process.
    _instance = this;

    // Node telemetry: construct its QObject singleton here - on the main thread and only now
    // that QApplication (m_app) exists. It must not be created earlier in main(): SGCT's
    // network threads are already running by then, and a QObject constructed before the GUI
    // app is up (or from a non-main thread winning the construction race) corrupts Qt's
    // main-thread bookkeeping and crashes at launch. From this point on the dataTransfer
    // callbacks may touch the manager: instance() flips NodeTelemetryManager::isReady().
    NodeTelemetryManager::instance();

    // Same main-thread-only construction rule for the loader verifier (always-on load-failure
    // reporting over the same DataTransfer channel; no enable command to re-broadcast, so a
    // late construction only delays first reports until the next failure change/reconnect).
    NodeLoaderVerifier::instance();
    // Same rule for the cluster shutdown coordinator (node closed reports, quit command).
    NodeShutdownCoordinator::instance();
    connect(&NodeCaptureInventory::instance(), &NodeCaptureInventory::nodesChanged, this, &Application::captureNodesChanged);

    m_config = KSharedConfig::openConfig(QStringLiteral("C-Play/cplay.conf"));
    m_shortcuts = new KConfigGroup(m_config, QStringLiteral("Shortcuts"));
    m_schemes = KColorSchemeManager::instance();
    m_systemDefaultStyle = m_app->style()->objectName();
    m_streamsModel = new StreamModel(this);
    m_mpvOptionsModel = new MpvOptionsModel(this);
    m_httpClientModel = new HttpClientModel(this);
    m_tcpControlManager = new TcpControlManager(this,
        QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
            + QStringLiteral("/C-Play/tcp-control.json"));
    m_ytdlpMetadataModel = new YtdlpMetadataModel(this);
#ifdef CLUX_SUPPORT
    m_cluxClient = new CLuxClient(this);
    m_cluxClient->loadServerConfig(); // load the single C-Lux server from data/clux-server.json
    m_cluxClient->loadStateCache();   // restore the cached state so preview mode works offline

    // The startup behaviour is a UserInterfaceSettings choice (Window & UI page), all off by
    // default; the server URL and cached state themselves stay in the JSON files. The 3D view
    // overlay is initialised from the setting here; the C-Lux Editor's toggle stays runtime-only.
    m_cluxPreviewVisible = UserInterfaceSettings::cluxShowIn3DViewAtStartup();
    if (UserInterfaceSettings::cluxConnectAtStartup()) {
        if (UserInterfaceSettings::cluxGoLiveAtStartup()) {
            // Going live drives the physical lights and requires a connection (the client
            // refuses it while disconnected), so it is deferred to the first successful
            // connect: a one-shot handler enters live mode and removes itself again.
            auto liveOnConnect = std::make_shared<QMetaObject::Connection>();
            *liveOnConnect = connect(m_cluxClient, &CLuxClient::connectionStateChanged, this,
                                     [this, liveOnConnect]() {
                                         if (m_cluxClient->connected()) {
                                             m_cluxClient->setLiveMode(true);
                                             QObject::disconnect(*liveOnConnect);
                                         }
                                     });
        }
        m_cluxClient->connectToServer();
    }
#endif
    m_wwsClientModel = new WwsClientModel(this);
    // Also pushes the speaker setup from the audio settings to the PortAudio layer mixers.
    m_audioMappingModel = new AudioMappingModel(this);
#ifdef MEDIA_MTX_SUPPORT
    m_mediaMtxServersModel = new MediaMtxServersModel(this);
    m_mediaMtxModel = new MediaMtxModel(this);
    m_mediaMtxModel->setServersModel(m_mediaMtxServersModel);
#endif
#ifdef WEBRTC_SUPPORT
    m_vdoNinjaRoomsModel = new VdoNinjaRoomsModel(this);
    m_vdoNinjaSlotsModel = new VdoNinjaSlotsModel(this);
    m_vdoNinjaSlotsModel->setRoomsModel(m_vdoNinjaRoomsModel);
#endif
#ifdef NDI_SUPPORT
    m_ndiSendersModel = new NDISendersModel(this);
    m_portAudioModel = new PortAudioModel(this);
#endif
#ifdef SPOUT_SUPPORT
    m_spoutSendersModel = new SpoutSendersModel(this);
#endif
#ifdef DIRECTSHOW_SUPPORT
    m_directShowModel = new DirectShowModel(this);
    m_directShowPresetsModel = new DirectShowPresetsModel(this);
#endif
#ifdef OMT_SUPPORT
    m_omtSendersModel = new OMTSendersModel(this);
#endif
#ifdef CAPTURE_SUPPORT
    m_captureModel = new CaptureModel(this);
    m_capturePresetsModel = new CapturePresetsModel(this);
#endif

    if (UserInterfaceSettings::useBreezeIconTheme()) {
        QIcon::setThemeName(QStringLiteral("breeze"));
    }

    if (UserInterfaceSettings::guiStyle() != QStringLiteral("System")) {
        QApplication::setStyle(UserInterfaceSettings::guiStyle());
    }

    if (UserInterfaceSettings::floatingWindowShownInScreen()) {
        QList<QScreen*> screens = QGuiApplication::screens();
        bool geometrySet = false;
        for (auto screen : screens) {
            if (screen != QGuiApplication::primaryScreen()) {
                if (screen->name() == UserInterfaceSettings::floatingWindowScreenName()
                    || UserInterfaceSettings::floatingWindowScreenName().isEmpty()) {
                    QRect geometry = screen->geometry();
                    UserInterfaceSettings::setFloatingWindowWidth(geometry.width());
                    UserInterfaceSettings::setFloatingWindowHeight(geometry.height());
                    UserInterfaceSettings::setFloatingWindowPosX(geometry.x());
                    UserInterfaceSettings::setFloatingWindowPosY(geometry.y());
                    geometrySet = true;
                    break;
                }
            }
        }
        if (!geometrySet) {
            UserInterfaceSettings::setFloatingWindowShownInScreen(false);
        }
    }

    // Qt sets the locale in the QGuiApplication constructor, but libmpv
    // requires the LC_NUMERIC category to be set to "C", so change it back.
    // std::setlocale(LC_NUMERIC, "C");
    std::locale::global(std::locale("C"));

    setupWorkerThread();
    setupAboutData();
    registerQmlTypes();
    setupQmlSettingsTypes();

    updateFonts();

    m_engine = new QQmlApplicationEngine(m_app);
    QObject::connect(m_engine, &QQmlApplicationEngine::quit, this, &Application::quitApp);
    QQmlEngine::setObjectOwnership(m_app, QQmlEngine::CppOwnership);
    // Pictures for the seek preview of the progress bar (image://seekpreview/...).
    m_engine->addImageProvider(QStringLiteral("seekpreview"), new SeekPreviewImageProvider);

    m_app->installEventFilter(m_appEventFilter.get());
    QObject::connect(m_appEventFilter.get(), &ApplicationEventFilter::applicationInteraction, this, &Application::applicationInteraction);

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    setupQmlContextProperties();

    m_engine->loadFromModule("org.ctoolbox.cplay", "Main");
#else
    const QUrl url(QStringLiteral("qrc:/qt5/main.qml"));
    auto onObjectCreated = [url](QObject *obj, const QUrl &objUrl) {
        if (!obj && url == objUrl) {
            QCoreApplication::exit(-1);
        }
    };
    QObject::connect(m_engine, &QQmlApplicationEngine::objectCreated,
                     m_app, onObjectCreated, Qt::QueuedConnection);
    m_engine->addImportPath(QStringLiteral("qrc:/qt5"));

    setupQmlContextProperties();

    m_engine->load(url);
#endif

    QString cPlayFileLoc = LocationSettings::cPlayFileLocation();
    if (!cPlayFileLoc.isEmpty()) {
        LocationSettings::self()->setFileDialogLastLocation(cPlayFileLoc);
    }
}

Application *Application::_instance = nullptr;

void Application::create(int &argc, char **argv, const QString &applicationName) {
    _instance = new Application(argc, argv, applicationName);
}

Application &Application::instance() {
    if (_instance == nullptr) {
        throw std::logic_error("Using the instance before it was created or set");
    }
    return *_instance;
}

bool Application::isCreated() {
    return _instance != nullptr;
}

ScopedSharedGLContext::ScopedSharedGLContext() {
    // Nodes never create the Application, and their GUI thread renders with GLFW.
    if (QOpenGLContext::currentContext() || !Application::isCreated())
        return;
    auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    QOpenGLContext *share = QOpenGLContext::globalShareContext();
    if (!app || !share || QThread::currentThread() != app->thread())
        return;
    Application &application = Application::instance();
    if (!application.m_sharedGLContext) {
        auto *context = new QOpenGLContext();
        context->setShareContext(share);
        context->setFormat(share->format());
        auto *surface = new QOffscreenSurface();
        surface->setFormat(share->format());
        surface->create();
        if (!context->create() || !surface->isValid()) {
            delete context;
            delete surface;
            return;
        }
        application.m_sharedGLContext = context;
        application.m_sharedGLSurface = surface;
    }
    m_current = application.m_sharedGLContext->makeCurrent(application.m_sharedGLSurface);
}

ScopedSharedGLContext::~ScopedSharedGLContext() {
    if (m_current && Application::isCreated() && Application::instance().m_sharedGLContext)
        Application::instance().m_sharedGLContext->doneCurrent();
}

Application::~Application() {
    shutdownLayers();
    shutdownWorkerThread();
#ifdef WEBRTC_SUPPORT
    WebRtcHub::instance().shutdown();
#endif
#ifdef MOVIE_PREVIEW_SUPPORT
    if (MoviePreviewStreamer::instance())
        MoviePreviewStreamer::instance()->shutdown();
#endif
    delete m_engine;
    m_engine = nullptr;
    // After the QML objects (layers, mpv) that may have used it, before the application.
    delete m_sharedGLContext;
    m_sharedGLContext = nullptr;
    delete m_sharedGLSurface;
    m_sharedGLSurface = nullptr;
    _instance = nullptr;
    delete m_aboutData;
    m_aboutData = nullptr;
    delete m_shortcuts;
    m_shortcuts = nullptr;
    delete m_fontDatabase;
    m_fontDatabase = nullptr;
    delete m_app;
    m_app = nullptr;
}

int Application::run() {
    QEventLoop loop;
    connect(&renderThread, &QThread::finished, &loop, &QEventLoop::quit);
    // Engine::create left SGCT's shared context current on this (GUI) thread. Release it so the
    // render thread can bind it: GLX (Linux) refuses a context that is current on another thread.
    glfwMakeContextCurrent(nullptr);
    renderThread.render();
    int returnCode = m_app->exec();
    sgct::Log::Info("Qt Application exited");
    // Stop telemetry before SGCT's NetworkManager is destroyed on the render thread;
    // its sweep timer would otherwise keep calling NetworkManager::instance() (null).
    if (NodeTelemetryManager::isReady())
        NodeTelemetryManager::instance().shutdown();
    if (NodeShutdownCoordinator::isReady())
        NodeShutdownCoordinator::instance().shutdown();
    shutdownLayers();
    shutdownWorkerThread();
    renderThread.terminate();

    // SGCT's engine teardown (on the render thread) joins its network threads. A sync
    // server thread can stay blocked in accept() forever, so never wait unbounded here.
    constexpr int RenderThreadShutdownTimeoutMs = 5000;
    QTimer::singleShot(RenderThreadShutdownTimeoutMs, &loop, &QEventLoop::quit);
    if (!renderThread.isFinished())
        loop.exec();
    const bool renderThreadFinished = renderThread.isFinished();

    // Release the last NDI library user (the NDI sender) while the process is still
    // fully alive. Otherwise the NDI runtime is only torn down during process exit
    // (DLL detach), where its worker threads deadlock and the master never closes.
    // The model itself stays alive, QML bindings still reference it until the engine is deleted.
    if (NdiSenderModel::instance())
        NdiSenderModel::instance()->releaseSender();
#ifdef NDI_SUPPORT
    NDISendersModel::shutdownNdi();
#endif

    if (!renderThreadFinished) {
        sgct::Log::Warning("Render thread did not finish shutdown in time (SGCT network "
                           "teardown blocked); forcing process exit");
        std::fflush(nullptr);
#ifdef _WIN32
        // ExitProcess/_Exit still run DLL detach, where the NDI runtime deadlocks.
        // TerminateProcess skips DLL notifications entirely.
        ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(returnCode));
#endif
        std::_Exit(returnCode);
    }

    return returnCode;
}

void Application::shutdownLayers() {
    LayersRendererQtItem::beginShutdown();

    std::lock_guard<std::mutex> layerAccessLock(LayersRendererQtItem::layerAccessMutex());

    if (m_slidesModel)
        m_slidesModel->clearAllForShutdown();
}

void Application::shutdownWorkerThread() {
    if (!m_workerThread)
        return;

    if (m_workerThread->isRunning()) {
        m_workerThread->quit();
        m_workerThread->wait();
    }

    if (m_worker) {
        Worker::destroy();
        m_worker = nullptr;
    }

    delete m_workerThread;
    m_workerThread = nullptr;
}

void Application::setupWorkerThread() {
    m_worker = Worker::instance();
    m_workerThread = new QThread();
    m_worker->moveToThread(m_workerThread);
    m_workerThread->start();
}

void Application::setupAboutData() {
    // Builds from a beta branch also name the build date, branch and commit, so testers can
    // tell which build they are running.
    QString aboutVersion = Application::version();
    const QString gitBranch = QString::fromUtf8(BuildInfo::gitBranch());
    if (gitBranch.contains(QStringLiteral("beta"), Qt::CaseInsensitive)) {
        aboutVersion += QStringLiteral(" (built %1, %2 @ %3)")
                            .arg(QString::fromUtf8(BuildInfo::buildDate()), gitBranch,
                                 QString::fromUtf8(BuildInfo::gitSha()));
    }
    m_aboutData = new KAboutData(QStringLiteral("C-Play"),
                             QStringLiteral("C-Play"),
                             aboutVersion);
    m_aboutData->setShortDescription(QStringLiteral("A media player for immersive content and cluster environments."));
    m_aboutData->setLicense(KAboutLicense::GPL_V3);
    m_aboutData->setCopyrightStatement(QString::fromUtf8("(c) Erik Sundén 2021-2026"));

    m_aboutData->setHomepage(QStringLiteral("https://c-toolbox.github.io/C-Play/"));
    m_aboutData->setBugAddress(QStringLiteral("https://github.com/c-toolbox/C-Play/issues").toUtf8());
    m_aboutData->setDesktopFileName(QStringLiteral("org.ctoolbox.cplay"));

    m_aboutData->addAuthor(QString::fromUtf8("Contact/owner: Erik Sundén"),
                          QStringLiteral("Creator of C-Play"),
                          QStringLiteral("eriksunden85@gmail.com"));

    KAboutData::setApplicationData(*m_aboutData);
}

void Application::registerQmlTypes() {
    qmlRegisterType<MpvObject>("org.ctoolbox.cplay", 1, 0, "MpvObject");
    qmlRegisterType<MpvView>("org.ctoolbox.cplay", 1, 0, "MpvView");
    qmlRegisterType<PreparedVideoView>("org.ctoolbox.cplay", 1, 0, "PreparedVideoView");
    qmlRegisterType<LayerQtItem>("org.ctoolbox.cplay", 1, 0, "LayerQtItem");
    qmlRegisterType<LayersRendererQtItem>("org.ctoolbox.cplay", 1, 0, "LayersRendererQtItem");
    qmlRegisterType<LayersMirrorQtItem>("org.ctoolbox.cplay", 1, 0, "LayersMirrorQtItem");
    qmlRegisterType<SlidesQtItem>("org.ctoolbox.cplay", 1, 0, "SlidesQtItem");
    qmlRegisterType<CPlayFileDialog>("org.ctoolbox.cplay", 1, 0, "CPlayFileDialog");
    qmlRegisterType<MultiVideoComposer>("org.ctoolbox.cplay", 1, 0, "MultiVideoComposerBackend");
    qRegisterMetaType<QAction *>();
    qRegisterMetaType<KFileMetaData::PropertyMultiMap>("KFileMetaData::PropertyMultiMap");
}

void Application::setupQmlSettingsTypes() {
    qmlRegisterUncreatableType<TcpControlServer>("org.ctoolbox.cplay", 1, 0, "TcpControlServer",
                                               QStringLiteral("Owned by TcpControlManager"));
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "TcpControlSettings", TcpControlSettings::self());
    qmlRegisterUncreatableType<TcpControlClient>("org.ctoolbox.cplay", 1, 0, "TcpControlClient",
                                               QStringLiteral("Owned by PlayerController"));
    qmlRegisterUncreatableType<TcpControlManager>("org.ctoolbox.cplay", 1, 0, "TcpControlManager",
                                                QStringLiteral("Owned by Application"));
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "AudioSettings", AudioSettings::self());
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "GridSettings", GridSettings::self());
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "ImageSettings", ImageSettings::self());
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "LoggingSettings", LoggingSettings::self());
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "NodeShutdown", &NodeShutdownCoordinator::instance());
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "PresentationSettings", PresentationSettings::self());
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "StreamSettings", StreamSettings::self());
    BaseLayer::applyNodeStreamSettings();
    QObject::connect(StreamSettings::self(), &KCoreConfigSkeleton::configChanged, this, [this] {
        const bool preferNdiBefore = BaseLayer::nodeStreamPreferNdi();
        BaseLayer::applyNodeStreamSettings();
        // Layers without a per-layer override follow the global NDI preference, so they
        // may have to swap between a NodeStreamLayer and an NdiLayer on the nodes.
        if (BaseLayer::nodeStreamPreferNdi() != preferNdiBefore && m_slidesModel) {
            m_slidesModel->markAllLayersNeedSync();
        }
    });
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "LocationSettings", LocationSettings::self());
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "MouseSettings", MouseSettings::self());
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "PlaybackSettings", PlaybackSettings::self());
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "PlaylistSettings", PlaylistSettings::self());
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "SubtitleSettings", SubtitleSettings::self());
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "UserInterfaceSettings", UserInterfaceSettings::self());

    // Runtime knowledge of the cluster configuration the process was started with
    // (nodes, windows, fullscreen state, command line options). The instance is a
    // process-wide cache created in main() before the QML engine exists, so it is
    // registered as a singleton instance rather than via QML_SINGLETON.
    qmlRegisterSingletonInstance("org.ctoolbox.cplay", 1, 0, "ConfigModel", &ConfigModel::instance());
}

void Application::setupQmlContextProperties() {
    m_engine->rootContext()->setContextProperty(QStringLiteral("app"), this);
    qmlRegisterUncreatableType<Application>("Application", 1, 0, "Application",
                                            QStringLiteral("Application should not be created in QML"));

    auto *playerController = new PlayerController(this);
    m_engine->rootContext()->setContextProperty(QStringLiteral("playerController"), playerController);

    auto *ndiSenderModel = new NdiSenderModel(this);
    m_engine->rootContext()->setContextProperty(QStringLiteral("ndiSender"), ndiSenderModel);

    // The nodes address the master sender by its full NDI name, known once the sender runs.
    connect(ndiSenderModel, &NdiSenderModel::ndiNameChanged, playerController, [playerController, ndiSenderModel]() {
        playerController->setMasterNdiName(ndiSenderModel->ndiName());
    });

#ifdef PDF_SUPPORT
    m_engine->rootContext()->setContextProperty(QStringLiteral("PDF_SUPPORT"), QVariant(true));
#else
    m_engine->rootContext()->setContextProperty(QStringLiteral("PDF_SUPPORT"), QVariant(false));
#endif

#ifdef NDI_SUPPORT
    m_engine->rootContext()->setContextProperty(QStringLiteral("NDI_SUPPORT"), QVariant(true));
#else
    m_engine->rootContext()->setContextProperty(QStringLiteral("NDI_SUPPORT"), QVariant(false));
#endif

#ifdef SPOUT_SUPPORT
    m_engine->rootContext()->setContextProperty(QStringLiteral("SPOUT_SUPPORT"), QVariant(true));
#else
    m_engine->rootContext()->setContextProperty(QStringLiteral("SPOUT_SUPPORT"), QVariant(false));
#endif

#ifdef OMT_SUPPORT
    m_engine->rootContext()->setContextProperty(QStringLiteral("OMT_SUPPORT"), QVariant(true));
#else
    m_engine->rootContext()->setContextProperty(QStringLiteral("OMT_SUPPORT"), QVariant(false));
#endif

#ifdef CAPTURE_SUPPORT
    m_engine->rootContext()->setContextProperty(QStringLiteral("CAPTURE_SUPPORT"), QVariant(true));
#else
    m_engine->rootContext()->setContextProperty(QStringLiteral("CAPTURE_SUPPORT"), QVariant(false));
#endif

// mpv layers (ao=jack) into the PortAudio audio mapping, see audio/jackaudioinput.h
#ifdef CPLAY_JACK_AUDIO_INPUT
    m_engine->rootContext()->setContextProperty(QStringLiteral("JACK_AUDIO_MAPPING_SUPPORT"), QVariant(true));
#else
    m_engine->rootContext()->setContextProperty(QStringLiteral("JACK_AUDIO_MAPPING_SUPPORT"), QVariant(false));
#endif

#ifdef JACK_SUPPORT
    m_engine->rootContext()->setContextProperty(QStringLiteral("JACK_SUPPORT"), QVariant(true));
#else
    m_engine->rootContext()->setContextProperty(QStringLiteral("JACK_SUPPORT"), QVariant(false));
#endif

#ifdef CLUX_SUPPORT
    m_engine->rootContext()->setContextProperty(QStringLiteral("CLUX_SUPPORT"), QVariant(true));
#else
    m_engine->rootContext()->setContextProperty(QStringLiteral("CLUX_SUPPORT"), QVariant(false));
#endif

#ifdef NODE_STREAM_SUPPORT
    m_engine->rootContext()->setContextProperty(QStringLiteral("NODE_STREAM_SUPPORT"), QVariant(true));
#else
    m_engine->rootContext()->setContextProperty(QStringLiteral("NODE_STREAM_SUPPORT"), QVariant(false));
#endif

#ifdef WEB_VIEWS_SUPPORT
    m_engine->rootContext()->setContextProperty(QStringLiteral("WEB_VIEWS_SUPPORT"), QVariant(true));
#else
    m_engine->rootContext()->setContextProperty(QStringLiteral("WEB_VIEWS_SUPPORT"), QVariant(false));
#endif

#ifdef WEBVIEW_SUPPORT
    m_engine->rootContext()->setContextProperty(QStringLiteral("WEBVIEW_SUPPORT"), QVariant(true));
#else
    m_engine->rootContext()->setContextProperty(QStringLiteral("WEBVIEW_SUPPORT"), QVariant(false));
#endif
}

QUrl Application::configFilePath() {
    auto configPath = QStandardPaths::writableLocation(m_config->locationType());
    auto configFilePath = configPath.append(QStringLiteral("/")).append(m_config->name());
    QUrl url(configFilePath);
    url.setScheme(QStringLiteral("file"));
    return url;
}

QUrl Application::configFolderPath() {
    auto configPath = QStandardPaths::writableLocation(m_config->locationType());
    auto configFilePath = configPath.append(QStringLiteral("/")).append(m_config->name());
    QFileInfo fileInfo(configFilePath);
    QUrl url(fileInfo.absolutePath());
    url.setScheme(QStringLiteral("file"));
    return url;
}

QString Application::version() {
    return QStringLiteral(CPLAY_VERSION);
}

void Application::sendQuitToNodes() {
    if (sgct::Engine::instance().isMaster()) {
        SyncHelper::instance().variables.terminateNodes = true;
        // Never block the GUI thread for good if a connection does not drop.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (sgct::NetworkManager::instance().activeConnectionsCount() > 0 &&
               std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

bool Application::beginNodeShutdown() {
    if (!sgct::Engine::instance().isMaster())
        return false;
    if (!NodeShutdownCoordinator::instance().beginShutdown())
        return false;
    // Nodes without a DataTransfer connection still close through the sync frame.
    SyncHelper::instance().variables.terminateNodes = true;
    return true;
}

void Application::quitApp() {
    // The main window's onClosing handler closes the nodes: it may first ask whether to turn
    // logging off for next start, and when the nodes are connected over DataTransfer it holds
    // the close until they have reported closed (NodeShutdown.finished re-triggers the quit).
    // quit() closes the windows, so it is cancelled while onClosing holds the close. If no main
    // window exists (QML failed to load), terminate the nodes as before.
    if (m_engine->rootObjects().isEmpty()) {
        sendQuitToNodes();
    }
    m_app->quit();
}

QUrl Application::parentUrl(const QString &path) {
    const QString localPath = PathUtils::toLocalPath(path);
    const QUrl url(localPath);
    // A stream URL has no parent folder; a scheme of one letter is a Windows drive.
    if (localPath.isEmpty() || (url.scheme().size() > 1 && !url.isLocalFile())) {
        return QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation));
    }
    return QUrl::fromLocalFile(QFileInfo(localPath).absolutePath());
}

QUrl Application::pathToUrl(const QString &path) {
    const QString existingPath = PathUtils::checkAndCorrectPath(path, {});
    const QString localPath = existingPath.isEmpty() ? PathUtils::toLocalPath(path) : existingPath;
    if (localPath.isEmpty())
        return QUrl();
    // A relative location such as "./data/multivideo" is relative to the working folder.
    return QUrl::fromLocalFile(QFileInfo(localPath).absoluteFilePath());
}

QString Application::urlToPath(const QString &url) {
    return PathUtils::toLocalPath(url);
}

void Application::setLayersRenderer(LayersRendererQtItem* item) {
    m_layersRenderer = item;
}

QVector3D Application::layersCameraPosition() const {
    if (!m_layersRenderer)
        return QVector3D(0.0f, 0.0f, 0.0f);
    return m_layersRenderer->cameraPosition();
}

QVector3D Application::layersCameraRotation() const {
    if (!m_layersRenderer)
        return QVector3D(0.0f, 0.0f, 0.0f);
    return m_layersRenderer->cameraEulerRotation();
}

QString Application::formatTime(const double time) {
    QTime t(0, 0, 0);
    QString formattedTime = t.addSecs(static_cast<qint64>(time)).toString(QStringLiteral("hh:mm:ss"));
    return formattedTime;
}

double Application::timeToSeconds(const QString &time) {
    QTime t = QTime::fromString(time, QStringLiteral("hh:mm:ss"));
    QTime zero(0, 0, 0);
    return double(zero.msecsTo(t)) / 1000.0;
}

void Application::hideCursor() {
    QApplication::setOverrideCursor(Qt::BlankCursor);
}

void Application::showCursor() {
    QApplication::setOverrideCursor(Qt::ArrowCursor);
}

void Application::copyToClipboard(const QString &text) {
    QGuiApplication::clipboard()->setText(text);
}

QAction *Application::actionForShortcut(const QKeySequence &sequence) const {
    if (sequence.isEmpty() || !m_collection)
        return nullptr;
    for (QAction *candidate : m_collection->actions()) {
        if (!candidate || !candidate->isEnabled())
            continue;
        for (const QKeySequence &shortcut : candidate->shortcuts()) {
            if (shortcut.matches(sequence) == QKeySequence::ExactMatch)
                return candidate;
        }
    }
    return nullptr;
}

int Application::heldActionModifierCount(const QString &name) {
    QAction *a = action(name);
    if (!a)
        return 0;

    const Qt::KeyboardModifiers held = QGuiApplication::keyboardModifiers();
    int best = 0;
    for (const QKeySequence &sequence : a->shortcuts()) {
        if (sequence.isEmpty())
            continue;
        // A recorded modifier-only shortcut may carry the modifier as the key (Key_Shift), as a flag, or both.
        const QKeyCombination combination = sequence[0];
        Qt::KeyboardModifiers required = combination.keyboardModifiers();
        switch (combination.key()) {
        case Qt::Key_Shift: required |= Qt::ShiftModifier; break;
        case Qt::Key_Control: required |= Qt::ControlModifier; break;
        case Qt::Key_Alt: required |= Qt::AltModifier; break;
        case Qt::Key_Meta: required |= Qt::MetaModifier; break;
        default: break;
        }
        if (required != Qt::NoModifier && (held & required) == required)
            best = std::max(best, static_cast<int>(std::popcount(static_cast<uint>(required.toInt()))));
    }
    return best;
}

QVariantList Application::autosavedFiles() {
    QVariantList list;
    for (const QString &type : {QStringLiteral("cplaypres"), QStringLiteral("cplaylist"), QStringLiteral("cplayfile")}) {
        for (const QFileInfo &file : Autosave::files(type)) {
            QVariantMap entry;
            entry.insert(QStringLiteral("type"), type);
            entry.insert(QStringLiteral("path"), file.absoluteFilePath());
            const QString text = Autosave::displayName(file) + QStringLiteral("  (")
                + QLocale().toString(file.lastModified(), QLocale::ShortFormat) + QStringLiteral(")");
            entry.insert(QStringLiteral("text"), text);
            list.append(entry);
        }
    }
    return list;
}

void Application::clearAutosavedFiles() {
    Autosave::removeAll();
}

int Application::getFadeDurationCurrentTime(bool restart) {
    if (restart) {
        fadeDurationTimer.start();
        return 0;
    } else {
        return fadeDurationTimer.elapsed();
    }
}

int Application::getFadeDurationSetting() {
    return PlaybackSettings::fadeDuration();
}

void Application::setStartupFile(std::string filePath) {
    m_startupFileFromCmd = QString::fromStdString(filePath);
}

QStringList Application::fonts() {
    return m_fontScanResult.families;
}

void Application::updateFonts() {
    m_fontDatabase->removeAllApplicationFonts();
    m_fontScanResult = scanFonts(m_fontDatabase);
    Q_EMIT fontsChanged();
}

ScreensModel* Application::screensModel() {
    return m_screensModel;
}

SlidesModel *Application::slidesModel() {
    return m_slidesModel;
}

StreamModel* Application::streamsModel() {
    return m_streamsModel;
}

void Application::setStreamsModel(StreamModel* model) {
    if (m_streamsModel == model) {
        return;
    }
    if (model && !model->parent()) {
        model->setParent(this);
    }
    m_streamsModel = model;
    Q_EMIT streamsModelChanged();
}

MpvOptionsModel* Application::mpvOptionsModel() {
    return m_mpvOptionsModel;
}

void Application::setMpvOptionsModel(MpvOptionsModel* model) {
    if (m_mpvOptionsModel == model) {
        return;
    }
    if (model && !model->parent()) {
        model->setParent(this);
    }
    m_mpvOptionsModel = model;
    Q_EMIT mpvOptionsModelChanged();
}

YtdlpMetadataModel* Application::ytdlpMetadataModel() {
    return m_ytdlpMetadataModel;
}

HttpClientModel* Application::httpClientModel() {
    return m_httpClientModel;
}

void Application::setHttpClientModel(HttpClientModel* model) {
    if (m_httpClientModel == model) {
        return;
    }
    if (model && !model->parent()) {
        model->setParent(this);
    }
    m_httpClientModel = model;
    Q_EMIT httpClientModelChanged();
}

#ifdef CLUX_SUPPORT
CLuxClient* Application::cluxClient() {
    return m_cluxClient;
}

void Application::setCluxClient(CLuxClient* client) {
    if (m_cluxClient == client) {
        return;
    }
    if (client && !client->parent()) {
        client->setParent(this);
    }
    m_cluxClient = client;
    Q_EMIT cluxClientChanged();
}

bool Application::cluxPreviewVisible() {
    return m_cluxPreviewVisible;
}

void Application::setCluxPreviewVisible(bool visible) {
    if (m_cluxPreviewVisible == visible) {
        return;
    }
    m_cluxPreviewVisible = visible;
    Q_EMIT cluxPreviewVisibleChanged();
}
#endif

WwsClientModel* Application::wwsClientModel() {
    return m_wwsClientModel;
}

AudioMappingModel* Application::audioMapping() {
    return m_audioMappingModel;
}

void Application::setWwsClientModel(WwsClientModel* model) {
    if (m_wwsClientModel == model) {
        return;
    }
    if (model && !model->parent()) {
        model->setParent(this);
    }
    m_wwsClientModel = model;
    Q_EMIT wwsClientModelChanged();
}

#ifdef MEDIA_MTX_SUPPORT
MediaMtxServersModel* Application::mediaMtxServersModel() {
    return m_mediaMtxServersModel;
}

MediaMtxModel* Application::mediaMtxModel() {
    return m_mediaMtxModel;
}
#endif

#ifdef WEBRTC_SUPPORT
VdoNinjaRoomsModel* Application::vdoNinjaRoomsModel() {
    return m_vdoNinjaRoomsModel;
}

VdoNinjaSlotsModel* Application::vdoNinjaSlotsModel() {
    return m_vdoNinjaSlotsModel;
}
#endif

#ifdef NDI_SUPPORT

NDISendersModel* Application::ndiSendersModel() {
    return m_ndiSendersModel;
}

void Application::setNdiSendersModel(NDISendersModel* model) {
    if (m_ndiSendersModel == model) {
        return;
    }
    if (model && !model->parent()) {
        model->setParent(this);
    }
    m_ndiSendersModel = model;
    Q_EMIT ndiSendersModelChanged();
}
PortAudioModel* Application::portAudioModel() {
    return m_portAudioModel;
}
void Application::setPortAudioModel(PortAudioModel* model) {
    if (m_portAudioModel == model) {
        return;
    }
    if (model && !model->parent()) {
        model->setParent(this);
    }
    m_portAudioModel = model;
    Q_EMIT portAudioModelChanged();
}
#endif

#ifdef SPOUT_SUPPORT
SpoutSendersModel* Application::spoutSendersModel() {
    return m_spoutSendersModel;
}

void Application::setSpoutSendersModel(SpoutSendersModel* model) {
    if (m_spoutSendersModel == model) {
        return;
    }
    if (model && !model->parent()) {
        model->setParent(this);
    }
    m_spoutSendersModel = model;
    Q_EMIT spoutSendersModelChanged();
}
#endif

#ifdef DIRECTSHOW_SUPPORT
DirectShowModel* Application::directShowModel() {
    return m_directShowModel;
}

void Application::setDirectShowModel(DirectShowModel* model) {
    if (m_directShowModel == model) {
        return;
    }
    if (model && !model->parent()) {
        model->setParent(this);
    }
    m_directShowModel = model;
    Q_EMIT directShowModelChanged();
}

DirectShowPresetsModel* Application::directShowPresetsModel() {
    return m_directShowPresetsModel;
}

void Application::setDirectShowPresetsModel(DirectShowPresetsModel* model) {
    if (m_directShowPresetsModel == model) {
        return;
    }
    if (model && !model->parent()) {
        model->setParent(this);
    }
    m_directShowPresetsModel = model;
    Q_EMIT directShowPresetsModelChanged();
}
#endif

#ifdef OMT_SUPPORT
OMTSendersModel* Application::omtSendersModel() {
    return m_omtSendersModel;
}

void Application::setOmtSendersModel(OMTSendersModel* model) {
    if (m_omtSendersModel == model) {
        return;
    }
    if (model && !model->parent()) {
        model->setParent(this);
    }
    m_omtSendersModel = model;
    Q_EMIT omtSendersModelChanged();
}
#endif

QString Application::argument(int key) {
    return m_args[key];
}

void Application::addArgument(int key, const QString &value) {
    m_args.insert(key, value);
}

QAction *Application::action(const QString &name) {
    auto resultAction = m_collection->action(name);

    if (!resultAction) {
        setupActions(name);
        resultAction = m_collection->action(name);
    }

    return resultAction;
}

QString Application::getFileContent(const QString &file) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        return QStringLiteral("");
    }
    QString content = TextEncoding::decode(f.readAll());
    f.close();
    return content;
}

QString Application::mimeType(QUrl url) {
    QMimeDatabase db;
    QMimeType type = db.mimeTypeForUrl(url);
    return type.name();
}

bool Application::getFontPath(const std::string& inFontName, std::string& outPath) {
    const QString fontName = QString::fromStdString(inFontName);
    if (m_fontScanResult.familyToPath.contains(fontName)) {
        outPath = m_fontScanResult.familyToPath[fontName].toStdString();
        return true;
    }
    return false;
}

static QString mpvConfRootPath() {
    // Derive the mpv-conf root (e.g. ./data/mpv-conf/) from the configured
    // global config file path (e.g. ./data/mpv-conf/<folder>/all.json),
    // i.e. the parent of the parent directory. Fallback to ./data/mpv-conf/.
    QString confAll = QString::fromStdString(SyncHelper::instance().configuration.confAll);
    QFileInfo confAllInfo(confAll);
    QDir folderDir = confAllInfo.absoluteDir();
    if (folderDir.cdUp()) {
        QString root = folderDir.absolutePath();
        if (QDir(root).exists()) {
            return root;
        }
    }

    // Fallback: data is installed next to the executable under bin/data.
    QString appDirRoot = QCoreApplication::applicationDirPath() + QStringLiteral("/data/mpv-conf");
    if (QDir(appDirRoot).exists()) {
        return appDirRoot;
    }

    return QStringLiteral("./data/mpv-conf");
}

QString Application::mpvOptionsPath(const QString &name, const QString &suffix) {
    if (name.isEmpty())
        return QStringLiteral("");
    return mpvConfRootPath() + QStringLiteral("/") + name + suffix + QStringLiteral(".json");
}

QStringList Application::mpvConfigurations() {
    QStringList folders;
    const QDir rootDir(mpvConfRootPath());
    for (const QString &folder : rootDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::LocaleAware)) {
        if (QFileInfo::exists(rootDir.filePath(folder + QStringLiteral("/all.json"))))
            folders << folder;
    }
    return folders;
}

QString Application::loadedMpvConfiguration() {
    return QString::fromStdString(SyncHelper::instance().configuration.mpvConfFolder);
}

bool Application::isYouTubeUrl(const QString &path) {
    return YtdlpResolver::isYouTubeUrl(path.toStdString());
}

QString Application::resolveYtdlpPath() {
    return QString::fromStdString(YtdlpResolver::resolveYtdlpPath());
}

QVariantMap Application::jackServerStatus() {
    QVariantMap status;
#ifdef JACK_SUPPORT
    jack_status_t openStatus{};
    jack_client_t *client = jack_client_open("cplay-probe", JackNoStartServer, &openStatus);
    if (!client) {
        status[QStringLiteral("running")] = false;
        status[QStringLiteral("text")] = (openStatus & JackServerFailed)
                                             ? tr("No JACK server found. Start it, e.g. with QjackCtl.")
                                             : tr("Could not connect to the JACK server.");
        return status;
    }
    const auto countPorts = [client](unsigned long flags) {
        const char **ports = jack_get_ports(client, nullptr, JACK_DEFAULT_AUDIO_TYPE, flags);
        int count = 0;
        if (ports) {
            while (ports[count])
                ++count;
            jack_free(ports);
        }
        return count;
    };
    const jack_nframes_t sampleRate = jack_get_sample_rate(client);
    const jack_nframes_t bufferSize = jack_get_buffer_size(client);
    const int playbackPorts = countPorts(JackPortIsPhysical | JackPortIsInput);
    const int capturePorts = countPorts(JackPortIsPhysical | JackPortIsOutput);
    jack_client_close(client);

    status[QStringLiteral("running")] = true;
    status[QStringLiteral("text")] =
        tr("JACK server running: %1 Hz, %2 frames (%3 ms), %4 playback / %5 capture ports")
            .arg(sampleRate)
            .arg(bufferSize)
            .arg(sampleRate > 0 ? 1000.0 * bufferSize / sampleRate : 0.0, 0, 'f', 1)
            .arg(playbackPorts)
            .arg(capturePorts);
#else
    status[QStringLiteral("running")] = false;
    status[QStringLiteral("text")] = tr("C-Play is built without JACK support.");
#endif
    return status;
}

QStringList Application::availableGuiStyles() {
    return QStyleFactory::keys();
}

void Application::setGuiStyle(const QString &style) {
    if (style == QStringLiteral("Default")) {
        QApplication::setStyle(m_systemDefaultStyle);
        return;
    }
    QApplication::setStyle(style);
}

QAbstractItemModel *Application::colorSchemesModel() {
    return m_schemes->model();
}

void Application::activateColorScheme(const QString &name) {
    m_schemes->activateScheme(m_schemes->indexForScheme(name));
}

namespace {
// KShortcutsDialog only records shortcuts with a regular key. The list marking actions are a
// modifier held while clicking, so the key editors of those actions must also accept a lone modifier.
class ModifierOnlyShortcutEnabler : public QObject {
public:
    explicit ModifierOnlyShortcutEnabler(const QStringList &actionTexts)
        : m_actionTexts(actionTexts) {}

    bool eventFilter(QObject *obj, QEvent *event) override {
        if (event->type() != QEvent::Show)
            return false;
        auto *editor = qobject_cast<KKeySequenceWidget *>(obj);
        if (!editor)
            return false;
        // The editor is shown for the current row of the dialog's action tree.
        for (QObject *p = editor->parent(); p; p = p->parent()) {
            if (auto *tree = qobject_cast<QTreeWidget *>(p)) {
                if (tree->currentItem() && m_actionTexts.contains(tree->currentItem()->text(0)))
                    editor->setPatterns(KKeySequenceRecorder::Modifier | KKeySequenceRecorder::ModifierAndKey);
                break;
            }
        }
        return false;
    }

private:
    QStringList m_actionTexts;
};
}

void Application::configureShortcuts() {
    KShortcutsDialog dlg(KShortcutsEditor::ApplicationAction, KShortcutsEditor::LetterShortcutsAllowed, nullptr);
    connect(&dlg, &KShortcutsDialog::accepted, this, [=]() {
        m_collection->writeSettings(m_shortcuts);
        m_config->sync();
        Q_EMIT actionsUpdated();
    });
    dlg.setModal(true);
    dlg.addCollection(m_collection);

    QStringList modifierOnlyActionTexts;
    for (const QString &name : {QStringLiteral("listMarkToggle"), QStringLiteral("listMarkRange")}) {
        if (QAction *a = action(name))
            modifierOnlyActionTexts << KLocalizedString::removeAcceleratorMarker(a->text());
    }
    ModifierOnlyShortcutEnabler enabler(modifierOnlyActionTexts);
    qApp->installEventFilter(&enabler);
    dlg.configure(true);
    qApp->removeEventFilter(&enabler);
}

void Application::updateAboutOtherText(const QString &mpvVersion, const QString &ffmpegVersion) {
    QStringList ffmpeg_version_num = ffmpegVersion.split(QStringLiteral("-"), Qt::SkipEmptyParts);
    QString ffmpeg_version_clean;
    for (const QChar c : std::as_const(ffmpeg_version_num[0])) {
        if (!c.isLetter()) {
            ffmpeg_version_clean.append(c);
        }
    }
    QStringList mpv_version_num = mpvVersion.split(QStringLiteral("-"), Qt::SkipEmptyParts);
    QString mpv_version_clean;
    for (const QChar c : std::as_const(mpv_version_num[0])) {
        if (!c.isLetter()) {
            mpv_version_clean.append(c);
        }
    }
    QString otherText = QStringLiteral("Using the following external libraries:\n\n");

    otherText += QStringLiteral("Qt ") + QStringLiteral(QT_VERSION_STR) + QStringLiteral(" for master QML-based user interface.\n");
    otherText += QStringLiteral("SGCT ") + QString::fromStdString(std::string(sgct::Version)) + QStringLiteral(" for cluster environment and client rendering.\n");
    int glfwMajor = 0, glfwMinor = 0, glfwRev = 0;
    glfwGetVersion(&glfwMajor, &glfwMinor, &glfwRev);
    otherText += QStringLiteral("GLFW ") + QString::number(glfwMajor) + QStringLiteral(".") + QString::number(glfwMinor) + QStringLiteral(".") + QString::number(glfwRev) + QStringLiteral(" for windowing, OpenGL contexts and input on render nodes.\n");
#ifdef SGCT_HAS_OPENXR
    otherText += QStringLiteral("OpenXR ") + QString::number(XR_VERSION_MAJOR(XR_CURRENT_API_VERSION)) + QStringLiteral(".") + QString::number(XR_VERSION_MINOR(XR_CURRENT_API_VERSION)) + QStringLiteral(".") + QString::number(XR_VERSION_PATCH(XR_CURRENT_API_VERSION)) + QStringLiteral(" for VR headset support.\n");
#endif
    otherText += QStringLiteral("MPV ") + mpv_version_clean + QStringLiteral(" + FFmpeg ") + ffmpeg_version_clean;
#ifdef JACK_SUPPORT
    otherText += QStringLiteral(" + Jack ") + QString::fromStdString(jack_get_version_string()) + QStringLiteral(" for media playback.\n");
#else
    otherText += QStringLiteral(" for media playback.\n");
#endif
#ifdef VULKAN_ENGINE_SUPPORT
    if (const cplay::vkengine::Api *vkApi = cplay::vkengine::api()) {
        QStringList codecs;
        for (const std::string &codec : cplay::vkengine::config().codecs)
            codecs << QString::fromStdString(codec);
        const QString routed = cplay::vkengine::config().routing == "all"
                                   ? QStringLiteral("all local video files")
                                   : codecs.join(QStringLiteral(", "));
        // "FFmpeg n9.1-dev-2787-g72eb8909e, libplacebo, Vulkan" -> "9.1"
        QString vkFFmpegVersion = QString::fromUtf8(vkApi->version_string()).section(QLatin1Char(','), 0, 0);
        vkFFmpegVersion = vkFFmpegVersion.section(QLatin1Char(' '), 1, 1).section(QLatin1Char('-'), 0, 0);
        vkFFmpegVersion.removeIf([](QChar c) { return c.isLetter(); });
        otherText += QStringLiteral("FFmpeg ") + vkFFmpegVersion + QStringLiteral(" + libplacebo for Vulkan playback of ")
                     + routed + QStringLiteral(".\n");
    } else {
        otherText += QStringLiteral("Vulkan engine (libplacebo) not in use: ")
                     + QString::fromStdString(cplay::vkengine::unavailableReason()) + QStringLiteral(".\n");
    }
#endif

#ifdef MDK_SUPPORT
    otherText += QStringLiteral("MDK ") + QString::number(MDK_MAJOR) + QStringLiteral(".") + QString::number(MDK_MINOR) + QStringLiteral(".") + QString::number(MDK_MICRO) + QStringLiteral(" for extra GPU-powered playback for some codecs.\n");
#endif
#ifdef NDI_SUPPORT
    otherText += QStringLiteral("NDI ") + m_ndiSendersModel->getNDIVersionString() + QStringLiteral(" for network streams of video and audio.\n");
#endif
#ifdef OMT_SUPPORT
    otherText += QStringLiteral("OMT ") + m_omtSendersModel->getOMTVersionString() + QStringLiteral(" for open media transport over network.\n");
#endif
#ifdef SPOUT_SUPPORT
    otherText += QStringLiteral("Spout ") + m_spoutSendersModel->getSpoutVersionString() + QStringLiteral(" for sharing video across Windows apps.\n");
#endif
#ifdef CAPTURE_DATAPATH
    otherText += QStringLiteral("Datapath RGBEasy for direct capture card input.\n");
#endif
#ifdef CAPTURE_BLACKMAGIC
    otherText += QStringLiteral("Blackmagic DeckLink SDK for direct capture card input.\n");
#endif
#ifdef CAPTURE_BLACKMAGIC_GPUDIRECT
    otherText += QStringLiteral("NVIDIA GPUDirect for Video (DVP) for GPU direct capture.\n");
#endif
#if defined(WUFFS_SUPPORT) && defined(SAIL_SUPPORT)
    otherText += QStringLiteral("Wuffs and Sail ") + QStringLiteral(SAIL_VERSION_STRING) + QStringLiteral(" for extended image format decoding.\n");
#elif defined(WUFFS_SUPPORT)
    otherText += QStringLiteral("Wuffs for extended image format decoding.\n");
#elif defined(SAIL_SUPPORT)
    otherText += QStringLiteral("Sail ") + QStringLiteral(SAIL_VERSION_STRING) + QStringLiteral(" for extended image format decoding.\n");
#endif
#ifdef PDF_SUPPORT
    otherText += QStringLiteral("Poppler ") + QString::fromStdString(poppler::version_string()) + QStringLiteral(" for rendering PDF documents.\n");
#endif
    m_aboutData->setOtherText(otherText);
    KAboutData::setApplicationData(*m_aboutData);
}

QString Application::getStartupFile() {
    if (m_startupFileFromCmd.isEmpty())
        return PlaylistSettings::playlistToLoadOnStartup();
    else
        return m_startupFileFromCmd;
}

Application::FontScanResult Application::scanFonts(QFontDatabase* db) {
    Application::FontScanResult result;
    QStringList fontPaths;
    QDir cPlayFontPath(QStringLiteral("./data/fonts"));
    fontPaths.append(cPlayFontPath.absolutePath());
    if (SubtitleSettings::loadSystemFonts()) {
        fontPaths.append(QStandardPaths::standardLocations(QStandardPaths::FontsLocation));
    }

    for (const QString& fpath : fontPaths) {
        QDir dir(fpath);
        QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo& fileInfo : files) {
            QString path = fileInfo.absoluteFilePath();
            int idx = db->addApplicationFont(path);
            if(idx >= 0) {
                QStringList names = db->applicationFontFamilies(idx);
                for (const QString& n : names) {
                    if (result.familyToPath.contains(n)) {
                        //Let's overwrite path file "n" is named as file name
                        QString condensedFontName = n;
                        auto it = std::remove_if(condensedFontName.begin(), condensedFontName.end(), [](const QChar& c) { return !c.isLetterOrNumber(); });
                        condensedFontName.chop(std::distance(it, condensedFontName.end()));
                        QString condensedFileName = fileInfo.baseName();
                        it = std::remove_if(condensedFileName.begin(), condensedFileName.end(), [](const QChar& c) { return !c.isLetterOrNumber(); });
                        condensedFileName.chop(std::distance(it, condensedFileName.end()));
                        if (condensedFontName == condensedFileName) {
                            result.familyToPath[n] = path;
                        }
                    }
                    else {
                        result.familyToPath[n] = path;
                        result.families.append(n);
                    }
                }
            }
        }
    }
    return result;
}

void Application::aboutApplication() {
    static QPointer<QDialog> dialog;
    if (!dialog) {
        dialog = new KAboutApplicationDialog(KAboutData::applicationData(), KAboutApplicationDialog::Option::HideLibraries);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->adjustSize();
        const int width = std::max(dialog->width(), 640);
        int height = dialog->height();
        // Word-wrapped labels need their height recomputed for the final width.
        if (QLayout *layout = dialog->layout(); layout && layout->hasHeightForWidth())
            height = std::max(height, layout->totalHeightForWidth(width));
        height += dialog->fontMetrics().lineSpacing() * 2;
        if (const QScreen *screen = dialog->screen())
            height = std::min(height, screen->availableGeometry().height() * 9 / 10);
        dialog->resize(width, height);
    }
    dialog->show();
}

void Application::setupActions(const QString &actionName) {
    if (actionName == QStringLiteral("play_pause")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Play/Pause"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-pause")));
        m_collection->setDefaultShortcut(action, Qt::Key_Space);
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("stop_rewind")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Stop/Rewind"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-stop")));
        m_collection->setDefaultShortcut(action, Qt::Key_Backspace);
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("file_quit")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Quit"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("application-exit")));
        connect(action, &QAction::triggered, m_engine, &QQmlApplicationEngine::quit);
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+Q")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("options_configure_keybinding")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Keyboard Shortcuts"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("configure-shortcuts")));
        connect(action, &QAction::triggered, this, &Application::configureShortcuts);
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+K")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("configure")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Preferences"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("configure")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+P")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("togglePlaylist")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Playlist"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("format-list-unordered")));
        m_collection->setDefaultShortcut(action, Qt::Key_P);
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("toggleSections")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Sections"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("drive-partition")));
        m_collection->setDefaultShortcut(action, Qt::Key_S);
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("toggleSlides")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Slides"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("view-list-details")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Shift+S")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("toggleLayers")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Layers"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("dialog-layers")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Shift+L")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("openFile")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Open File"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("folder-videos-symbolic")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+O")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("saveAsCPlayFile")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Save As C-Play file"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("document-save-as")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+S")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("aboutCPlay")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("About C-Play"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("help-about-symbolic")));
        m_collection->addAction(actionName, action);
        connect(action, &QAction::triggered, this, &Application::aboutApplication);
    }
    if (actionName == QStringLiteral("playNext")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Play Next"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("media-skip-forward")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Shift+N")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("playPrevious")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Play Previous"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("media-skip-backward")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Shift+B")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("volumeUp")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Volume Up"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("audio-volume-high")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Shift++")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("volumeDown")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Volume Down"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("audio-volume-low")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Shift+-")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("volumeFadeUp")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Volume Fade Up"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("audio-volume-high")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Shift+Up")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("volumeFadeDown")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Volume Fade Down"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("audio-volume-low")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Shift+Down")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("mute")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Volume Mute"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("audio-on")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+M")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("visibilityFadeUp")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Visibility Fade Up"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("view-visible")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Shift+PgUp")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("visibilityFadeDown")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Visibility Fade Down"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("view-hidden")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Shift+PgDown")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("seekForwardSmall")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Seek Small Step Forward"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("media-seek-forward")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Shift+Right")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("seekBackwardSmall")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Seek Small Step Backward"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("media-seek-backward")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Shift+Left")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("seekForwardMedium")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Seek Medium Step Forward"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("media-seek-forward")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+Right")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("seekBackwardMedium")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Seek Medium Step Backward"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("media-seek-backward")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+Left")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("seekForwardBig")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Seek Big Step Forward"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("media-seek-forward")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+Shift+Right")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("seekBackwardBig")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Seek Big Step Backward"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("media-seek-backward")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+Shift+Left")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("toggleFullScreen")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Toggle Full Screen"));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+Shift+F")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("toggleMenuBar")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Toggle Menu Bar"));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+Shift+M")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("toggleHeader")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Toggle Top Bar"));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+Shift+T")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("toggleFooter")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Toggle Bottom Bar"));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+Shift+B")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("slidePrevious")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Slide backwards/previous"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("go-previous")));
        QList<QKeySequence> slidePrevShortcuts;
        slidePrevShortcuts.push_back(QKeySequence(QStringLiteral("PgUp")));
        slidePrevShortcuts.push_back(QKeySequence(QKeySequence::MoveToPreviousChar));
        m_collection->setDefaultShortcuts(action, slidePrevShortcuts);
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("slideNext")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Slide forwards/next"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("go-next")));
        QList<QKeySequence> slideNextShortcuts;
        slideNextShortcuts.push_back(QKeySequence(QStringLiteral("PgDown")));
        slideNextShortcuts.push_back(QKeySequence(QKeySequence::MoveToNextChar));
        m_collection->setDefaultShortcuts(action, slideNextShortcuts);
        m_collection->addAction(actionName, action);
    }
    // Slide steps that do not offer the step to Web layers' pages first (slide keys).
    if (actionName == QStringLiteral("slidePreviousSkipWeb")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Slide backwards/previous (skip web page steps)"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("go-previous")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Alt+Left")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("slideNextSkipWeb")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Slide forwards/next (skip web page steps)"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("go-next")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Alt+Right")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("layerCopy")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Copy Layer"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("edit-copy")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+C")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("layerPaste")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Paste Layer"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("edit-paste")));
        action->setEnabled(false);
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+V")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("layerPasteProperties")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Paste Properties onto Layer"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("edit-paste")));
        action->setEnabled(false);
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+Shift+V")));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("removeSelected")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Remove Selected Items"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("layer-delete")));
        m_collection->setDefaultShortcut(action, QKeySequence(Qt::Key_Delete));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("undoRemove")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Undo Remove of Slides, Layers, Playlist Items or Sections, or Layer Moved to Another Slide"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("edit-undo")));
        m_collection->setDefaultShortcut(action, QKeySequence(QStringLiteral("Ctrl+Z")));
        m_collection->addAction(actionName, action);
    }
    // Modifier held while left clicking a row in the slides, layers, playlist or sections list.
    // Never triggered as a shortcut, only read on click via heldActionModifierCount().
    if (actionName == QStringLiteral("listMarkToggle")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Mark/Unmark List Item (hold while clicking)"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("edit-select")));
        m_collection->setDefaultShortcut(action, QKeySequence(Qt::Key_Control));
        m_collection->addAction(actionName, action);
    }
    if (actionName == QStringLiteral("listMarkRange")) {
        auto action = new HAction(this);
        action->setText(QStringLiteral("Mark Range of List Items (hold while clicking)"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("edit-select-all")));
        m_collection->setDefaultShortcut(action, QKeySequence(Qt::Key_Shift));
        m_collection->addAction(actionName, action);
    }
    m_collection->readSettings(m_shortcuts);
}

SyncHelper *SyncHelper::_instance = nullptr;

SyncHelper::SyncHelper() {}

SyncHelper::~SyncHelper() {
    _instance = nullptr;
}

SyncHelper &SyncHelper::instance() {
    if (!_instance) {
        _instance = new SyncHelper();
    }
    return *_instance;
}

QVariantList Application::captureNodes() const {
    return NodeCaptureInventory::instance().nodes();
}

void Application::refreshCaptureNodes() {
    NodeCaptureInventory::instance().requestFromNodes();
}
