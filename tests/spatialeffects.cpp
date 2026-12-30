// SPDX-License-Identifier: GPL-3.0-or-later

#include "animation/layereffects.h"
#include "animation/maskglsl.h"
#include <iostream>

using namespace cplay::anim;

#define CHECK(expr) do { if (!(expr)) { std::cerr << "Failed: " #expr << '\n'; return 1; } } while (false)

int main() {
    static_assert(static_cast<int>(EffectPreset::Particles) == 11);
    static_assert(static_cast<int>(MaskType::Dissolve) == 4);
    CHECK(!effectPresetIsSpatial(11));
    CHECK(!effectPresetIsSpatial(effectPresetCount()));
    LayerEffect effect;
    effect.easing = static_cast<int>(Easing::Linear);
    effect.feather = 0.25f;
    for (int id = 12; id <= 18; ++id) {
        CHECK(effectPresetIsSpatial(id) && effectPresetCategory(id) == 6);
        effect.preset = id;
        for (int phase : {0, 1}) {
            effect.phase = phase;
            LayerAnimState visible, hidden, middle;
            applyEffect(effect, phase ? 0.f : 1.f, visible);
            applyEffect(effect, phase ? 1.f : 0.f, hidden);
            applyEffect(effect, phase ? 0.75f : 0.25f, middle);
            CHECK(visible.isIdentity() && hidden.alphaMul == 0.f);
            CHECK(middle.hasSpatialEffect() && middle.maskType == id - 7);
            CHECK(middle.maskProgress == 0.25f && middle.maskFeather == 0.25f);
            CHECK(middle.alphaMul == (id == 13 ? 0.25f : 1.f));
            CHECK(effectPresetUsesFeather(id) == (id != 13));
        }
    }

    // Two cameras must see the same rotated point in dome coordinates.
    LayerAnimState rotation;
    rotation.maskProgress = 0.5f;
    const glm::vec4 point(0.f, 0.f, -1.f, 1.f);
    const auto camera = glm::perspective(1.f, 1.5f, 0.1f, 20.f)
        * glm::rotate(glm::mat4(1.f), 0.4f, glm::vec3(1.f, 0.f, 0.f));
    const auto moved = glm::inverse(camera) * spatialRotation(rotation, camera) * camera * point;
    CHECK(glm::length(moved - glm::vec4(0.707107f, 0.f, -0.707107f, 1.f)) < 0.0001f);

    SlideTransition transition;
    LayerAnimState legacy;
    transition.apply(0.5f, false, legacy);
    CHECK(legacy.isIdentity());
    for (int id = 12; id <= 18; ++id) {
        transition.preset = id;
        transition.direction = static_cast<int>(EffectDirection::TopRight);
        for (float p : {0.f, 0.1f, 0.5f, 0.9f, 1.f}) {
            LayerAnimState incoming, outgoing;
            transition.apply(p, false, incoming);
            transition.apply(p, true, outgoing);
            if (p == 0.f || p == 1.f) {
                CHECK(incoming.isIdentity() && outgoing.isIdentity());
            } else if (id == static_cast<int>(EffectPreset::DomeRotation)) {
                CHECK(incoming.alphaMul == 1.f && outgoing.alphaMul == 1.f);
                CHECK(incoming.maskProgress == p && outgoing.maskProgress == 1.f - p);
                CHECK(std::abs(incoming.maskAngle - outgoing.maskAngle + glm::radians(180.f)) < 0.0001f);
            } else {
                CHECK(incoming.maskProgress == p && outgoing.maskProgress == p);
                CHECK(incoming.maskAngle == outgoing.maskAngle && incoming.maskFeather == outgoing.maskFeather);
                CHECK(!incoming.maskInvert && outgoing.maskInvert);
                CHECK(std::abs(incoming.alphaMul * p - 1.f) < 0.0001f);
                CHECK(std::abs(outgoing.alphaMul * (1.f - p) - 1.f) < 0.0001f);
            }
        }
    }
    return 0;
}
