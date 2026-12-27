# SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

"""Layers of presentation files: how the tools describe them, and how C-Play stores them.

The keys are the ones that src/layersmodel.cpp reads. A value that is left out gets the default of
the venue in C-Play, so only what was asked for is written.
"""

import math
import re
from pathlib import Path
from typing import Annotated, Any, Literal, Protocol

from mcp.server.mcpserver.exceptions import ToolError
from pydantic import Field

from .common import MAPPINGS, STEREO_MODES, Arguments, Degrees, Mapping, Percent, Placement, Seconds, Stereo, compact, tidy
from .presentation import Layer, Slide

LayerType = Literal["Image", "Video", "MultiVideo", "Audio", "PDF", "Text", "Web", "Shader", "NDI", "OMT", "Spout", "Stream", "YouTube",
                    "WebRTC", "DirectShow", "Capture", "NodeStream", "Control", "REST", "TCP"]

FILE_TYPES = ("Image", "Video", "MultiVideo", "Audio", "PDF", "Shader", "DirectShow")
# C-Play looks for these files next to the presentation too, so their paths can be relative.
RELATIVE_TYPES = ("Image", "Video", "Audio", "PDF", "Shader")
SOURCE_TYPES = ("NDI", "OMT", "Spout", "Stream", "YouTube", "WebRTC", "Web")
COMMAND_TYPES = ("Control", "REST", "TCP")
INVISIBLE_TYPES = ("Audio", "NodeStream", *COMMAND_TYPES)

NEEDS_2_5 = "need C-Play 2.5."  # The end of remarks that are left out when a C-Play 2.5 runs.
# Arrows, mathematical signs, symbols, Chinese, Japanese and Korean, and emoji, which Noto Sans and most other fonts lack. Not the minus sign.
SYMBOLS = "\u2190-\u2211\u2213-\u2bff\u2e80-\ua4cf\uac00-\U0010ffff"

OPERATIONS = ("Play", "Pause", "Stop", "Rewind", "Seek", "SetPosition", "SetSpeed", "SetVolume", "SetSlideVolume", "FadeSlideVolumeDown",
              "FadeSlideVolumeUp", "FadeVolumeDown", "FadeVolumeUp", "FadeImageDown", "FadeImageUp", "SetSyncVolumeVisibilityFading",
              "LoadFromPlaylist", "LoadFromSlides", "LoadFromSections", "LoadFromAudioTracks", "SpinPitchUp", "SpinPitchDown",
              "SpinYawLeft", "SpinYawRight", "SpinRollCW", "SpinRollCCW", "OrientationAndSpinReset", "RunSurfaceTransition",
              "SetBackgroundVisibility", "SetBackgroundMode", "SetBackgroundColor", "SetForegroundVisibility", "SetNodeWindowsOpacity")

PRESETS = ("appear", "fade", "fly", "float", "zoom", "spin", "wipe", "iris", "clock", "dissolve", "move", "particles")
TRIGGERS = ("on_click", "with_previous", "after_previous")
DIRECTIONS = ("left", "right", "top", "bottom", "top_left", "top_right", "bottom_left", "bottom_right")
EASINGS = ("linear", *(f"{way}_{curve}" for curve in ("quad", "cubic", "quart", "quint", "sine", "expo", "circ", "back", "elastic", "bounce")
                       for way in ("in", "out", "in_out")), "hold", "bezier")
POSE = ("azimuth", "elevation", "roll", "distance", "horizontal", "vertical")

# Settings without a field of their own, which can be given as properties.
PROPERTIES = frozenset("""
    width height maxFps slideStepKeys syncPageTiming url method parameters ignoreStatus tcpCommandId shaderSpeed shaderRestart shaderInputs
    shaderSound shaderEffect shaderReduction shaderTargets directShowPreset captureNode capturePreset locked audioId qrCodeDetection
    textureDuplicateCount textureDivisionMode textureDivisionGrid textureDivisionMergeColumns textureDivisionMergeRows divisionSubLayers
    jackAudio flipY audioMapping spatialAudio ndiOutput ndiSenderName existOnMasterOnly receiveOnNodesOnly receiveOnNodesOnlySourceSize
    audioToMaster nodeStreamFormat nodeStreamSync nodeStreamGroup nodeStreamPort nodeStreamMaxFps nodeStreamUseNdi nodeStreamOutput
    masterRelay syncDelayMs eye_mode roi postEffects timelineKeyframes layerId""".split())
# Known too, but only to be set in C-Play: they hold secrets, or could read files or run scripts on the master.
ONLY_IN_CPLAY = frozenset("mpvOptions noSignalImage requestBody streamKey whepAuthPassword whepAuthUsername".split())
SECRETS = ("streamKey", "whepAuthPassword", "whepAuthUsername")
# Stored by the fields below.
TYPED = frozenset("""
    type title path operation parameter grid stereoscopic text font size alignment color numPages page visibilityMax visibility volume
    end_of_file section_enabled time_start time_end keepVisibilityForNumSlides hierarchy plane dome sphere animationEffects""".split())


class Effect(Arguments):
    """An animation of a layer when its slide is shown or left."""

    preset: Literal["appear", "fade", "fly", "float", "zoom", "spin", "wipe", "iris", "clock", "dissolve", "move", "particles"] = "fade"
    phase: Annotated[Literal["in", "out"], Field(description="in = when the slide is shown, out = when it is left")] = "in"
    start: Literal["on_click", "with_previous", "after_previous"] = "with_previous"
    order: Annotated[int | None, Field(ge=1, description="Place among all effects of the slide. Left out: after them")] = None
    delay_ms: Annotated[int, Field(ge=0)] = 0
    duration_ms: Annotated[int | None, Field(ge=1)] = None
    easing: Annotated[str, Field(description="linear, hold, or in_, out_, in_out_ with quad, cubic, quart, quint, sine, expo, circ, back, "
                                             "elastic or bounce")] = "out_cubic"
    direction: Annotated[Literal["left", "right", "top", "bottom", "top_left", "top_right", "bottom_left", "bottom_right"] | None,
                         Field(description="For fly, float, wipe and spin")] = None
    amount: Annotated[float | None, Field(ge=0.1, le=3, description="Strength of fly, float, zoom, spin and particles")] = None
    softness: Annotated[float | None, Field(ge=0, le=1, description="Edge of wipe, iris, clock and dissolve")] = None
    move_to: Annotated[Placement | None, Field(description="For move: where the layer goes. Only the position, not the size")] = None
    move_from: Annotated[Placement | None, Field(description="For move. Left out: where it is")] = None


class Orientation(Arguments):
    """Turns a dome (only yaw) or sphere layer or video, in degrees."""

    yaw: Degrees | None = None
    pitch: Degrees | None = None
    roll: Degrees | None = None


class LayerChanges(Arguments):
    """Settings of a layer. What is left out keeps its value, or gets C-Play's default in a new layer."""

    title: str | None = None
    source: Annotated[str | None, Field(description="File path for Image, Video, MultiVideo, Audio, PDF and Shader; sender name for NDI, OMT "
                                                    "and Spout; URL for Web, Stream, YouTube and WebRTC")] = None
    mapping: Annotated[Mapping | None, Field(description="plane = flat at a placement; dome = fisheye picture over the dome; sphere = 360x180 degree "
                                                         "panorama. Pictures are mapped by their size when left out, videos need it")] = None
    stereo: Stereo | None = None
    placement: Annotated[Placement | None, Field(description="For mapping plane")] = None
    orientation: Annotated[Orientation | None, Field(description="For mapping dome and sphere")] = None
    text: Annotated[str | None, Field(description="For Text layers. Several lines with \\n. No emoji, arrows or symbols: fonts lack them")] = None
    font: str | None = None
    font_size: Annotated[int | None, Field(ge=8, le=1000, description="Pixels; also sets how large the text is shown. About 120 for a title, "
                                                                      "80 for text")] = None
    color: Annotated[str | None, Field(pattern="^#[0-9a-fA-F]{6}$", description="Of the text, #RRGGBB")] = None
    align: Literal["left", "center", "right"] | None = None
    page: Annotated[int | None, Field(ge=1, description="For PDF layers")] = None
    volume: Percent | None = None
    loop: Annotated[bool | None, Field(description="Whether video or audio starts again at its end")] = None
    start: Annotated[Seconds | None, Field(description="Play only a part of the video or audio: from here")] = None
    end: Annotated[Seconds | None, Field(description="to here")] = None
    max_visibility: Annotated[Percent | None, Field(description="Opacity when the layer is shown")] = None
    keep_for_slides: Annotated[int | Literal["all"] | None, Field(description="How many of the following slides still show the layer, such as a "
                                                                              "background")] = None
    in_front: Annotated[bool | None, Field(description="Only on the master slide: above all slides instead of behind the main video")] = None
    operation: Annotated[str | None, Field(description="For Control layers, see get_format_help control")] = None
    parameter: Annotated[str | None, Field(description="Value for the operation")] = None
    effects: Annotated[list[Effect] | None, Field(description="All effects of the layer; [] removes them. Without any, it fades with the "
                                                              "slide")] = None
    properties: Annotated[dict[str, Any] | None, Field(description="Other settings under their names in the file, see get_format_help "
                                                                   "layers. null removes one")] = None


class LayerSpec(LayerChanges):
    """A new layer."""

    type: LayerType


class Media(Protocol):
    """Finds the media files that layers name."""

    def stored(self, source: str, relative: bool) -> tuple[Path, str]:
        """The file, and how its path is written in the show file."""


def new_layer(spec: LayerSpec, media: Media, master: bool, remarks: list[str]) -> Layer:
    kind = spec.type
    needed = {"Text": spec.text, "Control": spec.operation}.get(kind, spec.source if kind in FILE_TYPES + SOURCE_TYPES else "given")
    if not needed:
        raise ToolError(f"A {kind} layer needs {({'Text': 'a text', 'Control': 'an operation'}).get(kind, 'a source')}.")
    data: dict[str, Any] = {"type": kind, "title": "", "path": "", "grid": "", "stereoscopic": "no", "keepVisibilityForNumSlides": 0,
                            "visibility": 100 if master else 0}
    if kind in COMMAND_TYPES or kind == "NodeStream":
        data["grid"] = "pre-split"
        if kind == "Control":
            data["existOnMasterOnly"] = True
    elif kind != "Image" or spec.mapping or spec.placement:
        data["grid"] = "plane"
    if kind == "Video" and not spec.mapping:
        raise ToolError(f"Say which mapping the video {spec.source} needs: dome for a round fisheye video, sphere for a 360 degree video, "
                        "plane for a flat one.")
    if kind == "Web":
        data |= {"width": 2048, "height": 2048}
    if kind == "Shader":
        remarks.append(f"Shader layers {NEEDS_2_5}")
    layer = Layer(data)
    change_layer(layer, spec, media, master, remarks)
    if not data["title"]:
        name = data["path"].replace("\\", "/").rsplit("/", 1)[-1] if kind in FILE_TYPES else data["path"]
        data["title"] = (spec.text or spec.operation or name or kind).split("\n")[0][:60]
    return layer


def change_layer(layer: Layer, changes: LayerChanges, media: Media, master: bool, remarks: list[str]) -> None:
    """Writes the changes into the layer, except keep_for_slides and effects, which concern its slides."""
    data = layer.data
    kind = data.get("type")

    def only_for(field: str, *kinds: str) -> bool:
        if getattr(changes, field) is None:
            return False
        if kind not in kinds:
            raise ToolError(f'"{field}" is only for {", ".join(kinds)} layers, and "{layer.title or kind}" is a {kind} layer.')
        return True

    if changes.title is not None:
        data["title"] = changes.title
    if changes.stereo:
        data["stereoscopic"] = changes.stereo
    if only_for("source", *FILE_TYPES, *SOURCE_TYPES, "Capture"):
        if kind in FILE_TYPES:
            file, data["path"] = media.stored(changes.source or "", kind in RELATIVE_TYPES)
            if kind == "Image" and not data["grid"]:
                data["grid"] = guess_mapping(file, data["stereoscopic"]) or "plane"
            if kind == "PDF":
                data |= {"numPages": pdf_pages(file) or max(1, changes.page or 1), "page": 1}
        else:
            data["path"] = changes.source
    if only_for("page", "PDF"):
        if changes.page > data.get("numPages", 1):
            raise ToolError(f'The PDF "{layer.title or data["path"]}" has only {data.get("numPages", 1)} pages.')
        data["page"] = changes.page
    if only_for("operation", "Control"):
        if changes.operation not in OPERATIONS:
            raise ToolError(f"C-Play has no operation {changes.operation}. Choose from: {', '.join(OPERATIONS)}")
        data["operation"] = changes.operation
        data.setdefault("parameter", "")
    if only_for("parameter", "Control"):
        data["parameter"] = changes.parameter

    if changes.mapping:
        if kind in INVISIBLE_TYPES:
            raise ToolError(f"A {kind} layer is not visible, so it has no mapping.")
        data["grid"] = "sphere-eqr" if changes.mapping == "sphere" else changes.mapping
    if changes.placement:
        if mapping_of(data) != "plane":
            raise ToolError(f'"{layer.title or data["path"]}" is mapped as {mapping_of(data)}. Only the mapping plane has a placement.')
        data["plane"] = [change_plane(_first(data.get("plane")), changes.placement)]
    if changes.orientation:
        values = changes.orientation.model_dump(exclude_none=True)
        mapping = mapping_of(data)
        if mapping not in ("dome", "sphere", "sphere-eac") or (mapping == "dome" and set(values) - {"yaw"}):
            raise ToolError("Only dome and sphere layers have an orientation, and dome layers only a yaw. Flat layers have a placement.")
        key = "dome" if mapping == "dome" else "sphere"
        data[key] = [{**_first(data.get(key)), **values}]

    if kind == "Text":
        _change_text(data, changes, remarks)
    elif any(value is not None for value in (changes.text, changes.font, changes.font_size, changes.color, changes.align)):
        raise ToolError(f'Only Text layers have a text, font and color. "{layer.title or kind}" is a {kind} layer.')

    if changes.max_visibility is not None:
        data["visibilityMax"] = changes.max_visibility
        if master:
            data["visibility"] = changes.max_visibility
    if changes.volume is not None:
        if kind in ("Image", "PDF", "Text", "Shader", *COMMAND_TYPES):
            raise ToolError(f"A {kind} layer has no sound.")
        data["volume"] = changes.volume
    if only_for("loop", "Video", "MultiVideo", "Audio", "YouTube"):
        data["end_of_file"] = "loop" if changes.loop else "pause"
    if only_for("start", "Video", "Audio", "YouTube") | only_for("end", "Video", "Audio", "YouTube"):
        start = data.get("time_start", 0) if changes.start is None else changes.start
        end = data.get("time_end", 0) if changes.end is None else changes.end
        if end <= start:
            raise ToolError("Give both start and end, with the end after the start.")
        data |= {"section_enabled": True, "time_start": start, "time_end": end}
    if changes.in_front is not None:
        if not master:
            raise ToolError("in_front is only for layers of the master slide. On other slides, the first layer is in front.")
        data["hierarchy"] = "front" if changes.in_front else "back"

    for key, value in (changes.properties or {}).items():
        if key not in PROPERTIES:
            reason = "can only be set in C-Play itself" if key in ONLY_IN_CPLAY else "has a field of its own" if key in TYPED else "is not known"
            raise ToolError(f'The property "{key}" {reason}. get_format_help layers lists the properties.')
        if value is None:
            data.pop(key, None)
        else:
            data[key] = value


def describe_layer(layer: Layer, slide: Slide, number: int, owner: int, master: bool = False) -> dict[str, Any]:
    """The layer in the words of LayerSpec. owner: the index of the slide that a kept layer belongs to, else -1."""
    data = layer.data
    kind = data.get("type")
    mapping = mapping_of(data)
    plane, turned = _first(data.get("plane")), _first(data.get("dome" if mapping == "dome" else "sphere"))
    placement = None
    if mapping == "plane" and kind not in INVISIBLE_TYPES and plane:
        used = {1: ("height",), 2: ("width",)}.get(plane.get("aspectRatio", 1), ("width", "height"))
        placement = {key: tidy(plane[key]) for key in (*POSE, *used) if key in plane}
        if plane.get("circular"):
            placement |= {name: tidy(plane[key]) for name, key in (("centre_degrees", "centreDegrees"), ("width_degrees", "widthDegrees")) if key in plane}
    maximum = data.get("visibilityMax", -1)
    animations = data if layer in slide.own else slide.animations.get(layer, {})
    others = {key: value for key, value in data.items() if key not in TYPED and value is not False and value not in ("", [], {})}
    others = {key: "(set)" if key in SECRETS else value for key, value in others.items()}
    if not _first(others.get("roi")).get("enabled"):
        others.pop("roi", None)
    if layer not in slide.own:
        others.pop("timelineKeyframes", None)
        others |= {key: value for key, value in animations.items() if key == "timelineKeyframes"}
    return compact({
        "number": number, "type": kind, "title": layer.title, "kept_from_slide": owner + 1 if layer not in slide.own else None,
        "source": data.get("path"), "mapping": mapping if kind not in INVISIBLE_TYPES else None,
        "stereo": data.get("stereoscopic") if data.get("stereoscopic") not in ("no", "mono") else None, "placement": placement,
        "orientation": {key: tidy(turned[key]) for key in ("yaw", "pitch", "roll") if turned.get(key)} if mapping != "plane" else None,
        "text": data.get("text"), "font": data.get("font"), "font_size": data.get("size"), "color": data.get("color"), "align": data.get("alignment"),
        "page": data.get("page"), "pages": data.get("numPages"), "volume": data.get("volume"),
        "loop": data["end_of_file"] == "loop" if "end_of_file" in data else None,
        "start": data.get("time_start") if data.get("section_enabled") else None, "end": data.get("time_end") if data.get("section_enabled") else None,
        "max_visibility": maximum if 0 <= maximum < 100 else None,
        "visible_when_opened": True if data.get("visibility") and not master else None,
        "keep_for_slides": layer.keep or None, "in_front": True if data.get("hierarchy") == "front" else None,
        "operation": data.get("operation"), "parameter": data.get("parameter"),
        "effects": [_describe_effect(effect) for effect in animations.get("animationEffects") or []], "properties": others,
    })


# Effects

def set_effects(slide: Slide, wanted: list[tuple[Layer, list[Effect]]]) -> None:
    """Gives layers new effects, and puts these into the sequence of the slide."""
    for layer, _ in wanted:
        _animations(slide, layer).pop("animationEffects", None)
    new = [(layer, effect) for layer, effects in wanted for effect in effects]
    # Effects with a place first, so that each finds the ones that come before it.
    for layer, effect in sorted(new, key=lambda entry: entry[1].order or math.inf):
        phase = 0 if effect.phase == "in" else 1
        sequence = sorted((other for row in slide.rows for other in _animations(slide, row).get("animationEffects") or []
                           if other.get("phase", 0) == phase), key=lambda other: other.get("order", 0))
        order = sequence[-1].get("order", 0) + 1 if sequence else 0
        if effect.order and effect.order <= len(sequence):
            order = sequence[effect.order - 1].get("order", 0)
            for other in sequence[effect.order - 1:]:
                other["order"] = other.get("order", 0) + 1
        _animations(slide, layer).setdefault("animationEffects", []).append(_effect_data(effect, layer, phase, order))


def _animations(slide: Slide, layer: Layer) -> dict[str, Any]:
    return layer.data if layer in slide.own else slide.animations.setdefault(layer, {})


def _effect_data(effect: Effect, layer: Layer, phase: int, order: int) -> dict[str, Any]:
    if layer.data.get("type") in INVISIBLE_TYPES:
        raise ToolError(f'"{layer.title}" is a {layer.data["type"]} layer, which cannot be animated.')
    if effect.easing not in EASINGS or effect.easing == "bezier":
        raise ToolError(f"There is no easing {effect.easing}. Choose from: {', '.join(EASINGS[:-1])}")
    data: dict[str, Any] = {
        "phase": phase, "order": order, "preset": PRESETS.index(effect.preset), "trigger": TRIGGERS.index(effect.start), "delayMs": effect.delay_ms,
        "durationMs": effect.duration_ms or (1500 if effect.preset == "particles" else 500), "easing": EASINGS.index(effect.easing)}
    if effect.direction:
        data["direction"] = DIRECTIONS.index(effect.direction)
    if effect.amount is not None:
        data["amount"] = effect.amount
    if effect.softness is not None:
        data["feather"] = effect.softness
    if effect.preset == "move":
        if not effect.move_to:
            raise ToolError("A move effect needs move_to.")
        data["planeTarget"] = _pose(effect.move_to, layer)
        if effect.move_from:
            data["planeStart"] = _pose(effect.move_from, layer)
    elif effect.move_to or effect.move_from:
        raise ToolError("move_to and move_from are only for the preset move.")
    return data


def _pose(placement: Placement, layer: Layer) -> dict[str, float]:
    """A whole position, as C-Play takes missing values of a move as 0 and not from the layer."""
    if mapping_of(layer.data) != "plane":
        raise ToolError("Only layers with the mapping plane can move.")
    values = {"roll": 0.0, "horizontal": 0.0, "vertical": 0.0, **_first(layer.data.get("plane")), **placement.model_dump(exclude_none=True)}
    missing = [key for key in POSE if key not in values]
    if missing:
        raise ToolError(f'To move "{layer.title}", give its {", ".join(missing)} in move_to or in the placement of the layer.')
    return {key: values[key] for key in POSE}


def _describe_effect(effect: dict[str, Any]) -> dict[str, Any]:
    def name(names: tuple[str, ...], key: str, default: int) -> Any:
        value = effect.get(key, default)
        return names[value] if isinstance(value, int) and 0 <= value < len(names) else value

    result = {
        "preset": name(PRESETS, "preset", 1), "phase": name(("in", "out"), "phase", 0), "start": name(TRIGGERS, "trigger", 1),
        "order": effect.get("order", 0) + 1, "delay_ms": effect.get("delayMs") or None, "duration_ms": effect.get("durationMs", 500),
        "easing": name(EASINGS, "easing", 0), "amount": effect.get("amount") if effect.get("amount") != 1 else None,
    }
    if result["preset"] in ("fly", "float", "wipe", "spin"):
        result["direction"] = name(DIRECTIONS, "direction", 0)
    if result["preset"] == "move":
        result |= {"move_to": effect.get("planeTarget"), "move_from": effect.get("planeStart")}
    return compact(result)


# Pictures, planes and texts

def mapping_of(data: dict[str, Any]) -> str:
    grid = str(data.get("grid", ""))
    grid = {"none": "pre-split", "flat": "plane", "sphere-eqr": "sphere", "eqr": "sphere", "eac": "sphere-eac"}.get(grid, grid)
    return grid if grid in MAPPINGS else "plane"


def picture_size(file: Path) -> tuple[int, int] | None:
    from PIL import Image

    Image.MAX_IMAGE_PIXELS = None  # Only the header is read, and dome pictures are larger than Pillow's limit.
    try:
        with Image.open(file) as picture:
            return picture.size
    except (OSError, ValueError, SyntaxError):
        return None


def guess_mapping(file: Path, stereo: str = "no") -> str | None:
    """The mapping C-Play suggests for a picture of this size (BaseLayer::guessGridModeFromSize), None when it cannot be read."""
    size = picture_size(file)
    if not size:
        return None
    width, height = size
    if stereo == STEREO_MODES[1]:
        width //= 2
    elif stereo in STEREO_MODES[2:]:
        height //= 2
    return "dome" if width == height else "sphere-eqr" if width == 2 * height else "plane"


def pdf_pages(file: Path) -> int | None:
    import pypdf
    from pypdf.errors import PyPdfError

    try:
        return len(pypdf.PdfReader(file).pages)
    except (PyPdfError, OSError, ValueError, KeyError, RecursionError):
        return None


def change_plane(plane: dict[str, Any], placement: Placement) -> dict[str, Any]:
    values = placement.model_dump(exclude_none=True)
    result = {**plane, **{key: value for key, value in values.items() if key not in ("centre_degrees", "width_degrees")}}
    if placement.width is not None or placement.height is not None:
        # 0 = both as given, 1 = the width follows the height and the picture, 2 = the other way round.
        result["aspectRatio"] = 0 if placement.width is not None and placement.height is not None else 1 if placement.height is not None else 2
    for name, key in (("centre_degrees", "centreDegrees"), ("width_degrees", "widthDegrees")):
        if name in values:
            result |= {key: values[name], "circular": True}
    return result


def _change_text(data: dict[str, Any], changes: LayerChanges, remarks: list[str]) -> None:
    for key, value in (("text", changes.text), ("font", changes.font), ("color", changes.color), ("alignment", changes.align), ("size", changes.font_size)):
        if value is not None:
            data[key] = value.replace("\r\n", "\n") if key == "text" else value
    if changes.text and not changes.text.isascii():
        if symbols := "".join(dict.fromkeys(re.findall(f"[{SYMBOLS}]", changes.text))):
            remarks.append(f'Most fonts lack {symbols} (in "{changes.text[:40]}"), and C-Play leaves out what the font lacks. Use a picture for it.')
        if re.search(rf"[^\x00-\x7f{SYMBOLS}]", changes.text):
            remarks.append(f"Letters outside ASCII in Text layers {NEEDS_2_5}")
    if changes.text is None and changes.font_size is None:
        return
    size = data.setdefault("size", 48)
    old = data.get("width"), data.get("height")
    needed = _text_size(str(data.get("text", "")), size)
    if old[0] and old[1]:
        needed = max(old[0], needed[0]), max(old[1], needed[1])
    data["width"], data["height"] = needed
    plane = _first(data.get("plane"))
    if not old[1]:
        # The plane follows the font size: 0.35 cm for each pixel, which is a good size to read in a dome.
        if "height" not in plane and "width" not in plane:
            data["plane"] = [{**plane, "height": round(needed[1] * 0.35, 1), "aspectRatio": 1}]
    elif plane:  # The letters keep their size when the texture grows.
        for key, position in (("width", 0), ("height", 1)):
            if key in plane:
                plane[key] = round(plane[key] * needed[position] / old[position], 1)


def _text_size(text: str, size: int) -> tuple[int, int]:
    """Pixels a text needs, as C-Play cuts off what does not fit. The widths are those of Noto Sans, rounded up."""

    def width(line: str) -> float:
        return sum(0.95 if letter in "MWmw@%&ÆæŒœ©®—…‰" else 0.42 if letter in "iljtfrI.,:;'!|()[] -" else 0.78 if letter.isupper() else 0.65 for letter in line)

    lines = text.split("\n")
    # The font size is in points, so an em has 4/3 of it in pixels. Left-aligned text starts at a seventh of the width.
    pixels = (max(width(line) for line in lines) * 4 / 3 + 1) * size * 7 / 6, (1.6 * len(lines) + 1.4) * size
    return math.ceil(pixels[0] / 16) * 16, math.ceil(pixels[1] / 16) * 16


def _first(value: Any) -> dict[str, Any]:
    """The object in plane, dome, sphere and roi, which C-Play stores as an array with one object."""
    if isinstance(value, list) and value:
        value = value[0]
    return value if isinstance(value, dict) else {}
