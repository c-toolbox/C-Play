/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SHADERLIBRARYMODEL_H
#define SHADERLIBRARYMODEL_H

#include <QAbstractListModel>
#include <QList>
#include <QStringList>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

// The shader files that can be chosen for a Shader layer: those that come with C-Play and those in
// the folders of LocationSettings::shaderFolders(). The files are read in the background.
class ShaderLibraryModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT

    // What is shown: the words of the search in the name, description or categories, a category
    // (see categories) and a folder. Empty for all.
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY filterChanged)
    Q_PROPERTY(QString category READ category WRITE setCategory NOTIFY filterChanged)
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY filterChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int total READ total NOTIFY filesChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY filesChanged)
    // Categories that several of the files are in, besides the fixed ones: ":pictures", ":loops",
    // ":effects" and ":sound".
    Q_PROPERTY(QStringList categories READ categories NOTIFY filesChanged)
    // The first is that of the shaders that come with C-Play.
    Q_PROPERTY(QStringList folders READ folders NOTIFY foldersChanged)

public:
    enum Roles {
        FileRole = Qt::UserRole + 1,
        TitleRole,
        DescriptionRole,
        CategoriesRole, // for the user interface
        PictureRole,    // empty when there is none
        EffectRole,
        SoundRole,
        LoopRole, // seconds, 0 when it does not say that it loops
        ErrorRole // why the file cannot be used
    };
    Q_ENUM(Roles)

    explicit ShaderLibraryModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString search() const { return m_search; }
    void setSearch(const QString &search);
    QString category() const { return m_category; }
    void setCategory(const QString &category);
    QString folder() const { return m_folder; }
    void setFolder(const QString &folder);
    int count() const { return static_cast<int>(m_shown.size()); }
    int total() const { return static_cast<int>(m_files.size()); }
    bool loading() const { return m_loading; }
    QStringList categories() const { return m_categories; }
    QStringList folders() const;

    // Reads the folders again.
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void addFolder(const QString &folder);
    Q_INVOKABLE void removeFolder(const QString &folder);
    // The row of a file, or -1.
    Q_INVOKABLE int indexOf(const QString &file) const;
    // All roles of a row by name. Empty for a row that does not exist.
    Q_INVOKABLE QVariantMap get(int row) const;

Q_SIGNALS:
    void filterChanged();
    void countChanged();
    void filesChanged();
    void foldersChanged();

private:
    struct Entry {
        QString file;
        QString folder; // one of folders()
        QString title;
        QString description;
        QStringList categories;
        QUrl picture;
        bool effect = false;
        bool sound = false;
        float loop = 0.f;
        QString error;
    };

    static QList<Entry> read(const QStringList &folders);
    static Entry readFile(const QString &file, const QString &folder);
    bool matches(const Entry &entry) const;
    QList<qsizetype> filtered() const;
    void applyFilter();

    QList<Entry> m_files;
    QList<qsizetype> m_shown; // indices in m_files
    QStringList m_categories;
    QString m_search;
    QString m_category;
    QString m_folder;
    bool m_loading = false;
    int m_generation = 0; // of refresh()
};

#endif // SHADERLIBRARYMODEL_H
