/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "shaderlibrarymodel.h"

#include "locationsettings.h"
#include <utils/documenttypes.h>
#include <utils/isfshader.h>
#include <utils/textencoding.h>

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QSet>
#include <QThreadPool>

#include <algorithm>
#include <map>
#include <tuple>

namespace {

constexpr qint64 MaxFileSize = 4 * 1024 * 1024;
// A folder that was chosen by mistake, such as a whole disk, should not keep it busy for long.
constexpr int MaxFilesPerFolder = 2000;
constexpr int MaxOtherFilesPerFolder = 50000;

// Categories of ISF files that say what the other properties already tell, or nothing about the look.
bool isGeneralCategory(const QString &category) {
    static const QStringList general = {QStringLiteral("Generator"), QStringLiteral("Filter"), QStringLiteral("Overlay"),
                                        QStringLiteral("Dome"), QStringLiteral("Sound"), QStringLiteral("Audio Reactive"),
                                        QStringLiteral("Audio Visualizer")};
    return general.contains(category, Qt::CaseInsensitive);
}

// "black_hole.fs" is Black hole.
QString titleOf(const QFileInfo &file) {
    QString title = file.completeBaseName();
    title.replace(QLatin1Char('_'), QLatin1Char(' '));
    title = title.simplified();
    if (!title.isEmpty())
        title[0] = title[0].toUpper();
    return title;
}

// previews/black_hole.jpg next to black_hole.fs.
QUrl pictureOf(const QFileInfo &file) {
    const QString base = file.absolutePath() + QStringLiteral("/previews/") + file.completeBaseName();
    for (const char *suffix : {".jpg", ".png"}) {
        const QString picture = base + QLatin1String(suffix);
        if (QFileInfo::exists(picture))
            return QUrl::fromLocalFile(picture);
    }
    return {};
}

} // namespace

ShaderLibraryModel::ShaderLibraryModel(QObject *parent)
    : QAbstractListModel(parent) {
    refresh();
}

int ShaderLibraryModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : count();
}

QVariant ShaderLibraryModel::data(const QModelIndex &index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    const Entry &entry = m_files[m_shown[index.row()]];
    switch (role) {
    case FileRole:
        return entry.file;
    case Qt::DisplayRole:
    case TitleRole:
        return entry.title;
    case DescriptionRole:
        return entry.description;
    case CategoriesRole:
        return entry.categories.join(QStringLiteral(", "));
    case PictureRole:
        return entry.picture;
    case EffectRole:
        return entry.effect;
    case SoundRole:
        return entry.sound;
    case LoopRole:
        return entry.loop;
    case ErrorRole:
        return entry.error;
    default:
        return {};
    }
}

QHash<int, QByteArray> ShaderLibraryModel::roleNames() const {
    return {{FileRole, "file"},       {TitleRole, "title"},   {DescriptionRole, "description"}, {CategoriesRole, "categories"},
            {PictureRole, "picture"}, {EffectRole, "effect"}, {SoundRole, "sound"},             {LoopRole, "loop"},
            {ErrorRole, "error"}};
}

void ShaderLibraryModel::setSearch(const QString &search) {
    if (m_search == search)
        return;
    m_search = search;
    applyFilter();
    Q_EMIT filterChanged();
}

void ShaderLibraryModel::setCategory(const QString &category) {
    if (m_category == category)
        return;
    m_category = category;
    applyFilter();
    Q_EMIT filterChanged();
}

void ShaderLibraryModel::setFolder(const QString &folder) {
    if (m_folder == folder)
        return;
    m_folder = folder;
    applyFilter();
    Q_EMIT filterChanged();
}

QStringList ShaderLibraryModel::folders() const {
    QStringList folders = {QDir::cleanPath(QDir(QStringLiteral("data/shaders")).absolutePath())};
    for (const QString &folder : LocationSettings::shaderFolders()) {
        if (!folder.isEmpty() && !folders.contains(folder))
            folders.append(folder);
    }
    return folders;
}

void ShaderLibraryModel::addFolder(const QString &folder) {
    const QString path = QDir::cleanPath(folder);
    if (folder.isEmpty() || folders().contains(path))
        return;
    LocationSettings::setShaderFolders(LocationSettings::shaderFolders() << path);
    LocationSettings::self()->save();
    Q_EMIT foldersChanged();
    refresh();
}

void ShaderLibraryModel::removeFolder(const QString &folder) {
    QStringList folders = LocationSettings::shaderFolders();
    if (folders.removeAll(folder) == 0)
        return;
    LocationSettings::setShaderFolders(folders);
    LocationSettings::self()->save();
    if (m_folder == folder)
        setFolder(QString());
    Q_EMIT foldersChanged();
    refresh();
}

void ShaderLibraryModel::refresh() {
    m_loading = true;
    Q_EMIT filesChanged();
    const int generation = ++m_generation;
    QThreadPool::globalInstance()->start([model = QPointer<ShaderLibraryModel>(this), generation, folders = folders()]() {
        QList<Entry> files = read(folders);
        QCoreApplication *app = QCoreApplication::instance();
        if (!app)
            return;
        QMetaObject::invokeMethod(app, [model, generation, files = std::move(files)]() mutable {
            if (!model || model->m_generation != generation)
                return;
            std::map<QString, int> uses;
            for (const Entry &entry : files) {
                for (const QString &category : entry.categories)
                    ++uses[category];
            }
            model->m_categories.clear();
            for (const auto &[category, count] : uses) {
                if (count > 1)
                    model->m_categories.append(category);
            }
            model->beginResetModel();
            model->m_files = std::move(files);
            model->m_shown = model->filtered();
            model->endResetModel();
            model->m_loading = false;
            Q_EMIT model->countChanged();
            Q_EMIT model->filesChanged();
        }, Qt::QueuedConnection);
    });
}

QList<ShaderLibraryModel::Entry> ShaderLibraryModel::read(const QStringList &folders) {
    QList<Entry> files;
    for (const QString &folder : folders) {
        QDirIterator it(folder, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
        for (int count = 0, others = 0; it.hasNext() && count < MaxFilesPerFolder && others < MaxOtherFilesPerFolder;) {
            const QFileInfo file(it.next());
            if (!DocumentTypes::isShaderFile(file) || file.size() > MaxFileSize) {
                ++others;
                continue;
            }
            ++count;
            files.append(readFile(QDir::cleanPath(file.absoluteFilePath()), folder));
        }
    }
    // Effects after the pictures, and what cannot be used last.
    std::ranges::stable_sort(files, [&folders](const Entry &a, const Entry &b) {
        const auto key = [&folders](const Entry &e) { return std::make_tuple(!e.error.isEmpty(), e.effect, folders.indexOf(e.folder)); };
        return key(a) != key(b) ? key(a) < key(b) : a.title.localeAwareCompare(b.title) < 0;
    });
    // Folders can be inside each other.
    QSet<QString> seen;
    files.removeIf([&seen](const Entry &entry) {
        const bool again = seen.contains(entry.file);
        seen.insert(entry.file);
        return again;
    });
    return files;
}

ShaderLibraryModel::Entry ShaderLibraryModel::readFile(const QString &path, const QString &folder) {
    const QFileInfo info(path);
    Entry entry;
    entry.file = path;
    entry.folder = folder;
    entry.title = titleOf(info);
    entry.picture = pictureOf(info);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        entry.error = tr("The file cannot be read");
        return entry;
    }
    const cplay::isf::ParseResult result = cplay::isf::parse(TextEncoding::toUtf8(file.readAll()).toStdString());
    if (!result.shader) {
        entry.error = tr("This shader cannot be used: %1").arg(QString::fromStdString(result.error));
        return entry;
    }
    entry.description = QString::fromStdString(result.shader->description);
    entry.effect = !result.shader->image.empty();
    entry.sound = result.shader->usesSound();
    entry.loop = result.shader->loop();
    for (const std::string &category : result.shader->categories) {
        const QString name = QString::fromStdString(category).trimmed();
        if (!name.isEmpty() && !isGeneralCategory(name))
            entry.categories.append(name);
    }
    return entry;
}

bool ShaderLibraryModel::matches(const Entry &entry) const {
    if (!m_folder.isEmpty() && entry.folder != m_folder)
        return false;
    if (m_category == QStringLiteral(":pictures")) {
        if (entry.effect || !entry.error.isEmpty())
            return false;
    } else if (m_category == QStringLiteral(":loops")) {
        if (entry.loop <= 0.f)
            return false;
    } else if (m_category == QStringLiteral(":effects")) {
        if (!entry.effect)
            return false;
    } else if (m_category == QStringLiteral(":sound")) {
        if (!entry.sound)
            return false;
    } else if (!m_category.isEmpty() && !entry.categories.contains(m_category)) {
        return false;
    }
    const QStringList words = m_search.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    return std::ranges::all_of(words, [&entry](const QString &word) {
        return entry.title.contains(word, Qt::CaseInsensitive) || entry.description.contains(word, Qt::CaseInsensitive)
            || QFileInfo(entry.file).fileName().contains(word, Qt::CaseInsensitive)
            || std::ranges::any_of(entry.categories, [&word](const QString &c) { return c.contains(word, Qt::CaseInsensitive); });
    });
}

QList<qsizetype> ShaderLibraryModel::filtered() const {
    QList<qsizetype> shown;
    for (qsizetype i = 0; i < m_files.size(); ++i) {
        if (matches(m_files[i]))
            shown.append(i);
    }
    return shown;
}

void ShaderLibraryModel::applyFilter() {
    QList<qsizetype> shown = filtered();
    if (shown == m_shown)
        return;
    beginResetModel();
    m_shown = std::move(shown);
    endResetModel();
    Q_EMIT countChanged();
}

int ShaderLibraryModel::indexOf(const QString &file) const {
    const QString path = QDir::cleanPath(QFileInfo(file).absoluteFilePath());
#ifdef Q_OS_WIN
    constexpr Qt::CaseSensitivity sensitivity = Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity sensitivity = Qt::CaseSensitive;
#endif
    for (int row = 0; !file.isEmpty() && row < count(); ++row) {
        if (m_files[m_shown[row]].file.compare(path, sensitivity) == 0)
            return row;
    }
    return -1;
}

QVariantMap ShaderLibraryModel::get(int row) const {
    QVariantMap map;
    if (row < 0 || row >= count())
        return map;
    const QHash<int, QByteArray> names = roleNames();
    for (auto it = names.begin(); it != names.end(); ++it)
        map[QString::fromLatin1(it.value())] = data(index(row), it.key());
    return map;
}
