/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "shaderlayer.h"

#include "application.h"
#include <utils/glstateguard.h>
#include <utils/textencoding.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QObject>
#include <QTimer>

#include <sgct/log.h>
#include <sgct/opengl.h>
#include <sgct/sgct.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

using namespace cplay;

namespace {

constexpr qint64 MaxFileSize = 4 * 1024 * 1024;
constexpr int MinTextureSize = 16;
constexpr int MaxTextureSize = 16384;

// cplay_since_<event> before the event has been triggered.
constexpr float NeverTriggered = 1.0e6f;

// Unique within this master, so that a copied layer can keep the one it was copied with.
uint64_t nextRevision() {
    static std::atomic<uint64_t> s_revision{0};
    return ++s_revision;
}

// Year, month, day and the seconds since midnight, as ISF's DATE.
glm::vec4 localDate() {
    const QDateTime now = QDateTime::currentDateTime();
    return glm::vec4(now.date().year(), now.date().month(), now.date().day(),
                     static_cast<float>(now.time().msecsSinceStartOfDay()) / 1000.f);
}

// GL_KHR_parallel_shader_compile: lets a program compile while the show goes on.
constexpr GLenum CompletionStatus = 0x91B1;

bool canCompileInBackground() {
    static const bool s_supported = []() {
        GLint count = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &count);
        for (GLint i = 0; i < count; ++i) {
            const char *name = reinterpret_cast<const char *>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
            if (name && (std::strcmp(name, "GL_KHR_parallel_shader_compile") == 0
                         || std::strcmp(name, "GL_ARB_parallel_shader_compile") == 0))
                return true;
        }
        return false;
    }();
    return s_supported;
}

GLuint startShader(GLenum type, std::string_view source) {
    const GLuint shader = glCreateShader(type);
    const char *text = source.data();
    const GLint length = static_cast<GLint>(source.size());
    glShaderSource(shader, 1, &text, &length);
    glCompileShader(shader);
    return shader;
}

std::string infoLog(GLuint id, bool isProgram) {
    GLint length = 0;
    isProgram ? glGetProgramiv(id, GL_INFO_LOG_LENGTH, &length) : glGetShaderiv(id, GL_INFO_LOG_LENGTH, &length);
    if (length <= 1)
        return {};
    std::string log(static_cast<size_t>(length), '\0');
    GLsizei written = 0;
    isProgram ? glGetProgramInfoLog(id, length, &written, log.data()) : glGetShaderInfoLog(id, length, &written, log.data());
    log.resize(static_cast<size_t>(std::max(0, written)));
    return log;
}

QVariantList toList(const isf::Value &value, int components) {
    QVariantList list;
    for (int i = 0; i < components; ++i)
        list.append(value[static_cast<size_t>(i)]);
    return list;
}

QString inputTypeName(isf::InputType type) {
    switch (type) {
    case isf::InputType::Float: return QStringLiteral("float");
    case isf::InputType::Bool: return QStringLiteral("bool");
    case isf::InputType::Long: return QStringLiteral("long");
    case isf::InputType::Color: return QStringLiteral("color");
    case isf::InputType::Point2D: return QStringLiteral("point2D");
    case isf::InputType::Event: return QStringLiteral("event");
    }
    return {};
}

} // namespace

// Tells the layer when its file changes. Lives on the GUI thread, whatever thread the layer is
// created and deleted on.
struct ShaderFileWatch : public QObject {
    static std::shared_ptr<ShaderFileWatch> create(ShaderLayer *layer, const QString &path) {
        std::shared_ptr<ShaderFileWatch> watch(new ShaderFileWatch(layer, path), [](ShaderFileWatch *w) { w->deleteLater(); });
        watch->moveToThread(qApp->thread());
        QMetaObject::invokeMethod(watch.get(), [w = watch.get()]() { w->begin(); });
        return watch;
    }

    void detach() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_layer = nullptr;
    }

private:
    ShaderFileWatch(ShaderLayer *layer, QString path)
        : m_layer(layer)
        , m_path(std::move(path)) {
    }

    void begin() {
        m_watcher = new QFileSystemWatcher(this);
        m_watcher->addPath(m_path);
        // Editors write a file in several steps, or replace it.
        m_settle = new QTimer(this);
        m_settle->setSingleShot(true);
        m_settle->setInterval(200);
        connect(m_watcher, &QFileSystemWatcher::fileChanged, this, [this]() {
            m_attempts = 0;
            m_settle->start();
        });
        connect(m_settle, &QTimer::timeout, this, [this]() { fileSettled(); });
    }

    void fileSettled() {
        if (!QFile::exists(m_path)) {
            // Replaced: the new file is not there yet. A deleted one leaves the shader as it is.
            if (++m_attempts < 25)
                m_settle->start();
            return;
        }
        if (!m_watcher->files().contains(m_path))
            m_watcher->addPath(m_path);
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_layer)
            m_layer->readFile(true);
    }

    std::mutex m_mutex;
    ShaderLayer *m_layer;
    const QString m_path;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_settle = nullptr;
    int m_attempts = 0;
};

// ---- Clock -----------------------------------------------------------------

double ShaderLayer::Clock::now() const {
    if (m_paused)
        return m_base;
    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - m_since;
    return m_base + elapsed.count() * m_speed;
}

void ShaderLayer::Clock::setSpeed(double speed) {
    m_base = now();
    m_since = std::chrono::steady_clock::now();
    m_speed = speed;
}

void ShaderLayer::Clock::setPaused(bool paused) {
    m_base = now();
    m_since = std::chrono::steady_clock::now();
    m_paused = paused;
}

void ShaderLayer::Clock::restart() {
    m_base = 0.0;
    m_since = std::chrono::steady_clock::now();
}

// ---- Life cycle ------------------------------------------------------------

ShaderLayer::ShaderLayer() {
#ifdef SHADER_LAYER
    setType(BaseLayer::LayerType::SHADER);
#endif
    setStereoMode(BaseLayer::StereoMode::No_2D);
    defaultTextureSize(gridMode(), renderData.width, renderData.height);
}

ShaderLayer::~ShaderLayer() {
    stopWatchingFile();
    cleanup();
}

void ShaderLayer::cleanup() {
    discardPending();
    if (m_program.id)
        glDeleteProgram(m_program.id);
    m_program = {};
    m_compiledRevision = 0;
    if (renderData.texId)
        glDeleteTextures(1, &renderData.texId);
    renderData.texId = 0;
    m_actualWidth = 0;
    m_actualHeight = 0;
    m_ready = false;
    BaseLayer::cleanup();
}

void ShaderLayer::initialize() {
    m_hasInitialized = true;
    // The nodes get the source from the master.
    if (!isMaster() || filepath().empty())
        return;
    readFile(false);
    watchFile();
}

void ShaderLayer::update(bool updateRendering) {
    updateProgram();
    if (m_program.id && (updateRendering || !m_ready)) {
        render();
        m_updatedThisFrame = true;
    }
}

void ShaderLayer::updateFrame() {
    // Called after update() for a layer that is also shown in another window.
    if (m_updatedThisFrame) {
        m_updatedThisFrame = false;
        return;
    }
    updateProgram();
    if (m_program.id)
        render();
}

bool ShaderLayer::ready() const {
    return m_ready;
}

bool ShaderLayer::hasTexture() const {
    return true;
}

void ShaderLayer::start() {
    // Also called for layers that are already shown, once a presentation has loaded.
    if (m_shown.exchange(true))
        return;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_restartWhenShown)
        restartTimeLocked();
}

void ShaderLayer::stop() {
    m_shown = false;
}

bool ShaderLayer::pause() {
    return !m_shown;
}

// ---- File ------------------------------------------------------------------

void ShaderLayer::reloadFile() {
    readFile(true);
    // Also finds a file that did not exist before.
    watchFile();
}

void ShaderLayer::readFile(bool force) {
    QFile file(QString::fromStdString(filepath()));
    if (!file.open(QIODevice::ReadOnly)) {
        rejectFile("The shader file cannot be read");
        return;
    }
    if (file.size() > MaxFileSize) {
        rejectFile("The file is too large to be a shader");
        return;
    }
    std::string source = TextEncoding::toUtf8(file.readAll()).toStdString();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!force && m_shader && source == m_source)
            return;
    }

    isf::ParseResult result = isf::parse(source);
    if (!result.shader) {
        rejectFile("This shader cannot be used: " + result.error);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_source = std::move(source);
        m_shader = std::move(result.shader);
        m_shaderRevision = nextRevision();
        m_fileRejected = false;
        // What it says was about the earlier content. Compiling can set it again.
        clearLoadError();
    }
    setNeedSync();
}

void ShaderLayer::rejectFile(const std::string &reason) {
    // A shader that was loaded before stays, so that a mistake while editing one does not
    // take the picture away.
    std::lock_guard<std::mutex> lock(m_mutex);
    m_fileRejected = true;
    setLoadError(filepath(), reason);
    sgct::Log::Warning(std::format("ShaderLayer: {}: {}", filepath(), reason));
}

void ShaderLayer::watchFile() {
    stopWatchingFile();
    m_watch = ShaderFileWatch::create(this, QString::fromStdString(filepath()));
}

void ShaderLayer::stopWatchingFile() {
    if (m_watch)
        m_watch->detach();
    m_watch.reset();
}

uint64_t ShaderLayer::shaderRevision() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_shaderRevision;
}

QString ShaderLayer::description() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_shader)
        return {};
    QString text = QString::fromStdString(m_shader->description);
    if (!m_shader->credit.empty())
        text += (text.isEmpty() ? QString() : QStringLiteral("\n")) + QString::fromStdString(m_shader->credit);
    return text;
}

// ---- Settings --------------------------------------------------------------

void ShaderLayer::defaultTextureSize(int gridMode, int &width, int &height) {
    switch (gridMode) {
    case BaseLayer::GridMode::Dome:
        width = 2048;
        height = 2048;
        break;
    case BaseLayer::GridMode::Sphere_EQR:
        width = 4096;
        height = 2048;
        break;
    case BaseLayer::GridMode::Sphere_EAC:
        width = 3072;
        height = 2048;
        break;
    default:
        width = 1920;
        height = 1080;
        break;
    }
}

void ShaderLayer::useDefaultTextureSize() {
    int width = 0;
    int height = 0;
    defaultTextureSize(gridMode(), width, height);
    setTextureSize(width, height);
}

void ShaderLayer::setTextureSize(int width, int height) {
    width = std::clamp(width, MinTextureSize, MaxTextureSize);
    height = std::clamp(height, MinTextureSize, MaxTextureSize);
    if (width == renderData.width && height == renderData.height)
        return;
    renderData.width = width;
    renderData.height = height;
    setNeedSync();
}

void ShaderLayer::gridModeChanged(int previousGridMode) {
    int width = 0;
    int height = 0;
    defaultTextureSize(previousGridMode, width, height);
    if (width == renderData.width && height == renderData.height)
        useDefaultTextureSize();
}

double ShaderLayer::speed() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_clock.speed();
}

void ShaderLayer::setSpeed(double speed) {
    if (!std::isfinite(speed))
        return;
    std::lock_guard<std::mutex> lock(m_mutex);
    m_clock.setSpeed(std::clamp(speed, 0.0, 100.0));
}

bool ShaderLayer::restartWhenShown() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_restartWhenShown;
}

void ShaderLayer::setRestartWhenShown(bool restart) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_restartWhenShown = restart;
}

bool ShaderLayer::timePaused() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_clock.paused();
}

void ShaderLayer::setTimePaused(bool paused) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_clock.setPaused(paused);
}

void ShaderLayer::restartTime() {
    std::lock_guard<std::mutex> lock(m_mutex);
    restartTimeLocked();
}

void ShaderLayer::restartTimeLocked() {
    m_clock.restart();
    // The times of the triggers are on the clock that just started over.
    for (auto &[name, event] : m_events)
        event[1] = -1.f;
}

double ShaderLayer::shaderTime() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return isMaster() ? m_clock.now() : m_syncedTime;
}

// ---- Parameters ------------------------------------------------------------

isf::Value ShaderLayer::valueOf(const isf::Input &input) const {
    if (input.type == isf::InputType::Event) {
        const auto event = m_events.find(input.name);
        return event == m_events.end() ? input.defaultValue : event->second;
    }
    const auto changed = m_changedValues.find(input.name);
    return changed == m_changedValues.end() ? input.defaultValue : input.clamped(changed->second.value);
}

std::vector<isf::Value> ShaderLayer::valuesFor(const isf::Shader &shader) const {
    std::vector<isf::Value> values;
    values.reserve(shader.inputs.size());
    for (const isf::Input &input : shader.inputs) {
        if (isMaster()) {
            values.push_back(valueOf(input));
            continue;
        }
        // The values are in the order of the newest shader. The one on screen can be an earlier
        // one, while the newest compiles or because it does not.
        const isf::Input *synced = m_shader ? m_shader->input(input.name) : nullptr;
        const size_t index = synced ? static_cast<size_t>(synced - m_shader->inputs.data()) : m_syncedValues.size();
        values.push_back(index < m_syncedValues.size() ? m_syncedValues[index] : input.defaultValue);
    }
    return values;
}

QVariantList ShaderLayer::inputDefinitions() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    QVariantList list;
    if (!m_shader)
        return list;
    for (const isf::Input &input : m_shader->inputs) {
        QVariantMap map;
        map[QStringLiteral("name")] = QString::fromStdString(input.name);
        map[QStringLiteral("label")] = QString::fromStdString(input.label);
        map[QStringLiteral("type")] = inputTypeName(input.type);
        map[QStringLiteral("minimum")] = toList(input.minimum, input.components());
        map[QStringLiteral("maximum")] = toList(input.maximum, input.components());
        map[QStringLiteral("hasRange")] = input.hasRange;
        QVariantList choices;
        for (size_t i = 0; i < input.values.size(); ++i)
            choices.append(QVariantMap{{QStringLiteral("value"), input.values[i]},
                                       {QStringLiteral("text"), QString::fromStdString(input.labels[i])}});
        map[QStringLiteral("choices")] = choices;
        list.append(map);
    }
    return list;
}

QVariantMap ShaderLayer::inputValues() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    QVariantMap map;
    if (!m_shader)
        return map;
    for (const isf::Input &input : m_shader->inputs) {
        if (input.type != isf::InputType::Event)
            map[QString::fromStdString(input.name)] = toList(valueOf(input), input.components());
    }
    return map;
}

bool ShaderLayer::setInputValue(const QString &name, const QVariantList &value) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const std::string key = name.toStdString();
    const isf::Input *input = m_shader ? m_shader->input(key) : nullptr;
    if (!input || input->type == isf::InputType::Event)
        return false;

    const isf::Value previous = valueOf(*input);
    isf::Value next = previous;
    for (qsizetype i = 0; i < std::min<qsizetype>(value.size(), input->components()); ++i)
        next[static_cast<size_t>(i)] = value[i].toFloat();
    next = input->clamped(next);
    if (next == previous)
        return false;
    if (next == input->defaultValue)
        m_changedValues.erase(key);
    else
        m_changedValues[key] = {next, input->components()};
    return true; // sent to the nodes with the next frame
}

void ShaderLayer::triggerEvent(const QString &name) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const std::string key = name.toStdString();
    const isf::Input *input = m_shader ? m_shader->input(key) : nullptr;
    if (!input || input->type != isf::InputType::Event)
        return;
    isf::Value &event = m_events[key];
    event[0] += 1.f;
    event[1] = static_cast<float>(m_clock.now());
}

void ShaderLayer::resetInputs() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_changedValues.clear();
}

QJsonObject ShaderLayer::inputsToJson() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    QJsonObject object;
    for (const auto &[name, changed] : m_changedValues) {
        const isf::Input *input = m_shader ? m_shader->input(name) : nullptr;
        const QString key = QString::fromStdString(name);
        // Without the noise of a float in a double: 0.1 instead of 0.10000000149011612.
        const auto number = [](float v) { return std::round(static_cast<double>(v) * 1.0e6) / 1.0e6; };
        if (changed.components > 1) {
            QJsonArray array;
            for (int i = 0; i < changed.components; ++i)
                array.append(number(changed.value[static_cast<size_t>(i)]));
            object.insert(key, array);
        } else if (input && input->type == isf::InputType::Bool) {
            object.insert(key, changed.value[0] != 0.f);
        } else {
            object.insert(key, number(changed.value[0]));
        }
    }
    return object;
}

void ShaderLayer::setInputsFromJson(const QJsonObject &values) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_changedValues.clear();
    for (auto it = values.begin(); it != values.end(); ++it) {
        ChangedValue changed;
        if (it->isArray()) {
            const QJsonArray array = it->toArray();
            changed.components = std::clamp(static_cast<int>(array.size()), 1, 4);
            for (qsizetype i = 0; i < std::min<qsizetype>(array.size(), 4); ++i)
                changed.value[static_cast<size_t>(i)] = static_cast<float>(array[i].toDouble());
        } else {
            changed.value[0] = it->isBool() ? (it->toBool() ? 1.f : 0.f) : static_cast<float>(it->toDouble());
        }
        m_changedValues[it.key().toStdString()] = changed;
    }
}

// ---- Sync ------------------------------------------------------------------

void ShaderLayer::encodeTypeCore(std::vector<std::byte> &data) {
    std::lock_guard<std::mutex> lock(m_mutex);
    sgct::serializeObject(data, m_shaderRevision);
    sgct::serializeObject(data, m_source);
}

void ShaderLayer::decodeTypeCore(const std::vector<std::byte> &data, unsigned int &pos) {
    uint64_t revision = 0;
    std::string source;
    sgct::deserializeObject(data, pos, revision);
    sgct::deserializeObject(data, pos, source);
    if (revision == 0 || revision == shaderRevision())
        return;
    // The master has read it without errors.
    isf::ParseResult result = isf::parse(source);
    std::lock_guard<std::mutex> lock(m_mutex);
    m_source = std::move(source);
    m_shader = std::move(result.shader);
    m_shaderRevision = revision;
}

void ShaderLayer::encodeTypeAlways(std::vector<std::byte> &data) {
    const glm::vec4 date = localDate();
    std::lock_guard<std::mutex> lock(m_mutex);
    sgct::serializeObject(data, m_shaderRevision);
    sgct::serializeObject(data, m_clock.now());
    sgct::serializeObject(data, date);
    sgct::serializeObject(data, m_shader ? valuesFor(*m_shader) : std::vector<isf::Value>());
}

void ShaderLayer::decodeTypeAlways(const std::vector<std::byte> &data, unsigned int &pos) {
    uint64_t revision = 0;
    double time = 0.0;
    glm::vec4 date(0.f);
    std::vector<isf::Value> values;
    sgct::deserializeObject(data, pos, revision);
    sgct::deserializeObject(data, pos, time);
    sgct::deserializeObject(data, pos, date);
    sgct::deserializeObject(data, pos, values);
    std::lock_guard<std::mutex> lock(m_mutex);
    m_syncedTime = time;
    m_syncedDate = date;
    // Of a shader that is still on its way, they would go to the wrong parameters.
    if (revision == m_shaderRevision)
        m_syncedValues = std::move(values);
}

void ShaderLayer::encodeTypeProperties(std::vector<std::byte> &data) {
    std::lock_guard<std::mutex> lock(m_mutex);
    sgct::serializeObject(data, renderData.width);
    sgct::serializeObject(data, renderData.height);
    // The nodes need none of the rest, but a copy of the layer does.
    sgct::serializeObject(data, m_clock.speed());
    sgct::serializeObject(data, m_restartWhenShown);
    sgct::serializeObject(data, static_cast<uint32_t>(m_changedValues.size()));
    for (const auto &[name, changed] : m_changedValues) {
        sgct::serializeObject(data, name);
        sgct::serializeObject(data, changed);
    }
}

void ShaderLayer::decodeTypeProperties(const std::vector<std::byte> &data, unsigned int &pos) {
    std::lock_guard<std::mutex> lock(m_mutex);
    sgct::deserializeObject(data, pos, renderData.width);
    sgct::deserializeObject(data, pos, renderData.height);
    double speed = 1.0;
    uint32_t count = 0;
    sgct::deserializeObject(data, pos, speed);
    sgct::deserializeObject(data, pos, m_restartWhenShown);
    sgct::deserializeObject(data, pos, count);
    m_clock.setSpeed(speed);
    m_changedValues.clear();
    for (uint32_t i = 0; i < count; ++i) {
        std::string name;
        ChangedValue changed;
        sgct::deserializeObject(data, pos, name);
        sgct::deserializeObject(data, pos, changed);
        m_changedValues[name] = changed;
    }
}

// ---- Rendering -------------------------------------------------------------

void ShaderLayer::updateProgram() {
    ShaderPtr shader;
    uint64_t revision = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        shader = m_shader;
        revision = m_shaderRevision;
    }
    if (revision != m_compiledRevision) {
        m_compiledRevision = revision;
        discardPending();
        if (shader)
            beginCompile(shader);
    }
    if (!m_pending.program)
        return;
    if (canCompileInBackground()) {
        GLint complete = GL_TRUE;
        glGetProgramiv(m_pending.program, CompletionStatus, &complete);
        if (!complete)
            return; // the previous program goes on until then
    }
    finishCompile();
}

void ShaderLayer::beginCompile(const ShaderPtr &shader) {
    m_pending.shader = shader;
    m_pending.vertex = startShader(GL_VERTEX_SHADER, isf::vertexSource());
    m_pending.fragment = startShader(GL_FRAGMENT_SHADER, shader->fragment);
    m_pending.program = glCreateProgram();
    glAttachShader(m_pending.program, m_pending.vertex);
    glAttachShader(m_pending.program, m_pending.fragment);
    glLinkProgram(m_pending.program);
}

void ShaderLayer::finishCompile() {
    GLint linked = GL_FALSE;
    glGetProgramiv(m_pending.program, GL_LINK_STATUS, &linked);
    if (!linked) {
        std::string log = infoLog(m_pending.fragment, false);
        GLint compiled = GL_FALSE;
        glGetShaderiv(m_pending.fragment, GL_COMPILE_STATUS, &compiled);
        if (compiled)
            log = infoLog(m_pending.program, true);
        discardPending();
        sgct::Log::Error(std::format("ShaderLayer: {} does not compile:\n{}", filepath(), log));
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_shaderRevision == m_compiledRevision && !m_fileRejected)
            setLoadError(filepath(), "The shader does not compile: " + isf::describeErrors(log));
        return;
    }

    if (m_program.id)
        glDeleteProgram(m_program.id);
    m_program = {};
    m_program.id = m_pending.program;
    m_program.shader = m_pending.shader;
    m_pending.program = 0;
    discardPending();

    const auto location = [this](const std::string &name) { return glGetUniformLocation(m_program.id, name.c_str()); };
    m_program.time = location("TIME");
    m_program.timeDelta = location("TIMEDELTA");
    m_program.renderSize = location("RENDERSIZE");
    m_program.date = location("DATE");
    m_program.frameIndex = location("FRAMEINDEX");
    m_program.gridMode = location("cplay_gridMode");
    m_program.halfFov = location("cplay_halfFov");
    m_program.animated = m_program.time >= 0 || m_program.timeDelta >= 0 || m_program.frameIndex >= 0;
    for (const isf::Input &input : m_program.shader->inputs) {
        const bool event = input.type == isf::InputType::Event;
        m_program.inputs.push_back(location(input.name));
        m_program.since.push_back(event ? location("cplay_since_" + input.name) : -1);
        m_program.animated |= m_program.since.back() >= 0;
    }
    m_picture = {};
    m_eventShown = false;

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_shaderRevision == m_compiledRevision && !m_fileRejected)
        clearLoadError();
}

void ShaderLayer::discardPending() {
    // A program keeps its shaders until it is deleted itself.
    if (m_pending.vertex)
        glDeleteShader(m_pending.vertex);
    if (m_pending.fragment)
        glDeleteShader(m_pending.fragment);
    if (m_pending.program)
        glDeleteProgram(m_pending.program);
    m_pending = {};
}

void ShaderLayer::resizeTexture(int width, int height) {
    if (renderData.texId && width == m_actualWidth && height == m_actualHeight)
        return;
    if (renderData.texId)
        glDeleteTextures(1, &renderData.texId);
    m_actualWidth = width;
    m_actualHeight = height;

    glGenTextures(1, &renderData.texId);
    glBindTexture(GL_TEXTURE_2D, renderData.texId);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void ShaderLayer::render() {
    Picture picture;
    double time = 0.0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        time = isMaster() ? m_clock.now() : m_syncedTime;
        picture.values = valuesFor(*m_program.shader);
        if (m_program.date >= 0)
            picture.date = isMaster() ? localDate() : m_syncedDate;
    }
    const std::vector<isf::Input> &inputs = m_program.shader->inputs;

    GLint maxSize = MaxTextureSize;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    picture.program = m_program.id;
    picture.width = std::clamp(renderData.width, 1, static_cast<int>(maxSize));
    picture.height = std::clamp(renderData.height, 1, static_cast<int>(maxSize));
    picture.gridMode = gridMode();
    picture.halfFov = glm::radians(static_cast<float>(SyncHelper::instance().variables.fov) * 0.5f);
    if (m_program.animated)
        picture.time = time;
    if (picture == m_picture && !m_eventShown)
        return;

    // An event is true in the one picture after it was triggered.
    const bool hasPrevious = m_picture.program == m_program.id;
    std::vector<bool> triggered(inputs.size(), false);
    m_eventShown = false;
    for (size_t i = 0; i < inputs.size(); ++i) {
        if (inputs[i].type != isf::InputType::Event)
            continue;
        const isf::Value &event = picture.values[i];
        // Not when it happened long ago, while the layer was hidden.
        triggered[i] = hasPrevious && event[0] != m_picture.values[i][0] && event[1] >= 0.f && time - event[1] < 1.0;
        m_eventShown |= triggered[i];
    }

    resizeTexture(picture.width, picture.height);

    const GlStateGuard guard;
    // Framebuffers and vertex arrays belong to one context, and the layer may be deleted with
    // another one, so none are kept.
    GLuint framebuffer = 0;
    GLuint vertexArray = 0;
    glGenFramebuffers(1, &framebuffer);
    glGenVertexArrays(1, &vertexArray);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, renderData.texId, 0);
    glBindVertexArray(vertexArray);

    glViewport(0, 0, picture.width, picture.height);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0.f, 0.f, 0.f, 0.f);
    glClear(GL_COLOR_BUFFER_BIT); // where the shader discards

    glUseProgram(m_program.id);
    glUniform1f(m_program.time, static_cast<float>(time));
    glUniform1f(m_program.timeDelta, hasPrevious ? static_cast<float>(std::clamp(time - m_picture.time, 0.0, 0.25)) : 0.f);
    glUniform1i(m_program.frameIndex, static_cast<GLint>(std::fmod(time * 60.0, 2147483647.0)));
    glUniform2f(m_program.renderSize, static_cast<float>(picture.width), static_cast<float>(picture.height));
    glUniform4f(m_program.date, picture.date.x, picture.date.y, picture.date.z, picture.date.w);
    glUniform1i(m_program.gridMode, picture.gridMode);
    glUniform1f(m_program.halfFov, picture.halfFov);
    for (size_t i = 0; i < inputs.size(); ++i) {
        const isf::Value &value = picture.values[i];
        const GLint location = m_program.inputs[i];
        switch (inputs[i].type) {
        case isf::InputType::Float:
            glUniform1f(location, value[0]);
            break;
        case isf::InputType::Bool:
        case isf::InputType::Long:
            glUniform1i(location, static_cast<GLint>(std::lround(value[0])));
            break;
        case isf::InputType::Color:
            glUniform4f(location, value[0], value[1], value[2], value[3]);
            break;
        case isf::InputType::Point2D:
            glUniform2f(location, value[0], value[1]);
            break;
        case isf::InputType::Event:
            glUniform1i(location, triggered[i] ? 1 : 0);
            glUniform1f(m_program.since[i], value[1] < 0.f ? NeverTriggered : std::max(0.f, static_cast<float>(time - value[1])));
            break;
        }
    }
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glDeleteFramebuffers(1, &framebuffer);
    glDeleteVertexArrays(1, &vertexArray);
    m_picture = std::move(picture);
    publishTextureFence();
    m_ready = true;
}
