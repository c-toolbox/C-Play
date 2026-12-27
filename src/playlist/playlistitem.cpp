/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "playlistitem.h"
#include "_debug.h"
#include "locationsettings.h"
#include "layers/baselayer.h"
#include "utils/fisheyecrop.h"
#include "utils/pathutils.h"
#include "utils/jsonfile.h"
#include "utils/textencoding.h"
#include <algorithm>

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>

QString PlayListItemData::filePath() const {
    return m_filePath;
}

QString PlayListItemData::fileName() const {
    return m_fileName;
}

QString PlayListItemData::fileFolderPath() const {
    return m_fileFolderPath;
}

QString PlayListItemData::mediaFile() const {
    return m_mediaFile;
}

QString PlayListItemData::mediaTitle() const {
    return m_mediaTitle;
}

QString PlayListItemData::listTitle() const {
    return m_listTitle;
}

bool PlayListItemData::useListTitle() const {
    return m_useListTitle;
}

double PlayListItemData::duration() const {
    return m_duration;
}

double PlayListItemData::listFileStartTime() const {
    return m_listFileStartTime;
}

bool PlayListItemData::useListFileStartTime() const {
    return m_useListFileStartTime;
}

double PlayListItemData::listFileEndTime() const {
    return m_listFileEndTime;
}

bool PlayListItemData::useListFileEndTime() const {
    return m_useListFileEndTime;
}

int PlayListItemData::listStereoMode() const {
    return m_listStereoMode;
}

bool PlayListItemData::useListStereoMode() const {
    return m_useListStereoMode;
}

int PlayListItemData::listGridMode() const {
    return m_listGridMode;
}

bool PlayListItemData::useListGridMode() const {
    return m_useListGridMode;
}

QString PlayListItemData::listAudioFile() const {
    return m_listAudioFile;
}

bool PlayListItemData::useListAudioFile() const {
    return m_useListAudioFile;
}

QString PlayListItemData::separateOverlayFile() const {
    return m_separateOverlayFile;
}

QString PlayListItemData::separateAudioFile() const {
    return m_separateAudioFile;
}

int PlayListItemData::eofMode() const {
    return m_eofMode;
}

int PlayListItemData::transitionMode() const {
    return m_transitionMode;
}

int PlayListItemData::gridToMapOn() const {
    return m_gridToMapOn;
}

int PlayListItemData::stereoVideo() const {
    return m_stereoVideo;
}

double PlayListItemData::rotateX() const {
    return m_rotateX;
}

double PlayListItemData::rotateY() const {
    return m_rotateY;
}

double PlayListItemData::rotateZ() const {
    return m_rotateZ;
}

bool PlayListItemData::saveOrientation() const {
    return m_saveOrientation;
}

PlayListItemData::PlanePlacement PlayListItemData::planePlacement() const {
    return m_planePlacement;
}

bool PlayListItemData::savePlanePlacement() const {
    return m_savePlanePlacement;
}

BaseLayer::FisheyeCrop PlayListItemData::fisheyeCrop() const {
    return m_fisheyeCrop;
}

namespace {
// The "plane" block of a C-Play file: where the main video plane is placed when the grid is
// "plane". Keys match the plane values of flat layers in presentations.
QJsonObject planePlacementToJson(const PlayListItemData::PlanePlacement &p) {
    QJsonObject o;
    o.insert(QStringLiteral("azimuth"), p.azimuth);
    o.insert(QStringLiteral("elevation"), p.elevation);
    o.insert(QStringLiteral("distance"), p.distance);
    o.insert(QStringLiteral("horizontal"), p.horizontal);
    o.insert(QStringLiteral("vertical"), p.vertical);
    o.insert(QStringLiteral("width"), p.width);
    o.insert(QStringLiteral("height"), p.height);
    o.insert(QStringLiteral("size_from_video"), p.sizeFromVideo);
    return o;
}

PlayListItemData::PlanePlacement planePlacementFromJson(const QJsonObject &o, PlayListItemData::PlanePlacement p) {
    p.azimuth = o.value(QStringLiteral("azimuth")).toDouble(p.azimuth);
    p.elevation = o.value(QStringLiteral("elevation")).toDouble(p.elevation);
    p.distance = o.value(QStringLiteral("distance")).toDouble(p.distance);
    p.horizontal = o.value(QStringLiteral("horizontal")).toDouble(p.horizontal);
    p.vertical = o.value(QStringLiteral("vertical")).toDouble(p.vertical);
    p.width = o.value(QStringLiteral("width")).toDouble(p.width);
    p.height = o.value(QStringLiteral("height")).toDouble(p.height);
    p.sizeFromVideo = std::clamp(o.value(QStringLiteral("size_from_video")).toInt(p.sizeFromVideo), 0, 2);
    return p;
}
} // namespace

QList<PlayListItemData::Section> PlayListItemData::sections() const {
    return m_sections;
}

bool PlayListItemData::isPlaying() const {
    return m_isPlaying;
}

int PlayListItemData::index() const {
    return m_index;
}

PlayListItem::PlayListItem(const QString &path, int i, QObject *parent)
    : QObject(parent) {
    updateToNewFile(path);
    setIndex(i);
}

PlayListItem::PlayListItem(const PlayListItem &p1) {
    setData(p1.data());
}

PlayListItem::PlayListItem(const PlayListItemData &d) {
    setData(d);
}

PlayListItem &PlayListItem::operator=(const PlayListItem &p1) {
    setData(p1.data());
    return *this;
}

QString PlayListItem::filePath() const {
    return m_data.m_filePath;
}

void PlayListItem::setFilePath(const QString &filePath) {
    m_data.m_filePath = filePath;
}

QString PlayListItem::fileName() const {
    return m_data.m_fileName;
}

void PlayListItem::setFileName(const QString &fileName) {
    m_data.m_fileName = fileName;
}

QString PlayListItem::fileFolderPath() const {
    return m_data.m_fileFolderPath;
}

void PlayListItem::setFileFolderPath(const QString &folderPath) {
    m_data.m_fileFolderPath = folderPath;
}

QString PlayListItem::mediaFile() const {
    return m_data.m_mediaFile;
}

void PlayListItem::setMediaFile(const QString &file) {
    m_data.m_mediaFile = file;
}

QString PlayListItem::mediaTitle() const {
    return m_data.m_mediaTitle;
}

void PlayListItem::setMediaTitle(const QString &title) {
    m_data.m_mediaTitle = title;
}

QString PlayListItem::listTitle() const {
    return m_data.m_listTitle;
}

void PlayListItem::setListTitle(const QString &title) {
    m_data.m_listTitle = title;
}

bool PlayListItem::useListTitle() const {
    return m_data.m_useListTitle;
}

void PlayListItem::setUseListTitle(bool use) {
    m_data.m_useListTitle = use;
}

QString PlayListItem::durationFormatted() const {
    QTime t(0, 0, 0);
    QString formattedTime = t.addSecs(static_cast<qint64>(m_data.m_duration)).toString(QStringLiteral("hh:mm:ss"));
    return formattedTime;
}

double PlayListItem::duration() const {
    return m_data.m_duration;
}

void PlayListItem::setDuration(double duration) {
    m_data.m_duration = duration;
}

double PlayListItem::listFileStartTime() const {
    return m_data.m_listFileStartTime;
}

void PlayListItem::setListFileStartTime(double startTime) {
    m_data.m_listFileStartTime = startTime;
}

bool PlayListItem::useListFileStartTime() const {
    return m_data.m_useListFileStartTime;
}

void PlayListItem::setUseListFileStartTime(bool use) {
    m_data.m_useListFileStartTime = use;
}

double PlayListItem::listFileEndTime() const {
    return m_data.m_listFileEndTime;
}

void PlayListItem::setListFileEndTime(double endTime) {
    m_data.m_listFileEndTime = endTime;
}

bool PlayListItem::useListFileEndTime() const {
    return m_data.m_useListFileEndTime;
}

void PlayListItem::setUseListFileEndTime(bool use) {
    m_data.m_useListFileEndTime = use;
}

int PlayListItem::listStereoMode() const {
    return m_data.m_listStereoMode;
}

void PlayListItem::setListStereoMode(int stereoMode) {
    m_data.m_listStereoMode = stereoMode;
}

bool PlayListItem::useListStereoMode() const {
    return m_data.m_useListStereoMode;
}

void PlayListItem::setUseListStereoMode(bool use) {
    m_data.m_useListStereoMode = use;
}

int PlayListItem::listGridMode() const {
    return m_data.m_listGridMode;
}

void PlayListItem::setListGridMode(int gridMode) {
    m_data.m_listGridMode = gridMode;
}

bool PlayListItem::useListGridMode() const {
    return m_data.m_useListGridMode;
}

void PlayListItem::setUseListGridMode(bool use) {
    m_data.m_useListGridMode = use;
}

QString PlayListItem::listAudioFile() const {
    return m_data.m_listAudioFile;
}

void PlayListItem::setListAudioFile(const QString &audioFile) {
    m_data.m_listAudioFile = audioFile;
}

bool PlayListItem::useListAudioFile() const {
    return m_data.m_useListAudioFile;
}

void PlayListItem::setUseListAudioFile(bool use) {
    m_data.m_useListAudioFile = use;
}

QString PlayListItem::multivideoConfigFile() const {
    return m_data.m_multivideoConfigFile;
}

void PlayListItem::setMultivideoConfigFile(const QString &multivideoConfigFile) {
    m_data.m_multivideoConfigFile = multivideoConfigFile;
}

bool PlayListItem::useMultivideoConfig() const {
    return m_data.m_useMultivideoConfig;
}

void PlayListItem::setUseMultivideoConfig(bool use) {
    m_data.m_useMultivideoConfig = use;
}

QString PlayListItem::separateOverlayFile() const {
    return m_data.m_separateOverlayFile;
}

void PlayListItem::setSeparateOverlayFile(const QString &overlayFile) {
    m_data.m_separateOverlayFile = overlayFile;
}

QString PlayListItem::separateAudioFile() const {
    return m_data.m_separateAudioFile;
}

void PlayListItem::setSeparateAudioFile(const QString &audioFile) {
    m_data.m_separateAudioFile = audioFile;
}

int PlayListItem::eofMode() const {
    return m_data.m_eofMode;
}

void PlayListItem::setEofMode(int eofMode) {
    m_data.m_eofMode = eofMode;
}

int PlayListItem::transitionMode() const {
    return m_data.m_transitionMode;
}

void PlayListItem::setTransitionMode(int transitionMode) {
    m_data.m_transitionMode = transitionMode;
}

int PlayListItem::gridToMapOn() const {
    return m_data.m_gridToMapOn;
}

void PlayListItem::setGridToMapOn(int gridToMapOn) {
    m_data.m_gridToMapOn = gridToMapOn;
}

int PlayListItem::stereoVideo() const {
    return m_data.m_stereoVideo;
}

void PlayListItem::setStereoVideo(int stereoVideo) {
    m_data.m_stereoVideo = stereoVideo;
}

double PlayListItem::rotateX() const {
    return m_data.m_rotateX;
}

void PlayListItem::setRotateX(double value) {
    m_data.m_rotateX = value;
}

double PlayListItem::rotateY() const {
    return m_data.m_rotateY;
}

void PlayListItem::setRotateY(double value) {
    m_data.m_rotateY = value;
}

double PlayListItem::rotateZ() const {
    return m_data.m_rotateZ;
}

void PlayListItem::setRotateZ(double value) {
    m_data.m_rotateZ = value;
}

bool PlayListItem::saveOrientation() const {
    return m_data.m_saveOrientation;
}

void PlayListItem::setSaveOrientation(bool value) {
    m_data.m_saveOrientation = value;
}

QVariantMap PlayListItem::planePlacement() const {
    const auto &p = m_data.m_planePlacement;
    return {{QStringLiteral("azimuth"), p.azimuth},
            {QStringLiteral("elevation"), p.elevation},
            {QStringLiteral("distance"), p.distance},
            {QStringLiteral("horizontal"), p.horizontal},
            {QStringLiteral("vertical"), p.vertical},
            {QStringLiteral("width"), p.width},
            {QStringLiteral("height"), p.height},
            {QStringLiteral("sizeFromVideo"), p.sizeFromVideo}};
}

void PlayListItem::setPlanePlacement(const QVariantMap &values) {
    auto &p = m_data.m_planePlacement;
    p.azimuth = values.value(QStringLiteral("azimuth"), p.azimuth).toDouble();
    p.elevation = values.value(QStringLiteral("elevation"), p.elevation).toDouble();
    p.distance = values.value(QStringLiteral("distance"), p.distance).toDouble();
    p.horizontal = values.value(QStringLiteral("horizontal"), p.horizontal).toDouble();
    p.vertical = values.value(QStringLiteral("vertical"), p.vertical).toDouble();
    p.width = values.value(QStringLiteral("width"), p.width).toDouble();
    p.height = values.value(QStringLiteral("height"), p.height).toDouble();
    p.sizeFromVideo = values.value(QStringLiteral("sizeFromVideo"), p.sizeFromVideo).toInt();
}

PlayListItemData::PlanePlacement PlayListItem::planePlacementData() const {
    return m_data.m_planePlacement;
}

void PlayListItem::setPlanePlacementData(const PlayListItemData::PlanePlacement &values) {
    m_data.m_planePlacement = values;
}

bool PlayListItem::savePlanePlacement() const {
    return m_data.m_savePlanePlacement;
}

void PlayListItem::setSavePlanePlacement(bool value) {
    m_data.m_savePlanePlacement = value;
}

BaseLayer::FisheyeCrop PlayListItem::fisheyeCropData() const {
    return m_data.m_fisheyeCrop;
}

void PlayListItem::setFisheyeCropData(const BaseLayer::FisheyeCrop &value) {
    m_data.m_fisheyeCrop = value;
}

bool PlayListItem::isPlaying() const {
    return m_data.m_isPlaying;
}

void PlayListItem::setIsPlaying(bool isPlaying) {
    m_data.m_isPlaying = isPlaying;
}

void PlayListItem::addSection(QString title, double startTime, double endTime, int eosMode) {
    m_data.m_sections.append(PlayListItemData::Section(title, startTime, endTime, eosMode));
}

void PlayListItem::addSection(QString title, QString startTime, QString endTime, int eosMode) {
    QTime start = QTime::fromString(startTime, QStringLiteral("hh:mm:ss"));
    QTime end = QTime::fromString(endTime, QStringLiteral("hh:mm:ss"));
    QTime zero = QTime(0, 0);
    addSection(title, double(zero.msecsTo(start)) / 1000.0, double(zero.msecsTo(end)) / 1000.0, eosMode);
}

void PlayListItem::removeSection(int i) {
    if (i < 0 || i >= m_data.m_sections.size())
        return;

    m_data.m_sections.removeAt(i);
}

void PlayListItem::replaceSection(int i, QString title, double startTime, double endTime, int eosMode) {
    if (i < 0 || i >= m_data.m_sections.size())
        return;

    m_data.m_sections.replace(i, PlayListItemData::Section(title, startTime, endTime, eosMode));
}

void PlayListItem::replaceSection(int i, QString title, QString startTime, QString endTime, int eosMode) {
    if (i < 0 || i >= m_data.m_sections.size())
        return;

    QTime start = QTime::fromString(startTime, QStringLiteral("hh:mm:ss"));
    QTime end = QTime::fromString(endTime, QStringLiteral("hh:mm:ss"));
    QTime zero = QTime(0, 0);
    replaceSection(i, title, double(zero.msecsTo(start)) / 1000.0, double(zero.msecsTo(end)) / 1000.0, eosMode);
}

void PlayListItem::moveSection(int from, int to) {
    if (from < 0 || from >= m_data.m_sections.size() ||
        to < 0 || to >= m_data.m_sections.size())
        return;

    m_data.m_sections.move(from, to);
}

QString PlayListItem::sectionTitle(int i) const {
    if (i < 0 || i >= m_data.m_sections.size())
        return QStringLiteral("");

    return m_data.m_sections.at(i).title;
}

double PlayListItem::sectionStartTime(int i) const {
    if (i < 0 || i >= m_data.m_sections.size())
        return 0;

    return m_data.m_sections.at(i).startTime;
}

double PlayListItem::sectionEndTime(int i) const {
    if (i < 0 || i >= m_data.m_sections.size())
        return 0;

    return m_data.m_sections.at(i).endTime;
}

int PlayListItem::sectionEOSMode(int i) const {
    if (i < 0 || i >= m_data.m_sections.size())
        return 0;

    return m_data.m_sections.at(i).eosMode;
}

int PlayListItem::numberOfSections() const {
    return m_data.m_sections.size();
}

const PlayListItemData::Section &PlayListItem::getSection(int i) const {
    return m_data.m_sections.at(i);
}

QList<PlayListItemData::Section> PlayListItem::sections() {
    return m_data.m_sections;
}

bool PlayListItem::isSectionPlaying(int index) const {
    if (index < 0 || index >= m_data.m_sections.size())
        return false;

    return m_data.m_sections[index].isPlaying;
}

void PlayListItem::setIsSectionPlaying(int index, bool isPlaying) {
    if (index < 0 || index >= m_data.m_sections.size())
        return;

    m_data.m_sections[index].isPlaying = isPlaying;
}

int PlayListItem::index() const {
    return m_data.m_index;
}

void PlayListItem::setIndex(int index) {
    m_data.m_index = index;
}

QString PlayListItem::makePathRelativeTo(const QString &filePath, const QStringList &pathsToConsider) const {
    return PathUtils::makePathRelativeTo(filePath, pathsToConsider);
}

QJsonDocument PlayListItem::asJSONPlayFileDocument(const QStringList &pathsToConsider) const {
    QJsonDocument doc;
    QJsonObject obj = doc.object();

    obj.insert(QStringLiteral("video"), makePathRelativeTo(mediaFile(), pathsToConsider));

    if (!separateOverlayFile().isEmpty())
        obj.insert(QStringLiteral("overlay"), makePathRelativeTo(separateOverlayFile(), pathsToConsider));

    if (!separateAudioFile().isEmpty())
        obj.insert(QStringLiteral("audio"), makePathRelativeTo(separateAudioFile(), pathsToConsider));

    if (useMultivideoConfig() && !multivideoConfigFile().isEmpty()) {
        obj.insert(QStringLiteral("multivideo"), makePathRelativeTo(multivideoConfigFile(), pathsToConsider));
    }

    if (!mediaTitle().isEmpty())
        obj.insert(QStringLiteral("title"), mediaTitle());

    obj.insert(QStringLiteral("duration"), duration());

    QString grid;
    int gridIdx = gridToMapOn();
    if (gridIdx == BaseLayer::GridMode::Plane) {
        grid = QStringLiteral("plane");
    }
    else if (gridIdx == BaseLayer::GridMode::Dome) {
        grid = QStringLiteral("dome");
    }
    else if (gridIdx == BaseLayer::GridMode::Sphere_EQR) {
        grid = QStringLiteral("sphere-eqr");
    }
    else if (gridIdx == BaseLayer::GridMode::Sphere_EAC) {
        grid = QStringLiteral("sphere-eac");
    } else { // 0
        grid = QStringLiteral("pre-split");
    }
    obj.insert(QStringLiteral("grid"), grid);

    QString sv;
    int stereoVideoIdx = stereoVideo();
    if (stereoVideoIdx == 1) {
        sv = QStringLiteral("side-by-side");
    } else if (stereoVideoIdx == 2) {
        sv = QStringLiteral("top-bottom");
    } else if (stereoVideoIdx == 3) {
        sv = QStringLiteral("top-bottom-flip");
    } else { // 0
        sv = QStringLiteral("no");
    }
    obj.insert(QStringLiteral("stereoscopic"), sv);

    if (m_data.m_saveOrientation && gridIdx >= BaseLayer::GridMode::Dome) {
        QJsonObject rotationObj;
        rotationObj.insert(QStringLiteral("yaw"), m_data.m_rotateY);
        if (gridIdx > BaseLayer::GridMode::Dome) {
            rotationObj.insert(QStringLiteral("pitch"), m_data.m_rotateX);
            rotationObj.insert(QStringLiteral("roll"), m_data.m_rotateZ);
        }
        obj.insert(QStringLiteral("orientation"), rotationObj);
    }

    if (m_data.m_savePlanePlacement && gridIdx == BaseLayer::GridMode::Plane)
        obj.insert(QStringLiteral("plane"), planePlacementToJson(m_data.m_planePlacement));

    if (gridIdx == BaseLayer::GridMode::Dome && FisheyeCropUtils::isSet(m_data.m_fisheyeCrop))
        obj.insert(QStringLiteral("fisheyeCrop"), FisheyeCropUtils::toJson(m_data.m_fisheyeCrop));

    QJsonArray sectionsArray;
    for (int i = 0; i < m_data.m_sections.size(); i++) {
        QJsonObject item_data;

        int eosMode = m_data.m_sections[i].eosMode;
        QString eosModeText;
        switch (eosMode) {
        case 1:
            eosModeText = QStringLiteral("fade_out");
            break;
        case 2:
            eosModeText = QStringLiteral("continue");
            break;
        case 3:
            eosModeText = QStringLiteral("next");
            break;
        case 4:
            eosModeText = QStringLiteral("loop");
            break;
        default:
            eosModeText = QStringLiteral("pause");
            break;
        }

        item_data.insert(QStringLiteral("section_title"), QJsonValue(m_data.m_sections[i].title));
        item_data.insert(QStringLiteral("time_begin"), QJsonValue(m_data.m_sections[i].startTime));
        item_data.insert(QStringLiteral("time_end"), QJsonValue(m_data.m_sections[i].endTime));
        item_data.insert(QStringLiteral("transition_at_end"), QJsonValue(eosModeText));

        sectionsArray.push_back(QJsonValue(item_data));
    }
    if (!sectionsArray.isEmpty())
        obj.insert(QStringLiteral("video_sections"), QJsonValue(sectionsArray));

    doc.setObject(obj);
    return doc;
}

bool PlayListItem::saveAsJSONPlayFile(const QString &path) const {
    QString fileToSave = PathUtils::toLocalPath(path);
    QFileInfo fileToSaveInfo(fileToSave);

    QStringList pathsToConsider;
    pathsToConsider.append(LocationSettings::cPlayMediaLocation());
    pathsToConsider.append(fileToSaveInfo.absoluteDir().absolutePath());

    return JsonFile::save(fileToSave, asJSONPlayFileDocument(pathsToConsider));
}

void PlayListItem::asJSON(QJsonObject& obj) {
    obj.insert(QStringLiteral("video"), mediaFile());

    if (!separateOverlayFile().isEmpty())
        obj.insert(QStringLiteral("overlay"), separateOverlayFile());

    if (!separateAudioFile().isEmpty())
        obj.insert(QStringLiteral("audio"), separateAudioFile());

    if (useMultivideoConfig() && !multivideoConfigFile().isEmpty()) {
        obj.insert(QStringLiteral("multivideo"), multivideoConfigFile());
    }

    if (!mediaTitle().isEmpty())
        obj.insert(QStringLiteral("title"), mediaTitle());

    obj.insert(QStringLiteral("duration"), duration());

    QString grid;
    int gridIdx = gridToMapOn();
    if (gridIdx == BaseLayer::GridMode::Plane) {
        grid = QStringLiteral("plane");
    }
    else if (gridIdx == BaseLayer::GridMode::Dome) {
        grid = QStringLiteral("dome");
    }
    else if (gridIdx == BaseLayer::GridMode::Sphere_EQR) {
        grid = QStringLiteral("sphere-eqr");
    }
    else if (gridIdx == BaseLayer::GridMode::Sphere_EAC) {
        grid = QStringLiteral("sphere-eac");
    }
    else { // 0
        grid = QStringLiteral("pre-split");
    }
    obj.insert(QStringLiteral("grid"), grid);

    QString sv;
    int stereoVideoIdx = stereoVideo();
    if (stereoVideoIdx == 1) {
        sv = QStringLiteral("side-by-side");
    }
    else if (stereoVideoIdx == 2) {
        sv = QStringLiteral("top-bottom");
    }
    else if (stereoVideoIdx == 3) {
        sv = QStringLiteral("top-bottom-flip");
    }
    else { // 0
        sv = QStringLiteral("no");
    }
    obj.insert(QStringLiteral("stereoscopic"), sv);

    if (m_data.m_saveOrientation && gridIdx >= BaseLayer::GridMode::Dome) {
        QJsonObject rotationObj;
        rotationObj.insert(QStringLiteral("pitch"), m_data.m_rotateX);
        rotationObj.insert(QStringLiteral("yaw"), m_data.m_rotateY);
        rotationObj.insert(QStringLiteral("roll"), m_data.m_rotateZ);
        obj.insert(QStringLiteral("orientation"), rotationObj);
    }

    if (m_data.m_savePlanePlacement && gridIdx == BaseLayer::GridMode::Plane)
        obj.insert(QStringLiteral("plane"), planePlacementToJson(m_data.m_planePlacement));

    if (gridIdx == BaseLayer::GridMode::Dome && FisheyeCropUtils::isSet(m_data.m_fisheyeCrop))
        obj.insert(QStringLiteral("fisheyeCrop"), FisheyeCropUtils::toJson(m_data.m_fisheyeCrop));

    QJsonArray sectionsArray;
    for (int i = 0; i < m_data.m_sections.size(); i++) {
        QJsonObject item_data;

        int eosMode = m_data.m_sections[i].eosMode;
        QString eosModeText;
        switch (eosMode) {
        case 1:
            eosModeText = QStringLiteral("fade_out");
            break;
        case 2:
            eosModeText = QStringLiteral("continue");
            break;
        case 3:
            eosModeText = QStringLiteral("next");
            break;
        case 4:
            eosModeText = QStringLiteral("loop");
            break;
        default:
            eosModeText = QStringLiteral("pause");
            break;
        }

        item_data.insert(QStringLiteral("section_title"), QJsonValue(m_data.m_sections[i].title));
        item_data.insert(QStringLiteral("time_begin"), QJsonValue(m_data.m_sections[i].startTime));
        item_data.insert(QStringLiteral("time_end"), QJsonValue(m_data.m_sections[i].endTime));
        item_data.insert(QStringLiteral("transition_at_end"), QJsonValue(eosModeText));

        sectionsArray.push_back(QJsonValue(item_data));
    }
    if (!sectionsArray.isEmpty())
        obj.insert(QStringLiteral("video_sections"), QJsonValue(sectionsArray));
}

PlayListItemData PlayListItem::data() const {
    return m_data;
}

void PlayListItem::setData(PlayListItemData d) {
    m_data = d;
}

void PlayListItem::updateToNewFile(const QString &path) {
    QUrl url(path);

    if (url.scheme().startsWith(QStringLiteral("http"))) {
        setFilePath(url.toString());
        setFileName(QStringLiteral(""));
        setFileFolderPath(QStringLiteral(""));
        setMediaFile(url.toString());
    } else {
        QFileInfo fileInfo(path);
        setFileName(fileInfo.fileName());
        setFilePath(fileInfo.absoluteFilePath());
        setFileFolderPath(fileInfo.absolutePath());
        setMediaFile(fileInfo.absoluteFilePath());
    }
    setSeparateOverlayFile(QStringLiteral(""));
    setSeparateAudioFile(QStringLiteral(""));
    m_hasDescriptionFile = false;
}

void PlayListItem::loadDetailsFromDisk() {
    QFileInfo checkedFilePathInfo(filePath());
    const QString fileExt = checkedFilePathInfo.suffix().toLower();

    m_hasDescriptionFile = false;

    if (fileExt == QStringLiteral("cplayfile") || fileExt == QStringLiteral("cplay_file")) {
        loadJSONPlayfile();
    } else if (fileExt == QStringLiteral("fdv")) {
        loadUniviewFDV();
    } else if (fileExt == QStringLiteral("cplaymulti")) {
        loadMultiVideoComposition();
    }
}

void PlayListItem::loadMultiVideoComposition() {
    // The entry is the composition itself: playing it starts the composition, and the media
    // file is the master reference (for display and metadata). Nothing is loaded here.
    setMultivideoConfigFile(filePath());
    setUseMultivideoConfig(true);
    m_hasDescriptionFile = true;

    QFile f(filePath());
    if (!f.open(QIODevice::ReadOnly)) {
        qDebug() << QStringLiteral("Failed to open multi-video composition ") << filePath();
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(TextEncoding::toUtf8(f.readAll()));
    f.close();
    const QJsonObject master = doc.object().value(QStringLiteral("master")).toObject();

    // The master preview's modes, shown in the playlist (same names as in MpvObject::loadMultiVideo).
    const QString grid = master.value(QStringLiteral("gridMode")).toString();
    const QStringList grids{QStringLiteral("None"), QStringLiteral("Plane"), QStringLiteral("Dome"),
                            QStringLiteral("Sphere_EQR"), QStringLiteral("Sphere_EAC")};
    if (grids.contains(grid))
        setGridToMapOn(static_cast<int>(grids.indexOf(grid)));
    const QString stereo = master.value(QStringLiteral("stereoMode")).toString();
    const QStringList stereos{QStringLiteral("No_2D"), QStringLiteral("SBS_3D"), QStringLiteral("TB_3D"),
                              QStringLiteral("TBF_3D")};
    if (stereos.contains(stereo))
        setStereoVideo(static_cast<int>(stereos.indexOf(stereo)));

    const QString masterFile = master.value(QStringLiteral("file")).toString();
    if (masterFile.isEmpty())
        return;

    const QFileInfo jsonFileInfo(filePath());
    QStringList fileSearchPaths;
    fileSearchPaths.append(jsonFileInfo.absoluteDir().absolutePath());
    fileSearchPaths.append(LocationSettings::cPlayMediaLocation());
    fileSearchPaths.append(LocationSettings::cPlayFileLocation());
    fileSearchPaths.append(LocationSettings::univiewVideoLocation());
    const QString masterPath = checkAndCorrectPath(masterFile, fileSearchPaths);
    if (!masterPath.isEmpty())
        setMediaFile(masterPath);
}

bool PlayListItem::hasDescriptionFile() {
    return m_hasDescriptionFile;
}

bool PlayListItem::guessGridModeOnLoad() const {
    return m_guessGridModeOnLoad;
}

void PlayListItem::setGuessGridModeOnLoad(bool guess) {
    m_guessGridModeOnLoad = guess;
}

QStringList PlayListItem::searchPathsFor(const QString &playFile) {
    return {QFileInfo(playFile).absoluteDir().absolutePath(), LocationSettings::cPlayMediaLocation(),
            LocationSettings::cPlayFileLocation(), LocationSettings::univiewVideoLocation()};
}

QStringList PlayListItem::missingFilesIn(const QString &playFile, const QStringList &searchPaths) {
    QFile f(playFile);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject obj = QJsonDocument::fromJson(TextEncoding::toUtf8(f.readAll())).object();
    QStringList missing;
    for (const auto &key : {QStringLiteral("video"), QStringLiteral("overlay"), QStringLiteral("audio"), QStringLiteral("multivideo")}) {
        const QString file = obj.value(key).toString();
        if (!file.isEmpty() && !file.contains(QStringLiteral("://")) && PathUtils::checkAndCorrectPath(file, searchPaths).isEmpty())
            missing.append(file);
    }
    return missing;
}

void PlayListItem::loadJSONPlayfile() {
    QFileInfo jsonFileInfo(filePath());
    if (!jsonFileInfo.exists()) {
        qDebug() << QStringLiteral("C-play file ") << filePath() << QStringLiteral(" did not exist.");
        return;
    }

    QFile f(filePath());
    if(!f.open(QIODevice::ReadOnly)) {
        qDebug() << QStringLiteral("Failed to open C-play file ") << filePath();
        return;
    }
    const auto doc = QJsonDocument::fromJson(TextEncoding::toUtf8(f.readAll()));
    if (!doc.isObject() || f.error() != QFileDevice::NoError) {
        qDebug() << QStringLiteral("Parsing C-play file failed: ") << filePath();
        return;
    }

    QJsonObject obj = doc.object();

    const QStringList fileSearchPaths = searchPathsFor(filePath());

    // A re-read replaces file-derived fields, including optional keys that were
    // removed. Keep playlist overrides, the item's identity and playing state.
    m_data.m_mediaFile = filePath();
    m_data.m_mediaTitle.clear();
    m_data.m_duration = 0.0;
    m_data.m_separateAudioFile.clear();
    m_data.m_separateOverlayFile.clear();
    m_data.m_gridToMapOn = -1;
    m_data.m_stereoVideo = -1;
    m_data.m_rotateX = m_data.m_rotateY = m_data.m_rotateZ = 0.0;
    m_data.m_saveOrientation = false;
    m_data.m_planePlacement = {};
    m_data.m_savePlanePlacement = false;
    m_data.m_fisheyeCrop = {};
    m_data.m_multivideoConfigFile.clear();
    m_data.m_useMultivideoConfig = false;
    m_data.m_sections.clear();

    if (obj.contains(QStringLiteral("video"))) {
        QString videoFile = obj.value(QStringLiteral("video")).toString();
        QString videoFilePath = checkAndCorrectPath(videoFile, fileSearchPaths);
        // Kept when not found, as the drive or folder may only be unavailable right now: saving
        // the C-Play file must not lose the video. The same goes for the overlay and the audio.
        if (videoFilePath.isEmpty())
            videoFilePath = PathUtils::toLocalPath(videoFile);
        if (!videoFilePath.isEmpty())
            setMediaFile(videoFilePath);
    } else if (obj.contains(QStringLiteral("stream"))) {
        QString streamPath = obj.value(QStringLiteral("stream")).toString();
        if (!streamPath.isEmpty())
            setMediaFile(streamPath);
    }

    if (obj.contains(QStringLiteral("overlay"))) {
        QString overlayFile = obj.value(QStringLiteral("overlay")).toString();
        QString overlayFilePath = checkAndCorrectPath(overlayFile, fileSearchPaths);
        setSeparateOverlayFile(overlayFilePath.isEmpty() ? PathUtils::toLocalPath(overlayFile) : overlayFilePath);
    }

    if (obj.contains(QStringLiteral("audio"))) {
        QString audioFile = obj.value(QStringLiteral("audio")).toString();
        QString audioFilePath = checkAndCorrectPath(audioFile, fileSearchPaths);
        setSeparateAudioFile(audioFilePath.isEmpty() ? PathUtils::toLocalPath(audioFile) : audioFilePath);
    }

    if (obj.contains(QStringLiteral("title"))) {
        QString title = obj.value(QStringLiteral("title")).toString();
        setMediaTitle(title);
    }

    if (obj.contains(QStringLiteral("duration"))) {
        double duration = obj.value(QStringLiteral("duration")).toDouble();
        setDuration(duration);
    }

    if (obj.contains(QStringLiteral("grid"))) {
        QString grid = obj.value(QStringLiteral("grid")).toString();
        if (grid == QStringLiteral("none")) {
            setGridToMapOn(BaseLayer::GridMode::None);
        } else if (grid == QStringLiteral("pre-split")) {
            setGridToMapOn(BaseLayer::GridMode::None);
        } else if (grid == QStringLiteral("plane")) {
            setGridToMapOn(BaseLayer::GridMode::Plane);
        } else if (grid == QStringLiteral("flat")) {
            setGridToMapOn(BaseLayer::GridMode::Plane);
        } else if (grid == QStringLiteral("dome")) {
            setGridToMapOn(BaseLayer::GridMode::Dome);
        } else if (grid == QStringLiteral("sphere")) {
            setGridToMapOn(BaseLayer::GridMode::Sphere_EQR);
        } else if (grid == QStringLiteral("eqr")) {
            setGridToMapOn(BaseLayer::GridMode::Sphere_EQR);
        } else if (grid == QStringLiteral("sphere-eqr")) {
            setGridToMapOn(BaseLayer::GridMode::Sphere_EQR);
        } else if (grid == QStringLiteral("eac")) {
            setGridToMapOn(BaseLayer::GridMode::Sphere_EAC);
        } else if (grid == QStringLiteral("sphere-eac")) {
            setGridToMapOn(BaseLayer::GridMode::Sphere_EAC);
        }
    }

    if (obj.contains(QStringLiteral("orientation"))) {
        QJsonObject orientationObj = obj.value(QStringLiteral("orientation")).toObject();
        if (orientationObj.contains(QStringLiteral("pitch")))
            setRotateX(orientationObj.value(QStringLiteral("pitch")).toDouble());
        if (orientationObj.contains(QStringLiteral("yaw")))
            setRotateY(orientationObj.value(QStringLiteral("yaw")).toDouble());
        if (orientationObj.contains(QStringLiteral("roll")))
            setRotateZ(orientationObj.value(QStringLiteral("roll")).toDouble());
        setSaveOrientation(true);
    }

    if (obj.contains(QStringLiteral("plane")) && obj.value(QStringLiteral("plane")).isObject()) {
        setPlanePlacementData(planePlacementFromJson(obj.value(QStringLiteral("plane")).toObject(),
                                                     m_data.m_planePlacement));
        setSavePlanePlacement(true);
    }

    if (obj.value(QStringLiteral("fisheyeCrop")).isObject())
        setFisheyeCropData(FisheyeCropUtils::fromJson(obj.value(QStringLiteral("fisheyeCrop")).toObject()));

    if (obj.contains(QStringLiteral("stereoscopic"))) {
        QString stereo = obj.value(QStringLiteral("stereoscopic")).toString();
        if (stereo == QStringLiteral("no")) {
            setStereoVideo(0);
        } else if (stereo == QStringLiteral("mono")) {
            setStereoVideo(0);
        } else if (stereo == QStringLiteral("yes")) { // Assume side-by-side if yes
            setStereoVideo(1);
        } else if (stereo == QStringLiteral("sbs")) {
            setStereoVideo(1);
        } else if (stereo == QStringLiteral("side-by-side")) {
            setStereoVideo(1);
        } else if (stereo == QStringLiteral("tb")) {
            setStereoVideo(2);
        } else if (stereo == QStringLiteral("top-bottom")) {
            setStereoVideo(2);
        } else if (stereo == QStringLiteral("tbf")) {
            setStereoVideo(3);
        } else if (stereo == QStringLiteral("top-bottom-flip")) {
            setStereoVideo(3);
        }
    }

    if (obj.contains(QStringLiteral("video_sections"))) {
        QJsonValue value = obj.value(QStringLiteral("video_sections"));
        QJsonArray array = value.toArray();
        for (auto v : array) {
            QJsonObject o = v.toObject();
            if (o.contains(QStringLiteral("section_title")) && o.contains(QStringLiteral("time_begin")) && o.contains(QStringLiteral("time_end"))) {
                QString title = o.value(QStringLiteral("section_title")).toString();
                double startTime = o.value(QStringLiteral("time_begin")).toDouble();
                double endTime = o.value(QStringLiteral("time_end")).toDouble();
                int eosMode = 0; // Pause by default
                if (o.contains(QStringLiteral("transition_at_end"))) {
                    QString eosModeText = o.value(QStringLiteral("transition_at_end")).toString();
                    if (eosModeText == QStringLiteral("pause")) {
                        eosMode = 0;
                    } else if (eosModeText == QStringLiteral("fade_out")) {
                        eosMode = 1;
                    } else if (eosModeText == QStringLiteral("continue")) {
                        eosMode = 2;
                    } else if (eosModeText == QStringLiteral("next")) {
                        eosMode = 3;
                    } else if (eosModeText == QStringLiteral("loop")) {
                        eosMode = 4;
                    }
                }
                addSection(title, startTime, endTime, eosMode);
            }
        }
    }

    // Parse multivideo composition JSON path
    if (obj.contains(QStringLiteral("multivideo"))) {
        QString multivideoFile = obj.value(QStringLiteral("multivideo")).toString();
        QString multivideoFilePath = checkAndCorrectPath(multivideoFile, fileSearchPaths);
        if (!multivideoFilePath.isEmpty()) {
            setMultivideoConfigFile(multivideoFilePath);
            setUseMultivideoConfig(true);
        }
    }

    m_hasDescriptionFile = true;
}

void PlayListItem::loadUniviewFDV() {
    QFileInfo fileToLoad(filePath());
    if (!fileToLoad.exists()) {
        qDebug() << QStringLiteral("FDV files ") << filePath() << QStringLiteral(" did not exist.");
        return;
    }

    QFile f(filePath());
    if(!f.open(QIODevice::ReadOnly)) {
        qDebug() << QStringLiteral("Failed to open FDV file ") << filePath();
        return;
    }
    QString fileContent = TextEncoding::decode(f.readAll());
    f.close();

    QStringList fileEntries = fileContent.split(QRegularExpression(QStringLiteral("[\r\n]")), Qt::SkipEmptyParts);
    qInfo() << QStringLiteral("File Content: ") << fileEntries;

    QString fileMainPath = LocationSettings::univiewVideoLocation();

    // A header, and one line each for the video, audio, title and duration.
    if (fileEntries.size() < 5) {
        qWarning() << "FDV file" << filePath() << "is not complete";
    } else {
        QString videoFileRelatiePath = fileEntries.at(1).mid(6); //"Video="
        QString videoFile = videoFileRelatiePath;
        if (!fileMainPath.isEmpty())
            videoFile = QDir::cleanPath(fileMainPath + QDir::separator() + videoFileRelatiePath);

        QString audioFileRelatiePath = fileEntries.at(2).mid(6); //"Audio="
        QString audioFile = audioFileRelatiePath;
        if (!fileMainPath.isEmpty())
            audioFile = QDir::cleanPath(fileMainPath + QDir::separator() + audioFileRelatiePath);

        QString title = fileEntries.at(3).mid(6);              //"Title="
        double duration = fileEntries.at(4).mid(9).toDouble(); //"Duration="

        setMediaFile(videoFile);
        setSeparateAudioFile(audioFile);
        setMediaTitle(title);
        setDuration(duration);
        setGridToMapOn(0); // Assume Pre-split with FDV files

        if (title.contains(QStringLiteral("3D"))) // Assume 3D side-by-side stereo
            setStereoVideo(1);
        else
            setStereoVideo(0);
    }

    m_hasDescriptionFile = true;
}

QString PlayListItem::checkAndCorrectPath(const QString &filePath, const QStringList &searchPaths) {
    return PathUtils::checkAndCorrectPath(filePath, searchPaths);
}
