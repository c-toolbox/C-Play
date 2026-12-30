// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CPLAY_EFFECTPASTE_H
#define CPLAY_EFFECTPASTE_H

#include "layereffects.h"
#include "posteffects.h"

#include <QVector>
#include <algorithm>
#include <array>
#include <functional>

namespace cplay::anim {

// Only authored effects belong on the clipboard. The destination slide schedules them.
struct CopiedEffects {
    std::array<QVector<LayerEffect>, 2> phases;
    PostEffects post;

    CopiedEffects(const QVector<LayerEffect> &effects, const PostEffects &postEffects)
        : post(postEffects)
    {
        for (const auto &effect : effects)
            phases[effect.phase].append(effect);
        for (auto &phase : phases)
            std::stable_sort(phase.begin(), phase.end(), [](const auto &a, const auto &b) {
                return a.order < b.order;
            });
    }

    // Order is slide-wide. Reuse the replaced effects' positions among other layers,
    // then assign fresh positions to any additional effects, in playback order.
    void pasteAnimation(QVector<LayerEffect> &target, bool append, std::array<int, 2> &nextOrder) const {
        for (int phase = 0; phase < 2; ++phase) {
            const auto &source = phases[phase];
            if (source.isEmpty())
                continue;
            QVector<int> positions;
            if (!append) {
                for (int i = 0; i < target.size(); ++i) {
                    if (target[i].phase == phase)
                        positions.append(i);
                }
                std::stable_sort(positions.begin(), positions.end(), [&](int a, int b) {
                    return target[a].order < target[b].order;
                });
            }
            for (int i = 0; i < source.size(); ++i) {
                LayerEffect effect = source[i];
                if (i < positions.size()) {
                    effect.order = target[positions[i]].order;
                    target[positions[i]] = effect;
                }
                else {
                    effect.order = nextOrder[phase]++;
                    target.append(effect);
                }
            }
            if (positions.size() > source.size()) {
                std::sort(positions.begin() + source.size(), positions.end(), std::greater<int>());
                for (int i = source.size(); i < positions.size(); ++i)
                    target.removeAt(positions[i]);
            }
        }
    }

    // Each post effect has one slot. Appending updates matching slots and leaves
    // all unselected parameters (including disabled effects) alone.
    PostEffects pastePost(PostEffects target, bool append) const {
        if (!post.active())
            return target;
        if (!append)
            return post;
        target.enabled |= post.enabled;
        if (post.has(PostChromaKey)) {
            target.keyColor = post.keyColor;
            target.keySimilarity = post.keySimilarity;
            target.keySmoothness = post.keySmoothness;
            target.keySpill = post.keySpill;
        }
        if (post.has(PostLumaKey)) {
            target.lumaThreshold = post.lumaThreshold;
            target.lumaSmoothness = post.lumaSmoothness;
            target.lumaInvert = post.lumaInvert;
        }
        if (post.has(PostColorCorrection)) {
            target.brightness = post.brightness;
            target.contrast = post.contrast;
            target.saturation = post.saturation;
            target.gamma = post.gamma;
            target.hue = post.hue;
        }
        if (post.has(PostTint)) {
            target.tintColor = post.tintColor;
            target.tintAmount = post.tintAmount;
        }
        if (post.has(PostBlur))
            target.blurRadius = post.blurRadius;
        if (post.has(PostSharpen))
            target.sharpenAmount = post.sharpenAmount;
        if (post.has(PostPixelate))
            target.pixelSize = post.pixelSize;
        if (post.has(PostVignette)) {
            target.vignetteRadius = post.vignetteRadius;
            target.vignetteSoftness = post.vignetteSoftness;
            target.vignetteAmount = post.vignetteAmount;
            target.vignetteMode = post.vignetteMode;
        }
        return target;
    }
};

}

#endif // CPLAY_EFFECTPASTE_H
