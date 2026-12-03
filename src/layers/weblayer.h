/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef WEBLAYER_H
#define WEBLAYER_H

#include <layers/baselayer.h>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

class QString;
struct WebFrameExchange;
struct WebRendererHolder;
struct WebPageStateBox;

// Shows a web page (an URL, for instance a WebGL dome application drawing a fisheye
// domemaster or an equirectangular frame) as a layer. The page is rendered offscreen with
// Qt WebEngine (WebPageRenderer, GUI thread); this layer copies its newest frame into its own
// texture on the render thread.
//
// By default (set when the layer is created) the nodes get the master's frames through Node
// stream (UDP or NDI), which BaseLayer handles for any layer with a texture. With Node stream
// off, every node renders the page itself, muted: sharper and without stream latency, but each
// node runs its own browser, so only static pages or pages that synchronize themselves (for
// instance over a WebSocket) look the same on all nodes.
//
// The URL is the layer's file path. The page size in pixels is the texture size, so a
// domemaster page is typically square (2048, 4096).
//
// Pages get window.cplay (see webpagerenderer.cpp). For pages that run on every node (Node stream
// off) it carries a shared clock, the master's presentation time sent with every frame, and a
// shared state: the master's page shares a JSON value, which reaches every machine's page (the
// master's too) in the frame it is sent to the nodes, and again after a page (re)loads.
//
// Pages that were not written for C-Play get a sort-of sync instead (syncPageTiming(), on by
// default, active with Node stream off in a cluster): every copy's page clock runs on the shared
// clock from a start moment the master sets after its page loaded, Math.random is seeded from the
// URL, and the nodes follow the master's media, CSS/Web Animations and scroll position.
class WebLayer : public BaseLayer {
public:
    WebLayer();
    ~WebLayer();

    void cleanup() override;
    void initialize() override;
    void update(bool updateRendering = true) override;
    void updateFrame() override;
    bool ready() const override;
    bool hasTexture() const override;

    int pageWidth() const;
    int pageHeight() const;
    void setPageSize(int width, int height);

    int maxFps() const;
    void setMaxFps(int fps);

    void reload();

    // Input for the page from the layer preview (GUI thread). It goes to this machine's renderer
    // and, from the master, to the nodes that render the page themselves (Node stream off), which
    // replay it on theirs. Positions are normalized to the page, 0..1 from the top left.
    // kind: 0 press, 1 release, 2 move.
    void sendMouse(int kind, double x, double y, int button, int buttons, int modifiers);
    void sendWheel(double x, double y, int angleDx, int angleDy, int pixelDx, int pixelDy, int buttons, int modifiers);
    void sendKey(bool press, int key, int modifiers, const QString &text, bool autoRepeat);
    void setInputFocus(bool focus);
    // Called (GUI thread) with each key press this machine's page did not use. Set from the GUI
    // thread; replaces the previous handler, an empty function removes it.
    using UnusedKeyHandler = std::function<void(int key, int modifiers, const QString &text, bool autoRepeat)>;
    void setUnusedKeyHandler(UnusedKeyHandler handler);

    // Slide keys: stepping to the next/previous slide first sends this key pair to the page;
    // the slide only changes when the page does not use the key (for pages with own steps).
    enum SlideStepKeys { SlideStepOff = 0, SlideStepLeftRight = 1, SlideStepPageUpDown = 2, SlideStepUpDown = 3 };
    int slideStepKeys() const;
    void setSlideStepKeys(int keys);
    // The key sent for a step forward or backward, 0 when off.
    static int slideStepKey(int keys, bool forward);
    // On (master), and the page has loaded.
    bool takesSlideSteps() const;
    // GUI thread: sends the step key to the page and calls done(used) once: false a few
    // milliseconds later if the page did not use the key, true if it did (no answer in time).
    void offerSlideStep(bool forward, std::function<void(bool used)> done);
    // Without an answer by then, the page used the key (unused keys come back within a few ms).
    static constexpr int kKeyUsedAfterMs = 150;

    // A page can step the slide itself with window.cplay.next() and window.cplay.previous().
    // Calls on the master go to this handler (GUI thread) with the calling layer's id; calls of
    // pages rendered on nodes are ignored. Set from the GUI thread, an empty function removes it.
    using PageSlideStepHandler = std::function<void(uint64_t layerId, bool forward)>;
    static void setPageSlideStepHandler(PageSlideStepHandler handler);
    // Unique for each web layer of this run.
    uint64_t webLayerId() const;

    // Sort-of sync for pages that do not use window.cplay (see the class comment).
    bool syncPageTiming() const;
    void setSyncPageTiming(bool sync);
    // Whether it applies now: on, Node stream off, and a cluster with nodes.
    bool pageTimingSyncActive() const;
    // The pages' time 0 comes this long after the master's page loaded, so the nodes' copies
    // can load too (a copy that loads later than that joins running pages).
    static constexpr int64_t kPageStartDelayMs = 2000;

    // 0 = loading, 1 = loaded, -1 = failed or no renderer.
    int loadState() const;
    int loadProgress() const;

    // The master's presentation time in microseconds, the same base on every machine through
    // the synced frame data (window.cplay.now()).
    static int64_t masterTimeUs();

    void encodeTypeAlways(std::vector<std::byte>& data) override;
    void decodeTypeAlways(const std::vector<std::byte>& data, unsigned int& pos) override;
    void encodeTypeProperties(std::vector<std::byte>& data) override;
    void decodeTypeProperties(const std::vector<std::byte>& data, unsigned int& pos) override;

    static constexpr int kDefaultSize = 2048;
    static constexpr int kMaxSize = 8192;
    static constexpr int kDefaultMaxFps = 60;

private:
    // One input event, as sent to the nodes.
    struct InputEvent {
        enum Type : int32_t { Mouse = 0, Wheel = 1, Key = 2, Focus = 3 };
        uint32_t seq = 0;
        int32_t type = Mouse;
        float x = 0.f;
        float y = 0.f;
        // Mouse: kind, button, buttons, modifiers. Wheel: angle dx, dy, pixel dx, dy, buttons,
        // modifiers. Key: press, key, modifiers, auto repeat. Focus: focus.
        int32_t v[6] = {0, 0, 0, 0, 0, 0};
        std::string text; // Key: UTF-8 text
        int64_t timeMs = 0; // master only, for pruning
    };
    void queueInput(InputEvent event);
    void applyInput(const InputEvent &event);

    void startRenderer();
    void stopRenderer();
    // Render thread: hands the page a clock sample (about 10 per second) and new shared states.
    void sendClockToPage(int64_t masterUs, int64_t capturedSteadyUs, int64_t wallOffsetUs);
    void deliverPageState(uint32_t seq, const std::string &json);
    void deliverTimingReport(uint32_t seq, const std::string &json);
    // Master render thread: the page start moment is chosen again once the page has loaded.
    void resetPageStart();
    void updatePageStart();
    void copyNewestFrame();
    void releaseOwnTexture();

    // Only touched on the GUI thread (in posted functions).
    std::shared_ptr<WebRendererHolder> m_holder;
    const uint64_t m_webLayerId;
    // Swapped on the render thread only.
    std::shared_ptr<WebFrameExchange> m_exchange;

    std::atomic_int m_pageWidth{kDefaultSize};
    std::atomic_int m_pageHeight{kDefaultSize};
    std::atomic_int m_maxFps{kDefaultMaxFps};
    std::atomic_bool m_reloadRequested{false};
    std::atomic_int m_slideStepKeys{SlideStepOff};
    // Counts reloads on the master; a node reloads when the synced count changes.
    std::atomic_int m_reloadCount{0};
    int m_syncedReloadCount = -1;
    // Master: the input of the last moments, sent every frame (nodes skip what they replayed).
    std::mutex m_inputMutex;
    std::deque<InputEvent> m_inputEvents;
    uint32_t m_inputSeq = 0;
    // Node: the newest input event replayed; -1 until the first sync (older input is skipped).
    int64_t m_lastAppliedInput = -1;
    // window.cplay's shared state: written on the GUI thread (master page), read on the render thread.
    std::shared_ptr<WebPageStateBox> m_pageState;
    // Render thread: the newest state handed to this machine's page, the last clock sample sent.
    uint32_t m_deliveredStateSeq = 0;
    int64_t m_clockSentUs = 0;
    // Master render thread: what was last sent of the state, and the URL it belongs to.
    uint32_t m_stateSentSeq = 0;
    int64_t m_stateSentMs = 0;
    std::string m_stateUrl;

    // Sort-of sync (syncPageTiming()).
    std::atomic_bool m_syncPageTiming{true};
    // Render thread: whether the renderer was told to sync the page's timing.
    bool m_appliedTimingSync = false;
    // The page start moment in master time (us), 0 while the master's page loads. Set on the
    // master, synced to the nodes.
    std::atomic<int64_t> m_pageStartUs{0};
    int64_t m_deliveredPageStartUs = -1;
    bool m_pageStartWaiting = true;
    bool m_pageStartSawLoading = false;
    // The master's page reports its media, animation and scroll positions (JSON); the nodes'
    // pages follow them.
    std::shared_ptr<WebPageStateBox> m_timingReport;
    uint32_t m_timingSentSeq = 0;
    int64_t m_timingSentMs = 0;
    uint32_t m_deliveredTimingSeq = 0;
    // Copied from the exchange on the render thread, for the UI.
    std::atomic_int m_loadState{0};
    std::atomic_int m_loadProgress{0};

    // What the renderer currently shows (render thread).
    std::string m_appliedUrl;
    int m_appliedWidth = 0;
    int m_appliedHeight = 0;
    int m_appliedMaxFps = 0;
    bool m_rendererStarted = false;

    unsigned int m_texture = 0;
    std::atomic_bool m_hasFrame{false};
};

#endif // WEBLAYER_H
