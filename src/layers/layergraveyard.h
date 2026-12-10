/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LAYERGRAVEYARD_H
#define LAYERGRAVEYARD_H

#include <memory>

class BaseLayer;

// Keeps the layers the slides no longer own until they can be destroyed safely.
//
// A slide layer's OpenGL objects (textures, framebuffers, the mpv render context) belong to
// the context of the master's 3D view, which is only current on that view's render thread.
// Before, the last reference to a removed layer was dropped by whoever let go last: often the
// GUI thread, where that context is not current. Some drivers ignore OpenGL calls without a
// current context, others crash (removing a layer crashed on some machines, not on others).
//
// The graveyard keeps a reference, so it always holds the last one:
//  1. GUI thread: stop() is called once nothing else holds the layer, so no render pass is still
//     using it, or after a short grace period if a view keeps it (e.g. the selected plane).
//     The GUI thread owns WebRTC sources and others that stop() tears down.
//  2. Render thread of the 3D view: once stopped and held only here, the layer is destroyed
//     there, with the view's OpenGL context current.
//
// Without a collector (nodes, before the 3D view has rendered, after it shut down) nothing is
// buried and the caller keeps the old behavior.
namespace LayerGraveyard {

// Any thread. Returns false if no collector runs: the layer was not taken.
bool bury(const std::shared_ptr<BaseLayer>& layer);

// Render thread of the 3D view, with its OpenGL context current.
void attachCollector();
// Destroys the stopped layers that only the graveyard still holds.
void collect();
// The last collector to detach destroys everything left (shutdown).
void detachCollector();

} // namespace LayerGraveyard

#endif // LAYERGRAVEYARD_H
