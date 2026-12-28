/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GPUPLAYERSLOTS_H
#define GPUPLAYERSLOTS_H

/**
 * NVIDIA's driver crashes when about 30 mpv players draw on one graphics card at the same time,
 * counted over all processes: every one opens a CUDA context, also when it decodes on the CPU
 * (seen with driver 610.88). Each player therefore takes one of a fixed number of slots, which
 * all C-Play processes on this computer share. A player without a slot must be created with
 * gpu-hwdec-interop=no and hwdec=no, which opens no such context.
 *
 * How many contexts are left depends on every other program that draws on the card (26 instead
 * of 30 were seen, and each C-Play process takes some for itself). So before a player is created,
 * a background thread also tests whether the driver has room, which takes 0.1 s.
 */
class GpuPlayerSlot {
public:
    // For all players on this computer, with room for other programs that use CUDA.
    static constexpr int Total = 26;
    // The layers of the slides leave the rest to the main video, which has to play well.
    static constexpr int ForLayers = 20;

    GpuPlayerSlot() = default;
    ~GpuPlayerSlot() { release(); }
    GpuPlayerSlot(const GpuPlayerSlot &) = delete;
    GpuPlayerSlot &operator=(const GpuPlayerSlot &) = delete;

    enum class Answer { Wait, Yes, No };

    // Needs a current OpenGL context. Ask again on the next frame until it is not Wait. After Yes
    // the player must be created at once, followed by created(). Always Yes on graphics cards
    // from other makers.
    Answer ask(bool mainVideo);
    // The same, but waits for the answer. False for No.
    bool acquire(bool mainVideo);
    // The player's drawing context exists: the next one can be tested for.
    void created();
    void release();
    bool held() const { return m_held; }

    // Starts the test before there is a slot. True when acquire() will not have to wait.
    static bool prepared();
    // How often the driver had no room for another player.
    static int shortages();

private:
    bool takeSlot(bool mainVideo);

    bool m_held = false;
    bool m_waiting = false;  // for the answer of the test
    bool m_creating = false; // between Yes and created()
    void *m_handle = nullptr;
};

#endif // GPUPLAYERSLOTS_H
