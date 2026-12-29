/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "playlistmodel.h"
#include "_debug.h"
#include "application.h"
#include "locationsettings.h"
#include "playbacksettings.h"
#include "playlistitem.h"
#include "worker.h"
#include "utils/autosave.h"
#include "utils/documenttypes.h"
#include "utils/jsonfile.h"
#include "utils/listtext.h"
#include "utils/rowmove.h"
#include "utils/pathutils.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <KSharedConfig>

#include <algorithm>
#include <functional>

namespace {
// Removal steps that can be undone. Older steps are dropped.
constexpr int kMaxRemovalUndoSteps = 50;

// Rows highest first, so removing one row does not shift the rows still to be removed.
QList<int> descendingUniqueRows(QList<int> rows) {
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    return rows;
}
}

PlaySectionsModel::PlaySectionsModel(QObject *parent)
    : QAbstractListModel(parent),
      m_currentEditItem(nullptr) {
    m_autosaveTimer = new QTimer(this);
    m_autosaveTimer->setInterval(Autosave::intervalMs);
    m_autosaveTimer->setSingleShot(true);
    connect(m_autosaveTimer, &QTimer::timeout, this, &PlaySectionsModel::autosave);
    // Not restarted by further edits, so continuous edits are still autosaved regularly.
    connect(this, &PlaySectionsModel::currentEditItemIsEditedChanged, m_autosaveTimer, [this]() {
        if (m_currentEditItemIsEdited && !m_autosaveTimer->isActive())
            m_autosaveTimer->start();
    });
    // Edits since the last autosave are written on exit.
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this]() {
        if (m_autosaveTimer->isActive()) {
            m_autosaveTimer->stop();
            autosave();
        }
    });
}

void PlaySectionsModel::autosave() {
    // Saved or replaced by another item since the edit that started the timer.
    if (!m_currentEditItemIsEdited || !m_currentEditItem || m_currentEditItem->mediaFile().isEmpty())
        return;

    // Named after the cplayfile that was loaded, or else after the media file.
    QString sourcePath = m_currentEditItem->filePath();
    const QString ext = QFileInfo(sourcePath).suffix().toLower();
    if (ext != QStringLiteral("cplayfile") && ext != QStringLiteral("cplay_file"))
        sourcePath = m_currentEditItem->mediaFile();

    // Absolute paths, as the autosave is not in the folder of the cplayfile.
    const QString path = Autosave::filePathFor(sourcePath, QFileInfo(sourcePath).completeBaseName(), QStringLiteral("cplayfile"));
    Autosave::write(path, m_currentEditItem->asJSONPlayFileDocument({}));
}

int PlaySectionsModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid() || !m_currentEditItem)
        return 0;

    return m_currentEditItem->numberOfSections();
}

QVariant PlaySectionsModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || !m_currentEditItem || m_currentEditItem->numberOfSections() == 0)
        return QVariant();

    const int row = index.row();
    if (row < 0 || row >= m_currentEditItem->numberOfSections())
        return QVariant();

    auto playListItemSection = m_currentEditItem->getSection(row);

    switch (role) {
    case TitleRole:
        return QVariant(playListItemSection.title);
    case StartTimeRole:
        return QVariant(Application::formatTime(playListItemSection.startTime));
    case EndTimeRole:
        return QVariant(Application::formatTime(playListItemSection.endTime));
    case DurationRole:
        return QVariant(Application::formatTime(playListItemSection.endTime - playListItemSection.startTime));
    case EndOfSectionModeRole:
        if (playListItemSection.eosMode == 1) { // Fade out
            return QVariant(QStringLiteral("Fade out"));
        } else if (playListItemSection.eosMode == 2) { // Continue
            return QVariant(QStringLiteral("Continue playing"));
        } else if (playListItemSection.eosMode == 3) { // Next
            return QVariant(QStringLiteral("Next section"));
        } else if (playListItemSection.eosMode == 4) { // Loop
            return QVariant(QStringLiteral("Loop section"));
        } else { // Pause (0)
            return QVariant(QStringLiteral("Pause"));
        }
    case PlayingRole:
        return QVariant(playListItemSection.isPlaying);
    }

    return QVariant();
}

QHash<int, QByteArray> PlaySectionsModel::roleNames() const {
    QHash<int, QByteArray> roles;
    roles[TitleRole] = "title";
    roles[StartTimeRole] = "startTime";
    roles[EndTimeRole] = "endTime";
    roles[DurationRole] = "duration";
    roles[EndOfSectionModeRole] = "eosMode";
    roles[PlayingRole] = "isPlaying";
    return roles;
}

void PlaySectionsModel::setPlayingSection(int section) {
    if (!m_currentEditItem)
        return;

    if (section < 0 || section >= m_currentEditItem->numberOfSections())
        section = -1;
    if (section == m_playingSection)
        return;

    if (m_playingSection >= 0 && m_playingSection < m_currentEditItem->numberOfSections()) {
        // unset current playing section
        m_currentEditItem->setIsSectionPlaying(m_playingSection, false);
        Q_EMIT dataChanged(index(m_playingSection, 0), index(m_playingSection, 0));
    }

    if (section < 0) {
        m_playingSection = -1;
        Q_EMIT playingSectionChanged();
        return;
    }

    // set new playing section
    m_currentEditItem->setIsSectionPlaying(section, true);
    Q_EMIT dataChanged(index(section, 0), index(section, 0));

    m_playingSection = section;

    Q_EMIT playingSectionChanged();
}

int PlaySectionsModel::getPlayingSection() {
    if (!m_currentEditItem)
        return -1;

    return m_playingSection;
}

int PlaySectionsModel::getNumberOfSections() {
    if (!m_currentEditItem)
        return -1;

    return m_currentEditItem->numberOfSections();
}

void PlaySectionsModel::clear() {
    const int previous = m_playingSection;
    m_playingSection = -1;
    m_removalUndo.clear();
    beginResetModel();
    if (m_currentEditItem) {
        delete m_currentEditItem;
        m_currentEditItem = nullptr;
        Q_EMIT currentEditItemChanged();
    }
    endResetModel();
    if (previous != -1)
        Q_EMIT playingSectionChanged();
}

bool PlaySectionsModel::isEmpty() {
    return m_currentEditItem == nullptr;
}

PlayListItem *PlaySectionsModel::currentEditItem() {
    return m_currentEditItem;
}

void PlaySectionsModel::setCurrentEditItem(PlayListItem *item) {
    const int previous = m_playingSection;
    m_playingSection = -1;
    m_removalUndo.clear();
    beginResetModel();
    m_currentEditItem = item;
    Q_EMIT currentEditItemChanged();
    endResetModel();
    if (previous != -1)
        Q_EMIT playingSectionChanged();
}

void PlaySectionsModel::updateCurrentEditItem(PlayListItem &item) {
    const int previous = m_playingSection;
    m_playingSection = -1;
    m_removalUndo.clear();
    beginResetModel();
    if (!m_currentEditItem) {
        m_currentEditItem = new PlayListItem(item.data());
        m_currentEditItem->setParent(this);
    } else {
        m_currentEditItem->setData(item.data());
    }
    Q_EMIT currentEditItemChanged();
    endResetModel();
    if (previous != -1)
        Q_EMIT playingSectionChanged();
}

void PlaySectionsModel::setCurrentEditItemIsEdited(bool value) {
    m_currentEditItemIsEdited = value;
    m_currentEditItemHasUserEdits = value;
    Q_EMIT currentEditItemIsEditedChanged();
}

void PlaySectionsModel::setCurrentEditItemLoaded(bool savedAsPlayFile) {
    m_currentEditItemIsEdited = !savedAsPlayFile;
    m_currentEditItemHasUserEdits = false;
    Q_EMIT currentEditItemIsEditedChanged();
}

bool PlaySectionsModel::currentEditItemHasPlayFile() const {
    if (!m_currentEditItem)
        return false;
    const QString ext = QFileInfo(m_currentEditItem->filePath()).suffix().toLower();
    return ext == QStringLiteral("cplayfile") || ext == QStringLiteral("cplay_file") || ext == QStringLiteral("fdv");
}

bool PlaySectionsModel::currentEditItemNeedsSave() const {
    return m_currentEditItem && m_currentEditItemHasUserEdits
        && (currentEditItemHasPlayFile() || m_currentEditItem->numberOfSections() > 0);
}

bool PlaySectionsModel::getCurrentEditItemIsEdited() {
    return m_currentEditItemIsEdited;
}

QUrl PlaySectionsModel::getSuggestedFileURL() {
    QString suggestFolderPath;
    if (!LocationSettings::cPlayFileLocation().isEmpty()) {
        suggestFolderPath = LocationSettings::cPlayFileLocation();
    } else {
        suggestFolderPath = LocationSettings::fileDialogLastLocation();
    }

    if (m_currentEditItem) {
        QFileInfo filePathInfo(m_currentEditItem->filePath());
        const QString fileExt = filePathInfo.suffix().toLower();
        if (fileExt == QStringLiteral("cplayfile") || fileExt == QStringLiteral("cplay_file")) {
            return PathUtils::toFileUrl(m_currentEditItem->filePath());
        } else {
            QString fileName = filePathInfo.baseName();
            if (fileName.isEmpty()) {
                QFileInfo mediaInfo(m_currentEditItem->mediaFile());
                fileName = mediaInfo.baseName();
            }
            fileName.replace(QStringLiteral(" "), QStringLiteral("_"));
            return PathUtils::toFileUrl(suggestFolderPath + QStringLiteral("/") + fileName + QStringLiteral(".cplayfile"));
        }
    } else {
        return QUrl();
    }
}

void PlaySectionsModel::addSection(QString name, QString startTime, QString endTime, int eosMode) {
    if (!m_currentEditItem)
        return;

    beginInsertRows(QModelIndex(), m_currentEditItem->numberOfSections(), m_currentEditItem->sections().size());
    m_currentEditItem->addSection(name, startTime, endTime, eosMode);
    endInsertRows();
    setCurrentEditItemIsEdited(true);
}

void PlaySectionsModel::removeSection(int i) {
    removeSections({i});
}

bool PlaySectionsModel::removeSections(const QList<int> &rows) {
    if (!m_currentEditItem)
        return false;

    const int previous = m_playingSection;
    QList<RemovedSection> step;
    for (const int i : descendingUniqueRows(rows)) {
        if (i < 0 || i >= m_currentEditItem->numberOfSections())
            continue;

        step.append({i, m_currentEditItem->sectionTitle(i), m_currentEditItem->sectionStartTime(i),
                     m_currentEditItem->sectionEndTime(i), m_currentEditItem->sectionEOSMode(i)});
        beginRemoveRows(QModelIndex(), i, i);
        if (m_playingSection == i)
            m_playingSection = -1;
        else if (m_playingSection > i)
            --m_playingSection;
        m_currentEditItem->removeSection(i);
        endRemoveRows();
    }
    if (step.isEmpty())
        return false;

    m_removalUndo.append(step);
    while (m_removalUndo.size() > kMaxRemovalUndoSteps)
        m_removalUndo.removeFirst();
    if (previous != m_playingSection)
        Q_EMIT playingSectionChanged();
    setCurrentEditItemIsEdited(true);
    return true;
}

bool PlaySectionsModel::undoRemove() {
    if (!m_currentEditItem || m_removalUndo.isEmpty())
        return false;

    const int previous = m_playingSection;
    const QList<RemovedSection> step = m_removalUndo.takeLast();
    // Rows were removed highest first, so they are put back lowest first.
    for (auto it = step.crbegin(); it != step.crend(); ++it) {
        const int last = m_currentEditItem->numberOfSections();
        const int row = std::clamp(it->row, 0, last);
        beginInsertRows(QModelIndex(), row, row);
        m_currentEditItem->addSection(it->title, it->startTime, it->endTime, it->eosMode);
        m_currentEditItem->moveSection(last, row);
        if (m_playingSection >= row)
            ++m_playingSection;
        endInsertRows();
    }
    if (previous != m_playingSection)
        Q_EMIT playingSectionChanged();
    setCurrentEditItemIsEdited(true);
    return true;
}

void PlaySectionsModel::replaceSection(int i, QString name, QString startTime, QString endTime, int eosMode) {
    if (!m_currentEditItem || i < 0 || i >= m_currentEditItem->numberOfSections())
        return;

    beginResetModel();
    m_currentEditItem->replaceSection(i, name, startTime, endTime, eosMode);
    m_currentEditItem->setIsSectionPlaying(i, i == m_playingSection);
    endResetModel();
    setCurrentEditItemIsEdited(true);
}

void PlaySectionsModel::moveSection(int i, int t) {
    if (!m_currentEditItem)
        return;

    if (i < 0 || t < 0 || i >= m_currentEditItem->numberOfSections() || t >= m_currentEditItem->numberOfSections() || i == t) {
        return;
    }

    int destinationRow = (t > i) ? (t + 1) : t;

    if (!beginMoveRows(QModelIndex(), i, i, QModelIndex(), destinationRow)) {
        return;
    }

    const int previous = m_playingSection;
    m_currentEditItem->moveSection(i, t);
    m_playingSection = ModelUtils::rowAfterMove(previous, i, t);
    endMoveRows();
    if (previous != m_playingSection)
        Q_EMIT playingSectionChanged();
    setCurrentEditItemIsEdited(true);
}

void PlaySectionsModel::moveSectionUp(int i) {
    moveSection(i, i - 1);
}

void PlaySectionsModel::moveSectionDown(int i) {
    moveSection(i, i + 1);
}

QString PlaySectionsModel::sectionTitle(int i) const {
    if (!m_currentEditItem)
        return QStringLiteral(">");

    return m_currentEditItem->sectionTitle(i);
}

double PlaySectionsModel::sectionStartTime(int i) const {
    if (!m_currentEditItem)
        return -1;

    return m_currentEditItem->sectionStartTime(i);
}

double PlaySectionsModel::sectionEndTime(int i) const {
    if (!m_currentEditItem)
        return -1;

    return m_currentEditItem->sectionEndTime(i);
}

int PlaySectionsModel::sectionEOSMode(int i) const {
    if (!m_currentEditItem)
        return 0;

    return m_currentEditItem->sectionEOSMode(i);
}

std::string PlaySectionsModel::getSectionsAsFormattedString(int charsPerItem) const {
    if (!m_currentEditItem)
        return "";

    std::string fullItemList = "";
    for (int i = 0; i < m_currentEditItem->numberOfSections(); i++) {
        std::string title = std::to_string(i + 1) + ". ";

        auto playListItemSection = m_currentEditItem->getSection(i);

        title += playListItemSection.title.toStdString();

        std::string duration = Application::formatTime(playListItemSection.endTime - playListItemSection.startTime).toStdString();

        ListText::fitTitle(title, charsPerItem, duration.size());
        std::string itemText = title + duration;
        fullItemList += itemText;
        if (i < m_currentEditItem->numberOfSections() - 1)
            fullItemList += "\n";
    }
    return fullItemList;
}

PlayListModel::PlayListModel(QObject *parent)
    : QAbstractListModel(parent) {
    m_config = KSharedConfig::openConfig(QStringLiteral("C-Play/cplay.conf"));
    m_autosaveTimer = new QTimer(this);
    m_autosaveTimer->setInterval(Autosave::intervalMs);
    m_autosaveTimer->setSingleShot(true);
    connect(m_autosaveTimer, &QTimer::timeout, this, &PlayListModel::autosave);
    // Not restarted by further edits, so continuous edits are still autosaved regularly.
    connect(this, &PlayListModel::playListIsEditedChanged, m_autosaveTimer, [this]() {
        if (m_playListEdited && !m_autosaveTimer->isActive())
            m_autosaveTimer->start();
    });
    // Edits since the last autosave are written on exit.
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this]() {
        if (m_autosaveTimer->isActive()) {
            m_autosaveTimer->stop();
            autosave();
        }
    });
    connect(this, &PlayListModel::videoAdded,
            Worker::instance(), &Worker::getMetaData);

    connect(Worker::instance(), &Worker::metaDataReady, this, [=](int i, KFileMetaData::PropertyMultiMap metaData) {
        if (i < 0 || i >= m_playList.size() || !m_playList[i]) {
            return;
        }

        auto duration = metaData.value(KFileMetaData::Property::Duration).toInt();
        auto title = metaData.value(KFileMetaData::Property::Title).toString();

        m_playList[i]->setDuration(duration);
        m_playList[i]->setMediaTitle(title);

        Q_EMIT dataChanged(index(i, 0), index(i, 0));
    });

    m_playListName = QStringLiteral("");
    m_playListPath = QStringLiteral("");
}

int PlayListModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid())
        return 0;

    return m_playList.size();
}

QVariant PlayListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || m_playList.empty())
        return QVariant();

    const int row = index.row();
    if (row < 0 || row >= m_playList.size())
        return QVariant();

    auto playListItem = m_playList.at(row);

    if (!playListItem) {
        qWarning() << "PlayListItem pointer was null";
        return QVariant();
    }

    int stereoVideo = playListItem->useListStereoMode()
                          ? playListItem->listStereoMode()
                          : playListItem->stereoVideo();
    int gridToMapOn = playListItem->useListGridMode()
                          ? playListItem->listGridMode()
                          : playListItem->gridToMapOn();
    int eofMode = playListItem->eofMode();

    switch (role) {
    case NameRole:
        return QVariant(playListItem->fileName());
    case TitleRole:
        if (!playListItem->listTitle().isEmpty())
            return QVariant(playListItem->listTitle());
        return playListItem->mediaTitle().isEmpty()
                   ? QVariant(playListItem->fileName())
                   : QVariant(playListItem->mediaTitle());
    case PathRole:
        return QVariant(playListItem->mediaFile());
    case DurationRole: {
        bool useStart = playListItem->useListFileStartTime();
        bool useEnd = playListItem->useListFileEndTime();
        if (useStart || useEnd) {
            double startTime = useStart ? playListItem->listFileStartTime() : 0.0;
            double endTime = useEnd ? playListItem->listFileEndTime() : playListItem->duration();
            double effectiveDuration = endTime - startTime;
            if (effectiveDuration < 0.0)
                effectiveDuration = 0.0;
            return QVariant(Application::formatTime(effectiveDuration));
        }
        return QVariant(Application::formatTime(playListItem->duration()));
    }
    case PlayingRole:
        return QVariant(playListItem->isPlaying());
    case FolderPathRole:
        return QVariant(playListItem->fileFolderPath());
    case StereoRole:
        if (stereoVideo == 0) {
            return QVariant(QStringLiteral("2D"));
        } else if (stereoVideo > 0) {
            return QVariant(QStringLiteral("3D"));
        } else {
            return QVariant(QStringLiteral(""));
        }
    case GridRole:
        if (gridToMapOn == 0) {
            return QVariant(QStringLiteral("Split"));
        } else if (gridToMapOn == 1) {
            return QVariant(QStringLiteral("Flat"));
        } else if (gridToMapOn == 2) {
            return QVariant(QStringLiteral("Dome"));
        } else if (gridToMapOn == 3 || gridToMapOn == 4) {
            return QVariant(QStringLiteral("Sphere"));
        } else {
            return QVariant(QStringLiteral(""));
        }
    case EofRole:
        if (eofMode == 1) { // Continue
            return QVariant(QStringLiteral("Continue to next"));
        } else if (eofMode == 2) { // Loop
            return QVariant(QStringLiteral("Loop video"));
        } else { // Pause (0)
            return QVariant(QStringLiteral("Pause at end"));
        }
    case HasDescriptionFileRole:
        return QVariant(playListItem->hasDescriptionFile());
    }

    return QVariant();
}

QHash<int, QByteArray> PlayListModel::roleNames() const {
    QHash<int, QByteArray> roles;
    roles[NameRole] = "name";
    roles[TitleRole] = "title";
    roles[PathRole] = "path";
    roles[FolderPathRole] = "folderPath";
    roles[DurationRole] = "duration";
    roles[PlayingRole] = "isPlaying";
    roles[StereoRole] = "stereoVideo";
    roles[GridRole] = "gridToMapOn";
    roles[EofRole] = "eofMode";
    roles[HasDescriptionFileRole] = "hasDescriptionFile";
    return roles;
}

void PlayListModel::getVideos(QString path) {
    clear();
    path = PathUtils::toLocalPath(path);
    QFileInfo pathInfo(path);
    QStringList videoFiles;
    if (pathInfo.exists() && pathInfo.isFile()) {
        QDirIterator it(pathInfo.absolutePath(), QDir::Files, QDirIterator::NoIteratorFlags);
        while (it.hasNext()) {
            QString file = it.next();
            QFileInfo fileInfo(file);
            if (fileInfo.exists() && DocumentTypes::isVideoFile(fileInfo)) {
                videoFiles.append(fileInfo.absoluteFilePath());
            }
        }
    }
    QCollator collator;
    collator.setNumericMode(true);
    std::sort(videoFiles.begin(), videoFiles.end(), collator);

    if (videoFiles.isEmpty()) {
        return;
    }

    beginInsertRows(QModelIndex(), 0, videoFiles.count() - 1);

    for (int i = 0; i < videoFiles.count(); ++i) {
        auto video = new PlayListItem(videoFiles.at(i), i, this);
        m_playList.append(QPointer<PlayListItem>(video));
        if (path == videoFiles.at(i)) {
            setPlayingVideo(i);
        }
        Q_EMIT videoAdded(i, video->filePath());
    }

    endInsertRows();
}

Playlist PlayListModel::items() const {
    return m_playList;
}

QString PlayListModel::configFolder() {
    auto configPath = QStandardPaths::writableLocation(m_config->locationType());
    auto configFilePath = configPath.append(QStringLiteral("/")).append(m_config->name());
    QFileInfo fileInfo(configFilePath);

    return fileInfo.absolutePath();
}

Playlist PlayListModel::getPlayList() const {
    return m_playList;
}

void PlayListModel::discardOldestRemoval() {
    const auto step = m_removalUndo.takeFirst();
    for (const auto &removed : step) {
        auto *item = removed.second.data();
        if (item && item->parent() == this && !m_playList.contains(item))
            item->deleteLater();
    }
}

void PlayListModel::setPlayList(const Playlist &playList) {
    const int previous = m_playingVideo;
    beginResetModel();
    const Playlist old = m_playList;
    m_playList = playList;
    m_playingVideo = -1;
    QSet<PlayListItem *> retained;
    for (const auto &item : m_playList) {
        if (!item)
            continue;
        if (!item->parent())
            item->setParent(this);
        item->setIsPlaying(false);
        retained.insert(item.data());
    }
    while (!m_removalUndo.isEmpty())
        discardOldestRemoval();
    for (const auto &item : old) {
        if (item && item->parent() == this && !retained.contains(item.data()))
            item->deleteLater();
    }
    endResetModel();
    if (previous != -1)
        Q_EMIT playingVideoChanged();
    setPlayListIsEdited(false);
}

std::string PlayListModel::getListAsFormattedString(int charsPerItem) const {
    std::string fullItemList = "";
    for (int i = 0; i < m_playList.size(); i++) {
        if (!m_playList[i])
            continue;
        std::string title = std::to_string(i + 1) + ". ";
        if (!m_playList[i]->listTitle().isEmpty()) {
            title += m_playList[i]->listTitle().toStdString();
        } else if (!m_playList[i]->mediaTitle().isEmpty()) {
            title += m_playList[i]->mediaTitle().toStdString();
        } else {
            title += m_playList[i]->fileName().toStdString();
        }
        std::string duration = Application::formatTime(m_playList[i]->duration()).toStdString();

        ListText::fitTitle(title, charsPerItem, duration.size());
        std::string itemText = title + duration;
        fullItemList += itemText;
        if (i < m_playList.size() - 1)
            fullItemList += "\n";
    }
    return fullItemList;
}

void PlayListModel::setPlayListName(QString name) {
    m_playListName = name;
}

QString PlayListModel::getPlayListName() const {
    return m_playListName;
}

void PlayListModel::setPlayListPath(QString path) {
    m_playListPath = path;
}

QString PlayListModel::getPlayListPath() const {
    return m_playListPath;
}

QUrl PlayListModel::getPlayListPathAsURL() const {
    return PathUtils::toFileUrl(m_playListPath);
}

int PlayListModel::getPlayingVideo() const {
    return m_playingVideo;
}

void PlayListModel::clear() {
    m_playListName.clear();
    m_playListPath.clear();
    setPlayList({});
}

QString PlayListModel::getPath(int i) {
    if (i < 0 || i >= m_playList.size() || !m_playList[i]) {
        return QString();
    }
    return m_playList[i]->mediaFile();
}

int PlayListModel::getPlayListSize() const {
    return m_playList.size();
}

void PlayListModel::addItem(PlayListItem *item) {
    insertItem(m_playList.size(), item);
}

int PlayListModel::insertItem(int i, PlayListItem *item) {
    if (!item)
        return -1;
    if (!item->parent())
        item->setParent(this);
    if (i < 0 || i > m_playList.size())
        i = m_playList.size();
    const int previous = m_playingVideo;
    insertRowItem(i, item);
    if (previous != m_playingVideo)
        Q_EMIT playingVideoChanged();
    setPlayListIsEdited(true);
    return i;
}

void PlayListModel::insertRowItem(int row, PlayListItem *item) {
    beginInsertRows(QModelIndex(), row, row);
    m_playList.insert(row, item);
    if (m_playingVideo >= row)
        ++m_playingVideo;
    endInsertRows();
}

QPointer<PlayListItem> PlayListModel::getItem(int i) {
    if (i < 0 || i >= getPlayListSize()) {
        return nullptr;
    }
    return m_playList[i];
}

void PlayListModel::removeItem(int i) {
    removeItems({i});
}

bool PlayListModel::removeItems(const QList<int> &rows) {
    const int previous = m_playingVideo;
    QList<QPair<int, QPointer<PlayListItem>>> step;
    for (const int i : descendingUniqueRows(rows)) {
        if (i < 0 || i >= m_playList.size())
            continue;
        step.append({i, m_playList[i]});
        beginRemoveRows(QModelIndex(), i, i);
        if (m_playingVideo == i && m_playList[i])
            m_playList[i]->setIsPlaying(false);
        m_playList.removeAt(i);
        if (m_playingVideo == i)
            m_playingVideo = -1;
        else if (m_playingVideo > i)
            m_playingVideo -= 1;
        endRemoveRows();
    }
    if (step.isEmpty())
        return false;

    m_removalUndo.append(step);
    while (m_removalUndo.size() > kMaxRemovalUndoSteps)
        discardOldestRemoval();
    if (previous != m_playingVideo)
        Q_EMIT playingVideoChanged();
    setPlayListIsEdited(true);
    return true;
}

bool PlayListModel::undoRemove() {
    while (!m_removalUndo.isEmpty()) {
        const QList<QPair<int, QPointer<PlayListItem>>> step = m_removalUndo.takeLast();
        const int previous = m_playingVideo;
        bool restored = false;
        // Rows were removed highest first, so they are put back lowest first.
        for (auto it = step.crbegin(); it != step.crend(); ++it) {
            if (!it->second)
                continue;
            insertRowItem(std::min(it->first, getPlayListSize()), it->second);
            restored = true;
        }
        if (restored) {
            if (previous != m_playingVideo)
                Q_EMIT playingVideoChanged();
            setPlayListIsEdited(true);
            return true;
        }
    }
    return false;
}

void PlayListModel::moveItem(int i, int t) {
    if (i < 0 || t < 0 || i >= m_playList.size() || t >= m_playList.size() || i == t)
        return;
    int destinationRow = (t > i) ? (t + 1) : t;
    if (!beginMoveRows(QModelIndex(), i, i, QModelIndex(), destinationRow))
        return;
    const int previous = m_playingVideo;
    m_playList.move(i, t);
    m_playingVideo = ModelUtils::rowAfterMove(previous, i, t);
    endMoveRows();
    if (previous != m_playingVideo)
        Q_EMIT playingVideoChanged();
    setPlayListIsEdited(true);
}

void PlayListModel::moveItemUp(int i) {
    moveItem(i, i - 1);
}

void PlayListModel::moveItemDown(int i) {
    moveItem(i, i + 1);
}

void PlayListModel::updateItem(int i) {
    if (i < 0 || i >= m_playList.size())
        return;
    Q_EMIT dataChanged(index(i, 0), index(i, 0));
    setPlayListIsEdited(true);
}

void PlayListModel::refreshItem(int i) {
    if (i >= 0 && i < m_playList.size()) {
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
    }
}

void PlayListModel::setPlayListIsEdited(bool value) {
    m_playListEdited = value;
    Q_EMIT playListIsEditedChanged();
}

bool PlayListModel::getPlayListIsEdited() {
    return m_playListEdited;
}

bool PlayListModel::hasPlayListFile() const {
    const QString ext = QFileInfo(m_playListPath).suffix().toLower();
    return !Autosave::isAutosave(m_playListPath)
        && (ext == QStringLiteral("cplaylist") || ext == QStringLiteral("cplay_playlist") || ext == QStringLiteral("cplay_list"));
}

bool PlayListModel::playListNeedsSave() const {
    // Nothing is lost with a list that was emptied again before it was ever saved.
    return m_playListEdited && (!m_playList.isEmpty() || !m_playListPath.isEmpty());
}

void PlayListModel::setPlayingVideo(int playingVideo) {
    if (playingVideo < 0 || playingVideo >= m_playList.size() || !m_playList[playingVideo])
        playingVideo = -1;
    if (playingVideo == m_playingVideo)
        return;
    if (m_playingVideo >= 0 && m_playingVideo < m_playList.size() && m_playList[m_playingVideo]) {
        m_playList[m_playingVideo]->setIsPlaying(false);
        Q_EMIT dataChanged(index(m_playingVideo, 0), index(m_playingVideo, 0), {PlayingRole});
    }
    if (playingVideo < 0) {
        m_playingVideo = -1;
        Q_EMIT playingVideoChanged();
        return;
    }
    m_playList[playingVideo]->setIsPlaying(true);
    Q_EMIT dataChanged(index(playingVideo, 0), index(playingVideo, 0), {PlayingRole});
    m_playingVideo = playingVideo;
    Q_EMIT playingVideoChanged();
}

QString PlayListModel::filePath(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->filePath();
    return QStringLiteral("");
}

QUrl PlayListModel::filePathAsURL(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return PathUtils::toFileUrl(m_playList[i].data()->filePath());
    return QUrl();
}

QString PlayListModel::fileName(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->fileName();
    return QStringLiteral("");
}

QString PlayListModel::fileFolderPath(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->fileFolderPath();
    return QStringLiteral("");
}

QUrl PlayListModel::fileFolderPathAsURL(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return PathUtils::toFileUrl(m_playList[i].data()->fileFolderPath());
    return QUrl();
}

QString PlayListModel::mediaFile(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->mediaFile();
    return QStringLiteral("");
}

QString PlayListModel::mediaTitle(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->mediaTitle();
    return QStringLiteral("");
}

QString PlayListModel::duration(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->durationFormatted();
    return QStringLiteral("");
}

QString PlayListModel::separateAudioFile(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->separateAudioFile();
    return QStringLiteral("");
}

QString PlayListModel::separateOverlayFile(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->separateOverlayFile();
    return QStringLiteral("");
}

int PlayListModel::eofMode(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->eofMode();
    // No item-specific EOF mode available (e.g. a plain media file loaded in the main player).
    // Fall back to the user-configured default (-1 = keep the current EOF mode).
    return PlaybackSettings::defaultEofModeOnFileLoad();
}

void PlayListModel::setEofMode(int i, int eofMode) {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        m_playList[i]->setEofMode(eofMode);
}

int PlayListModel::transitionMode(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->transitionMode();
    return 0;
}

int PlayListModel::gridToMapOn(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->gridToMapOn();
    return 0;
}

int PlayListModel::stereoVideo(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->stereoVideo();
    return 0;
}

int PlayListModel::numberOfSections(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->numberOfSections();
    return 0;
}

bool PlayListModel::hasDescriptionFile(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->hasDescriptionFile();
    return false;
}

double PlayListModel::listFileStartTime(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->listFileStartTime();
    return 0.0;
}

double PlayListModel::listFileEndTime(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->listFileEndTime();
    return 0.0;
}

QString PlayListModel::listFileStartTimeFormatted(int i) const {
    return Application::formatTime(listFileStartTime(i));
}

QString PlayListModel::listFileEndTimeFormatted(int i) const {
    return Application::formatTime(listFileEndTime(i));
}

int PlayListModel::listStereoMode(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->listStereoMode();
    return -1;
}

void PlayListModel::setListStereoMode(int i, int stereoMode) {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        m_playList[i]->setListStereoMode(stereoMode);
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
        setPlayListIsEdited(true);
    }
}

int PlayListModel::listGridMode(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->listGridMode();
    return -1;
}

void PlayListModel::setListGridMode(int i, int gridMode) {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        m_playList[i]->setListGridMode(gridMode);
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
        setPlayListIsEdited(true);
    }
}

QString PlayListModel::listTitle(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->listTitle();
    return QStringLiteral("");
}

void PlayListModel::setListTitle(int i, const QString &title) {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        m_playList[i]->setListTitle(title);
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
        setPlayListIsEdited(true);
    }
}

bool PlayListModel::useListTitle(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->useListTitle();
    return false;
}

void PlayListModel::setUseListTitle(int i, bool use) {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        m_playList[i]->setUseListTitle(use);
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
        setPlayListIsEdited(true);
    }
}

bool PlayListModel::useListFileStartTime(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->useListFileStartTime();
    return false;
}

void PlayListModel::setUseListFileStartTime(int i, bool use) {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        m_playList[i]->setUseListFileStartTime(use);
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
        setPlayListIsEdited(true);
    }
}

bool PlayListModel::useListFileEndTime(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->useListFileEndTime();
    return false;
}

void PlayListModel::setUseListFileEndTime(int i, bool use) {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        m_playList[i]->setUseListFileEndTime(use);
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
        setPlayListIsEdited(true);
    }
}

bool PlayListModel::useListStereoMode(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->useListStereoMode();
    return false;
}

void PlayListModel::setUseListStereoMode(int i, bool use) {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        m_playList[i]->setUseListStereoMode(use);
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
        setPlayListIsEdited(true);
    }
}

bool PlayListModel::useListGridMode(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->useListGridMode();
    return false;
}

void PlayListModel::setUseListGridMode(int i, bool use) {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        m_playList[i]->setUseListGridMode(use);
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
        setPlayListIsEdited(true);
    }
}

QString PlayListModel::listAudioFile(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->listAudioFile();
    else
        return QStringLiteral("");
}

void PlayListModel::setListAudioFile(int i, const QString &audioFile) {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        m_playList[i]->setListAudioFile(audioFile);
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
        setPlayListIsEdited(true);
    }
}

bool PlayListModel::useListAudioFile(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i])
        return m_playList[i].data()->useListAudioFile();
    else
        return false;
}

void PlayListModel::setUseListAudioFile(int i, bool use) {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        m_playList[i]->setUseListAudioFile(use);
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
        setPlayListIsEdited(true);
    }
}

QString PlayListModel::mediaFileFolderPath(int i) const {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        QFileInfo fi(m_playList[i].data()->mediaFile());
        return fi.absolutePath();
    }
    return QStringLiteral("");
}

void PlayListModel::setListFileStartTime(int i, double startTime) {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        m_playList[i]->setListFileStartTime(startTime);
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
        setPlayListIsEdited(true);
    }
}

void PlayListModel::setListFileEndTime(int i, double endTime) {
    if (i >= 0 && m_playList.size() > i && m_playList[i]) {
        m_playList[i]->setListFileEndTime(endTime);
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
        setPlayListIsEdited(true);
    }
}

void PlayListModel::setListFileStartTimeFromString(int i, const QString &startTime) {
    setListFileStartTime(i, Application::timeToSeconds(startTime));
}

void PlayListModel::setListFileEndTimeFromString(int i, const QString &endTime) {
    setListFileEndTime(i, Application::timeToSeconds(endTime));
}

QString PlayListModel::makePathRelativeTo(const QString &filePath, const QStringList &pathsToConsider) {
    return PathUtils::makePathRelativeTo(filePath, pathsToConsider);
}

QJsonDocument PlayListModel::asJSONPlaylistDocument(const QStringList &pathsToConsider) {
    QJsonDocument doc;
    QJsonObject obj = doc.object();

    QJsonArray playlistArray;
    for (int i = 0; i < m_playList.size(); i++) {
        if (!m_playList[i])
            continue;
        QJsonObject item_data;

        int eofMode = m_playList[i]->eofMode();
        QString eofModeText;
        switch (eofMode) {
        case 1:
            eofModeText = QStringLiteral("continue");
            break;
        case 2:
            eofModeText = QStringLiteral("loop");
            break;
        default:
            eofModeText = QStringLiteral("pause");
            break;
        }

        QString checkedFilePath = makePathRelativeTo(m_playList[i]->filePath(), pathsToConsider);

        item_data.insert(QStringLiteral("file"), QJsonValue(checkedFilePath));
        item_data.insert(QStringLiteral("on_file_end"), QJsonValue(eofModeText));

        if (!m_playList[i]->listTitle().isEmpty())
            item_data.insert(QStringLiteral("list_title"), QJsonValue(m_playList[i]->listTitle()));

        if (m_playList[i]->useListFileStartTime())
            item_data.insert(QStringLiteral("list_file_start"), QJsonValue(m_playList[i]->listFileStartTime()));

        if (m_playList[i]->useListFileEndTime())
            item_data.insert(QStringLiteral("list_file_end"), QJsonValue(m_playList[i]->listFileEndTime()));

        if (m_playList[i]->useListStereoMode())
            item_data.insert(QStringLiteral("list_stereo_mode"), QJsonValue(m_playList[i]->listStereoMode()));

        if (m_playList[i]->useListGridMode())
            item_data.insert(QStringLiteral("list_grid_mode"), QJsonValue(m_playList[i]->listGridMode()));

        if (m_playList[i]->useListAudioFile() && !m_playList[i]->listAudioFile().isEmpty())
            item_data.insert(QStringLiteral("list_audio_file"), makePathRelativeTo(m_playList[i]->listAudioFile(), pathsToConsider));

        playlistArray.push_back(QJsonValue(item_data));
    }

    obj.insert(QString(QStringLiteral("playlist")), QJsonValue(playlistArray));
    doc.setObject(obj);
    return doc;
}

bool PlayListModel::saveAsJSONPlaylist(const QString &path) {
    QString fileToSave = PathUtils::toLocalPath(path);
    QFileInfo fileToSaveInfo(fileToSave);

    QStringList pathsToConsider;
    pathsToConsider.append(LocationSettings::cPlayFileLocation());
    pathsToConsider.append(fileToSaveInfo.absoluteDir().absolutePath());

    QJsonDocument doc = asJSONPlaylistDocument(pathsToConsider);

    if (!JsonFile::save(fileToSave, doc))
        return false;

    setPlayListName(fileToSaveInfo.baseName());
    setPlayListPath(fileToSaveInfo.absoluteFilePath());
    setPlayListIsEdited(false);
    return true;
}

void PlayListModel::autosave() {
    // Saved or replaced since the edit that started the timer.
    if (!m_playListEdited || m_playList.isEmpty())
        return;

    // Absolute paths, as the autosave is not in the folder of the playlist.
    const QString path = Autosave::filePathFor(m_playListPath, m_playListName, QStringLiteral("cplaylist"));
    Autosave::write(path, asJSONPlaylistDocument({}));
}

void PlayListModel::asJSON(QJsonObject& obj) {

    QJsonArray playlistArray;
    for (int i = 0; i < m_playList.size(); i++) {
        if (!m_playList[i])
            continue;
        QJsonObject item_data;

        m_playList[i]->asJSON(item_data);

        int eofMode = m_playList[i]->eofMode();
        QString eofModeText;
        switch (eofMode) {
        case 1:
            eofModeText = QStringLiteral("continue");
            break;
        case 2:
            eofModeText = QStringLiteral("loop");
            break;
        default:
            eofModeText = QStringLiteral("pause");
            break;
        }
        item_data.insert(QStringLiteral("on_file_end"), QJsonValue(eofModeText));

        playlistArray.push_back(QJsonValue(item_data));
    }

    obj.insert(QString(QStringLiteral("playlist")), QJsonValue(playlistArray));
}
