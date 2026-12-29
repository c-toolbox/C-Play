// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QThread>
#include <QtQml/qqmlregistration.h>
#include "utils/showpackage.h"

class ShowPackager : public QThread {
    Q_OBJECT
    QML_ELEMENT
public:
    using QThread::QThread;
    ~ShowPackager() override;

    Q_INVOKABLE void collect(const QStringList &documents, const QString &folder);
    Q_INVOKABLE void cancel();

Q_SIGNALS:
    void progress(const QString &name, double fraction);
    void completed(const QString &folder, const QString &message);

private:
    void run() override;
    ShowPackage::Request m_request;
};
