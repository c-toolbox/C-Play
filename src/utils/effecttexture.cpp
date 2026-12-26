/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "utils/effecttexture.h"

#include <sgct/opengl.h>

namespace cplay {

EffectTexture::EffectTexture() {
    glGenTextures(1, &id);
}

EffectTexture::~EffectTexture() {
    glDeleteTextures(1, &id);
}

} // namespace cplay
