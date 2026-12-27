# SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

"""The tools that read and write show files: presentations, playlists and C-Play files.

They work on the files alone, so C-Play does not have to run.
"""

import io
import json
import os
import re
import secrets
import shutil
from collections.abc import Callable, Sequence
from pathlib import Path
from typing import Annotated, Any, Literal

from mcp.server.mcpserver import Image
from mcp.server.mcpserver.exceptions import ToolError
from pydantic import Field

from .client import CPlay
from .common import (FILE_ENDS, MAPPINGS, STEREO_MODES, Arguments, FileEnd, Mapping, Percent, Placement, Seconds, SectionEnd, Stereo,
                     compact, pick, tidy, tool, with_remarks)
from .guide import TOPICS
from .layers import (NEEDS_2_5, LayerChanges, LayerSpec, Orientation, change_layer, change_plane, describe_layer, guess_mapping, mapping_of,
                     new_layer, pdf_pages, picture_size, set_effects)
from .presentation import Layer, Presentation, Slide

SHOW_FILES = (".cplaypres", ".cplaylist", ".cplayfile", ".cplaymulti", ".cplaycue")
PICTURES = (".png", ".jpg", ".jpeg", ".bmp", ".tga", ".tif", ".tiff", ".webp")
VIDEOS = (".mp4", ".m4v", ".mov", ".mkv", ".webm", ".avi", ".mxf", ".ts", ".m2ts", ".mts", ".mpg", ".mpeg", ".m2v", ".wmv", ".flv", ".ogv", ".3gp")
SOUNDS = (".wav", ".flac", ".mp3", ".ogg", ".opus", ".m4a", ".aac", ".ac3", ".wma")
SHADERS = (".fs", ".isf", ".frag", ".glsl")
KINDS = {"show files": SHOW_FILES, "pictures": PICTURES, "videos": VIDEOS, "sounds": SOUNDS, "pdf": (".pdf",), "shaders": SHADERS}
MEDIA = (*PICTURES, *VIDEOS, *SOUNDS, *SHADERS, ".pdf", ".cplayfile", ".cplaymulti")
MOST_LISTED = 300
MOST_SEARCHED = 50_000

SLIDE_PROPERTIES = frozenset(("hasTimeline", "timelineDuration", "timelineOutroStart", "lockableLayers"))

SlideRef = Annotated[int | str, Field(description='Slide number (1 = first) or name, or "master"')]
LayerRef = Annotated[int | str, Field(description="Layer number on the slide as read_show_file lists it (1 = in front), or title")]
Position = Annotated[int | None, Field(ge=1, description="Number it gets")]
ShowFile = Annotated[str, Field(description="Path of the file, absolute or relative to one of the folders")]
Overwrite = Annotated[bool, Field(description="Replace an existing file. The old one is kept as *.bak")]


class SlideChanges(Arguments):
    """Settings of a slide."""

    name: Annotated[str | None, Field(description="C-Play's slide list shows 24 characters")] = None
    notes: Annotated[str | None, Field(description="Speaker notes")] = None
    skipped: Annotated[bool | None, Field(description="Next and previous pass over the slide")] = None
    volume: Annotated[Percent | None, Field(description="Volume of all its layers")] = None
    auto_advance_seconds: Annotated[Seconds | None, Field(description="Go to the next slide after this time (C-Play 2.5). 0 = off")] = None
    properties: Annotated[dict[str, Any] | None, Field(description="hasTimeline, timelineDuration, timelineOutroStart, lockableLayers")] = None


class SlideSpec(SlideChanges):
    """A new slide."""

    layers: Annotated[list[LayerSpec], Field(description="The first is in front, the last at the back")] = []


class AddSlide(Arguments):
    edit: Literal["add_slide"]
    slide: SlideSpec
    position: Position = None


class UpdateSlide(Arguments):
    edit: Literal["update_slide"]
    slide: SlideRef
    changes: SlideChanges


class MoveSlide(Arguments):
    edit: Literal["move_slide"]
    slide: SlideRef
    position: Annotated[int, Field(ge=1, description="Number it gets")]


class CopySlide(Arguments):
    edit: Literal["copy_slide"]
    slide: SlideRef
    position: Annotated[int | None, Field(ge=1, description="Left out: right after the slide")] = None
    name: str | None = None


class RemoveSlide(Arguments):
    edit: Literal["remove_slide"]
    slide: SlideRef


class AddLayer(Arguments):
    edit: Literal["add_layer"]
    slide: SlideRef
    layer: LayerSpec
    position: Annotated[int | None, Field(ge=1, description="Left out: 1, in front of all others")] = None


class UpdateLayer(Arguments):
    edit: Literal["update_layer"]
    slide: SlideRef
    layer: LayerRef
    changes: LayerChanges


class MoveLayer(Arguments):
    edit: Literal["move_layer"]
    slide: SlideRef
    layer: LayerRef
    position: Annotated[int, Field(ge=1, description="1 = in front")]


class RemoveLayer(Arguments):
    """Removes a layer. One that is kept from an earlier slide ends before this slide."""

    edit: Literal["remove_layer"]
    slide: SlideRef
    layer: LayerRef


Edit = Annotated[AddSlide | UpdateSlide | MoveSlide | CopySlide | RemoveSlide | AddLayer | UpdateLayer | MoveLayer | RemoveLayer,
                 Field(discriminator="edit")]


class PlaylistItem(Arguments):
    """An entry of a playlist."""

    file: Annotated[str, Field(description="A video, sound or C-Play file (*.cplayfile)")]
    title: Annotated[str | None, Field(description="Left out: the title of the file")] = None
    at_end: Annotated[FileEnd, Field(description="continue = go on with the next item")] = "pause"
    start: Annotated[Seconds | None, Field(description="Play only from here")] = None
    end: Annotated[Seconds | None, Field(description="to here")] = None
    mapping: Annotated[Mapping | None, Field(description="Left out: as in the C-Play file, or as it was last played")] = None
    stereo: Stereo | None = None
    audio_file: Annotated[str | None, Field(description="Separate sound file")] = None


class VideoSection(Arguments):
    title: str
    start: Seconds
    end: Seconds
    at_end: Annotated[SectionEnd, Field(description="continue = play on in the file, next = go to the next section")] = "pause"


class Folders:
    """The folders that the tools may use, with everything in them."""

    def __init__(self, folders: Sequence[Path]) -> None:
        self.roots = [Path(os.path.abspath(folder)) for folder in folders]
        self._real = [root.resolve() for root in self.roots]

    def path(self, text: str) -> Path:
        """The full path of a file or folder, which does not have to exist."""
        given = Path(text.strip().strip('"'))
        if any(":" in part for part in given.parts[1 if given.anchor else 0:]):
            raise ToolError(f"{text} is not a valid path.")
        # Compared as text first: only looking for a file on a foreign server would already sign in there.
        options = [Path(os.path.abspath(given if given.is_absolute() else root / given)) for root in self.roots]
        options = [option for option in options if any(option.is_relative_to(root) for root in (*self.roots, *self._real))]
        found = next((option for option in options if option.exists()), options[0] if options else None)
        # A link must not lead out of the folders.
        if found is None or not any(found.resolve().is_relative_to(root) for root in self._real):
            allowed = "; ".join(map(str, self.roots))
            raise ToolError(f"{text} is outside the folders these tools may use: {allowed}. More folders can be given with --folder "
                            "where the MCP server is set up.")
        return found

    def existing(self, text: str) -> Path:
        found = self.path(text)
        if not found.is_file():
            raise ToolError(f"There is no file {found}. list_show_files shows what there is.")
        return found


class MediaOf:
    """Finds the media for one show file (see layers.Media)."""

    def __init__(self, folders: Folders, show_file: Path) -> None:
        self._folders = folders
        self._base = show_file.parent

    def stored(self, source: str, relative: bool = True) -> tuple[Path, str]:
        # Media are named from the show file's folder in the file, so a name may be meant like that here too.
        beside = self._base / source.strip().strip('"')
        try:
            file = self._folders.path(str(beside))
        except ToolError:
            file = self._folders.path(source)
        if not file.is_file():
            file = self._folders.existing(source)
        if relative and file.is_relative_to(self._base):
            return file, file.relative_to(self._base).as_posix()
        return file, file.as_posix()


class FileTools:
    """Tools for show files on disk."""

    def __init__(self, folders: Folders, cplay: CPlay) -> None:
        self._folders = folders
        self._cplay = cplay
        self._written: dict[Path, bytes] = {}

    @tool(reads=True)
    def list_show_files(
        self,
        folder: Annotated[str | None, Field(description="Left out: all folders of this server")] = None,
        kind: Literal["all", "show files", "pictures", "videos", "sounds", "pdf", "shaders"] = "all",
        search: Annotated[str | None, Field(description="Only files with this text in their path")] = None,
    ) -> dict[str, Any]:
        """Lists show files and media, also in subfolders. Pictures come with their size and the mapping that suits it, PDFs with their pages."""
        roots = [self._folders.path(folder)] if folder else self._folders.roots
        if folder and not roots[0].is_dir():
            raise ToolError(f"There is no folder {roots[0]}.")
        endings = KINDS.get(kind, tuple(ending for group in KINDS.values() for ending in group))
        wanted = (search or "").casefold()
        files, complete = _files(roots)
        found = [file for file in files if file.suffix.lower() in endings and wanted in str(file).casefold()]
        listed: dict[str, list[str]] = {}
        for file in found[:MOST_LISTED]:
            listed.setdefault(str(file.parent), []).append(_file_label(file))
        result: dict[str, Any] = {"folders": [str(root) for root in roots], "files": listed}
        remarks = [f"{len(found) - MOST_LISTED} more files are not listed. Give a folder, kind or search."] if len(found) > MOST_LISTED else []
        if not complete:
            remarks.append(f"Only the first {MOST_SEARCHED} files were looked at, so there can be more. Give a folder.")
        return with_remarks(result, remarks)

    @tool(reads=True)
    def view_picture(self, path: ShowFile) -> list[str | Image]:
        """Shows a picture file, made smaller, to see what is on it."""
        from PIL import Image as Picture
        from PIL import ImageOps

        file = self._folders.existing(path)
        size = picture_size(file)
        if not size:
            raise ToolError(f"{file.name} is not a picture that can be shown here.")
        with Picture.open(file) as picture:
            picture.draft("RGB", (1600, 1600))  # Lets JPEG files be read in a smaller size, as dome pictures are huge.
            small = ImageOps.contain(picture.convert("RGBA"), (1024, 1024)) if max(size) > 1024 else picture.convert("RGBA")
        shown = Picture.new("RGB", small.size, (40, 40, 40))  # Behind transparent parts.
        shown.paste(small, mask=small.getchannel("A"))
        data = io.BytesIO()
        shown.save(data, "JPEG", quality=85)
        return [_file_label(file), Image(data=data.getvalue(), format="jpeg")]

    @tool(reads=True)
    def read_show_file(
        self,
        path: ShowFile,
        slide: Annotated[int | str | None, Field(description='Of a presentation: number, name or "master", to get all settings of its layers')] = None,
    ) -> dict[str, Any]:
        """Reads a presentation, playlist, C-Play file or cue list. For a presentation, first an overview of all slides."""
        file = self._folders.existing(path)
        document = _read(file)
        if file.suffix.lower() == ".cplaypres":
            presentation = _presentation(file, document)
            if slide is None:
                return _overview(file, presentation)
            return _describe_slide(presentation, _pick_slide(slide, presentation, master=True))
        if slide is not None:
            raise ToolError("Only presentations have slides.")
        return {"file": str(file), **(_describe_playlist(document) if file.suffix.lower() == ".cplaylist" else {"content": document})}

    @tool(overwrites=True)
    async def create_presentation(
        self,
        path: ShowFile,
        slides: Annotated[list[SlideSpec], Field(min_length=1)],
        master_layers: Annotated[list[LayerSpec], Field(description="Layers that are always there, behind the main video unless in_front")] = [],
        overwrite: Overwrite = False,
    ) -> dict[str, Any]:
        """Creates a presentation (*.cplaypres). Each slide fades in all its layers, and fades out when the next one comes.

        Layers without a placement get the venue's default, which is large and in front of the audience, so place flat layers that
        share a slide side by side or above each other. get_format_help has the topics layers, placement, effects and control.
        """
        file = self._new_file(path, ".cplaypres", overwrite)
        presentation = Presentation()
        editor = _Editor(presentation, MediaOf(self._folders, file))
        editor.add_layers(presentation.master, master_layers)
        for number, spec in enumerate(slides, 1):
            editor.add_slide(spec, number)
        remark = await self._is_open(file)
        self._write(file, presentation.document())
        return with_remarks(_overview(file, presentation), [*await self._still_true(editor.remarks), remark or OPEN_ONCE])

    @tool(overwrites=True)
    async def edit_presentation(
        self,
        path: ShowFile,
        edits: Annotated[list[Edit], Field(min_length=1)],
        discard_unsaved_changes: Annotated[bool, Field(description="Edit the file although it is open in C-Play with unsaved changes, "
                                                                   "which are lost when it is loaded again")] = False,
    ) -> dict[str, Any]:
        """Changes slides and layers of a presentation file (*.cplaypres). All edits are done in order, or none if one fails.

        Numbers in an edit are the ones after the edits before it. Layers that are kept on several slides belong to the first of them, and
        are changed there. For the presentation that is open in C-Play, small changes are better made with update_slide and update_layer.
        """
        file = self._folders.existing(path)
        _check_ending(file, ".cplaypres")
        presentation = _presentation(file, _read(file))
        editor = _Editor(presentation, MediaOf(self._folders, file))
        before = {slide: slide.kept for slide in presentation.slides}
        order = list(presentation.slides)
        for number, edit in enumerate(edits, 1):
            try:
                editor.apply(edit)
            except ToolError as error:
                raise ToolError(f"Edit {number} ({edit.edit}) failed, so nothing was changed: {error}") from None
        if [slide for slide in presentation.slides if slide in before] != [slide for slide in order if slide in presentation.slides] \
                or len(presentation.slides) != len(order):
            editor.check_numbers_in_control_layers()
        editor.report_kept_layers(before)
        remark = await self._is_open(file, discard_unsaved_changes)
        self._write(file, presentation.document())
        return with_remarks(_overview(file, presentation), [*await self._still_true(editor.remarks), *([remark] if remark else [])])

    @tool(overwrites=True)
    async def write_playlist(self, path: ShowFile, items: Annotated[list[PlaylistItem], Field(min_length=1)], overwrite: Overwrite = False) -> dict[str, Any]:
        """Writes a whole playlist (*.cplaylist). To change one, read it, and write it again with all its items."""
        file = self._new_file(path, ".cplaylist", overwrite)
        media = MediaOf(self._folders, file)
        entries = []
        for item in items:
            found, stored = media.stored(item.file)
            if found.suffix.lower() not in MEDIA:
                raise ToolError(f"{found.name} is not a media file or C-Play file.")
            _check_range(item.start, item.end)
            entries.append({key: value for key, value in {
                "file": stored, "on_file_end": item.at_end, "list_title": item.title, "list_file_start": item.start, "list_file_end": item.end,
                "list_grid_mode": MAPPINGS.index(item.mapping) if item.mapping else None,
                "list_stereo_mode": STEREO_MODES.index(item.stereo) if item.stereo else None,
                # C-Play does not search for this one.
                "list_audio_file": media.stored(item.audio_file, relative=False)[1] if item.audio_file else None,
            }.items() if value is not None})
        document = {"playlist": entries}
        self._write(file, document)
        return with_remarks({"file": str(file), **_describe_playlist(document)}, [OPEN_ONCE])

    @tool(overwrites=True)
    async def write_cplay_file(
        self,
        path: ShowFile,
        video: Annotated[str | None, Field(description="The video or sound. Needed for a new file")] = None,
        title: str | None = None,
        audio: Annotated[str | None, Field(description="Separate sound file")] = None,
        overlay: Annotated[str | None, Field(description="Picture shown over the video")] = None,
        mapping: Annotated[Mapping | None, Field(description="plane = flat, dome = round fisheye, sphere = 360x180 degrees")] = None,
        stereo: Stereo | None = None,
        orientation: Annotated[Orientation | None, Field(description="For dome and sphere")] = None,
        placement: Annotated[Placement | None, Field(description="For plane")] = None,
        sections: Annotated[list[VideoSection] | None, Field(description="All sections, in place of the old ones")] = None,
    ) -> dict[str, Any]:
        """Writes a C-Play file (*.cplayfile), which tells how a video is shown, and names sections in it. In an existing one, only what you give changes."""
        file = self._folders.path(path)
        _check_ending(file, ".cplayfile")
        new = not file.exists()
        if new:
            self._new_file(path, ".cplayfile", False)
        document = {} if new else _read(file)
        if new and not video:
            raise ToolError("A new C-Play file needs a video.")
        media = MediaOf(self._folders, file)
        for key, source in (("video", video), ("audio", audio), ("overlay", overlay)):
            if source:
                document[key] = media.stored(source)[1]
        if title is not None:
            document["title"] = title
        if video and not new:
            document.pop("duration", None)  # Of the old video. C-Play fills it in.
        if mapping:
            document["grid"] = "sphere-eqr" if mapping == "sphere" else mapping
        if stereo:
            document["stereoscopic"] = stereo
        shown_as = mapping_of(document) if document.get("grid") else None
        if orientation:
            values = orientation.model_dump(exclude_none=True)
            if shown_as not in ("dome", "sphere", "sphere-eac") or (shown_as == "dome" and set(values) - {"yaw"}):
                raise ToolError("An orientation needs the mapping dome (only yaw) or sphere.")
            document["orientation"] = {**document.get("orientation", {}), **values}
        if placement:
            if shown_as != "plane" or placement.roll is not None or placement.centre_degrees is not None or placement.width_degrees is not None:
                raise ToolError("A placement needs the mapping plane, and has no roll, centre_degrees and width_degrees for the main video.")
            plane = change_plane(document.get("plane", {}), placement)
            if "aspectRatio" in plane:
                plane["size_from_video"] = plane.pop("aspectRatio")
            document["plane"] = plane
        if sections is not None:
            for section in sections:
                _check_range(section.start, section.end)
            document["video_sections"] = [{"section_title": section.title, "time_begin": section.start, "time_end": section.end,
                                           "transition_at_end": section.at_end} for section in sections]
        self._write(file, document)
        return with_remarks({"file": str(file), "content": document}, [
            "C-Play reads it when it is opened or its playlist is loaded, so a new file has to be opened once in C-Play, or put in a playlist."])

    @tool(reads=True)
    def get_format_help(self, topic: Literal["layers", "placement", "effects", "control", "slides"]) -> str:
        """Explains how to use the layers, placement, effects, Control layers and slides of presentations."""
        return TOPICS[topic]

    # Files

    def _new_file(self, path: str, ending: str, overwrite: bool) -> Path:
        file = self._folders.path(path)
        _check_ending(file, ending)
        if not file.parent.is_dir():
            raise ToolError(f"There is no folder {file.parent}.")
        if file.exists() and not overwrite:
            raise ToolError(f"{file} exists already. Set overwrite to replace it, or choose another name.")
        return file

    def _write(self, file: Path, document: dict[str, Any]) -> None:
        content = (json.dumps(document, indent=4, ensure_ascii=False, sort_keys=True, allow_nan=False) + "\n").encode()
        temporary = file.with_name(f".{file.name}.{secrets.token_hex(4)}.tmp")
        try:
            # The backup is the last version that was not written here, so that several edits can be undone together.
            if file.exists() and file.read_bytes() != self._written.get(file):
                shutil.copy2(file, file.with_name(file.name + ".bak"))
            temporary.write_bytes(content)
            os.replace(temporary, file)
        except OSError as error:
            temporary.unlink(missing_ok=True)
            raise ToolError(f"{file} could not be written: {error.strerror or error}") from None
        self._written[file] = content

    async def _is_open(self, file: Path, discard: bool = False) -> str | None:
        """A remark when C-Play has this presentation open. An error when it has changes there that are not saved."""
        try:
            state = (await self._cplay.state("presentation"))["presentation"]
            recent = (await self._cplay.get("/presentation_recent")).json()["files"]
        except ToolError:
            return None  # C-Play does not run.
        if not (state["canSave"] and recent and _same_file(recent[0]["path"], file)):
            return None
        if state["needsSave"] and not discard:
            raise ToolError("This presentation is open in C-Play with changes that are not saved, and one of the two versions would be lost. "
                            "C-Play also counts slides that were shown. If there can be others, ask the user whether to save them first "
                            "(save_presentation) or lose them (edit_presentation with discard_unsaved_changes).")
        return "This presentation is open in C-Play, which still has the old version. Load it again with open_recent_file."

    async def _still_true(self, remarks: list[str]) -> list[str]:
        """The remarks without those on what needs C-Play 2.5, when that is what runs."""
        if any(remark.endswith(NEEDS_2_5) for remark in remarks) and await self._cplay.is_2_5():
            return [remark for remark in remarks if not remark.endswith(NEEDS_2_5)]
        return remarks


OPEN_ONCE = "C-Play only lets its recent files be opened from outside, so open a new file once in C-Play itself."


class _Editor:
    """Makes the changes in a presentation, and collects remarks on them."""

    def __init__(self, presentation: Presentation, media: MediaOf) -> None:
        self._show = presentation
        self._media = media
        self.remarks: list[str] = []
        self._to_the_end: set[Layer] = set()

    def apply(self, edit: Edit) -> None:
        show = self._show
        if isinstance(edit, AddSlide):
            self.add_slide(edit.slide, edit.position or len(show.slides) + 1)
            return
        index = _pick_slide(edit.slide, show, master=isinstance(edit, (AddLayer, UpdateLayer, MoveLayer, RemoveLayer)))
        slide = show.slides[index] if index >= 0 else show.master
        if isinstance(edit, UpdateSlide):
            self._change_slide(slide, edit.changes)
        elif isinstance(edit, MoveSlide):
            show.move(index, self._check_position(edit.position, len(show.slides), "slide"))
        elif isinstance(edit, CopySlide):
            to = index + 1 if edit.position is None else self._check_position(edit.position, len(show.slides) + 1, "slide")
            show.copy(index, to, edit.name or f"{slide.name[:19].rstrip()} copy")
        elif isinstance(edit, RemoveSlide):
            if slide.data.get("lockableLayers"):
                raise ToolError(f'Slide "{slide.name}" is locked. It can only be unlocked in C-Play.')
            show.remove(index)
        elif isinstance(edit, AddLayer):
            self.add_layers(slide, [edit.layer], self._check_position(edit.position or 1, len(slide.rows) + 1, "layer"))
        else:
            layer = slide.rows[pick(edit.layer, [row.title for row in slide.rows], "layer")]
            if isinstance(edit, UpdateLayer):
                self._change_layer(slide, index, layer, edit.changes)
            elif isinstance(edit, MoveLayer):
                to = self._check_position(edit.position, len(slide.rows), "layer")
                slide.rows.remove(layer)
                slide.rows.insert(to, layer)
            elif isinstance(edit, RemoveLayer):
                if layer.data.get("locked"):
                    raise ToolError(f'The layer "{layer.title}" is locked. It can only be unlocked in C-Play.')
                show.remove_layer(slide, layer)

    def add_slide(self, spec: SlideSpec, number: int) -> None:
        index = self._check_position(number, len(self._show.slides) + 1, "slide")
        slide = Slide({"name": spec.name or f"Slide {number}", "visibility": 0})
        self._change_slide(slide, spec)
        # At the end, a layer that shall be on all following slides goes on.
        self._show.insert(index, slide, list(self._to_the_end))
        self.add_layers(slide, spec.layers, new_slide=True)

    def add_layers(self, slide: Slide, specs: Sequence[LayerSpec], row: int = 0, new_slide: bool = False) -> None:
        master = slide is self._show.master
        effects = []
        layers = [(spec, new_layer(spec, self._media, master, self.remarks)) for spec in specs]
        if new_slide:  # Between the kept layers in front and the ones at the back.
            row = next((row for row, layer in enumerate(slide.rows) if self._is_background(slide, layer)), len(slide.rows))
        for offset, (spec, layer) in enumerate(layers):
            slide.add(layer, row + offset)
            self._keep(slide, layer, spec)
            if spec.effects:
                effects.append((layer, spec.effects))
        self._show.arrange()
        self._set_effects(slide, effects)

    def _is_background(self, slide: Slide, layer: Layer) -> bool:
        rows = slide.rows
        before = self._show.slides[self._show.slides.index(slide) - 1].rows
        behind = rows[rows.index(layer):]
        return before[len(before) - len(behind):] == behind

    def _change_slide(self, slide: Slide, changes: SlideChanges) -> None:
        data = slide.data
        if changes.name is not None:
            data["name"] = changes.name
            if len(changes.name) > 24:
                self.remarks.append(f'C-Play\'s slide list cuts "{changes.name}" after 24 characters.')
        for key, value, normal in (("notes", changes.notes, ""), ("skipped", changes.skipped, False), ("slideVolume", changes.volume, 100)):
            if value is not None:
                data[key] = value
                if value == normal:
                    del data[key]
        if changes.auto_advance_seconds is not None:
            data["autoAdvanceMs"] = round(changes.auto_advance_seconds * 1000)
            if data["autoAdvanceMs"]:
                self.remarks.append(f"Slides that go on to the next one by themselves {NEEDS_2_5}")
        for key, value in (changes.properties or {}).items():
            if key not in SLIDE_PROPERTIES:
                raise ToolError(f'Slides have no property "{key}". Choose from: {", ".join(sorted(SLIDE_PROPERTIES))}')
            data[key] = value
            if value is None:
                del data[key]

    def _change_layer(self, slide: Slide, index: int, layer: Layer, changes: LayerChanges) -> None:
        own = layer in slide.own
        if not own and changes.model_dump(exclude_none=True).keys() - {"effects"}:
            raise ToolError(f'"{layer.title}" is kept from slide {self._show.owner(layer) + 1}. Change it there. Here it only can have own effects.')
        change_layer(layer, changes, self._media, index < 0, self.remarks)
        self._keep(slide, layer, changes)
        self._show.arrange()
        if changes.effects is not None:
            self._set_effects(slide, [(layer, changes.effects)])

    def _keep(self, slide: Slide, layer: Layer, changes: LayerChanges) -> None:
        if changes.keep_for_slides is None:
            return
        if slide is self._show.master:
            raise ToolError("Layers of the master slide are on all slides, so keep_for_slides is not needed.")
        if changes.keep_for_slides == "all":
            layer.keep = len(self._show.slides) - 1 - self._show.slides.index(slide)
            self._to_the_end.add(layer)
        elif changes.keep_for_slides < 0:
            raise ToolError("keep_for_slides cannot be negative.")
        else:
            layer.keep = changes.keep_for_slides
            self._to_the_end.discard(layer)

    def _set_effects(self, slide: Slide, effects: list[Any]) -> None:
        if slide is self._show.master and any(wanted for _, wanted in effects):
            raise ToolError("Layers of the master slide cannot have effects, as it is always shown.")
        set_effects(slide, effects)

    @staticmethod
    def _check_position(number: int, last: int, what: str) -> int:
        """The index for a position, which counts from 1."""
        if number > last:
            raise ToolError(f"The position {number} is too high. The last possible one for a {what} is {last}.")
        return number - 1

    def check_numbers_in_control_layers(self) -> None:
        for number, slide in enumerate([self._show.master, *self._show.slides]):
            for layer in slide.layers:
                if layer.data.get("operation") in ("LoadFromSlides", "SetSlideVolume", "FadeSlideVolumeDown", "FadeSlideVolumeUp") \
                        and re.match(r"\s*\d", str(layer.data.get("parameter", ""))):
                    where = f"slide {number}" if number else "the master slide"
                    self.remarks.append(f'The Control layer "{layer.title}" on {where} names a slide by its number, which can be another slide '
                                        f'now ({layer.data["operation"]} {layer.data["parameter"]}; there 0 is the first slide).')

    def report_kept_layers(self, before: dict[Slide, list[Layer]]) -> None:
        for number, slide in enumerate(self._show.slides, 1):
            if slide not in before:
                continue
            for text, layers in (("no longer shows", [layer for layer in before[slide] if layer not in slide.rows]),
                                 ("now also shows", [layer for layer in slide.kept if layer not in before[slide]])):
                if layers:
                    self.remarks.append(f"Slide {number} ({slide.name}) {text} from earlier slides: {', '.join(layer.title for layer in layers)}.")


# Reading

def _files(roots: Sequence[Path]) -> tuple[list[Path], bool]:
    """The files below folders in natural order, without hidden folders and C-Play's own thumbnails, and whether these are all."""
    files: dict[Path, None] = {}
    for root in roots:
        for folder, folders, names in os.walk(root):
            folders[:] = sorted((name for name in folders if not name.startswith(".") and not name.endswith("_thumbnails")), key=_natural)
            files.update((Path(folder, name), None) for name in sorted(names, key=_natural) if not name.startswith("."))
            if len(files) > MOST_SEARCHED:
                return list(files)[:MOST_SEARCHED], False
    return list(files), True


def _natural(name: str) -> list[Any]:
    """Sorts slide2 before slide10."""
    return [(0, int(part), "") if part.isdecimal() else (1, 0, part) for part in re.split(r"(\d+)", name.casefold()) if part]


def _file_label(file: Path) -> str:
    if file.suffix.lower() in PICTURES and (size := picture_size(file)):
        mapping = (guess_mapping(file) or "").replace("sphere-eqr", "sphere")
        return f"{file.name} ({size[0]}x{size[1]}, {mapping})"
    if file.suffix.lower() == ".pdf" and (pages := pdf_pages(file)):
        return f"{file.name} ({pages} pages)"
    return file.name


def _read(file: Path) -> dict[str, Any]:
    try:
        content = file.read_bytes()
        try:
            document = json.loads(content.decode("utf-8-sig"))
        except UnicodeDecodeError:  # Files that were edited in an old text editor.
            document = json.loads(content.decode("cp1252", errors="replace"))
    except OSError as error:
        raise ToolError(f"{file} could not be read: {error.strerror or error}") from None
    except ValueError as error:
        raise ToolError(f"{file} is not valid JSON: {error}") from None
    if not isinstance(document, dict):
        raise ToolError(f"{file} is not a C-Play file: it does not hold a JSON object.")
    return document


def _presentation(file: Path, document: dict[str, Any]) -> Presentation:
    slides = document.get("slides")
    parts = [document.get("master") or {}, *slides] if isinstance(slides, list) else [None]
    if not all(isinstance(slide, dict) and isinstance(slide.get("layers") or [], list)
               and all(isinstance(layer, dict) for layer in slide.get("layers") or []) for slide in parts):
        raise ToolError(f"{file} is not a presentation that C-Play can read: its slides or layers are damaged.")
    return Presentation(document)


def _overview(file: Path, presentation: Presentation) -> dict[str, Any]:
    return compact({
        "file": str(file), "master_layers": [_row(presentation, presentation.master, layer) for layer in presentation.master.rows],
        "slides": [compact({**_slide_settings(slide), "number": number, "layers": [_row(presentation, slide, layer) for layer in slide.rows]})
                   for number, slide in enumerate(presentation.slides, 1)],
    })


def _slide_settings(slide: Slide) -> dict[str, Any]:
    data = slide.data
    return {"number": None, "name": slide.name, "skipped": data.get("skipped") or None, "locked": data.get("lockableLayers") or None,
            "notes": data.get("notes"), "volume": data.get("slideVolume"),
            "auto_advance_seconds": data["autoAdvanceMs"] / 1000 if data.get("autoAdvanceMs") else None,
            "timeline_ms": data.get("timelineDuration") if data.get("hasTimeline") else None}


def _row(presentation: Presentation, slide: Slide, layer: Layer) -> str:
    """One layer in the overview, e.g. "2. Stars (Image, dome, kept from slide 1)"."""
    details = [str(layer.data.get("type"))]
    if layer.data.get("grid") and layer.data.get("type") not in ("Audio", "Control", "REST", "TCP", "NodeStream"):
        details.append(mapping_of(layer.data))
    if layer not in slide.own:
        details.append(f"kept from slide {presentation.owner(layer) + 1}")
    elif layer.keep:
        details.append(f"kept for {layer.keep} more slides")
    return f"{slide.rows.index(layer) + 1}. {layer.title} ({', '.join(details)})"


def _describe_slide(presentation: Presentation, index: int) -> dict[str, Any]:
    slide = presentation.slides[index] if index >= 0 else presentation.master
    return compact({**_slide_settings(slide), "number": index + 1 if index >= 0 else "master",
                    "layers": [describe_layer(layer, slide, number, presentation.owner(layer), index < 0) for number, layer in enumerate(slide.rows, 1)]})


def _describe_playlist(document: dict[str, Any]) -> dict[str, Any]:
    items = []
    for number, entry in enumerate(document.get("playlist") or [], 1):
        grid, stereo = entry.get("list_grid_mode"), entry.get("list_stereo_mode")
        items.append(compact({
            "number": number, "file": entry.get("file"), "title": entry.get("list_title"), "at_end": entry.get("on_file_end", FILE_ENDS[0]),
            "start": _number(entry.get("list_file_start")), "end": _number(entry.get("list_file_end")),
            "mapping": MAPPINGS[grid] if grid in range(len(MAPPINGS)) else None, "stereo": STEREO_MODES[stereo] if stereo in range(len(STEREO_MODES)) else None,
            "audio_file": entry.get("list_audio_file")}))
    return {"items": items}


def _number(value: Any) -> Any:
    return tidy(value) if isinstance(value, (int, float)) else value


def _pick_slide(slide: int | str, presentation: Presentation, master: bool = False) -> int:
    if isinstance(slide, str) and slide.strip().casefold() == "master":
        if not master:
            raise ToolError("The master slide cannot be moved, copied, removed or renamed. Its layers can be changed.")
        return -1
    return pick(slide, [entry.name for entry in presentation.slides], "slide")


def _check_ending(file: Path, ending: str) -> None:
    if file.suffix.lower() != ending:
        raise ToolError(f"The file name has to end with {ending}.")


def _check_range(start: float | None, end: float | None) -> None:
    if start is not None and end is not None and end <= start:
        raise ToolError(f"The end ({end:g} s) has to come after the start ({start:g} s).")


def _same_file(first: str, second: Path) -> bool:
    form: Callable[[str], str] = lambda path: os.path.normcase(os.path.abspath(path))
    return form(first) == form(str(second)) or form(first) == form(str(second.resolve()))
