/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SHADERPREVIEW_H
#define SHADERPREVIEW_H

#include <QQuickFramebufferObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <mutex>

class ShaderPreview;

// The renderer lives on another thread and outlives the item, which is null once it is gone.
struct ShaderPreviewLink {
    std::mutex mutex;
    ShaderPreview *item = nullptr;
};

// Draws a shader file for choosing one, without a layer in the presentation. One made for domes is
// shown as a whole dome with the front at the bottom. An effect is shown on an example picture, and
// what follows the sound with example music.
class ShaderPreview : public QQuickFramebufferObject {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString file READ file WRITE setFile NOTIFY fileChanged)
    // Moves, and triggers the buttons of the shader now and then. Otherwise it is one picture.
    Q_PROPERTY(bool running READ running WRITE setRunning NOTIFY runningChanged)
    // The first picture is there.
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged)
    // Why there is none.
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)

public:
    explicit ShaderPreview(QQuickItem *parent = nullptr);
    ~ShaderPreview() override;

    Renderer *createRenderer() const override;

    QString file() const { return m_file; }
    void setFile(const QString &file);
    bool running() const { return m_running; }
    void setRunning(bool running);
    bool ready() const { return m_ready; }
    QString error() const { return m_error; }


Q_SIGNALS:
    void fileChanged();
    void runningChanged();
    void stateChanged();

private:
    friend class ShaderPreviewRenderer;

    // From the renderer, about a file that was set.
    void setState(const QString &file, bool ready, const QString &error);

    std::shared_ptr<ShaderPreviewLink> m_link;
    QString m_file;
    bool m_running = false;
    bool m_ready = false;
    QString m_error;
};

#endif // SHADERPREVIEW_H
