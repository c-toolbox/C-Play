// SPDX-License-Identifier: GPL-3.0-or-later

#include "animation/effectpaste.h"
#include <iostream>

using namespace cplay::anim;

#define CHECK(expr) do { if (!(expr)) { std::cerr << "Failed: " #expr << '\n'; return 1; } } while (false)

int main() {
    LayerEffect move;
    move.order = 9;
    move.preset = static_cast<int>(EffectPreset::Move);
    move.hasStart = true;
    move.start.azimuth = 30;
    move.target.roll = -15;
    move.trigger = static_cast<int>(EffectTrigger::OnClick);
    move.delayMs = 120;
    move.durationMs = 1234;
    LayerEffect wipe;
    wipe.preset = static_cast<int>(EffectPreset::SphericalWipe);
    wipe.order = 2;
    wipe.feather = 0.7f;
    LayerEffect exit;
    exit.phase = 1;
    exit.order = 4;
    exit.preset = static_cast<int>(EffectPreset::Particles);
    exit.particles = 48;

    // Both source and target can have a different storage and playback order.
    CopiedEffects copied({move, exit, wipe}, {});
    QVector<LayerEffect> target{{.order = 10}, {.order = 3, .phase = 1}, {.order = 1}, {.order = 5}};
    const LayerEffect oldExit = target[1];
    std::array<int, 2> next{12, 8};
    auto entranceOnly = copied;
    entranceOnly.phases[1].clear();
    entranceOnly.pasteAnimation(target, false, next);
    CHECK(target.size() == 3 && target[0] == oldExit);
    wipe.order = 1;
    move.order = 5;
    CHECK(target[1] == wipe && target[2] == move);
    CHECK(next[0] == 12 && next[1] == 8);

    // Appending to multiple layers allocates distinct positions in each phase.
    const auto previous = target;
    copied.pasteAnimation(target, true, next);
    CHECK(target.size() == 6 && target.first(3) == previous);
    wipe.order = 12;
    move.order = 13;
    exit.order = 8;
    CHECK(target[3] == wipe && target[4] == move && target[5] == exit);
    QVector<LayerEffect> second{{.order = 6}};
    copied.pasteAnimation(second, false, next);
    CHECK(second.size() == 3 && second[0].order == 6 && second[1].order == 14 && second[2].order == 9);

    PostEffects original;
    original.enabled = PostBlur | PostTint;
    original.tintColor = {0.6f, 0.3f, 0.15f};
    original.brightness = -0.5f;
    CHECK(copied.pastePost(original, false) == original);
    copied.post.enabled = PostBlur | PostInvert | PostVignette;
    copied.post.blurRadius = 9.f;
    copied.post.vignetteMode = 1;
    CHECK(copied.pastePost(original, false) == copied.post);
    auto merged = copied.pastePost(original, true);
    CHECK(merged.enabled == (original.enabled | copied.post.enabled));
    CHECK(merged.blurRadius == 9.f && merged.vignetteMode == 1);
    CHECK(merged.tintColor == original.tintColor && merged.brightness == original.brightness);
    CHECK(copied.pastePost(merged, true) == merged);
}
