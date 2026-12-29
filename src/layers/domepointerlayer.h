// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <layers/baselayer.h>
#include <utils/domepointer.h>
#include <QRect>

// Render-thread only, outside the saved layer stack. Reuse the normal dome
// shaders so tilt, projection, stereo and fades match the rest of the show.
class DomePointerLayer final : public BaseLayer {
public:
    ~DomePointerLayer() override;
    bool refresh();
    bool ready() const override { return hasTexture() && m_mark.mode != DomePointer::Mode::Off; }
    bool hasTexture() const override { return renderData.texId != 0; }

private:
    DomePointer::Mark m_mark;
    QRect m_bounds;
};
