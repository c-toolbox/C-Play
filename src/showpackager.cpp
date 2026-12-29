// SPDX-License-Identifier: GPL-3.0-or-later
#include "showpackager.h"
#include "locationsettings.h"
#include "utils/nodeidentityconfig.h"
#include <QDir>
#include <QElapsedTimer>

ShowPackager::~ShowPackager() {
    cancel();
    wait();
}

void ShowPackager::cancel() {
    requestInterruption();
}

void ShowPackager::collect(const QStringList &documents, const QString &folder) {
    if (isRunning() || documents.isEmpty() || folder.isEmpty())
        return;
    const QString name = QFileInfo(documents.first()).completeBaseName() + QStringLiteral(" - Package");
    m_request = {documents, QDir(folder).absoluteFilePath(name), LocationSettings::cPlayMediaLocation(),
                 LocationSettings::cPlayFileLocation(), LocationSettings::univiewVideoLocation(), {}};
    start();
}

void ShowPackager::run() {
    NodeIdentityConfig nodes;
    const auto path = NodeIdentityConfig::findDefaultFilePath();
    if (!path.empty() && nodes.loadFromFile(path)) {
        for (const auto &[address, id] : nodes.entries())
            m_request.nodeIds.append(QString::fromStdString(id));
    }
    QElapsedTimer timer;
    const auto result = ShowPackage::collect(m_request, [this, &timer](const QString &name, qint64 done, qint64 total) {
        if (!timer.isValid() || timer.elapsed() >= 100) {
            Q_EMIT progress(name, total ? double(done) / double(total) : 0.);
            timer.start();
        }
        return !isInterruptionRequested();
    });
    if (result.cancelled) {
        Q_EMIT completed({}, tr("Package cancelled."));
    } else if (!result.error.isEmpty()) {
        Q_EMIT completed({}, result.error);
    } else {
        QString message = tr("Collected %1 files in %2").arg(result.fileCount).arg(m_request.destination);
        for (const auto &warning : result.warnings)
            message += QChar(u'\n') + warning;
        Q_EMIT completed(m_request.destination, message);
    }
}
