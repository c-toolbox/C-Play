/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "cplayfiledialog.h"

#include "userinterfacesettings.h"
#include "utils/documenttypes.h"

#include <QDir>
#include <QFileDialog>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QHash>
#include <QMessageBox>
#include <QMetaObject>
#include <QPointer>
#include <QPushButton>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QThread>
#include <QTimer>
#include <QWidget>
#include <QWindow>

namespace {

class DocumentIconProvider final : public QObject, public QFileIconProvider {
public:
    using QObject::QObject;
    using QFileIconProvider::icon;

    QIcon icon(const QFileInfo &info) const override {
        const auto *type = DocumentTypes::fromSuffix(info.suffix());
        if (!type || !info.isFile())
            return QFileIconProvider::icon(info);

        // Share the decoded icons across all rows in this dialog.
        auto &icon = m_icons[type];
        if (icon.isNull())
            icon = QIcon(QString::fromLatin1(type->iconPath));
        return icon;
    }

private:
    mutable QHash<const DocumentTypes::Type *, QIcon> m_icons;
};

} // namespace

CPlayFileDialog::CPlayFileDialog(QObject* parent)
    : QObject(parent) {
}

CPlayFileDialog::~CPlayFileDialog() {
    close();
}

QObject* CPlayFileDialog::parentWindow() const {
    return m_parentWindow;
}

void CPlayFileDialog::setParentWindow(QObject* parentWindow) {
    if (m_parentWindow == parentWindow)
        return;

    m_parentWindow = parentWindow;
    Q_EMIT parentWindowChanged();
}

CPlayFileDialog::FileMode CPlayFileDialog::fileMode() const {
    return m_fileMode;
}

void CPlayFileDialog::setFileMode(FileMode fileMode) {
    if (m_fileMode == fileMode)
        return;

    m_fileMode = fileMode;
    Q_EMIT fileModeChanged();
}

bool CPlayFileDialog::useFolder() const {
    return m_useFolder;
}

void CPlayFileDialog::setUseFolder(bool useFolder) {
    if (m_useFolder == useFolder)
        return;

    m_useFolder = useFolder;
    Q_EMIT useFolderChanged();
}

QUrl CPlayFileDialog::currentFolder() const {
    return m_currentFolder;
}

void CPlayFileDialog::setCurrentFolder(const QUrl& currentFolder) {
    if (m_currentFolder == currentFolder)
        return;

    m_currentFolder = currentFolder;
    Q_EMIT currentFolderChanged();
}

QUrl CPlayFileDialog::currentFile() const {
    return m_currentFile;
}

void CPlayFileDialog::setCurrentFile(const QUrl& currentFile) {
    if (m_currentFile == currentFile)
        return;

    m_currentFile = currentFile;
    Q_EMIT currentFileChanged();
}

QStringList CPlayFileDialog::nameFilters() const {
    return m_nameFilters;
}

void CPlayFileDialog::setNameFilters(const QStringList& nameFilters) {
    if (m_nameFilters == nameFilters)
        return;

    m_nameFilters = nameFilters;
    Q_EMIT nameFiltersChanged();
}

QString CPlayFileDialog::title() const {
    return m_title;
}

void CPlayFileDialog::setTitle(const QString& title) {
    if (m_title == title)
        return;

    m_title = title;
    Q_EMIT titleChanged();
}

QUrl CPlayFileDialog::selectedFile() const {
    return m_selectedFile;
}

QUrl CPlayFileDialog::selectedFolder() const {
    return m_selectedFile;
}

void CPlayFileDialog::open() {
    if (thread() != QThread::currentThread()) {
        QMetaObject::invokeMethod(this, &CPlayFileDialog::open, Qt::QueuedConnection);
        return;
    }

    QTimer::singleShot(0, this, [this]() {
        openDialog();
    });
}

void CPlayFileDialog::close() {
    if (m_dialog) {
        // Closing an open picker can emit rejected() and clear m_dialog synchronously.
        QPointer<QFileDialog> dialog = m_dialog;
        m_dialog = nullptr;
        m_openingNativeDialog = false;
        dialog->close();
        if (dialog)
            dialog->deleteLater();
    }
}

void CPlayFileDialog::openDialog() {
    openDialog(UserInterfaceSettings::useNativeFileDialogs());
}

void CPlayFileDialog::openDialog(bool useNativeDialog) {
    if (m_dialog) {
        m_openingNativeDialog = false;
    }
    else {
        m_openingNativeDialog = useNativeDialog;
    }

    close();

    QWidget* parentWidget = nullptr;
    if (auto* quickWindow = qobject_cast<QQuickWindow*>(m_parentWindow)) {
        parentWidget = QWidget::find(quickWindow->winId());
    }

    try {
        m_dialog = new QFileDialog(parentWidget, m_title);
        m_dialog->setAttribute(Qt::WA_DeleteOnClose);
        if (!useNativeDialog) {
            m_dialog->setOption(QFileDialog::DontUseNativeDialog, true);
        }
        // Native dialogs use the system associations. Qt's own views also
        // work with portable installs that have never registered file types.
        if (!m_useFolder && m_dialog->iconProvider())
            m_dialog->setIconProvider(new DocumentIconProvider(m_dialog));
        if (m_useFolder) {
            m_dialog->setFileMode(QFileDialog::Directory);
            m_dialog->setOption(QFileDialog::ShowDirsOnly, true);
            m_dialog->setAcceptMode(QFileDialog::AcceptOpen);
        }
        else if (m_fileMode == SaveFile) {
            m_dialog->setFileMode(QFileDialog::AnyFile);
            m_dialog->setAcceptMode(QFileDialog::AcceptSave);
            // confirmSave() asks instead, after the extension is added and for native and
            // Qt dialogs alike.
            m_dialog->setOption(QFileDialog::DontConfirmOverwrite, true);
            // A name typed without extension gets the one of the first filter.
            static const QRegularExpression suffixPattern(QStringLiteral("\\*\\.([A-Za-z0-9_]+)"));
            const QRegularExpressionMatch match = suffixPattern.match(m_nameFilters.value(0));
            if (match.hasMatch()) {
                m_dialog->setDefaultSuffix(match.captured(1));
            }
        }
        else {
            m_dialog->setFileMode(QFileDialog::ExistingFile);
            m_dialog->setAcceptMode(QFileDialog::AcceptOpen);
        }
        if (!m_useFolder && !m_nameFilters.isEmpty()) {
            m_dialog->setNameFilters(m_nameFilters);
        }
        if (m_currentFolder.isLocalFile()) {
            m_dialog->setDirectory(m_currentFolder.toLocalFile());
        }
        else if (!m_currentFolder.isEmpty()) {
            m_dialog->setDirectory(m_currentFolder.toString());
        }
        const QUrl fileToSelect = m_reselectFile.isEmpty() ? m_currentFile : m_reselectFile;
        m_reselectFile.clear();
        if (!m_useFolder && fileToSelect.isLocalFile()) {
            // Open in the folder of the file, with only its name in the name field, so that
            // saving the loaded file again is one click.
            const QFileInfo info(fileToSelect.toLocalFile());
            if (info.absoluteDir().exists()) {
                m_dialog->setDirectory(info.absolutePath());
                m_dialog->selectFile(info.fileName());
            }
            else {
                m_dialog->selectFile(fileToSelect.toLocalFile());
            }
        }
        else if (!m_useFolder && !fileToSelect.isEmpty()) {
            m_dialog->selectFile(fileToSelect.toString());
        }
    }
    catch (...) {
        m_dialog = nullptr;
        if (useNativeDialog) {
            openNonNativeDialog();
        }
        else {
            Q_EMIT rejected();
        }
        return;
    }

    if (!m_dialog) {
        if (useNativeDialog) {
            openNonNativeDialog();
        }
        else {
            Q_EMIT rejected();
        }
        return;
    }

    QPointer<QFileDialog> dialog = m_dialog;
    connect(m_dialog, &QFileDialog::accepted, this, [this, dialog]() {
        if (!dialog)
            return;

        const QList<QUrl> urls = dialog->selectedUrls();
        const QUrl selected = urls.isEmpty() ? QUrl::fromLocalFile(dialog->selectedFiles().value(0)) : urls.first();
        m_dialog = nullptr;

        if (m_fileMode == SaveFile && !m_useFolder) {
            // Asked once the file dialog has closed, outside its signal.
            QTimer::singleShot(0, this, [this, selected]() {
                confirmSave(selected);
            });
            return;
        }
        acceptSelection(selected);
    });
    connect(m_dialog, &QFileDialog::rejected, this, [this]() {
        if (m_openingNativeDialog && m_openTimer.isValid() && m_openTimer.elapsed() < 500) {
            m_dialog = nullptr;
            openNonNativeDialog();
            return;
        }

        m_dialog = nullptr;
        Q_EMIT rejected();
    });

    try {
        m_openTimer.restart();
        m_dialog->open();
    }
    catch (...) {
        close();
        if (useNativeDialog) {
            openNonNativeDialog();
        }
        else {
            Q_EMIT rejected();
        }
        return;
    }

    if (useNativeDialog) {
        QPointer<CPlayFileDialog> self(this);
        QPointer<QFileDialog> nativeDialog(m_dialog);
        QTimer::singleShot(250, this, [self, nativeDialog]() {
            if (!self || !nativeDialog || !self->m_openingNativeDialog)
                return;

            if (!nativeDialog->isVisible()) {
                self->close();
                self->openNonNativeDialog();
            }
        });
    }
}

void CPlayFileDialog::openNonNativeDialog() {
    QTimer::singleShot(0, this, [this]() {
        openDialog(false);
    });
}

void CPlayFileDialog::acceptSelection(const QUrl& selected) {
    if (m_selectedFile != selected) {
        m_selectedFile = selected;
        Q_EMIT selectedFileChanged();
        Q_EMIT selectedFolderChanged();
    }
    Q_EMIT accepted();
}

void CPlayFileDialog::confirmSave(const QUrl& selected) {
    const QFileInfo info(selected.isLocalFile() ? selected.toLocalFile() : QString());
    if (!selected.isLocalFile() || !info.exists()) {
        acceptSelection(selected);
        return;
    }

    // The file that is loaded now (the one the dialog was opened with), or another one.
    const bool isCurrent = m_currentFile.isLocalFile() && QFileInfo(m_currentFile.toLocalFile()) == info;

    QMessageBox box;
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(tr("Overwrite file?"));
    if (isCurrent) {
        box.setText(tr("Overwrite the current file \"%1\"?").arg(info.fileName()));
        box.setInformativeText(tr("This is the file that is loaded now. Saving replaces it with the current changes.\n\nFolder: %1")
                                   .arg(QDir::toNativeSeparators(info.absolutePath())));
    }
    else {
        box.setText(tr("\"%1\" already exists. Overwrite it?").arg(info.fileName()));
        box.setInformativeText(tr("Saving replaces the existing file.\n\nFolder: %1")
                                   .arg(QDir::toNativeSeparators(info.absolutePath())));
    }
    QPushButton* overwriteButton = box.addButton(tr("Overwrite"), QMessageBox::AcceptRole);
    QPushButton* cancelButton = box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(isCurrent ? overwriteButton : cancelButton);
    box.setEscapeButton(cancelButton);
    // Keep it above the window that asked to save.
    if (auto* window = qobject_cast<QWindow*>(m_parentWindow)) {
        box.winId();
        if (box.windowHandle()) {
            box.windowHandle()->setTransientParent(window);
        }
    }
    box.exec();

    if (box.clickedButton() == overwriteButton) {
        acceptSelection(selected);
        return;
    }

    // Back to the save dialog with the chosen name, to pick another one or cancel there.
    m_reselectFile = selected;
    openDialog();
}
