// SPDX-License-Identifier: GPL-3.0-or-later
#include "layerarranger.h"
#include "layersmodel.h"
#include "slidesmodel.h"
#include "utils/texturesubdivision.h"
#ifdef SHADER_LAYER
#include "layers/shaderlayer.h"
#endif

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace {
bool canArrange(LayersModel *slide, int row, const std::shared_ptr<BaseLayer> &layer) {
    if (!layer || !layer->isEnabled() || slide->isLocked(row) || slide->isReference(row))
        return false;
    // Live inputs may have no texture yet when the operator prepares a show.
    if (!layer->hasTexture() && !layer->supportsTextureSubdivision())
        return false;
#ifdef SHADER_LAYER
    if (layer->type() == BaseLayer::SHADER && static_cast<ShaderLayer *>(layer.get())->usedAsEffect())
        return false;
#endif
    return layer->textureDivisionMode() == TextureSubdivision::None
        || layer->textureDivisionMode() == TextureSubdivision::Duplicate;
}
}

void LayerArranger::clear() {
    m_slides.clear();
    m_slide.clear();
    m_targets.clear();
    m_aspects.clear();
    m_planes.clear();
}

QVariantMap LayerArranger::begin(SlidesModel *slides, QList<int> rows) {
    clear();
    m_slides = slides;
    m_slide = slides ? slides->selectedSlide() : nullptr;
    QStringList names;
    int skipped = 0, converted = 0, estimated = 0;
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    for (int row : rows) {
        if (!m_slide || !m_slide->getLayersEnabled() || row < 0 || row >= m_slide->rowCount())
            continue;
        const auto owner = m_slide->rowLayerShared(row);
        if (!canArrange(m_slide, row, owner)) {
            ++skipped;
            continue;
        }
        const bool duplicate = owner->textureDivisionMode() == TextureSubdivision::Duplicate;
        const auto layers = duplicate ? owner->getSubLayers() : std::vector{owner};
        if (layers.empty())
            ++skipped;
        int sub = 0;
        for (const auto &layer : layers) {
            QString title = m_slide->layerTitle(row);
            if (duplicate) {
                title += u" / "_s + QString::fromStdString(owner->textureDuplicateName(sub));
                ++sub;
            }
            names.append(title);
            m_targets.push_back({owner, layer, row, sub});
            if (layer->gridMode() != BaseLayer::Plane || layer->planeCircular())
                ++converted;
            double aspect = layer->planeSourceAspect();
            if (duplicate && aspect <= 0)
                aspect = owner->planeSourceAspect();
            if (!(aspect > 0) || !std::isfinite(aspect)) {
                ++estimated;
                aspect = layer->planeWidth() > 0 && layer->planeHeight() > 0
                    ? layer->planeWidth() / layer->planeHeight() : 16.0 / 9;
            }
            m_aspects.push_back(aspect);
        }
    }
    return {{u"names"_s, names}, {u"skipped"_s, skipped}, {u"converted"_s, converted}, {u"estimated"_s, estimated}};
}

QVariantList LayerArranger::preview(const QVariantMap &settings) {
    using namespace cplay::arrangement;
    Options o;
    o.layout = static_cast<Layout>(settings.value(u"layout"_s).toInt());
    o.centre = settings.value(u"centre"_s).toDouble();
    o.span = settings.value(u"span"_s).toDouble();
    o.elevation = settings.value(u"elevation"_s).toDouble();
    o.distance = settings.value(u"distance"_s).toDouble();
    o.gap = settings.value(u"gap"_s).toDouble();
    o.columns = settings.value(u"columns"_s).toInt();
    o.focus = settings.value(u"focus"_s).toInt();
    o.equalWidth = settings.value(u"equalWidth"_s).toBool();
    o.reverse = settings.value(u"reverse"_s).toBool();
    m_distance = o.distance;
    m_planes = arrange(m_aspects, o);
    QVariantList result;
    for (const auto &p : m_planes) {
        result.append(QVariantMap{{u"azimuth"_s, p.azimuth}, {u"elevation"_s, p.elevation},
            {u"width"_s, p.width}, {u"height"_s, p.height}});
    }
    return result;
}

std::vector<LayerArranger::PreviewPlane> LayerArranger::previewPlanes() const {
    std::vector<PreviewPlane> result;
    result.reserve(m_planes.size());
    for (size_t i = 0; i < m_planes.size(); ++i)
        result.push_back({m_targets[i].owner, m_targets[i].layer, m_planes[i], m_distance});
    return result;
}

bool LayerArranger::apply() {
    if (!m_slides || !m_slide || m_slide != m_slides->selectedSlide() || !m_slide->getLayersEnabled()
        || m_planes.empty() || m_planes.size() != m_targets.size())
        return false;

    // A second editor or remote control may have changed the slide while the dialog
    // was open. Validate the entire selection before writing the first placement.
    std::vector<std::shared_ptr<BaseLayer>> layers;
    for (const Target &t : m_targets) {
        const auto owner = t.owner.lock(), layer = t.layer.lock();
        if (!layer || t.row >= m_slide->rowCount() || m_slide->rowLayerShared(t.row) != owner
            || !canArrange(m_slide, t.row, owner))
            return false;
        if (t.sub > 0) {
            const auto children = owner->getSubLayers();
            if (owner->textureDivisionMode() != TextureSubdivision::Duplicate
                || t.sub > static_cast<int>(children.size()) || children[t.sub - 1] != layer)
                return false;
        } else if (owner->textureDivisionMode() != TextureSubdivision::None) {
            return false;
        }
        layers.push_back(layer);
    }

    QList<SlidesModel::PlacementEdit> changes;
    for (size_t i = 0; i < layers.size(); ++i) {
        const auto before = layers[i]->placement();
        const auto &p = m_planes[i];
        auto after = before;
        after.gridMode = BaseLayer::Plane;
        after.circular = false;
        after.circularModeInitialized = true;
        after.azimuth = p.azimuth;
        after.elevation = p.elevation;
        after.roll = after.horizontal = after.vertical = 0;
        after.distance = m_distance;
        after.size = glm::vec2(p.width, p.height);
        after.aspectRatioConsideration = 1; // keep following the source aspect
        if (after == before)
            continue;
        const auto &t = m_targets[i];
        changes.append(SlidesModel::PlacementEdit{t.owner, t.sub, before});
        layers[i]->setPlacement(after);
    }
    if (!changes.isEmpty()) {
        m_slides->recordArrangement(changes);
        m_slide->setLayersNeedsSave(true);
        for (const auto &change : changes)
            m_slide->updateLayerRow(change.layer.lock().get());
    }
    clear();
    return true;
}
