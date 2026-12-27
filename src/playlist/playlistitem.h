/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PLAYLISTITEM_H
#define PLAYLISTITEM_H

#include <QJsonDocument>
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <layers/baselayer.h>

class PlayListItemData {
public:
    struct Section {
        Section(QString name, double start, double end, int eos)
            : title(name), startTime(start), endTime(end), eosMode(eos), isPlaying(false) {}
        QString title;
        double startTime;
        double endTime;
        // 0 = Pause
        // 1 = Fade out (then pause)
        // 2 = Continue
        // 3 = Next
        // 4 = Loop
        int eosMode; // End of section
        bool isPlaying;
    };

    QString filePath() const;
    QString fileName() const;
    QString fileFolderPath() const;
    QString mediaFile() const;
    QString mediaTitle() const;
    QString listTitle() const;
    bool useListTitle() const;
    double duration() const;
    double listFileStartTime() const;
    bool useListFileStartTime() const;
    double listFileEndTime() const;
    bool useListFileEndTime() const;
    int listStereoMode() const;
    bool useListStereoMode() const;
    int listGridMode() const;
    bool useListGridMode() const;
    QString listAudioFile() const;
    bool useListAudioFile() const;
    QString separateOverlayFile() const;
    QString separateAudioFile() const;
    int eofMode() const;
    int transitionMode() const;
    int gridToMapOn() const;
    int stereoVideo() const;
    double rotateX() const;
    double rotateY() const;
    double rotateZ() const;
    bool saveOrientation() const;
    // Main video plane placement (grid mode plane), saved as the "plane" block of a C-Play
    // file when savePlanePlacement is set. Sizes and offsets in cm, angles in degrees.
    struct PlanePlacement {
        double azimuth{0.0};
        double elevation{0.0};
        double distance{0.0};
        double horizontal{0.0};
        double vertical{0.0};
        double width{0.0};
        double height{0.0};
        // 0 = width and height as given, 1 = width from the video, 2 = height from the video
        int sizeFromVideo{0};
    };
    PlanePlacement planePlacement() const;
    bool savePlanePlacement() const;
    // Main video fisheye crop (grid mode dome), saved as the "fisheyeCrop" block of a C-Play
    // file once it is set.
    BaseLayer::FisheyeCrop fisheyeCrop() const;
    QList<PlayListItemData::Section> sections() const;

    bool isPlaying() const;
    int index() const;

    QString m_filePath;
    QString m_fileName;
    QString m_fileFolderPath;
    QString m_mediaFile;
    QString m_mediaTitle;
    QString m_listTitle;
    bool m_useListTitle{false};
    double m_duration{0.0};
    double m_listFileStartTime{0.0};
    bool m_useListFileStartTime{false};
    double m_listFileEndTime{0.0};
    bool m_useListFileEndTime{false};
    QString m_separateOverlayFile{QStringLiteral("")};
    QString m_separateAudioFile{QStringLiteral("")};
    int m_eofMode{0};
    int m_transitionMode{0};
    int m_gridToMapOn{-1};
    int m_stereoVideo{-1};
    double m_rotateX{0.0};
    double m_rotateY{0.0};
    double m_rotateZ{0.0};
    bool m_saveOrientation{false};
    PlanePlacement m_planePlacement;
    bool m_savePlanePlacement{false};
    BaseLayer::FisheyeCrop m_fisheyeCrop;
    int m_listStereoMode{0};
    bool m_useListStereoMode{false};
    int m_listGridMode{0};
    bool m_useListGridMode{false};
    QString m_listAudioFile{QStringLiteral("")};
    bool m_useListAudioFile{false};
    QString m_multivideoConfigFile{QStringLiteral("")};
    bool m_useMultivideoConfig{false};
    QList<Section> m_sections;

    bool m_isHovered{false};
    bool m_isPlaying{false};
    int m_index{-1};
};

class PlayListItem : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by PlayListModel")

public:
    explicit PlayListItem(const QString &path, int i = 0, QObject *parent = nullptr);
    PlayListItem(const PlayListItem &);
    PlayListItem(const PlayListItemData &);

    Q_INVOKABLE PlayListItem &operator=(const PlayListItem &);

    Q_INVOKABLE QString filePath() const;
    Q_INVOKABLE void setFilePath(const QString &filePath);

    Q_INVOKABLE QString fileName() const;
    Q_INVOKABLE void setFileName(const QString &fileName);

    Q_INVOKABLE QString fileFolderPath() const;
    Q_INVOKABLE void setFileFolderPath(const QString &folderPath);

    Q_INVOKABLE QString mediaFile() const;
    Q_INVOKABLE void setMediaFile(const QString &title);

    Q_INVOKABLE QString mediaTitle() const;
    Q_INVOKABLE void setMediaTitle(const QString &title);

    Q_INVOKABLE QString listTitle() const;
    Q_INVOKABLE void setListTitle(const QString &title);
    Q_INVOKABLE bool useListTitle() const;
    Q_INVOKABLE void setUseListTitle(bool use);

    Q_INVOKABLE QString durationFormatted() const;
    Q_INVOKABLE double duration() const;
    Q_INVOKABLE void setDuration(double duration);

    Q_INVOKABLE double listFileStartTime() const;
    Q_INVOKABLE void setListFileStartTime(double startTime);
    Q_INVOKABLE bool useListFileStartTime() const;
    Q_INVOKABLE void setUseListFileStartTime(bool use);

    Q_INVOKABLE double listFileEndTime() const;
    Q_INVOKABLE void setListFileEndTime(double endTime);
    Q_INVOKABLE bool useListFileEndTime() const;
    Q_INVOKABLE void setUseListFileEndTime(bool use);

    Q_INVOKABLE int listStereoMode() const;
    Q_INVOKABLE void setListStereoMode(int stereoMode);
    Q_INVOKABLE bool useListStereoMode() const;
    Q_INVOKABLE void setUseListStereoMode(bool use);

    Q_INVOKABLE int listGridMode() const;
    Q_INVOKABLE void setListGridMode(int gridMode);
    Q_INVOKABLE bool useListGridMode() const;
    Q_INVOKABLE void setUseListGridMode(bool use);

    Q_INVOKABLE QString listAudioFile() const;
    Q_INVOKABLE void setListAudioFile(const QString &audioFile);
    Q_INVOKABLE bool useListAudioFile() const;
    Q_INVOKABLE void setUseListAudioFile(bool use);

    Q_INVOKABLE QString multivideoConfigFile() const;
    Q_INVOKABLE void setMultivideoConfigFile(const QString &multivideoConfigFile);
    Q_INVOKABLE bool useMultivideoConfig() const;
    Q_INVOKABLE void setUseMultivideoConfig(bool use);

    Q_INVOKABLE QString separateOverlayFile() const;
    Q_INVOKABLE void setSeparateOverlayFile(const QString &audioFile);

    Q_INVOKABLE QString separateAudioFile() const;
    Q_INVOKABLE void setSeparateAudioFile(const QString &audioFile);

    // 0 = Pause
    // 1 = Continue to next
    // 2 = Loop
    Q_INVOKABLE int eofMode() const;
    Q_INVOKABLE void setEofMode(int eofMode);

    // 0 = Instant
    // 1 = Fade
    Q_INVOKABLE int transitionMode() const;
    Q_INVOKABLE void setTransitionMode(int transitionMode);

    // 0 = Pre-split
    // 1 = Plane
    // 2 = Dome
    // 3 = Sphere EQR
    // 4 = Sphere EAC
    Q_INVOKABLE int gridToMapOn() const;
    Q_INVOKABLE void setGridToMapOn(int gridToMapOn);

    // 0 = 2D (mono)
    // 1 = 3D (side-by-side)
    // 2 = 3D (top-bottom)
    // 3 = 3D (top-bottom-flip)
    Q_INVOKABLE int stereoVideo() const;
    Q_INVOKABLE void setStereoVideo(int stereoVideo);

    Q_INVOKABLE double rotateX() const;
    Q_INVOKABLE void setRotateX(double value);

    Q_INVOKABLE double rotateY() const;
    Q_INVOKABLE void setRotateY(double value);

    Q_INVOKABLE double rotateZ() const;
    Q_INVOKABLE void setRotateZ(double value);

    Q_INVOKABLE bool saveOrientation() const;
    Q_INVOKABLE void setSaveOrientation(bool value);

    // Main video plane placement as a map with the keys azimuth, elevation, distance,
    // horizontal, vertical, width, height and sizeFromVideo (see PlayListItemData::PlanePlacement).
    Q_INVOKABLE QVariantMap planePlacement() const;
    Q_INVOKABLE void setPlanePlacement(const QVariantMap &values);
    PlayListItemData::PlanePlacement planePlacementData() const;
    void setPlanePlacementData(const PlayListItemData::PlanePlacement &values);

    Q_INVOKABLE bool savePlanePlacement() const;
    Q_INVOKABLE void setSavePlanePlacement(bool value);

    BaseLayer::FisheyeCrop fisheyeCropData() const;
    void setFisheyeCropData(const BaseLayer::FisheyeCrop &value);

    Q_INVOKABLE bool isPlaying() const;
    Q_INVOKABLE void setIsPlaying(bool isPlaying);

    Q_INVOKABLE void addSection(QString title, double startTime, double endTime, int eosMode);
    Q_INVOKABLE void addSection(QString title, QString startTime, QString endTime, int eosMode);
    Q_INVOKABLE void removeSection(int i);
    Q_INVOKABLE void replaceSection(int i, QString title, double startTime, double endTime, int eosMode);
    Q_INVOKABLE void replaceSection(int i, QString title, QString startTime, QString endTime, int eosMode);
    Q_INVOKABLE void moveSection(int from, int to);
    Q_INVOKABLE QString sectionTitle(int i) const;
    Q_INVOKABLE double sectionStartTime(int i) const;
    Q_INVOKABLE double sectionEndTime(int i) const;
    Q_INVOKABLE int sectionEOSMode(int i) const;
    Q_INVOKABLE int numberOfSections() const;
    Q_INVOKABLE const PlayListItemData::Section &getSection(int i) const;
    Q_INVOKABLE QList<PlayListItemData::Section> sections();

    Q_INVOKABLE bool isSectionPlaying(int index) const;
    Q_INVOKABLE void setIsSectionPlaying(int index, bool isPlaying);

    Q_INVOKABLE int index() const;
    Q_INVOKABLE void setIndex(int index);

    Q_INVOKABLE QString makePathRelativeTo(const QString &filePath, const QStringList &pathsToConsider) const;
    Q_INVOKABLE bool saveAsJSONPlayFile(const QString &path) const;
    // The item as saved in a *.cplayfile, with paths relative to pathsToConsider where possible.
    QJsonDocument asJSONPlayFileDocument(const QStringList &pathsToConsider) const;

    void asJSON(QJsonObject& obj);

    PlayListItemData data() const;
    void setData(PlayListItemData d);
    void updateToNewFile(const QString &path);
    void loadDetailsFromDisk();

    // Where the files named in the C-Play file playFile are searched for.
    static QStringList searchPathsFor(const QString &playFile);
    // The media files named in playFile that are not found, as written there. Loading leaves them out.
    static QStringList missingFilesIn(const QString &playFile, const QStringList &searchPaths);
    bool hasDescriptionFile();

    // Set for media files dropped on the playlist: the grid mode is guessed from the
    // video size the first time the item is played. Not part of the saved data.
    bool guessGridModeOnLoad() const;
    void setGuessGridModeOnLoad(bool guess);

private:
    void loadJSONPlayfile();
    void loadUniviewFDV();
    // A *.cplaymulti entry: marks it as a multi-video composition and reads the master reference file.
    void loadMultiVideoComposition();

    bool m_hasDescriptionFile = false;
    bool m_guessGridModeOnLoad{false};
    PlayListItemData m_data;

    QString checkAndCorrectPath(const QString &filePath, const QStringList &searchPaths);
};

#endif // PLAYLISTITEM_H
