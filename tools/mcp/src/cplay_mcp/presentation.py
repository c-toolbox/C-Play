# SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

"""A presentation file (*.cplaypres) in memory, with the rules C-Play has for its slides.

A layer can stay visible on the slides after its own (keepVisibilityForNumSlides). Those slides
then list it among their own layers, and refer to it by its position in their files: "R2:0" is the
first layer of the slide two before. Here a slide refers to the layer object itself, so slides and
layers can be moved freely, and the positions are written anew when the file is saved.
"""

import secrets
from collections.abc import Sequence
from copy import deepcopy
from dataclasses import dataclass, field
from typing import Any

# What a slide object holds besides its own settings.
STRUCTURE = ("layers", "renderOrder", "referenceAnimations")
ANIMATIONS = ("timelineKeyframes", "animationEffects")


@dataclass(eq=False)
class Layer:
    """One layer. data is its object in the file."""

    data: dict[str, Any]

    @property
    def title(self) -> str:
        return str(self.data.get("title", ""))

    @property
    def keep(self) -> int:
        """How many slides after its own still show the layer."""
        value = self.data.get("keepVisibilityForNumSlides", 0)
        return max(0, int(value)) if isinstance(value, (int, float)) else 0

    @keep.setter
    def keep(self, slides: int) -> None:
        self.data["keepVisibilityForNumSlides"] = slides


@dataclass(eq=False)
class Slide:
    """One slide. data is its object in the file, without STRUCTURE."""

    data: dict[str, Any]
    # Its own layers and the ones kept from earlier slides, as C-Play lists them: the first is in front.
    rows: list[Layer] = field(default_factory=list)
    # The animations that kept layers have on this slide.
    animations: dict[Layer, dict[str, Any]] = field(default_factory=dict)
    own: set[Layer] = field(default_factory=set)

    @property
    def name(self) -> str:
        return str(self.data.get("name", ""))

    @property
    def layers(self) -> list[Layer]:
        """Its own layers, in the order of the rows, which is also their order in the file."""
        return [layer for layer in self.rows if layer in self.own]

    @property
    def kept(self) -> list[Layer]:
        return [layer for layer in self.rows if layer not in self.own]

    def add(self, layer: Layer, row: int) -> None:
        self.rows.insert(row, layer)
        self.own.add(layer)


class Presentation:
    def __init__(self, document: dict[str, Any] | None = None) -> None:
        document = document or {}
        self._other = {key: value for key, value in document.items() if key not in ("master", "slides")}
        self.master = _read_slide(document.get("master") or {"name": "Master", "visibility": 100})
        self.slides: list[Slide] = []
        for data in document.get("slides", []):
            slide = _read_slide(data)
            self.slides.append(slide)
            self._read_kept(len(self.slides) - 1, data)

    def document(self) -> dict[str, Any]:
        """The content of the file."""
        slides = [self._write_slide(slide, index) for index, slide in enumerate(self.slides)]
        return {**self._other, "master": self._write_slide(self.master, 0), "slides": slides}

    def kept(self, index: int) -> list[tuple[int, int, Layer]]:
        """Which layers of earlier slides a slide still shows: slides back, position there, layer."""
        return [(index - owner, position, layer) for owner in range(index - 1, -1, -1)
                for position, layer in enumerate(self.slides[owner].layers) if layer.keep >= index - owner]

    def owner(self, layer: Layer) -> int:
        """The index of the slide a layer belongs to, -1 for the master slide."""
        return next((index for index, slide in enumerate(self.slides) if layer in slide.own), -1)

    # Slides

    def insert(self, index: int, slide: Slide, shown: Sequence[Layer] = ()) -> None:
        """Inserts a slide. Layers that are visible before and after it are also kept on it.

        shown: earlier layers it shall show too, when they end right before it.
        """
        if index < len(self.slides):
            for layer, last in self._reach(index):
                if last >= index:
                    layer.keep += 1
        self.slides.insert(index, slide)
        for layer in shown:
            owner = self.owner(layer)
            if 0 <= owner < index and owner + layer.keep == index - 1:
                layer.keep += 1
        self.arrange()

    def remove(self, index: int) -> Slide:
        """Removes a slide. The others keep the same layers, except those that belonged to it."""
        for layer, last in self._reach(index):
            if last >= index:
                layer.keep -= 1
        slide = self.slides.pop(index)
        self.arrange()
        return slide

    def move(self, index: int, to: int) -> None:
        """Moves a slide, with the layers that it shows as far as that is possible."""
        shown = self.slides[index].kept
        self.insert(to, self.remove(index), shown)

    def copy(self, index: int, to: int, name: str) -> Slide:
        """Inserts a copy of a slide. Kept layers stay on, like in C-Play, instead of being doubled."""
        source = self.slides[index]
        data = deepcopy({key: value for key, value in source.data.items() if key not in ("thumbnail", "thumbnailFile", "lockableLayers")})
        copy = Slide({**data, "name": name, "visibility": 0})
        rows, animations = list(source.rows), dict(source.animations)
        self.insert(to, copy, [layer for layer in rows if layer.keep])

        kept = set(copy.kept)
        copy.rows = []
        new_ids: dict[str, str] = {}
        for layer in rows:
            if layer in kept:
                copy.rows.append(layer)
                if layer in animations:
                    copy.animations[layer] = deepcopy(animations[layer])
                continue
            values = deepcopy(layer.data)
            if layer in animations or layer not in source.own:
                values = {key: value for key, value in values.items() if key not in ANIMATIONS} | deepcopy(animations.get(layer, {}))
            values |= {"visibility": 0, "keepVisibilityForNumSlides": 0}
            if values.get("layerId"):
                values["layerId"] = new_ids[layer.data["layerId"]] = secrets.token_hex(6)
            copy.add(Layer(values), len(copy.rows))
        for layer in copy.layers:  # Effects of the copy are for the copied layers.
            if "shaderTargets" in layer.data:
                layer.data["shaderTargets"] = [new_ids.get(target, target) for target in layer.data["shaderTargets"]]
        self.arrange()
        return copy

    # Layers

    def add_layer(self, slide: Slide, layer: Layer, row: int) -> None:
        slide.add(layer, row)
        self.arrange()

    def remove_layer(self, slide: Slide, layer: Layer) -> None:
        """Removes a layer. One that is kept from an earlier slide ends before this slide instead, as in C-Play."""
        if layer in slide.own:
            slide.rows.remove(layer)
            slide.own.remove(layer)
        else:
            layer.keep = self.slides.index(slide) - self.owner(layer) - 1
        self.arrange()

    def arrange(self) -> None:
        """Brings the rows of all slides in line with which layers are kept on them."""
        for index, slide in enumerate(self.slides):
            kept = {layer for _, _, layer in self.kept(index)}
            slide.rows = [layer for layer in slide.rows if layer in slide.own or layer in kept]
            slide.animations = {layer: values for layer, values in slide.animations.items() if layer in kept}
            missing = kept.difference(slide.rows)
            if missing:
                _place(missing, kept, self.slides[index - 1].rows, slide.rows)

    # Internals

    def _reach(self, before: int) -> list[tuple[Layer, int]]:
        """The kept layers of the slides before an index, and the last slide that shows each."""
        return [(layer, index + layer.keep) for index, slide in enumerate(self.slides[:before]) for layer in slide.layers if layer.keep]

    def _read_kept(self, index: int, data: dict[str, Any]) -> None:
        # As LayersModel::applyPendingRenderOrder and applyPendingReferenceTracks in C-Play.
        slide = self.slides[index]
        kept = {f"R{back}:{position}": layer for back, position, layer in self.kept(index)}
        known = kept | {f"L{position}": layer for position, layer in enumerate(slide.rows)}
        order = [str(key) for key in data.get("renderOrder") or []]
        rows: list[Layer] = []
        if all(key in kept for key in order if key.startswith("R")):
            rows = [known[key] for key in dict.fromkeys(order) if key in known]
        slide.rows = rows + [layer for layer in [*kept.values(), *slide.rows] if layer not in rows]
        for values in data.get("referenceAnimations") or []:
            layer = kept.get(f"R{values.get('slideOffset')}:{values.get('layerIndex')}")
            if layer:
                slide.animations[layer] = {key: value for key, value in values.items() if key not in ("slideOffset", "layerIndex")}

    def _write_slide(self, slide: Slide, index: int) -> dict[str, Any]:
        layers = slide.layers
        result = {**slide.data, "layers": [layer.data for layer in layers]}
        kept = self.kept(index) if slide is not self.master else []
        if kept:
            keys = {layer: f"R{back}:{position}" for back, position, layer in kept}
            keys |= {layer: f"L{position}" for position, layer in enumerate(layers)}
            result["renderOrder"] = [keys[layer] for layer in slide.rows]
            animations = [{**slide.animations[layer], "slideOffset": back, "layerIndex": position}
                          for back, position, layer in kept if slide.animations.get(layer)]
            if animations:
                result["referenceAnimations"] = animations
        return result


def _read_slide(data: dict[str, Any]) -> Slide:
    layers = [Layer(values) for values in data.get("layers") or []]
    return Slide({key: value for key, value in data.items() if key not in STRUCTURE}, layers, own=set(layers))


def _place(missing: set[Layer], kept: set[Layer], before: list[Layer], rows: list[Layer]) -> None:
    """Adds newly kept layers to the rows of a slide, in the order that the slide before it has.

    Kept layers at the very back there, such as a background, go behind the slide's own layers.
    The others stay in front of them.
    """
    start = len(before)
    while start > 0 and before[start - 1] in kept:
        start -= 1
    for position in range(len(before) - 1, start - 1, -1):
        if before[position] in missing:
            behind = [rows.index(layer) for layer in before[position + 1:] if layer in rows]
            rows.insert(min(behind, default=len(rows)), before[position])
    for position in range(start):
        if before[position] in missing:
            in_front = [rows.index(layer) for layer in before[:position] if layer in rows]
            rows.insert(max(in_front, default=-1) + 1, before[position])
