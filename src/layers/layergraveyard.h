/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LAYERGRAVEYARD_H
#define LAYERGRAVEYARD_H

#include <layers/baselayer.h>

#include <memory>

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
//  2. Render thread of the 3D view: once stopped and held only here, the layer gives back what
//     needs the view's OpenGL context (BaseLayer::readyToClose()).
//  3. A thread of its own: what takes time, such as ending a player or closing a device
//     (BaseLayer::closeSlowParts()), so that drawing goes on meanwhile.
//  4. Render thread: the layer is destroyed there, with the view's OpenGL context current.
//
// The nodes do the same with the layers that left the list of the master, on their only thread.
//
// Without a collector (before the 3D view has rendered, after it shut down) nothing is buried
// and the caller keeps the old behavior.
namespace LayerGraveyard {

// Any thread. Returns false if no collector runs: the layer was not taken.
bool bury(const std::shared_ptr<BaseLayer>& layer);
// The same for a layer that needs no stop() anymore.
bool buryStopped(const std::shared_ptr<BaseLayer>& layer);

// Any thread: is a layer of this type buried and not destroyed yet? It may still have its device.
bool closes(BaseLayer::LayerType type);
// Any thread: is a removed layer about to give back a video player?
bool closesPlayers();

// Render thread of the 3D view or of a node, with its OpenGL context current.
void attachCollector();
// Every frame: closes and destroys the stopped layers that only the graveyard still holds.
// Never waits.
void collect();
// The last collector to detach destroys everything left (shutdown).
void detachCollector();

} // namespace LayerGraveyard

#endif // LAYERGRAVEYARD_H
