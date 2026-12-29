/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SHADERLAYER_H
#define SHADERLAYER_H

#include <audio/soundfeatures.h>
#include <layers/baselayer.h>
#include <utils/effecttexture.h>
#include <utils/isfshader.h>

#include <QJsonObject>
#include <QString>
#include <QVariant>
#include <glm/glm.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct ShaderFileWatch;

// Draws a fragment shader (ISF, see utils/isfshader.h) into the layer texture, on every machine
// by itself. The master reads the file and sends the source, so the nodes do not need it. It
// also sends the time and the parameter values each frame, so all nodes draw the same picture.
//
// It can also be used as an effect. Then it has no picture of its own, but draws those of other
// layers of its slide anew, and is as strong as it is visible (see applyEffects()).
//
// Parameters can follow the sound the master plays, and shaders can draw it. The master listens
// and sends what they need, see audio/soundanalyser.h.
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
    // As an effect: the picture it made of the first of its layers, for the layer editor.
    unsigned int textureId() const override;
    int width() const override;
    int height() const override;

    // Shown and hidden. The time keeps running while the layer is hidden.
    void start() override;
    void stop() override;
    bool pause() override;

    // Master, GUI thread: reads the file again, also when it has not changed.
    void reloadFile();
    // Keep input values, sound links, effect targets and texture size. Reject an invalid file
    // before changing either the program source or the file watcher.
    bool replaceFile(const std::string &path);
    // Takes over another file, with the values in it and nothing that follows the sound.
    void useFile(const std::string &path);
    // Changes when the shader does, and with it the parameters.
    uint64_t shaderRevision() const;
    QString description() const;
    // Draws from the direction of a pixel, see isf::Shader::usesDirection.
    bool suitsDome() const;

    // The texture size that suits a grid mode: square for a dome, 2:1 for a sphere.
    static void defaultTextureSize(int gridMode, int &width, int &height);
    int textureWidth() const { return renderData.width; }
    int textureHeight() const { return renderData.height; }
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
    void setTime(double seconds);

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

    // An effect either because it is used as one, or because the shader needs a picture to work on.
    bool isEffect() const { return m_effect; }
    bool needsPicture() const;
    bool usedAsEffect() const;
    void setUsedAsEffect(bool effect);
    // The layers it changes, by their referenceName().
    std::vector<std::string> effectTargets() const;
    void setEffectTargets(std::vector<std::string> names);
    // Master, each frame: the same layers by their identifier(), which is what the nodes know.
    void setTargetIdentifiers(std::vector<uint32_t> identifiers);
    // 1 draws the effect in the resolution of the layer, 2 and 4 in a half and a quarter of it.
    int effectReduction() const;
    void setEffectReduction(int reduction);
    // Render thread, each frame after the layers were updated: gives the layers their pictures with
    // the effects among them applied. The layers are in drawing order, bottom to top.
    static void applyEffects(const std::vector<std::shared_ptr<BaseLayer>> &layers,
                             const std::function<bool(const std::shared_ptr<BaseLayer> &)> &isShown = {});

    // Lets a parameter follow a SoundFrame::Band, or no longer when that is -1. amount is how far it
    // goes at full sound, as a part of its range: -1..1. An event is triggered on each beat.
    bool setSoundLink(const QString &name, int band, double amount);
    // By name of the parameter: band and amount.
    QVariantMap soundLinks() const;
    QJsonObject soundLinksToJson() const;
    void setSoundLinksFromJson(const QJsonObject &links);
    // The shader or one of its parameters does.
    bool followsSound() const;
    // For a preview: follows SoundFrame::example() instead of what the master plays.
    void useExampleSound() { m_exampleSound = true; }
    // As an effect: one of its layers is shown with it now. Any thread.
    bool effectShown() const { return m_effect && m_previewTexture != 0; }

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
        void set(double seconds);
        double speed() const { return m_speed; }
        bool paused() const { return m_paused; }

    private:
        double m_base = 0.0;
        std::chrono::steady_clock::time_point m_since = std::chrono::steady_clock::now();
        double m_speed = 1.0;
        bool m_paused = false;
    };

    struct SoundLink {
        int band = cplay::audio::SoundFrame::Bass;
        float amount = 0.f;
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
        int sound = -1;
        int beat = -1;
        int uvMatrix = -1;
        int uvOffset = -1;
        int effect = -1;
        int strength = -1;
        int imageSize = -1;
        int imageMatrix = -1;
        int imageOffset = -1;
        int layerSize = -1;
        int region = -1;
        int rotation = -1;
        std::vector<int> inputs;
        std::vector<int> since; // events: seconds since the last trigger
        bool animated = false;  // depends on the time
    };

    // Everything that a picture depends on, besides where it is drawn.
    struct Frame {
        unsigned int program = 0;
        float halfFov = 0.f;
        double time = 0.0; // 0 when the program does not depend on it
        glm::vec4 date = glm::vec4(0.f);
        std::vector<cplay::isf::Value> values; // in the order of the inputs
        cplay::audio::SoundFrame sound;        // what the program uses of it

        bool operator==(const Frame &) const = default;
    };

    // How the picture is shown that is drawn, and what it is made of.
    struct Mapping {
        int gridMode = 0;
        float halfFov = 0.f;
        glm::vec2 layerSize = glm::vec2(1.f); // pixels
        glm::vec4 region = glm::vec4(1.f, 1.f, 0.f, 0.f);
        glm::mat3 rotation = glm::mat3(1.f);
        int effect = 0; // see cplay_effect in isfshader.cpp
        float strength = 1.f;
    };

    // Master: takes over the content of the file, unless it is unchanged and force is false.
    bool readFile(bool force, const std::string *replacement = nullptr);
    void rejectFile(const std::string &reason);
    void watchFile();
    void stopWatchingFile();

    // Call with m_mutex held.
    std::vector<cplay::isf::Value> valuesFor(const cplay::isf::Shader &shader, const cplay::audio::SoundFrame &sound) const;
    cplay::isf::Value valueOf(const cplay::isf::Input &input) const;
    void restartTimeLocked();
    void updateEffectLocked();
    bool followsSoundLocked() const;
    // What the shader and the parameters follow now. Also triggers events on a beat.
    cplay::audio::SoundFrame soundLocked();

    // Render thread.
    void updateProgram();
    void beginCompile(const ShaderPtr &shader);
    void finishCompile();
    void discardPending();
    // False when nothing has changed since the previous frame.
    bool beginFrame();
    void draw(const Mapping &mapping, glm::ivec2 position, glm::ivec2 size, const glm::mat2 &uvMatrix, glm::vec2 uvOffset);
    void render();
    void resizeTexture(int width, int height);
    void bindSound();
    void applyTo(BaseLayer &layer, float strength);
    std::shared_ptr<cplay::EffectTexture> drawEffect(unsigned int source, const BaseLayer &shownAs, float strength, uint64_t key);
    void releaseEffect();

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
    cplay::audio::SoundFrame m_syncedSound;
    bool m_restartWhenShown = true;
    std::map<std::string, SoundLink> m_soundLinks;
    uint32_t m_beats = 0; // seen so far
    std::atomic_bool m_exampleSound{false};
    std::chrono::steady_clock::time_point m_beatsTime;
    bool m_usedAsEffect = false;
    std::vector<std::string> m_targets;
    std::vector<uint32_t> m_targetIdentifiers;
    int m_effectReduction = 1;
    std::atomic_bool m_effect{false};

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
    Frame m_frame;
    double m_frameTime = 0.0;
    float m_frameStep = 0.f;
    std::vector<bool> m_triggered;   // events that happen in this frame
    bool m_eventShown = false;       // the last picture had an event that has to be taken back
    bool m_updatedThisFrame = false; // by update(), so updateFrame() has nothing to do
    int m_actualWidth = 0;
    int m_actualHeight = 0;
    int m_actualGridMode = -1;
    std::array<unsigned int, 2> m_soundTextures{}; // waveform and spectrum
    // As an effect: the pictures made in the latest frame, by layer and texture of that layer.
    std::map<uint64_t, std::shared_ptr<cplay::EffectTexture>> m_effectTextures;
    std::map<uint64_t, std::shared_ptr<cplay::EffectTexture>> m_previousEffectTextures;
    // Read by the preview in the layer editor.
    std::atomic<unsigned int> m_previewTexture{0};
    std::atomic<int> m_previewWidth{0};
    std::atomic<int> m_previewHeight{0};
};

#endif // SHADERLAYER_H
