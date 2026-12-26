/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "shaderpreview.h"

#include <layers/shaderlayer.h>
#include <utils/glstateguard.h>

#include <QDeadlineTimer>
#include <QDir>
#include <QOpenGLFramebufferObject>
#include <QQuickOpenGLUtils>

#include <sgct/log.h>
#include <sgct/opengl.h>

#include <limits>
#include <memory>
#include <utility>

namespace {

// What effects are shown on.
constexpr char ExamplePicture[] = "data/shaders/stained_glass.fs";
// The time of a picture that does not move, when most shaders have something to show.
constexpr double PictureTime = 3.0;
constexpr qint64 FirstEvent = 500; // ms
constexpr qint64 EventInterval = 4000;
// Only for the two layers here, so they do not take numbers from those of the presentation.
constexpr uint32_t PictureIdentifier = std::numeric_limits<uint32_t>::max();
constexpr uint32_t ShaderIdentifier = PictureIdentifier - 1;

constexpr char Vertex[] = R"(#version 330 core
out vec2 uv;
void main() {
    uv = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
)";
// Over black, as in a dark dome. The result is premultiplied, as Qt Quick has it.
constexpr char Fragment[] = R"(#version 330 core
in vec2 uv;
out vec4 color;
uniform sampler2D picture;
uniform bool flipY;
uniform bool dome;
void main() {
    vec4 c = texture(picture, vec2(uv.x, flipY ? 1.0 - uv.y : uv.y));
    float radius = length(uv * 2.0 - 1.0);
    float shown = dome ? clamp((1.0 - radius) / fwidth(radius), 0.0, 1.0) : 1.0;
    color = vec4(clamp(c.rgb * clamp(c.a, 0.0, 1.0), 0.0, 1.0) * shown, shown);
}
)";

} // namespace

class ShaderPreviewRenderer : public QQuickFramebufferObject::Renderer {
public:
    explicit ShaderPreviewRenderer(std::shared_ptr<ShaderPreviewLink> link)
        : m_link(std::move(link)) {
    }

    ~ShaderPreviewRenderer() override {
        if (m_program)
            glDeleteProgram(m_program);
    }

    void synchronize(QQuickFramebufferObject *item) override {
        auto *preview = static_cast<ShaderPreview *>(item);
        if (preview->file() != m_file) {
            m_file = preview->file();
            m_load = true;
            m_ready = false;
            m_error.clear();
        }
        m_running = preview->running();
    }

    void render() override {
        if (m_load) {
            m_load = false;
            load();
        }
        const QSize size = framebufferObject()->size();
        unsigned int texture = 0;
        bool flipY = false;
        if (m_shader) {
            m_shader->setTimePaused(!m_running);
            if (m_running && m_nextEvents.hasExpired()) {
                m_nextEvents.setRemainingTime(EventInterval);
                triggerEvents();
            }
            texture = draw(size, flipY);
        }
        show(texture, flipY);
        QQuickOpenGLUtils::resetOpenGLState();

        QString error;
        for (const auto &layer : {m_shader, m_picture}) {
            if (layer && error.isEmpty())
                error = QString::fromStdString(layer->loadError());
        }
        if (m_ready != (texture != 0) || m_error != error) {
            m_ready = texture != 0;
            m_error = error;
            reportState();
        }
        // Again until the shader is compiled, and then as long as it moves.
        if (m_shader && error.isEmpty() && (m_running || !texture))
            update();
    }

private:
    void reportState() {
        std::lock_guard<std::mutex> lock(m_link->mutex);
        ShaderPreview *item = m_link->item;
        if (!item)
            return;
        // Dropped by Qt when the item is deleted before it gets there.
        QMetaObject::invokeMethod(item, [item, file = m_file, ready = m_ready, error = m_error]() {
            item->setState(file, ready, error);
        }, Qt::QueuedConnection);
    }

    static std::unique_ptr<ShaderLayer> createLayer(const QString &file, uint32_t identifier) {
        auto layer = std::make_unique<ShaderLayer>();
        layer->setIsMaster(true);
        layer->setIdentifier(identifier);
        layer->setAlpha(1.f);
        layer->useExampleSound();
        layer->setFilePath(file.toStdString());
        layer->initialize();
        layer->setGridMode(layer->suitsDome() ? BaseLayer::GridMode::Dome : BaseLayer::GridMode::None);
        layer->setTime(PictureTime);
        return layer;
    }

    void load() {
        m_shader.reset();
        m_picture.reset();
        if (m_file.isEmpty())
            return;
        m_shader = createLayer(m_file, ShaderIdentifier);
        if (m_shader->isEffect()) {
            m_picture = std::shared_ptr<ShaderLayer>(createLayer(QDir(QString::fromLatin1(ExamplePicture)).absolutePath(), PictureIdentifier));
            m_picture->setGridMode(m_shader->gridMode());
            m_picture->setTimePaused(true);
            m_shader->setTargetIdentifiers({PictureIdentifier});
        }
        m_nextEvents.setRemainingTime(FirstEvent);
    }

    void triggerEvents() {
        for (const QVariant &input : m_shader->inputDefinitions()) {
            const QVariantMap map = input.toMap();
            if (map.value(QStringLiteral("type")).toString() == QStringLiteral("event"))
                m_shader->triggerEvent(map.value(QStringLiteral("name")).toString());
        }
    }

    // The texture with the picture, or 0 when there is none yet.
    unsigned int draw(const QSize &size, bool &flipY) {
        m_shader->setTextureSize(size.width(), size.height());
        m_shader->update(true);
        if (!m_picture)
            return m_shader->ready() ? m_shader->textureId() : 0;
        m_picture->setTextureSize(size.width(), size.height());
        m_picture->update(true);
        if (!m_shader->ready() || !m_picture->ready())
            return 0;
        ShaderLayer::applyEffects({m_picture, m_shader});
        flipY = m_picture->renderFlipY();
        return m_picture->shownTextureId();
    }

    void show(unsigned int texture, bool flipY) {
        const GlStateGuard guard;
        framebufferObject()->bind();
        glViewport(0, 0, framebufferObject()->width(), framebufferObject()->height());
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_STENCIL_TEST);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glClearColor(0.f, 0.f, 0.f, 0.f);
        glClear(GL_COLOR_BUFFER_BIT);
        if (!texture || !createProgram())
            return;
        glUseProgram(m_program);
        glUniform1i(glGetUniformLocation(m_program, "picture"), 0);
        glUniform1i(glGetUniformLocation(m_program, "flipY"), flipY);
        glUniform1i(glGetUniformLocation(m_program, "dome"), m_shader->gridMode() == BaseLayer::GridMode::Dome);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        GLuint vertexArray = 0;
        glGenVertexArrays(1, &vertexArray);
        glBindVertexArray(vertexArray);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDeleteVertexArrays(1, &vertexArray);
    }

    bool createProgram() {
        if (m_program || m_programFailed)
            return m_program != 0;
        const auto compile = [](GLenum type, const char *source) {
            const GLuint shader = glCreateShader(type);
            glShaderSource(shader, 1, &source, nullptr);
            glCompileShader(shader);
            return shader;
        };
        const GLuint vertex = compile(GL_VERTEX_SHADER, Vertex);
        const GLuint fragment = compile(GL_FRAGMENT_SHADER, Fragment);
        m_program = glCreateProgram();
        glAttachShader(m_program, vertex);
        glAttachShader(m_program, fragment);
        glLinkProgram(m_program);
        glDeleteShader(vertex);
        glDeleteShader(fragment);
        GLint linked = GL_FALSE;
        glGetProgramiv(m_program, GL_LINK_STATUS, &linked);
        if (!linked) {
            sgct::Log::Error("ShaderPreview: the program that shows the picture does not compile");
            glDeleteProgram(m_program);
            m_program = 0;
            m_programFailed = true;
        }
        return linked;
    }

    const std::shared_ptr<ShaderPreviewLink> m_link;
    QString m_file;
    bool m_load = false;
    bool m_running = false;
    bool m_ready = false;
    QString m_error;
    // Shared, as ShaderLayer::applyEffects() takes them like the layers of a slide.
    std::shared_ptr<ShaderLayer> m_shader;
    std::shared_ptr<ShaderLayer> m_picture; // the one an effect is shown on
    QDeadlineTimer m_nextEvents;
    GLuint m_program = 0;
    bool m_programFailed = false;
};

ShaderPreview::ShaderPreview(QQuickItem *parent)
    : QQuickFramebufferObject(parent)
    , m_link(std::make_shared<ShaderPreviewLink>()) {
    m_link->item = this;
    // OpenGL draws from the bottom up.
    setMirrorVertically(true);
}

ShaderPreview::~ShaderPreview() {
    std::lock_guard<std::mutex> lock(m_link->mutex);
    m_link->item = nullptr;
}

QQuickFramebufferObject::Renderer *ShaderPreview::createRenderer() const {
    return new ShaderPreviewRenderer(m_link);
}

void ShaderPreview::setFile(const QString &file) {
    if (m_file == file)
        return;
    m_file = file;
    m_ready = false;
    m_error.clear();
    Q_EMIT fileChanged();
    Q_EMIT stateChanged();
    update();
}

void ShaderPreview::setRunning(bool running) {
    if (m_running == running)
        return;
    m_running = running;
    Q_EMIT runningChanged();
    update();
}

void ShaderPreview::setState(const QString &file, bool ready, const QString &error) {
    if (file != m_file || (ready == m_ready && error == m_error))
        return;
    m_ready = ready;
    m_error = error;
    Q_EMIT stateChanged();
}
