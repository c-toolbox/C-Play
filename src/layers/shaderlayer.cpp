/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "shaderlayer.h"

#include "application.h"
#include <audio/soundanalyser.h>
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
using audio::SoundFrame;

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

// Texture units while drawing.
constexpr GLint ImageUnit = 0;
constexpr GLint WaveformUnit = 1;
constexpr GLint SpectrumUnit = 2;

// In the order of SoundFrame::Band.
constexpr const char *BandNames[] = {"level", "bass", "mid", "treble", "beat"};

// Where the picture of an eye is in the texture of a layer: texture = matrix * picture + offset,
// both 0..1. As the renderers have it, see tr_uv in layersrenderer.cpp.
struct EyePicture {
    glm::mat2 matrix;
    glm::vec2 offset;
};

std::vector<EyePicture> eyePictures(int stereoMode, bool flipY) {
    std::vector<EyePicture> eyes;
    switch (stereoMode) {
    case BaseLayer::StereoMode::SBS_3D:
        eyes = {{{{0.5f, 0.f}, {0.f, 1.f}}, {0.f, 0.f}}, {{{0.5f, 0.f}, {0.f, 1.f}}, {0.5f, 0.f}}};
        break;
    case BaseLayer::StereoMode::TB_3D:
        eyes = {{{{1.f, 0.f}, {0.f, 0.5f}}, {0.f, 0.5f}}, {{{1.f, 0.f}, {0.f, 0.5f}}, {0.f, 0.f}}};
        break;
    case BaseLayer::StereoMode::TBF_3D:
        eyes = {{{{0.f, 1.f}, {-0.5f, 0.f}}, {0.5f, 0.f}}, {{{0.f, 1.f}, {-0.5f, 0.f}}, {1.f, 0.f}}};
        break;
    default:
        eyes = {{glm::mat2(1.f), {0.f, 0.f}}};
        break;
    }
    if (flipY) {
        for (EyePicture &eye : eyes) {
            eye.offset += eye.matrix[1];
            eye.matrix[1] = -eye.matrix[1];
        }
    }
    return eyes;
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

void ShaderLayer::Clock::set(double seconds) {
    m_base = seconds;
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
    releaseEffect();
    if (m_soundTextures[0])
        glDeleteTextures(static_cast<GLsizei>(m_soundTextures.size()), m_soundTextures.data());
    m_soundTextures = {};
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
    if (m_program.id && (updateRendering || !ready())) {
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
    return m_ready && (m_effect || renderData.texId != 0);
}

bool ShaderLayer::hasTexture() const {
    return !m_effect;
}

unsigned int ShaderLayer::textureId() const {
    return m_effect ? m_previewTexture.load() : BaseLayer::textureId();
}

int ShaderLayer::width() const {
    return m_effect && m_previewTexture ? m_previewWidth.load() : BaseLayer::width();
}

int ShaderLayer::height() const {
    return m_effect && m_previewTexture ? m_previewHeight.load() : BaseLayer::height();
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

void ShaderLayer::useFile(const std::string &path) {
    setFilePath(path);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_changedValues.clear();
        m_soundLinks.clear();
        m_events.clear();
    }
    reloadFile();
}

bool ShaderLayer::replaceFile(const std::string &path) {
    if (!readFile(true, &path))
        return false;
    watchFile();
    return true;
}

bool ShaderLayer::readFile(bool force, const std::string *replacement) {
    const auto fail = [&](const std::string &reason) {
        if (!replacement)
            rejectFile(reason);
        return false;
    };
    QFile file(QString::fromStdString(replacement ? *replacement : filepath()));
    if (!file.open(QIODevice::ReadOnly))
        return fail("The shader file cannot be read");
    if (file.size() > MaxFileSize)
        return fail("The file is too large to be a shader");
    std::string source = TextEncoding::toUtf8(file.readAll()).toStdString();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!force && m_shader && source == m_source)
            return true;
    }

    isf::ParseResult result = isf::parse(source);
    if (!result.shader)
        return fail("This shader cannot be used: " + result.error);
    if (replacement)
        setFilePath(*replacement);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_source = std::move(source);
        m_shader = std::move(result.shader);
        m_shaderRevision = nextRevision();
        updateEffectLocked();
        m_fileRejected = false;
        // What it says was about the earlier content. Compiling can set it again.
        clearLoadError();
    }
    setNeedSync();
    return true;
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

bool ShaderLayer::suitsDome() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_shader && m_shader->usesDirection;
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
    m_clock.set(0.0);
    // The times of the triggers are on the clock that just started over.
    for (auto &[name, event] : m_events)
        event[1] = -1.f;
}

void ShaderLayer::setTime(double seconds) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_clock.set(seconds);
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

std::vector<isf::Value> ShaderLayer::valuesFor(const isf::Shader &shader, const SoundFrame &sound) const {
    std::vector<isf::Value> values;
    values.reserve(shader.inputs.size());
    for (const isf::Input &input : shader.inputs) {
        if (isMaster()) {
            isf::Value value = valueOf(input);
            const auto link = m_soundLinks.find(input.name);
            if (link != m_soundLinks.end() && input.type == isf::InputType::Float) {
                value[0] += link->second.amount * (input.maximum[0] - input.minimum[0]) * sound.bands[static_cast<size_t>(link->second.band)];
                value = input.clamped(value);
            }
            values.push_back(value);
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

// ---- Effect ----------------------------------------------------------------

bool ShaderLayer::needsPicture() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_shader && !m_shader->image.empty();
}

bool ShaderLayer::usedAsEffect() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_usedAsEffect;
}

void ShaderLayer::setUsedAsEffect(bool effect) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_usedAsEffect == effect)
            return;
        m_usedAsEffect = effect;
        updateEffectLocked();
    }
    setNeedSync();
}

void ShaderLayer::updateEffectLocked() {
    m_effect = m_usedAsEffect || (m_shader && !m_shader->image.empty());
}

std::vector<std::string> ShaderLayer::effectTargets() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_targets;
}

void ShaderLayer::setEffectTargets(std::vector<std::string> names) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_targets = std::move(names);
}

void ShaderLayer::setTargetIdentifiers(std::vector<uint32_t> identifiers) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_targetIdentifiers = std::move(identifiers);
}

int ShaderLayer::effectReduction() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_effectReduction;
}

void ShaderLayer::setEffectReduction(int reduction) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_effectReduction = reduction >= 4 ? 4 : reduction >= 2 ? 2 : 1;
    }
    setNeedSync();
}

// ---- Sound -----------------------------------------------------------------

bool ShaderLayer::setSoundLink(const QString &name, int band, double amount) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const std::string key = name.toStdString();
    const isf::Input *input = m_shader ? m_shader->input(key) : nullptr;
    if (!input || (input->type != isf::InputType::Float && input->type != isf::InputType::Event) || !std::isfinite(amount))
        return false;
    if (band < 0)
        return m_soundLinks.erase(key) > 0;
    const SoundLink link{std::min<int>(band, SoundFrame::BandCount - 1), static_cast<float>(std::clamp(amount, -1.0, 1.0))};
    const auto previous = m_soundLinks.find(key);
    if (previous != m_soundLinks.end() && previous->second.band == link.band && previous->second.amount == link.amount)
        return false;
    m_soundLinks[key] = link;
    return true;
}

QVariantMap ShaderLayer::soundLinks() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    QVariantMap map;
    for (const auto &[name, link] : m_soundLinks)
        map[QString::fromStdString(name)] = QVariantMap{{QStringLiteral("band"), link.band},
                                                        {QStringLiteral("amount"), link.amount}};
    return map;
}

QJsonObject ShaderLayer::soundLinksToJson() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    QJsonObject object;
    for (const auto &[name, link] : m_soundLinks)
        object.insert(QString::fromStdString(name),
                      QJsonObject{{QStringLiteral("band"), QLatin1String(BandNames[link.band])},
                                  {QStringLiteral("amount"), std::round(static_cast<double>(link.amount) * 1.0e4) / 1.0e4}});
    return object;
}

void ShaderLayer::setSoundLinksFromJson(const QJsonObject &links) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_soundLinks.clear();
    for (auto it = links.begin(); it != links.end(); ++it) {
        const QJsonObject object = it->toObject();
        const auto name = std::ranges::find(BandNames, object.value(QStringLiteral("band")).toString().toStdString());
        const double amount = object.value(QStringLiteral("amount")).toDouble();
        if (name != std::end(BandNames))
            m_soundLinks[it.key().toStdString()] = {static_cast<int>(name - std::begin(BandNames)),
                                                    static_cast<float>(std::clamp(amount, -1.0, 1.0))};
    }
}

bool ShaderLayer::followsSound() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return followsSoundLocked();
}

bool ShaderLayer::followsSoundLocked() const {
    if (!m_shader)
        return false;
    return m_shader->usesSound() || std::ranges::any_of(m_soundLinks, [this](const auto &link) { return m_shader->input(link.first); });
}

SoundFrame ShaderLayer::soundLocked() {
    if (!isMaster())
        return m_syncedSound;
    if (m_exampleSound)
        return SoundFrame::example(m_clock.now());
    if (alpha() <= 0.f || !followsSoundLocked())
        return {};

    const SoundFrame sound = audio::SoundAnalyser::instance().current();
    const auto now = std::chrono::steady_clock::now();
    const bool watching = now - m_beatsTime < std::chrono::milliseconds(500); // not just shown
    if (watching && sound.beats != m_beats) {
        for (const auto &[name, link] : m_soundLinks) {
            const isf::Input *input = m_shader->input(name);
            if (!input || input->type != isf::InputType::Event)
                continue;
            isf::Value &event = m_events[name];
            event[0] += 1.f;
            event[1] = static_cast<float>(m_clock.now());
        }
    }
    m_beats = sound.beats;
    m_beatsTime = now;
    return sound;
}

// ---- Sync ------------------------------------------------------------------

namespace {
// The parts of the sound in encodeTypeAlways().
constexpr uint8_t SoundLevels = 1;
constexpr uint8_t SoundWaveform = 2;
constexpr uint8_t SoundSpectrum = 4;

uint8_t usedSound(const isf::Shader &shader) {
    return (shader.readsLevels ? SoundLevels : 0) | (shader.waveforms.empty() ? 0 : SoundWaveform)
           | (shader.spectra.empty() ? 0 : SoundSpectrum);
}
} // namespace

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
    updateEffectLocked();
}

void ShaderLayer::encodeTypeAlways(std::vector<std::byte> &data) {
    const glm::vec4 date = localDate();
    std::lock_guard<std::mutex> lock(m_mutex);
    const SoundFrame sound = soundLocked();
    sgct::serializeObject(data, m_shaderRevision);
    sgct::serializeObject(data, m_clock.now());
    sgct::serializeObject(data, date);
    sgct::serializeObject(data, m_shader ? valuesFor(*m_shader, sound) : std::vector<isf::Value>());
    sgct::serializeObject(data, m_effect ? m_targetIdentifiers : std::vector<uint32_t>());

    const uint8_t parts = m_shader && alpha() > 0.f ? usedSound(*m_shader) : 0;
    sgct::serializeObject(data, parts);
    if (parts & SoundLevels)
        sgct::serializeObject(data, sound.bands);
    if (parts & SoundWaveform)
        sgct::serializeObject(data, sound.waveform);
    if (parts & SoundSpectrum)
        sgct::serializeObject(data, sound.spectrum);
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
    std::vector<uint32_t> targets;
    SoundFrame sound;
    uint8_t parts = 0;
    sgct::deserializeObject(data, pos, targets);
    sgct::deserializeObject(data, pos, parts);
    if (parts & SoundLevels)
        sgct::deserializeObject(data, pos, sound.bands);
    if (parts & SoundWaveform)
        sgct::deserializeObject(data, pos, sound.waveform);
    if (parts & SoundSpectrum)
        sgct::deserializeObject(data, pos, sound.spectrum);
    std::lock_guard<std::mutex> lock(m_mutex);
    m_syncedTime = time;
    m_syncedDate = date;
    m_syncedSound = sound;
    m_targetIdentifiers = std::move(targets);
    // Of a shader that is still on its way, they would go to the wrong parameters.
    if (revision == m_shaderRevision)
        m_syncedValues = std::move(values);
}

void ShaderLayer::encodeTypeProperties(std::vector<std::byte> &data) {
    std::lock_guard<std::mutex> lock(m_mutex);
    sgct::serializeObject(data, renderData.width);
    sgct::serializeObject(data, renderData.height);
    sgct::serializeObject(data, m_usedAsEffect);
    sgct::serializeObject(data, m_effectReduction);
    // The nodes need none of the rest, but a copy of the layer does.
    sgct::serializeObject(data, m_clock.speed());
    sgct::serializeObject(data, m_restartWhenShown);
    sgct::serializeObject(data, static_cast<uint32_t>(m_changedValues.size()));
    for (const auto &[name, changed] : m_changedValues) {
        sgct::serializeObject(data, name);
        sgct::serializeObject(data, changed);
    }
    sgct::serializeObject(data, static_cast<uint32_t>(m_soundLinks.size()));
    for (const auto &[name, link] : m_soundLinks) {
        sgct::serializeObject(data, name);
        sgct::serializeObject(data, link);
    }
    sgct::serializeObject(data, static_cast<uint32_t>(m_targets.size()));
    for (const std::string &name : m_targets)
        sgct::serializeObject(data, name);
}

void ShaderLayer::decodeTypeProperties(const std::vector<std::byte> &data, unsigned int &pos) {
    std::lock_guard<std::mutex> lock(m_mutex);
    sgct::deserializeObject(data, pos, renderData.width);
    sgct::deserializeObject(data, pos, renderData.height);
    sgct::deserializeObject(data, pos, m_usedAsEffect);
    sgct::deserializeObject(data, pos, m_effectReduction);
    updateEffectLocked();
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
    sgct::deserializeObject(data, pos, count);
    m_soundLinks.clear();
    for (uint32_t i = 0; i < count; ++i) {
        std::string name;
        SoundLink link;
        sgct::deserializeObject(data, pos, name);
        sgct::deserializeObject(data, pos, link);
        m_soundLinks[name] = link;
    }
    sgct::deserializeObject(data, pos, count);
    m_targets.clear();
    for (uint32_t i = 0; i < count; ++i)
        sgct::deserializeObject(data, pos, m_targets.emplace_back());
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
    m_program.sound = location("cplay_sound");
    m_program.beat = location("cplay_beat");
    m_program.uvMatrix = location("cplay_uvMatrix");
    m_program.uvOffset = location("cplay_uvOffset");
    m_program.effect = location("cplay_effect");
    m_program.strength = location("cplay_strength");
    m_program.imageSize = location("cplay_imageSize");
    m_program.imageMatrix = location("cplay_imageMatrix");
    m_program.imageOffset = location("cplay_imageOffset");
    m_program.layerSize = location("cplay_layerSize");
    m_program.region = location("cplay_region");
    m_program.rotation = location("cplay_rotation");
    m_program.animated = m_program.time >= 0 || m_program.timeDelta >= 0 || m_program.frameIndex >= 0;
    for (const isf::Input &input : m_program.shader->inputs) {
        const bool event = input.type == isf::InputType::Event;
        m_program.inputs.push_back(location(input.name));
        m_program.since.push_back(event ? location("cplay_since_" + input.name) : -1);
        m_program.animated |= m_program.since.back() >= 0;
    }
    m_frame = {};
    m_eventShown = false;

    // Which texture is in which unit does not change.
    {
        const isf::Shader &shader = *m_program.shader;
        GLint previous = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &previous);
        glUseProgram(m_program.id);
        glUniform1i(location("cplay_image"), ImageUnit);
        if (!shader.image.empty())
            glUniform1i(location(shader.image), ImageUnit);
        for (const std::string &name : shader.waveforms)
            glUniform1i(location(name), WaveformUnit);
        for (const std::string &name : shader.spectra)
            glUniform1i(location(name), SpectrumUnit);
        glUseProgram(static_cast<GLuint>(previous));
    }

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

bool ShaderLayer::beginFrame() {
    Frame frame;
    double time = 0.0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        frame.sound = soundLocked();
        frame.values = valuesFor(*m_program.shader, frame.sound);
        time = isMaster() ? m_clock.now() : m_syncedTime;
        if (m_program.date >= 0)
            frame.date = isMaster() ? localDate() : m_syncedDate;
    }
    const uint8_t used = usedSound(*m_program.shader);
    frame.sound.beats = 0;
    if (!(used & SoundLevels))
        frame.sound.bands = {};
    if (!(used & SoundWaveform))
        frame.sound.waveform = SoundFrame().waveform;
    if (!(used & SoundSpectrum))
        frame.sound.spectrum = {};
    frame.program = m_program.id;
    frame.halfFov = glm::radians(static_cast<float>(SyncHelper::instance().variables.fov) * 0.5f);
    if (m_program.animated)
        frame.time = time;
    if (frame == m_frame && !m_eventShown)
        return false;

    // An event is true in the one picture after it was triggered.
    const std::vector<isf::Input> &inputs = m_program.shader->inputs;
    const bool hasPrevious = m_frame.program == m_program.id;
    m_triggered.assign(inputs.size(), false);
    m_eventShown = false;
    for (size_t i = 0; i < inputs.size(); ++i) {
        if (inputs[i].type != isf::InputType::Event)
            continue;
        const isf::Value &event = frame.values[i];
        // Not when it happened long ago, while the layer was hidden.
        m_triggered[i] = hasPrevious && event[0] != m_frame.values[i][0] && event[1] >= 0.f && time - event[1] < 1.0;
        m_eventShown |= m_triggered[i];
    }
    m_frameStep = hasPrevious ? static_cast<float>(std::clamp(time - m_frameTime, 0.0, 0.25)) : 0.f;
    m_frameTime = time;
    m_frame = std::move(frame);
    bindSound();
    return true;
}

// The textures for the units of the sound, with that of this frame.
void ShaderLayer::bindSound() {
    const uint8_t used = usedSound(*m_program.shader);
    if (!(used & (SoundWaveform | SoundSpectrum)))
        return;

    GLint texture = 0, buffer = 0, rowLength = 0, alignment = 4;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &buffer);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (!m_soundTextures[0]) {
        glGenTextures(static_cast<GLsizei>(m_soundTextures.size()), m_soundTextures.data());
        for (const unsigned int id : m_soundTextures) {
            glBindTexture(GL_TEXTURE_2D, id);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, SoundFrame::Points, 1, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            // Shaders read any of the channels.
            constexpr GLint Grey[] = {GL_RED, GL_RED, GL_RED, GL_ONE};
            glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, Grey);
        }
    }
    const uint8_t *points[] = {m_frame.sound.waveform.data(), m_frame.sound.spectrum.data()};
    for (size_t i = 0; i < m_soundTextures.size(); ++i) {
        glBindTexture(GL_TEXTURE_2D, m_soundTextures[i]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SoundFrame::Points, 1, GL_RED, GL_UNSIGNED_BYTE, points[i]);
    }
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(texture));
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(buffer));
    glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength);
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
}

namespace {

// Draws into a texture. Framebuffers and vertex arrays belong to one context, and the layer may be
// deleted with another one, so none are kept.
class TextureTarget {
public:
    explicit TextureTarget(GLuint texture) {
        glGenFramebuffers(1, &m_framebuffer);
        glGenVertexArrays(1, &m_vertexArray);
        glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        glBindVertexArray(m_vertexArray);
        glDisable(GL_BLEND);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_STENCIL_TEST);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glClearColor(0.f, 0.f, 0.f, 0.f);
        glClear(GL_COLOR_BUFFER_BIT); // where the shader discards
    }
    ~TextureTarget() {
        glDeleteFramebuffers(1, &m_framebuffer);
        glDeleteVertexArrays(1, &m_vertexArray);
    }
    TextureTarget(const TextureTarget &) = delete;
    TextureTarget &operator=(const TextureTarget &) = delete;

private:
    const GlStateGuard m_guard;
    GLuint m_framebuffer = 0;
    GLuint m_vertexArray = 0;
};

} // namespace

// Draws one picture into the bound framebuffer. uvMatrix and uvOffset lead from there (0..1) to the
// picture, whose size is that of the framebuffer turned the same way.
void ShaderLayer::draw(const Mapping &mapping, glm::ivec2 position, glm::ivec2 size, const glm::mat2 &uvMatrix, glm::vec2 uvOffset) {
    const glm::vec2 pixels(size);
    const glm::vec2 pictureSize = glm::abs(uvMatrix[0].x) > 0.5f ? pixels : glm::vec2(pixels.y, pixels.x);

    // The renderers expect to find the units as they left them.
    const bool sound = usedSound(*m_program.shader) & (SoundWaveform | SoundSpectrum);
    GLint previous[2] = {};
    for (GLint i = 0; sound && i < 2; ++i) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + WaveformUnit + i));
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous[i]);
        glBindTexture(GL_TEXTURE_2D, m_soundTextures[static_cast<size_t>(i)]);
    }

    glViewport(position.x, position.y, size.x, size.y);
    glUseProgram(m_program.id);
    glUniform1f(m_program.time, static_cast<float>(m_program.shader->loopedTime(m_frameTime, m_frame.values)));
    glUniform1f(m_program.timeDelta, m_frameStep);
    glUniform1i(m_program.frameIndex, static_cast<GLint>(std::fmod(m_frameTime * 60.0, 2147483647.0)));
    glUniform2f(m_program.renderSize, pictureSize.x, pictureSize.y);
    glUniform4f(m_program.date, m_frame.date.x, m_frame.date.y, m_frame.date.z, m_frame.date.w);
    const auto &bands = m_frame.sound.bands;
    glUniform4f(m_program.sound, bands[SoundFrame::Level], bands[SoundFrame::Bass], bands[SoundFrame::Mid], bands[SoundFrame::Treble]);
    glUniform1f(m_program.beat, bands[SoundFrame::Beat]);

    glUniform1i(m_program.gridMode, mapping.gridMode);
    glUniform1f(m_program.halfFov, mapping.halfFov);
    glUniform2f(m_program.layerSize, mapping.layerSize.x, mapping.layerSize.y);
    glUniform4fv(m_program.region, 1, &mapping.region[0]);
    glUniformMatrix3fv(m_program.rotation, 1, GL_FALSE, &mapping.rotation[0][0]);
    glUniform1i(m_program.effect, mapping.effect);
    glUniform1f(m_program.strength, mapping.strength);
    glUniformMatrix2fv(m_program.uvMatrix, 1, GL_FALSE, &uvMatrix[0][0]);
    glUniform2f(m_program.uvOffset, uvOffset.x, uvOffset.y);
    glUniform2f(m_program.imageSize, pictureSize.x, pictureSize.y);

    const std::vector<isf::Input> &inputs = m_program.shader->inputs;
    for (size_t i = 0; i < inputs.size(); ++i) {
        const isf::Value &value = m_frame.values[i];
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
            glUniform1i(location, m_triggered[i] ? 1 : 0);
            glUniform1f(m_program.since[i], value[1] < 0.f ? NeverTriggered : std::max(0.f, static_cast<float>(m_frameTime - value[1])));
            break;
        }
    }
    glDrawArrays(GL_TRIANGLES, 0, 3);

    for (GLint i = 0; sound && i < 2; ++i) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + WaveformUnit + i));
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous[i]));
    }
    glActiveTexture(GL_TEXTURE0);
}

void ShaderLayer::render() {
    if (m_effect) {
        // Drawn by applyEffects().
        if (renderData.texId)
            glDeleteTextures(1, &renderData.texId);
        renderData.texId = 0;
        m_ready = true;
        return;
    }
    releaseEffect();
    if (!m_program.shader->image.empty())
        return; // of the file before, while that of this one compiles

    GLint maxSize = MaxTextureSize;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    const glm::ivec2 size(std::clamp(renderData.width, 1, static_cast<int>(maxSize)),
                          std::clamp(renderData.height, 1, static_cast<int>(maxSize)));
    const bool sameTarget = renderData.texId && size == glm::ivec2(m_actualWidth, m_actualHeight) && gridMode() == m_actualGridMode;
    if (!beginFrame() && sameTarget)
        return;
    resizeTexture(size.x, size.y);
    m_actualGridMode = gridMode();

    Mapping mapping;
    mapping.gridMode = gridMode();
    mapping.halfFov = m_frame.halfFov;
    mapping.layerSize = size;
    {
        const TextureTarget target(renderData.texId);
        draw(mapping, {0, 0}, size, glm::mat2(1.f), {0.f, 0.f});
    }
    publishTextureFence();
    m_ready = true;
}

// ---- Drawing as an effect ----------------------------------------------------

void ShaderLayer::applyEffects(const std::vector<std::shared_ptr<BaseLayer>> &layers,
                               const std::function<bool(const std::shared_ptr<BaseLayer> &)> &isShown) {
    for (const auto &layer : layers) {
        layer->setEffectTexture(nullptr);
        for (const auto &sublayer : layer->getSubLayers()) {
            if (sublayer)
                sublayer->setEffectTexture(nullptr);
        }
    }

    for (const auto &layer : layers) {
        if (layer->type() != BaseLayer::LayerType::SHADER)
            continue;
        auto *effect = static_cast<ShaderLayer *>(layer.get());
        if (!effect->m_effect)
            continue;
        std::vector<uint32_t> targets;
        {
            std::lock_guard<std::mutex> lock(effect->m_mutex);
            targets = effect->m_targetIdentifiers;
        }
        // Textures of the previous frame are used again, or deleted below.
        effect->m_previousEffectTextures = std::exchange(effect->m_effectTextures, {});
        const float alpha = effect->alpha();
        if (alpha > 0.f && effect->m_program.id && !targets.empty()) {
            effect->beginFrame();
            for (const auto &target : layers) {
                if (std::ranges::find(targets, target->identifier()) == targets.end() || !target->ready()
                    || !target->hasTexture() || target->alpha() <= 0.f || (isShown && !isShown(target)))
                    continue;
                // When both fade in or out, as with their slide, the effect keeps its strength.
                const float shown = target->alpha() / std::max(target->maximumAlpha(), 0.01f);
                float strength = std::clamp(alpha / shown, alpha, std::max(alpha, effect->maximumAlpha()));
                strength *= effect->renderAlpha() / alpha; // of the timeline
                if (strength > 0.f)
                    effect->applyTo(*target, std::min(strength, 1.f));
            }
        }
        effect->m_previousEffectTextures.clear();
        if (effect->m_effectTextures.empty())
            effect->m_previewTexture = 0;
    }
}

void ShaderLayer::applyTo(BaseLayer &layer, float strength) {
    const uint64_t key = static_cast<uint64_t>(layer.identifier()) << 16;
    if (!layer.hasSubLayers()) {
        if (const unsigned int source = layer.shownTextureId())
            layer.setEffectTexture(drawEffect(source, layer, strength, key));
        return;
    }
    // Parts of the layer usually show the texture of the layer, or else have one of their own.
    const unsigned int whole = layer.textureId();
    std::map<unsigned int, std::shared_ptr<EffectTexture>> drawn;
    for (const auto &part : layer.getSubLayers()) {
        const unsigned int source = part && part->type() != BaseLayer::LayerType::AUDIO ? part->shownTextureId() : 0;
        if (!source)
            continue;
        std::shared_ptr<EffectTexture> &texture = drawn[source];
        if (!texture)
            texture = drawEffect(source, part->textureId() == whole ? layer : *part, strength, key + drawn.size());
        part->setEffectTexture(texture);
    }
}

// Draws the texture of a layer anew. The result has the same layout, so that it can take its place.
std::shared_ptr<EffectTexture> ShaderLayer::drawEffect(unsigned int source, const BaseLayer &shownAs, float strength, uint64_t key) {
    GLint previous = 0, width = 0, height = 0, depth = 8;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
    glBindTexture(GL_TEXTURE_2D, source);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_RED_SIZE, &depth);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous));
    if (width <= 0 || height <= 0)
        return nullptr;

    const int reduction = effectReduction();
    const glm::ivec2 size(std::max(2, width / reduction), std::max(2, height / reduction));
    const GLenum format = depth > 8 ? GL_RGBA16F : GL_RGBA8;
    std::shared_ptr<EffectTexture> &texture = m_effectTextures[key];
    if (const auto kept = m_previousEffectTextures.find(key); kept != m_previousEffectTextures.end())
        texture = kept->second;
    if (!texture || texture->width != size.x || texture->height != size.y || texture->format != format) {
        texture = std::make_shared<EffectTexture>();
        texture->width = size.x;
        texture->height = size.y;
        texture->format = format;
        glBindTexture(GL_TEXTURE_2D, texture->id);
        glTexStorage2D(GL_TEXTURE_2D, 1, format, size.x, size.y);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous));
    }

    const bool flipY = shownAs.renderFlipY();
    Mapping mapping;
    mapping.gridMode = shownAs.gridMode();
    mapping.halfFov = m_frame.halfFov;
    mapping.layerSize = {width, height};
    mapping.effect = m_program.shader->image.empty() ? 2 : 1;
    mapping.strength = strength;
    // The renderers lay the region of interest over the grid: picture = grid * roi.zw + roi.xy.
    const glm::vec4 roi = shownAs.renderRoi();
    const glm::vec2 start(roi.x, flipY ? 1.f - roi.y - roi.w : roi.y);
    if (roi.z > 0.f && roi.w > 0.f)
        mapping.region = glm::vec4(1.f / roi.z, 1.f / roi.w, -start.x / roi.z, -start.y / roi.w);
    if (shownAs.fisheyeCropActive()) {
        mapping.halfFov = glm::radians(FisheyeCropMeshFov * 0.5f);
        mapping.rotation = glm::mat3(shownAs.fisheyeCropRotation());
    }

    {
        const TextureTarget target(texture->id);
        glActiveTexture(GL_TEXTURE0 + ImageUnit);
        glBindTexture(GL_TEXTURE_2D, source);
        glUseProgram(m_program.id);
        for (const EyePicture &eye : eyePictures(shownAs.renderStereoMode(), flipY)) {
            const glm::vec2 opposite = eye.matrix * glm::vec2(1.f) + eye.offset;
            const glm::vec2 corner = glm::min(eye.offset, opposite);
            const glm::vec2 extent = glm::abs(opposite - eye.offset);
            const glm::ivec2 begin(glm::round(corner * glm::vec2(size)));
            const glm::ivec2 end(glm::round((corner + extent) * glm::vec2(size)));
            const glm::mat2 inverse = glm::inverse(eye.matrix);
            glUniformMatrix2fv(m_program.imageMatrix, 1, GL_FALSE, &eye.matrix[0][0]);
            glUniform2f(m_program.imageOffset, eye.offset.x, eye.offset.y);
            draw(mapping, begin, end - begin, inverse * glm::mat2(extent.x, 0.f, 0.f, extent.y), inverse * (corner - eye.offset));
        }
    }

    if (m_effectTextures.size() == 1) {
        m_previewWidth = size.x;
        m_previewHeight = size.y;
        renderData.flipY = flipY;
        publishTextureFence();
        m_previewTexture = texture->id;
    }
    return texture;
}

void ShaderLayer::releaseEffect() {
    if (m_effectTextures.empty() && !m_previewTexture)
        return;
    m_previewTexture = 0;
    m_effectTextures.clear();
    renderData.flipY = false;
}
