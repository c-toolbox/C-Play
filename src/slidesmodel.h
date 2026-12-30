/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SLIDESMODEL_H
#define SLIDESMODEL_H

#include <qqml.h>
#include <QPointer>
#include <QAbstractListModel>
#include <QAbstractTableModel>
#include <QtQml/qqmlregistration.h>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <memory>
#include <mutex>
#include <layers/baselayer.h>
#include <utils/syncrequest.h>

class BaseLayer;
class LayersModel;
class PresentationTimelineModel;
class QTimer;

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#ifndef OPAQUE_PTR_LayersModel
#define OPAQUE_PTR_SLayersModel
Q_DECLARE_OPAQUE_POINTER(LayersModel *)
#endif
#endif

class SlideVisibilityModel : public QAbstractTableModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by SlidesModel")
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QML_ADDED_IN_VERSION(1, 1)
#else
    QML_ADDED_IN_MINOR_VERSION(1)
#endif

public:
    explicit SlideVisibilityModel(QList<QSharedPointer<LayersModel>> *slideList, QObject* parent = nullptr);
    ~SlideVisibilityModel();

    enum {
        DisplayRole = Qt::DisplayRole,
        ColorRole,
        TextRole,
        TimelineRole
    };

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    std::vector<std::pair<BaseLayer*, int>> getLayersVisibility(int slideIdx);

    Q_INVOKABLE void cellClicked(int column, int row);
    Q_INVOKABLE void resetTable();
    // Keeps the layer visible for k slides after its own, as clicking that cell does.
    // False when the layer is not listed.
    bool setKeepVisibility(BaseLayer *layer, int k);

Q_SIGNALS:
    // A layer's keep-visibility span was changed from the table.
    void keepVisibilityChanged(BaseLayer *layer);

private:
    BaseLayer* findLayer(int row);
    int calculateLocalIndex(int column, int row, bool ignoreKeepValue = false) const;
    QString cellColor(int column, int row) const;
    QString cellText(int column, int row) const;
    // True when the slide in this column animates the layer (timeline or effects).
    bool cellAnimated(int column, int row) const;

    QList<QSharedPointer<LayersModel>>* m_slideList;

    std::vector<int> m_keepVisibilityMatrix;
    std::vector<BaseLayer*> m_visibilityLayers;
    std::vector<int> m_layerOwnerSlide;
};

class SlidesModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT

public:
    explicit SlidesModel(QObject *parent = nullptr);
    ~SlidesModel();

    enum {
        NameRole = Qt::UserRole,
        PathRole,
        LayersRole,
        RefsRole,
        LayerMinStatusRole,
        LayerMaxStatusRole,
        LockedRole,
        LockedCountRole,
        VisibilityRole,
        SkippedRole
    };

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    virtual QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE int numberOfSlides();

    Q_PROPERTY(bool needsSync
        READ needsSync
        WRITE setNeedsSync
        NOTIFY needsSyncChanged)

    bool needsSync();
    void setNeedsSync(bool value);
    // Marks every node-streaming layer of every slide for a full re-sync.
    void markAllLayersNeedSync();

    Q_PROPERTY(bool preLoadLayers
        READ preLoadLayers
        WRITE setPreLoadLayers
        NOTIFY preLoadLayersChanged)

    bool preLoadLayers();
    void setPreLoadLayers(bool value);

    Q_PROPERTY(int selectedSlideIdx
        READ selectedSlideIdx
        WRITE setSelectedSlideIdx
        NOTIFY selectedSlideChanged)

    Q_INVOKABLE int selectedSlideIdx();
    Q_INVOKABLE void setSelectedSlideIdx(int value);

    Q_INVOKABLE int previousSlideIdx();
    Q_INVOKABLE int nextSlideIdx();
    Q_INVOKABLE int previousTriggeredIdx();
    // Nearest slide after/before idx that is not skipped, -1 if there is none.
    Q_INVOKABLE int nextNotSkippedSlideIdx(int idx);
    Q_INVOKABLE int previousNotSkippedSlideIdx(int idx);

    Q_PROPERTY(int triggeredSlideIdx
        READ triggeredSlideIdx
        WRITE setTriggeredSlideIdx
        NOTIFY triggeredSlideChanged)

    Q_INVOKABLE int triggeredSlideIdx();
    Q_INVOKABLE void setTriggeredSlideIdx(int value);
    Q_INVOKABLE bool startFromSlide(int index, int manualHoldMs, int clickWaitMs);

    Q_PROPERTY(int triggeredSlideVisibility
        READ triggeredSlideVisibility
        WRITE setTriggeredSlideVisibility
        NOTIFY triggeredSlideVisibilityChanged)

    Q_INVOKABLE int triggeredSlideVisibility();
    Q_INVOKABLE void setTriggeredSlideVisibility(int value);

    Q_PROPERTY(int slideFadeTime
        READ slideFadeTime
        WRITE setSlideFadeTime
        NOTIFY slideFadeTimeChanged)

    Q_INVOKABLE int slideFadeTime();
    Q_INVOKABLE void setSlideFadeTime(int value);

    // The master volume applied to the layers, 100 when it does not control them.
    Q_PROPERTY(int layersMasterVolume
        READ layersMasterVolume
        NOTIFY layersMasterVolumeChanged)

    int layersMasterVolume() const;
    float volumeScaling() const { return m_volumeScaling; }
    // slideRef is a slide name or else an index (-1 or "master" for the master), empty for
    // the selected slide. Returns false when there is no such slide.
    bool setSlideVolume(const QString &slideRef, int level);
    bool fadeSlideVolume(const QString &slideRef, bool up);
    LayersModel *slideFromRef(const QString &slideRef);
    // The master followed by the names of all slides.
    Q_INVOKABLE QStringList slideNames();

    Q_PROPERTY(LayersModel *selected
        READ selectedSlide
        NOTIFY selectedSlideChanged)

    Q_INVOKABLE LayersModel *masterSlide();
    Q_INVOKABLE LayersModel *slide(int i);
    Q_INVOKABLE LayersModel *slide(std::string name);
    Q_INVOKABLE LayersModel *selectedSlide();
    QSharedPointer<LayersModel> slideShared(int i);
    QList<QSharedPointer<LayersModel>> snapshotSlides();
    bool trySnapshotSlides(QList<QSharedPointer<LayersModel>>& out, bool* consumeSync = nullptr);

    // All slide layers, each once, bottom of the stack first: layers of slides other than
    // the triggered one in slide order, then the triggered slide's own render order
    // (its own layers and the layers it references from earlier slides) on top.
    // With busy, for the thread that sends the data to the nodes: never waits for a slide that is
    // being loaded or changed (see LayersModel::layersForFeed()), and sets busy if there was one.
    std::vector<std::shared_ptr<BaseLayer>> buildRenderStack(const QList<QSharedPointer<LayersModel>>& slides, bool* busy = nullptr) const;
    bool tryRenderStack(std::vector<std::shared_ptr<BaseLayer>>& out);

    Q_PROPERTY(SlideVisibilityModel *visibilityModel
        READ visibilityModel
        NOTIFY visibilityModelChanged)
    Q_INVOKABLE SlideVisibilityModel *visibilityModel();

    // The presentation as a multi-layer timeline (see PresentationTimelineModel).
    Q_PROPERTY(PresentationTimelineModel *timelineModel
        READ timelineModel
        CONSTANT)
    PresentationTimelineModel *timelineModel() const { return m_timelineModel; }

    Q_INVOKABLE int addSlide();
    // Adds a slide after slide i, or last when i is the master (-1). Returns its index.
    Q_INVOKABLE int addSlideAfter(int i);
    // Adds a hidden copy of slide i after it and returns its index, -1 if there is no slide i.
    // Layers that stay visible after slide i are not copied: they stay visible through the
    // copy too, which shows the same content without a second instance of them.
    Q_INVOKABLE int duplicateSlide(int i);
    // Pages in a PDF file: 0 when it could not be read, -1 when it needs a password.
    Q_INVOKABLE int pdfPageCount(const QString &path) const;
    // Adds one hidden slide per page of a PDF file after slide i, or last when i is the master
    // (-1). The pages use gridMode, or the placement and look of the layer in templateRow of the
    // selected slide (-1: none). Returns the index of the first page, -1 if none could be added.
    Q_INVOKABLE int addPdfSlides(const QString &path, int i, int gridMode, int templateRow);
    Q_INVOKABLE void removeSlide(int i);
    // Removes the slides in rows as one step that undoRemove() can put back.
    // Slides with lockable layers are kept. Returns false when nothing was removed.
    Q_INVOKABLE bool removeSlides(const QList<int> &rows);
    // Removes the layers in rows of slide (a slide or the master) as one step that
    // undoRemove() can put back. Locked layers are kept. Returns false when nothing was removed.
    Q_INVOKABLE bool removeLayers(LayersModel *slide, const QList<int> &rows);
    // Puts back the slides or layers of the last removal step.
    // Returns false when there was nothing left to put back.
    Q_INVOKABLE bool undoRemove();
    // Undo of moving, resizing, turning and cropping layers and of reordering them in a slide.
    // Call recordPlacementEdit() before changing the placement of layer (of its sublayer when
    // subLayer is 1 or more). Edits of the same property (what) that follow each other quickly,
    // as when dragging or stepping a value, are one step.
    void recordPlacementEdit(const std::shared_ptr<BaseLayer> &layer, int subLayer, const char *what);
    // Records a finished edit: before is the placement it started from.
    void recordPlacementEdited(const std::shared_ptr<BaseLayer> &layer, int subLayer, const BaseLayer::Placement &before);
    struct PlacementEdit {
        std::weak_ptr<BaseLayer> layer;
        int subLayer;
        BaseLayer::Placement before;
    };
    void recordArrangement(const QList<PlacementEdit> &edits);
    // Recheck the layer identity after the file picker closes. Returns an error or an empty string.
    Q_INVOKABLE QString replaceMediaSource(int row, uint identifier, const QUrl &file);
    // Call before the layers of the selected slide are reordered.
    Q_INVOKABLE void recordLayerOrder();
    // Undoes the latest of these edits and returns what was undone, to show to the user. Empty
    // when there was nothing to undo, e.g. since the layer is gone.
    Q_INVOKABLE QString undoLayerEdit();
    // Layer from was replaced by layer to (removing and moving to another slide create a new
    // object when undone): recorded edits of from now belong to it.
    void followLayerInUndo(const std::weak_ptr<BaseLayer> &from, const std::shared_ptr<BaseLayer> &to);
    Q_INVOKABLE void moveSlide(int i, int t);
    Q_INVOKABLE void moveSlideUp(int i);
    Q_INVOKABLE void moveSlideDown(int i);
    Q_INVOKABLE void updateSlide(int i);
    Q_INVOKABLE void updateSelectedSlide();
    Q_INVOKABLE void clearSlides();
    void clearAllForShutdown();
    Q_INVOKABLE void slideContentChanged();

    Q_INVOKABLE void copyLayer();
    Q_INVOKABLE void clearCopyLayer();
    Q_INVOKABLE bool copyIsAvailable();
    Q_INVOKABLE void pasteLayer();
    Q_INVOKABLE void pasteLayerAsProperties(int layerIdx);

    Q_PROPERTY(QVariantMap copiedEffects READ copiedEffects NOTIFY copiedEffectsChanged)
    QVariantMap copiedEffects() const;
    Q_INVOKABLE bool copyEffects(int row);
    Q_INVOKABLE QVariantList effectPasteTargets(const QList<int> &rows);
    Q_INVOKABLE int pasteEffects(const QList<uint> &ids, bool entrance, bool exit, bool post, bool append);

    Q_PROPERTY(int slideToPaste
        READ getSlideToPasteIdx
        WRITE setSlideToPasteIdx
        NOTIFY slideToPasteIdxChanged)

    Q_INVOKABLE void setSlideToPasteIdx(int value);
    Q_INVOKABLE int getSlideToPasteIdx();

    Q_PROPERTY(bool slidesNeedsSave
        READ getSlidesNeedsSave
        WRITE setSlidesNeedsSave
        NOTIFY slidesNeedsSaveChanged)

    Q_INVOKABLE void setSlidesNeedsSave(bool value);
    Q_INVOKABLE bool getSlidesNeedsSave();
    Q_INVOKABLE void setLayersNeedsSave(bool value);

    Q_PROPERTY(QString slidesName
        READ getSlidesName
        WRITE setSlidesName
        NOTIFY slidesNameChanged)

    Q_INVOKABLE void setSlidesName(QString name);
    Q_INVOKABLE QString getSlidesName() const;

    Q_INVOKABLE void setSlidesPath(QString path);
    Q_INVOKABLE QString getSlidesPath() const;
    Q_INVOKABLE QUrl getSlidesPathAsURL() const;
    // False for a presentation that was never saved, and for an opened autosave.
    Q_INVOKABLE bool hasPresentationFile() const;
    std::string getSlidesAsFormattedString(int charsPerItem = 18) const;

    Q_INVOKABLE QString makePathRelativeTo(const QString &filePath, const QStringList &pathsToConsider);
    Q_INVOKABLE bool loadFromJSONFile(const QString &path);
    Q_INVOKABLE bool beginPresentationLoad(const QString &path);
    Q_INVOKABLE void finishPresentationLoad();
    Q_INVOKABLE bool saveAsJSONFile(const QString &path);
    // The presentation as saved in a *.cplaypres, with paths relative to pathsToConsider where possible.
    QJsonDocument asJSONDocument(const QStringList &pathsToConsider);
    // Writes the thumbnail of the slide to its file in the thumbnail folder of the presentation.
    // Without a folder (not saved and no location set), it stays in memory until the presentation is saved.
    void storeThumbnail(LayersModel *slide);

    Q_INVOKABLE void runStartAfterPresentationLoad();
    Q_INVOKABLE void runUpdateAudioOutputOnLayers();
    Q_INVOKABLE void runUpdateVolumeOnLayers(int volume);
    Q_INVOKABLE void runUpdateMuteOnLayers(bool mute);
    Q_INVOKABLE void checkMasterLayersRunBasedOnMediaVisibility(int mediaVisibility);

    Q_PROPERTY(bool pauseLayerUpdate
        READ pauseLayerUpdate
        WRITE setPauseLayerUpdate
        NOTIFY pauseLayerUpdateChanged)

    bool pauseLayerUpdate();
    void setPauseLayerUpdate(bool value);

    Q_PROPERTY(QStringList recentPresentations
        READ recentPresentations
        WRITE setRecentPresentations
        NOTIFY recentPresentationsChanged)

    QStringList recentPresentations() const;
    void setRecentPresentations(QStringList list);
    Q_INVOKABLE void clearRecentPresentations();

    void runRenderOnLayersThatShouldUpdate(bool updateRendering);
    void releaseLayerGraphics(); // see BaseLayer::releaseGraphics()

    Q_INVOKABLE void startTimeline(int slideIdx);
    Q_INVOKABLE void startTimelineFrom(int slideIdx, int startMs);
    Q_INVOKABLE void startTimelineReverse(int slideIdx);
    Q_INVOKABLE void startTimelineIntro(int slideIdx);
    Q_INVOKABLE void startTimelineOutro(int slideIdx, int fromOutroMs = 0);
    Q_INVOKABLE void stopTimeline(int slideIdx);
    Q_INVOKABLE void stopOutro(int slideIdx);
    Q_INVOKABLE void stopAllTimelines();
    Q_INVOKABLE bool timelineRunning(int slideIdx) const;
    Q_INVOKABLE bool timelineReversed(int slideIdx) const;
    Q_INVOKABLE int  timelineSlideIdx() const;
    Q_INVOKABLE int  timelinePositionMs(int slideIdx) const;
    Q_INVOKABLE bool outroRunning(int slideIdx) const;

    // Returns true if slideIdx animates its layers (timeline keyframes or entrance/exit
    // effects), used by QML to decide whether to play the animation instead of
    // the normal fade.
    Q_INVOKABLE bool slideHasTimelineKeyframes(int slideIdx) const;

    // Jump a slide's layers to the intro start position (time 0) or the outro
    // start position, applying the timeline state without starting playback.
    Q_INVOKABLE void jumpToIntroStart(int slideIdx);
    Q_INVOKABLE void jumpToOutroStart(int slideIdx);

    // Returns the timeline progress [0,100] for slideIdx if it has timeline
    // keyframes, or -1 if not applicable.
    Q_INVOKABLE int slideTimelineVisibility(int slideIdx) const;

    // On-click animation steps of the triggered slide. Return true when a step was played,
    // so "next"/"previous" only change slide when no step is pending.
    Q_INVOKABLE bool nextAnimationStep();
    Q_INVOKABLE bool previousAnimationStep();
    Q_INVOKABLE bool hasPendingAnimationStep() const;

    // Clicks "next" spends on animation steps of the triggered slide before it changes slide:
    // 0 when the next click changes slide (also when another slide is selected).
    Q_PROPERTY(int remainingAnimationSteps
        READ remainingAnimationSteps
        NOTIFY remainingAnimationStepsChanged)
    int remainingAnimationSteps() const;

    // Web layers of the triggered slide with slide keys on get the step key first (pages with
    // their own steps). True when the key was sent: the caller waits, and webSlideStep()
    // follows if no page used it (then the step goes on). False when no layer takes it.
    Q_INVOKABLE bool offerStepToWebLayers(bool forward);

    // Slides with an auto-advance hold (LayersModel::autoAdvanceMs) trigger the next slide on
    // their own while this is on (not saved; for rehearsing with it off).
    Q_PROPERTY(bool autoAdvanceEnabled
        READ autoAdvanceEnabled
        WRITE setAutoAdvanceEnabled
        NOTIFY autoAdvanceEnabledChanged)
    bool autoAdvanceEnabled() const { return m_autoAdvanceEnabled; }
    void setAutoAdvanceEnabled(bool value);
    // Ms left of the triggered slide's hold before it advances: -1 when it does not advance,
    // its whole hold while its intro or an on-click step is still to come.
    Q_INVOKABLE int autoAdvanceRemainingMs() const;

private:
    friend class PresentationTimelineModel;
    void setNeedSync();
    // Inserts a slide and keeps the slide indices (selected, triggered...) on their slides.
    void insertSlideRow(int row, const QSharedPointer<LayersModel> &slide);
    // Inserts a new, connected slide at row.
    void insertNewSlide(int row);
    // Inserts count new slides after slide i, or last when i is the master (-1). Returns the
    // index of the first one. slideModelChanged is left to the caller.
    int insertSlidesAfter(int i, int count);
    // Layers of slides before row that stay visible to slide lastVisible or later.
    std::vector<std::shared_ptr<BaseLayer>> layersKeptTo(int lastVisible, int row) const;
    // Starts or stops watching the triggered slide for its auto-advance.
    void updateAutoAdvance();
    void onAutoAdvanceTick();
    // A page called window.cplay.next()/previous() (master, GUI thread).
    void onWebPageSlideStep(quint64 webLayerId, bool forward);
    void updateRecentLoadedPresentations(QString path);
    void onSlideVisibilityChanged(int slideIdx);
    // Outgoing layers using the destination's clock instead of an independent outro.
    QHash<const BaseLayer *, std::weak_ptr<BaseLayer>> m_transitionExits;
    void advanceTransitionExits(float progress);
    // True while the slide that was left runs its own exit over this layer: the incoming
    // slide's fade must then leave the layer's alpha to that exit.
    bool previousSlideExitDrivesLayer(const BaseLayer *layer) const;
    // Fades a layer of the slide that was left out with the triggered slide's fade in (unless
    // that slide's exit drives it). False when the layer is not in the left slide.
    bool fadeOutLeftSlideLayer(BaseLayer *layer, float valF);
    // Asks for the release of the video players farthest from the slide shown, when more are
    // loaded than the graphics driver takes.
    void releaseDistantPlayers();
    // After a layer's keep-visibility span changed: the last slide showing it fades it out
    // in its timeline outro, other slides drop that default fade.
    void updateReferenceOutroFades(BaseLayer *layer);
    // Hands every slide the layers of earlier slides that are still visible in it.
    void rebuildReferences();
    // Shared layers are driven by the triggered slide only; tell the other slides to leave them.
    void triggerSlide(int index, bool directStart);
    void updateTimelineSuppression(bool directStart = false);
    // Hands every slide the plane poses that Move effects of earlier slides leave its layers in.
    void scheduleMovePoseUpdate();
    void updateMovePoses();

Q_SIGNALS:
    void slideModelChanged();
    // undoLayerEdit() has a new step.
    void layerEditRecorded();
    void presentationHasLoaded();
    void slidesNeedsSaveChanged();
    void slideFadeTimeChanged();
    void layersMasterVolumeChanged();
    void selectedSlideChanged();
    void triggeredSlideVisibilityChanged();
    void triggeredSlideChanged();
    void remainingAnimationStepsChanged();
    void autoAdvanceEnabledChanged();
    void visibilityModelChanged();
    void needsSyncChanged();
    void slidesNameChanged();
    void slideToPasteIdxChanged();
    void copyCleared();
    void copiedEffectsChanged();
    void previousSlide();
    void nextSlide();
    // The slide steps, without offering the step to web layers again: after
    // offerStepToWebLayers() no page used the step key, or a page of the triggered slide called
    // window.cplay.next()/previous().
    void webSlideStep(bool forward);
    void pauseLayerUpdateChanged();
    void preLoadLayersChanged();
    void recentPresentationsChanged();
    // Asks the slides view to open the presentation at path, as File > Open Recent Presentations does.
    void openPresentationRequested(const QString &path);

private:
    QList<QSharedPointer<LayersModel>> m_slides;
    mutable std::recursive_mutex m_slidesMutex;
    QPointer<LayersModel> m_masterSlide;
    // The cplaypres_thumbnails folder for the presentation at slidesPath (empty if not saved),
    // empty when there is none. An autosave counts as not saved.
    QString thumbnailFolder(const QString &slidesPath) const;
    void writeThumbnailFile(LayersModel *slide, const QString &folder);

    LayersModel *m_dummySlide;
    SlideVisibilityModel* m_visibilityModel;
    PresentationTimelineModel *m_timelineModel = nullptr;
    std::weak_ptr<BaseLayer> m_layerToCopyFrom;
    struct EffectClipboard;
    std::shared_ptr<EffectClipboard> m_copiedEffects;
    cplay::sync::SyncRequest m_syncRequest;
    int m_selectedSlideIdx = -1; // Means master
    int m_previousSelectedSlideIdx = -1;
    int m_triggeredSlideIdx = -1;
    // remainingAnimationSteps(), notified only when it changes (timeline ticks recompute it).
    int m_remainingAnimationSteps = 0;
    void updateRemainingAnimationSteps();
    // The hold clock is valid only while the live slide is ready to advance.
    bool m_autoAdvanceEnabled = true;
    QTimer *m_autoAdvanceTimer = nullptr;
    int m_autoAdvanceSlide = -1;
    QElapsedTimer m_autoAdvanceHold;
    // The newest offerStepToWebLayers(); older offers that answer late are ignored.
    quint64 m_webStepOfferId = 0;
    // Last value passed to checkMasterLayersRunBasedOnMediaVisibility, -1 until then.
    int m_lastMediaVisibility = -1;
    int m_previousTriggeredSlideIdx = -1;
    int m_slideFadeTime = 0;
    float m_volumeScaling = 1.f;
    int m_slideToPasteIdx = -1;
    bool m_slidesNeedsSave = false;
    bool m_pauseLayerUpdate = false;
    // While many slides are added: slideModelChanged, which updates all slides, is sent once after.
    bool m_addingSlides = false;
    bool m_preloadLayers = false;
    bool m_movePoseUpdatePending = false;
    QString m_slidesName;
    QString m_slidesPath;
    QJsonDocument m_pendingPresentation;
    QString m_pendingPresentationPath;
    QTimer* m_clearCopyTimer;
    // Started by an edit, writes the autosave of the presentation (see utils/autosave.h).
    QTimer* m_autosaveTimer;
    void autosave();

    // Removed slides and layers, latest step last (see undoRemove). Cleared when another
    // presentation is loaded or the slides are cleared.
    struct RemovalStep;
    QList<std::shared_ptr<RemovalStep>> m_removalUndo;
    bool pushRemovalStep(const std::shared_ptr<RemovalStep> &step);
    // Edits of layers, latest step last (see undoLayerEdit). Cleared like m_removalUndo.
    struct LayerEditStep;
    QList<std::shared_ptr<LayerEditStep>> m_layerEditUndo;
    void pushLayerEditStep(const std::shared_ptr<LayerEditStep> &step);
    void clearUndo();
};

#endif // SLIDESMODEL_H
