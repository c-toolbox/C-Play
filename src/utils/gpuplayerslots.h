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

    // Needs a current OpenGL context. False when all slots are taken. Always true on graphics
    // cards from other makers.
    bool acquire(bool mainVideo);
    void release();

private:
    bool m_held = false;
    void *m_handle = nullptr;
};

#endif // GPUPLAYERSLOTS_H
