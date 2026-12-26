/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SHADERLAYER_H
#define SHADERLAYER_H

#include <layers/baselayer.h>
#include <utils/isfshader.h>

#include <QJsonObject>
#include <QString>
#include <QVariant>
#include <glm/glm.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct ShaderFileWatch;

// Draws a fragment shader (ISF, see utils/isfshader.h) into the layer texture, on every machine
// by itself. The master reads the file and sends the source, so the nodes do not need it. It
// also sends the time and the parameter values each frame, so all nodes draw the same picture.
class ShaderLayer : public BaseLayer {
public:
    ShaderLayer();
    ~ShaderLayer();

    void cleanup() override;
    void initialize() override;
    void update(bool updateRendering = true) override;
    void updateFrame() override;
    bool ready() const override;
    bool hasTexture() const override;

    // Shown and hidden. The time keeps running while the layer is hidden.
    void start() override;
    void stop() override;
    bool pause() override;

    // Master, GUI thread: reads the file again, also when it has not changed.
    void reloadFile();
    // Changes when the shader does, and with it the parameters.
    uint64_t shaderRevision() const;
    QString description() const;

    // The texture size that suits a grid mode: square for a dome, 2:1 for a sphere.
    static void defaultTextureSize(int gridMode, int &width, int &height);
    void useDefaultTextureSize();
    void setTextureSize(int width, int height);
    // Follows a change of grid mode, unless the size was set to something else.
    void gridModeChanged(int previousGridMode);

    double speed() const;
    void setSpeed(double speed);
    // Starts from time 0 each time the layer is shown (default).
    bool restartWhenShown() const;
    void setRestartWhenShown(bool restart);
    // Holds the time. Not saved.
    bool timePaused() const;
    void setTimePaused(bool paused);
    void restartTime();
    double shaderTime() const;

    // The parameters of the shader for the user interface: name, label, type, range and choices.
    QVariantList inputDefinitions() const;
    // Their values, by name: a list of numbers, one for all but colours and points.
    QVariantMap inputValues() const;
    // False when there is no such parameter or it has that value already.
    bool setInputValue(const QString &name, const QVariantList &value);
    void triggerEvent(const QString &name);
    void resetInputs();

    // The values that were changed, also those the shader does not have at the moment (the file
    // may be missing).
    QJsonObject inputsToJson() const;
    void setInputsFromJson(const QJsonObject &values);

    void encodeTypeCore(std::vector<std::byte> &data) override;
    void decodeTypeCore(const std::vector<std::byte> &data, unsigned int &pos) override;
    void encodeTypeAlways(std::vector<std::byte> &data) override;
    void decodeTypeAlways(const std::vector<std::byte> &data, unsigned int &pos) override;
    void encodeTypeProperties(std::vector<std::byte> &data) override;
    void decodeTypeProperties(const std::vector<std::byte> &data, unsigned int &pos) override;

private:
    friend struct ShaderFileWatch;

    using ShaderPtr = std::shared_ptr<const cplay::isf::Shader>;

    // Seconds that can run at another speed, pause and start over.
    class Clock {
    public:
        double now() const;
        void setSpeed(double speed);
        void setPaused(bool paused);
        void restart();
        double speed() const { return m_speed; }
        bool paused() const { return m_paused; }

    private:
        double m_base = 0.0;
        std::chrono::steady_clock::time_point m_since = std::chrono::steady_clock::now();
        double m_speed = 1.0;
        bool m_paused = false;
    };

    struct ChangedValue {
        cplay::isf::Value value{};
        int components = 1;
    };

    // A linked program and where its uniforms are.
    struct Program {
        unsigned int id = 0;
        ShaderPtr shader;
        int time = -1;
        int timeDelta = -1;
        int renderSize = -1;
        int date = -1;
        int frameIndex = -1;
        int gridMode = -1;
        int halfFov = -1;
        std::vector<int> inputs;
        std::vector<int> since; // events: seconds since the last trigger
        bool animated = false;  // depends on the time
    };

    // Everything a picture depends on, to skip drawing the same one again.
    struct Picture {
        unsigned int program = 0;
        int width = 0;
        int height = 0;
        int gridMode = 0;
        float halfFov = 0.f;
        double time = 0.0;
        glm::vec4 date = glm::vec4(0.f);
        std::vector<cplay::isf::Value> values; // in the order of the inputs

        bool operator==(const Picture &) const = default;
    };

    // Master: takes over the content of the file, unless it is unchanged and force is false.
    void readFile(bool force);
    void rejectFile(const std::string &reason);
    void watchFile();
    void stopWatchingFile();

    // Call with m_mutex held.
    std::vector<cplay::isf::Value> valuesFor(const cplay::isf::Shader &shader) const;
    cplay::isf::Value valueOf(const cplay::isf::Input &input) const;
    void restartTimeLocked();

    // Render thread.
    void updateProgram();
    void beginCompile(const ShaderPtr &shader);
    void finishCompile();
    void discardPending();
    void render();
    void resizeTexture(int width, int height);

    // Set on the GUI thread (master) or by the sync data (nodes), read by the render thread and
    // the sync encoder.
    mutable std::mutex m_mutex;
    std::string m_source;
    bool m_hasSource = false;
    bool m_fileRejected = false; // the file cannot be used, so m_source is what it held before
    ShaderPtr m_shader;
    uint64_t m_shaderRevision = 0; // 0 without a shader, the same on the master and the nodes
    std::map<std::string, ChangedValue> m_changedValues;
    std::map<std::string, cplay::isf::Value> m_events; // number of triggers, time of the last one
    Clock m_clock;                                     // master
    // Nodes: what the master sent for this frame.
    std::vector<cplay::isf::Value> m_syncedValues; // in the order of the inputs
    double m_syncedTime = 0.0;
    glm::vec4 m_syncedDate = glm::vec4(0.f);
    bool m_restartWhenShown = true;

    std::atomic_bool m_ready{false};
    std::atomic_bool m_shown{false};
    std::shared_ptr<ShaderFileWatch> m_watch;

    // Render thread.
    Program m_program;
    uint64_t m_compiledRevision = 0; // the last one handed to the compiler
    struct Pending {
        unsigned int program = 0;
        unsigned int vertex = 0;
        unsigned int fragment = 0;
        ShaderPtr shader;
    } m_pending;
    Picture m_picture;
    bool m_eventShown = false;       // the last picture had an event that has to be taken back
    bool m_updatedThisFrame = false; // by update(), so updateFrame() has nothing to do
    int m_actualWidth = 0;
    int m_actualHeight = 0;
};

#endif // SHADERLAYER_H
