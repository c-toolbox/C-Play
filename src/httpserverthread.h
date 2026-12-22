/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HTTPSERVERTHREAD_H
#define HTTPSERVERTHREAD_H

#include <QMutex>
#include <QJsonObject>
#include <atomic>
#include <functional>
#include <map>
#include <QSize>
#include <QThread>
#include <QWaitCondition>
#ifdef OPENSSL_SUPPORT
#define CPPHTTPLIB_OPENSSL_SUPPORT
#endif
#include <cpp-httplib/httplib.h>

class MpvObject;
class SlidesModel;
class LayersModel;
class BaseLayer;
class ControlEventFeed;
class TcpControlManager;
class PresenterController;
class MovieController;
class LayerViewController;

class HttpServerThread : public QThread {
    Q_OBJECT

public:
    HttpServerThread(QObject *parent = nullptr);
    ~HttpServerThread();

    void setupHttpServer();
    QJsonObject executeControlAction(const QString &path, const QJsonObject &parameters);
    void setMpv(MpvObject *mpv);
    void setSlidesModel(SlidesModel* sm);
    void setEventFeed(ControlEventFeed *feed) { m_eventFeed = feed; }
    void setTcpControlManager(TcpControlManager *manager) { m_tcpControlManager = manager; }
#ifdef WEB_VIEWS_SUPPORT
    void setPresenter(PresenterController *presenter) { m_presenter = presenter; }
    void setMovie(MovieController *movie) { m_movie = movie; }
    void setLayerView(LayerViewController *layerView) { m_layerView = layerView; }
#endif
    // From http-server-conf.json, known after setupHttpServer().
    bool serverEnabled() const { return runServer; }
    int serverPort() const { return portServer; }

    Q_INVOKABLE void terminate();

Q_SIGNALS:
    void quitCPlay();
    void pauseMedia();
    void playMedia();
    void rewindMedia();
    void setPosition(double position);
    void seekInMedia(int timeInSec);
    void setAutoPlay(bool value);
    void setSpeed(double factor);
    void setVolume(int level);
    void setViewMode(int mode);
    void setSyncVolumeVisibilityFading(bool sync);
    void setBackgroundVisibility(float value);
    void setBackgroundMode(int mode);
    void setBackgroundColor(const QString &color);
    void setForegroundVisibility(float value);
    void fadeVolumeDown();
    void fadeVolumeUp();
    void fadeImageDown();
    void fadeImageUp();
    void loadFromAudioTracks(int idx);
    void loadFromPlaylist(int idx);
    void loadFromSections(int idx);
    void loadFromSlides(int idx);
    void selectFromSlides(int idx);
    void spinPitchUp(bool run);
    void spinPitchDown(bool run);
    void spinYawLeft(bool run);
    void spinYawRight(bool run);
    void spinRollCCW(bool run);
    void spinRollCW(bool run);
    void orientationAndSpinReset();
    void runSurfaceTransition();
    void slidePrevious();
    void slideNext();
    void resetSlidesToStart();

protected:
    void run() override;

private:
    void registerPost(const std::string &path, httplib::Server::Handler handler);
    // Runs handler on the player (GUI) thread, which owns the models and controllers it reads, and
    // waits for its reply. 503 when C-Play does not respond in time. The handler only gets the
    // request's method, path and parameters.
    httplib::Server::Handler onPlayerThread(httplib::Server::Handler handler);
    // Reads the "index" parameter, valid from minimum up to the count that countItems returns on
    // the player thread. Otherwise replies with the error and returns false.
    bool readIndex(const httplib::Request &req, httplib::Response &res, int minimum, std::function<int()> countItems, int &index);
    std::map<std::string, httplib::Server::Handler> m_postHandlers;

    const std::string getAudioTracksItems(std::string charsPerItemStr = "", std::string removeLoadedFilePrefix = "");
    const std::string getPlayListItems(std::string charsPerItemStr = "");
    const std::string getSectionsItems(std::string charsPerItemStr = "");
    const std::string getSlideItems(std::string charsPerItemStr = "");
    const std::string getLayerItems(std::string slideName = "Master", std::string charsPerItemStr = "");
    const std::string getLayerItems(int slideIdx = -1, std::string charsPerItemStr = "");

    const std::string getPlaylingItemIndexFromAudioTracks();
    const std::string getPlaylingItemIndexFromPlaylist();
    const std::string getPlaylingItemIndexFromSections();
    const std::string getPlaylingItemIndexFromSlides();

#ifdef WEB_VIEWS_SUPPORT
    void setupPresenterRoutes();
    void setupMovieRoutes();
    void setupLayerViewRoutes();
    // Serves the built web app data/web/<folder> at <path>/.
    void mountWebApp(const std::string &path, const QString &folder);
#endif

    const std::string getLayerFromRequest(const httplib::Request& req, LayersModel* &lm, int &layerIdx, std::shared_ptr<BaseLayer> &resolvedLayer);

    MpvObject *m_mpv;
    ControlEventFeed *m_eventFeed = nullptr;
    TcpControlManager *m_tcpControlManager = nullptr;
#ifdef WEB_VIEWS_SUPPORT
    PresenterController *m_presenter = nullptr;
    MovieController *m_movie = nullptr;
    LayerViewController *m_layerView = nullptr;
#endif
    SlidesModel* m_slidesModel;
    httplib::Server svr;
    bool runServer;
    int portServer;

    QMutex mutex;
    QWaitCondition condition;
    bool abort = false;
    // Ends the waits for the player thread, which is itself waiting for the server to stop.
    std::atomic_bool m_stopping{false};
};

#endif // HTTPSERVERTHREAD_H
