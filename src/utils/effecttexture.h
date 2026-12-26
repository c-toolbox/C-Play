/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef EFFECTTEXTURE_H
#define EFFECTTEXTURE_H

namespace cplay {

// A texture that a Shader layer draws and another layer shows. Whichever of them goes last deletes
// it, so a layer never shows one that is gone. As with layers, that needs a current context.
struct EffectTexture {
    EffectTexture();
    ~EffectTexture();
    EffectTexture(const EffectTexture &) = delete;
    EffectTexture &operator=(const EffectTexture &) = delete;

    unsigned int id = 0;
    int width = 0;
    int height = 0;
    unsigned int format = 0;
};

} // namespace cplay

#endif // EFFECTTEXTURE_H
