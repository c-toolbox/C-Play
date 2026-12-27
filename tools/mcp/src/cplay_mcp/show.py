# SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

"""The tools that read and control a running C-Play.

C-Play numbers playlist items, sections, slides and layers from 1 on screen, but from 0 in its
HTTP API. The tools use the numbers on screen, and convert them here.
"""

import asyncio
import json
import time
import uuid
from typing import Annotated, Any, Literal

from mcp.server.mcpserver import Image
from mcp.server.mcpserver.exceptions import ToolError
from pydantic import Field

from .client import CPlay
from .common import (FILE_ENDS, MAPPINGS, SECTION_ENDS, STEREO_MODES, Arguments, Percent, Placement, Seconds, compact, pick,
                     tidy, tool, with_remarks)

VIDEO_TOPICS = ("position", "duration", "pause", "speed", "auto_play", "volume", "mute", "visibility", "grid_mode",
                "stereo_mode", "eof_mode", "movie")
DISPLAY_TOPICS = ("background_image", "background_mode", "background_color", "foreground_image", "view_mode")

# The end of the loading of a presentation takes this long after its slides are there (the
# delays in C-Play's presentation settings). Until then it would take a shown slide away again.
PRESENTATION_LOAD_SECONDS = 7

Slide = Annotated[int | str, Field(description='Slide number (1 = first) or name, or "master"')]
Layer = Annotated[int | str, Field(description="Layer number as get_slide lists it (1 = in front) or title")]
Item = Annotated[int | str, Field(description="Playlist item: number (1 = first) or title")]
Section = Annotated[int | str, Field(description='Section of the item: number (1 = first), title, or "none" for the whole file')]

SPINS = {"pitch_up": "/spin_pitch_up", "pitch_down": "/spin_pitch_down", "yaw_left": "/spin_yaw_left",
         "yaw_right": "/spin_yaw_right", "roll_clockwise": "/spin_roll_cw", "roll_counterclockwise": "/spin_roll_ccw"}


class Cue(Arguments):
    """One step of a cue list."""

    item: Item
    name: str = Field("", description="Label in the cue list")
    section: Section | None = None
    position: Seconds | None = Field(None, description="Seconds in the file. Left out: the start of the section or file")
    audio_track: Annotated[int, Field(ge=1)] | None = None
    play: Literal["auto", "play", "pause"] = Field("auto", description="auto = as C-Play's Auto Play setting")
    transition: Literal["cut", "fade"] = "cut"


class ShowTools:
    """Tools for a running C-Play."""

    def __init__(self, cplay: CPlay) -> None:
        self._cplay = cplay
        self._sound_faded_out = False

    # The state

    @tool(reads=True)
    async def get_status(self) -> dict[str, Any]:
        """What C-Play shows and plays now: main video, sound, background and presentation. Read it before changing anything."""
        values = await self._cplay.state(*VIDEO_TOPICS, *DISPLAY_TOPICS, "sync_image_volume_fade", "main_video_load", "presentation")
        load = values["main_video_load"] or {}
        return {
            **_playback(values),
            "picture_and_sound_fade_together": values["sync_image_volume_fade"],
            "display": _display(values),
            "presentation": _presentation(values["presentation"]),
            "nodes_not_ready": sorted({*load.get("waiting", []), *load.get("failed", [])}),
        }

    @tool(reads=True)
    async def get_playlist(self, item: Item | None = None) -> dict[str, Any]:
        """The playlist with the sections of its files. For one item also its audio tracks."""
        movie = (await self._cplay.state("movie"))["movie"]
        if item is None:
            playing = movie["playing"]
            return compact({"name": movie["name"], "playing_item": playing + 1 if playing >= 0 else "none",
                            "items": [_item(entry) for entry in movie["items"]]})
        index = _pick_item(item, movie)
        return {**_item(movie["items"][index]), "audio_tracks": await self._audio_tracks(index)}

    @tool(reads=True)
    async def get_presentation(
        self,
        notes: Annotated[bool, Field(description="Include the speaker notes")] = False,
        layers: Annotated[bool, Field(description="Include the titles of the layers")] = False,
    ) -> dict[str, Any]:
        """The open presentation: its slides, and which one is live, selected and next."""
        values = await self._cplay.state("presentation", "layerview")
        rows = {slide["index"]: slide["layers"] for slide in values["layerview"]["slides"]}

        def titles(index: int) -> list[str] | None:
            return [_layer_label(layer) for layer in rows.get(index, [])] if layers else None

        slides = [compact({"number": slide["index"] + 1, "name": slide["name"], "skipped": slide["skipped"] or None,
                           "has_picture": slide["thumbnail"] != 0, "notes": slide["notes"] if notes else None,
                           "layers": titles(slide["index"])})
                  for slide in values["presentation"]["slides"]]
        return compact({**_presentation(values["presentation"]), "master_layers": titles(-1), "slides": slides})

    @tool(reads=True)
    async def get_slide(self, slide: Slide) -> dict[str, Any]:
        """One slide with its notes and all its layers: type, file, mapping, visibility, volume and placement.

        The first layer is in front. Layers with "kept_from" belong to an earlier slide and stay visible on this one.
        """
        return await self._slide(slide)

    @tool(reads=True)
    async def get_slide_picture(self, slide: Slide) -> list[str | Image]:
        """The stored picture (thumbnail) of a slide. It can be older than the slide, or missing."""
        state = (await self._cplay.state("presentation"))["presentation"]
        index = _pick_slide(slide, state)
        reply = await self._cplay.get("/slide_thumbnail", index=index, allow=(404,))
        if reply.status_code == 404:
            raise ToolError(f"Slide {_slide_label(index, state)} has no picture yet. Show it and use capture_slide_picture.")
        return [f"Slide {_slide_label(index, state)}", _image(reply.content)]

    @tool(overwrites=True)
    async def capture_slide_picture(self) -> list[str | Image]:
        """Takes a picture of what C-Play's 3D view shows now, to look at the live slide.

        C-Play stores it as the picture (thumbnail) of that slide, in place of the old one.
        """
        state = (await self._cplay.state("presentation"))["presentation"]
        index = state["triggered"]
        if index < 0:
            raise ToolError("No slide is live, so there is nothing to store the picture in. Show a slide first.")
        still = await self._cplay.settle()
        before = state["slides"][index]["thumbnail"]
        if (await self._cplay.post("/slide_thumbnail_update", index=index, allow=(409,))).status_code == 409:
            raise ToolError("C-Play cannot take a picture now, as its 3D view is not running.")
        _, taken = await self._cplay.wait_for(("presentation",), lambda values: _picture_of(values, index) != before, 10)
        if not taken:
            raise ToolError("C-Play did not take the picture within 10 s. Is its window minimized?")
        picture = await self._cplay.get("/slide_thumbnail", index=index)
        note = "" if still else " (its layers were still changing)"
        return [f"Slide {_slide_label(index, state)}{note}", _image(picture.content)]

    @tool(reads=True)
    async def get_video_frame(
        self,
        position: Annotated[Seconds, Field(description="Seconds in the file")],
        item: Item | None = None,
        width: Annotated[int, Field(ge=80, le=1280)] = 640,
    ) -> list[str | Image]:
        """A still picture from a video at a position. Without item from the loaded file. The show is not touched."""
        movie = (await self._cplay.state("movie"))["movie"]
        index = -1 if item is None else _pick_item(item, movie)
        reply = await self._cplay.get("/movie_preview/thumbnail", index=index, position=position, width=width)
        if reply.status_code == 204:
            raise ToolError("C-Play has no picture for that position. It is not a video, or past its end.")
        name = _item_label(index, movie) if item is not None else (movie["loaded"] or {}).get("file", "")
        return [f"{name} at {tidy(position)} s", _image(reply.content)]

    # The main video

    @tool()
    async def set_playback(
        self,
        action: Annotated[Literal["play", "pause", "stop"] | None, Field(description="stop = pause at the start of the video")] = None,
        position: Annotated[Seconds | None, Field(description="Seconds in the file to go to")] = None,
        skip: Annotated[float | None, Field(description="Seconds to jump, negative for back")] = None,
        speed: Annotated[float | None, Field(ge=0.01, le=100, description="1 = normal")] = None,
        volume: Annotated[Percent | None, Field(description="Main volume, set at once. Use fade for a soft change")] = None,
        auto_play: Annotated[bool | None, Field(description="Whether videos start by themselves when they are loaded")] = None,
        fade_picture_and_sound_together: bool | None = None,
    ) -> dict[str, Any]:
        """Controls the main video that is loaded, and the main volume. Only what you give is changed."""
        if position is not None and skip is not None:
            raise ToolError("Give position or skip, not both.")
        if action == "stop" and (position is not None or skip is not None):
            raise ToolError("stop goes to the start of the video, so it cannot be combined with a position.")
        values = await self._cplay.state(*VIDEO_TOPICS)
        target = position
        if skip is not None:
            target = max(0.0, values["position"] + skip)
        if target is not None and not _video(values):
            raise ToolError("No video is loaded.")
        if target is not None and 0 < values["duration"] < target:
            raise ToolError(f"The video is only {tidy(values['duration'])} s long.")

        if volume is not None:
            await self._cplay.post("/volume", level=volume)
        if speed is not None:
            await self._cplay.post("/speed", factor=speed)
        if auto_play is not None:
            await self._cplay.post("/auto_play", on=auto_play)
        if fade_picture_and_sound_together is not None:
            await self._cplay.post("/sync_image_volume_fade", value=fade_picture_and_sound_together)
        paused = {"play": False, "pause": True, "stop": True}.get(action or "")
        if target is not None:
            await self._go_to(target, values, not values["pause"] if paused is None else not paused)
        if action:
            await self._cplay.post(f"/{action}")

        def done(now: dict[str, Any]) -> bool:
            goal = 0.0 if action == "stop" else target
            return ((volume is None or now["volume"] == volume) and (paused is None or now["pause"] == paused)
                    and (goal is None or -1 <= now["position"] - goal <= 5 * max(1.0, now["speed"])))

        values, confirmed = await self._cplay.wait_for(VIDEO_TOPICS, done, 8)
        return with_remarks(_playback(values), [] if confirmed else ["C-Play has not reported all of these changes yet."])

    async def _go_to(self, position: float, values: dict[str, Any], play: bool) -> None:
        # Within a section C-Play only plays that section, so leaving it means selecting another one,
        # as the movie view does.
        movie = values["movie"]
        sections = (movie["loaded"] or {}).get("sections", [])
        current = movie["section"]
        if 0 <= current < len(sections) and not sections[current]["start"] <= position < sections[current]["end"]:
            other = next((section["index"] for section in sections if section["start"] <= position < section["end"]), -1)
            await self._cplay.post("/movie_cue", section=other, position=position, play=play)
        else:
            await self._cplay.post("/position", set=position)

    @tool()
    async def load_video(
        self,
        item: Annotated[Item | None, Field(description="Playlist item: number (1 = first) or title. Left out: the file that is loaded")] = None,
        section: Section | None = None,
        position: Annotated[Seconds | None, Field(description="Seconds in the file. Left out: the start of the section or file")] = None,
        audio_track: Annotated[int | str | None, Field(description="Number (1 = first) or name from get_playlist")] = None,
        play: Annotated[bool | None, Field(description="Left out: as C-Play's Auto Play setting")] = None,
        transition: Annotated[Literal["cut", "fade", "crossfade"], Field(
            description="cut = at once; fade = fade out, load, fade in; crossfade = load hidden, then blend (C-Play 2.5)")] = "cut",
    ) -> dict[str, Any]:
        """Puts a playlist item, or another section of the loaded file, on the main screen. Returns when it is there."""
        values = await self._cplay.state(*VIDEO_TOPICS)
        movie = values["movie"]
        if item is None:
            index = movie["playing"]
            if not _video(values):
                raise ToolError("No video is loaded, so say which playlist item to load.")
            sections = (movie["loaded"] or {}).get("sections", [])
        else:
            index = _pick_item(item, movie)
            sections = movie["items"][index]["sections"]
        section_index = _pick_section(section, sections)
        audio_index = None
        if audio_track is not None:
            if index < 0:
                raise ToolError("Audio tracks can only be chosen for files in the playlist.")
            audio_index = pick(audio_track, await self._audio_tracks(index), "audio track")

        if transition == "crossfade":
            await self._crossfade(movie, index, section_index, position, audio_index, play)
            remarks: list[str] = []
        elif transition == "fade":
            remarks = await self._fade(False, True, values["volume"] > 0)
            try:
                remarks += await self._cue(movie, index, section_index, position, audio_index, False)
            except ToolError as error:
                raise ToolError(f"{error} The picture is faded out now.") from None
            await asyncio.sleep(0.5)
            if play or (play is None and values["auto_play"]):
                await self._cplay.post("/play")
            remarks += await self._fade(True, True, values["volume"] > 0)
        else:
            remarks = await self._cue(movie, index, section_index, position, audio_index, play)
            await asyncio.sleep(0.3)
        return with_remarks(_playback(await self._cplay.state(*VIDEO_TOPICS)), remarks)

    async def _cue(self, movie: dict[str, Any], index: int, section: int | None, position: float | None, audio: int | None,
                   play: bool | None) -> list[str]:
        """Loads and cues as the movie view does, and waits until master and nodes have the file. Returns remarks."""
        before = (await self._cplay.state("main_video_load"))["main_video_load"] or {}
        new_file = index != movie["playing"]
        await self._cplay.post("/movie_cue", index=index if new_file else None, section=section, position=position, audio=audio, play=play)
        if not new_file:
            return []
        _, loaded = await self._cplay.wait_for(("movie",), lambda now: now["movie"]["playing"] == index, 15)
        if not loaded:
            raise ToolError(f"C-Play did not load {_item_label(index, movie)}. Check that its file exists on the master.")

        def ready(now: dict[str, Any]) -> bool:
            load = now["main_video_load"] or {}
            return load.get("id") != before.get("id") and bool(load.get("ready"))

        values, _ = await self._cplay.wait_for(("main_video_load",), ready, 40)
        load = values["main_video_load"] or {}
        missing = sorted({*load.get("waiting", []), *load.get("failed", [])})
        return [f"These nodes do not have the video: {', '.join(map(str, missing))}."] if missing else []

    async def _crossfade(self, movie: dict[str, Any], index: int, section: int | None, position: float | None, audio: int | None,
                         play: bool | None) -> None:
        if index < 0:
            raise ToolError("Only playlist items can be crossfaded to.")
        # C-Play has one prepared video, shared with the movie view of the operator.
        if (movie.get("standby") or {}).get("state") in ("loading", "ready", "fading"):
            raise ToolError("Another video is prepared or fading in C-Play already. Use cut or fade, or wait until it was taken.")
        reply = await self._cplay.post("/movie_prepare", index=index, section=section, position=position, audio=audio, allow=(404, 409))
        if reply.status_code == 404:
            raise ToolError("Crossfades need C-Play 2.5. Use the transition fade instead.")
        if reply.status_code == 409:
            raise ToolError("C-Play cannot crossfade to this: the position is outside the section, or it is a multi video. Use fade instead.")
        prepared = reply.json()["id"]
        earlier = (movie.get("standby") or {}).get("id")  # The state can still hold this one for a moment.

        def ready(now: dict[str, Any]) -> bool:
            standby = now["movie"]["standby"]
            return standby["state"] in ("ready", "failed") if standby["id"] == prepared else standby["id"] != earlier

        try:
            values, _ = await self._cplay.wait_for(("movie",), ready, 40)
            standby = values["movie"]["standby"]
            if standby["id"] != prepared:
                raise ToolError("Someone else prepared another video in C-Play meanwhile. Nothing was changed.")
            if standby["state"] != "ready":
                raise ToolError(f"C-Play could not prepare {_item_label(index, movie)}. Nothing was changed.")
            await self._cplay.post("/movie_take", id=prepared, play=play)
        except BaseException:
            await asyncio.shield(self._cplay.post("/movie_discard", id=prepared, allow=(400, 409)))
            raise
        await self._cplay.wait_for(
            ("movie",), lambda now: now["movie"]["playing"] == index and now["movie"]["standby"]["state"] not in ("ready", "fading"), 40)

    async def _audio_tracks(self, index: int) -> list[str]:
        reply = await self._cplay.get("/movie_media", index=index, timeout=20, allow=(422,))
        if reply.status_code == 422:
            raise ToolError("C-Play could not open the file of this item.")
        return [track["text"].strip() for track in reply.json()["tracks"]]

    # Picture and sound

    @tool(repeatable=True)
    async def fade(
        self,
        direction: Annotated[Literal["in", "out"], Field(description="out = to black or silence, in = back again")],
        what: Annotated[Literal["picture", "sound", "both"], Field(description="picture = main video and master back layers")] = "both",
    ) -> dict[str, Any]:
        """Fades the main video and the main volume in or out, over C-Play's fade duration. Returns when it is done.

        The sound comes back to the level it had before it was faded out, or to 100 % if it was not.
        """
        remarks = []
        if direction == "in" and what == "both" and not self._sound_faded_out and (await self._cplay.state("volume"))["volume"] == 0:
            what = "picture"
            remarks = ["The sound stays off, as it was not faded out with this tool and could go up to 100 %. Set its level with set_playback, "
                       "or use fade with what = sound to bring back the level that C-Play remembers."]
        remarks += await self._fade(direction == "in", what != "sound", what != "picture")
        return with_remarks(_playback(await self._cplay.state(*VIDEO_TOPICS)), remarks)

    async def _fade(self, up: bool, picture: bool, sound: bool) -> list[str]:
        """Fades and waits until it is done. Returns remarks."""
        values = await self._cplay.state("volume", "visibility", "sync_image_volume_fade")
        remarks = []
        if values["sync_image_volume_fade"] and picture != sound:
            remarks.append("C-Play is set to fade picture and sound together, so both can have changed.")
        volume = values["volume"]
        if sound and up and volume > 0:
            # C-Play fades up to 100 % when the sound was not faded out before.
            sound = False
            if volume < 100:
                remarks.append(f"The volume stays at {volume} %, as the sound was not faded out.")
        sound = sound and (up or volume > 0)
        picture = picture and values["visibility"] != (100 if up else 0)
        if not picture and not sound:
            return remarks

        seconds = float((await self._cplay.get("/fade_duration")).text)
        start = time.monotonic()
        if picture:
            await self._cplay.post("/fade_image_up" if up else "/fade_image_down")
        if sound:
            await self._cplay.post("/fade_volume_up" if up else "/fade_volume_down")

        def done(now: dict[str, Any]) -> bool:
            return (not picture or now["visibility"] == (100 if up else 0)) and (not sound or up or now["volume"] == 0)

        _, finished = await self._cplay.wait_for(("volume", "visibility"), done, seconds + 5)
        if sound and up:  # Only C-Play knows the level it goes to.
            await asyncio.sleep(max(0.0, start + seconds + 0.5 - time.monotonic()))
        if sound:
            self._sound_faded_out = not up
        if not finished:
            remarks.append("The fade did not finish. Someone else may have stopped it.")
        return remarks

    @tool(repeatable=True)
    async def set_display(
        self,
        background: Annotated[Literal["off", "on", "image", "color"] | None, Field(
            description="What is behind the video: on = as it was, image = the picture set in C-Play, color = one color")] = None,
        background_color: Annotated[str | None, Field(description="#RRGGBB or a color name. Does not turn the background on")] = None,
        foreground: Annotated[bool | None, Field(description="Show the foreground picture that is set in C-Play")] = None,
        force_2d: Annotated[bool | None, Field(description="Show stereoscopic content in 2D")] = None,
    ) -> dict[str, Any]:
        """Changes the background, the foreground picture and the 2D mode. Only what you give is changed."""
        if background_color is not None:
            await self._cplay.post("/background_color", color=background_color)
        if background in ("off", "on"):
            await self._cplay.post("/background_image", on=background == "on")
        elif background:
            await self._cplay.post("/background_mode", mode=background)
        if foreground is not None:
            await self._cplay.post("/foreground_image", on=foreground)
        if force_2d is not None:
            await self._cplay.post("/view_mode", mode=force_2d)
        await asyncio.sleep(0.4)  # The state is sampled every 100 ms.
        display = _display(await self._cplay.state(*DISPLAY_TOPICS))
        no_image = background == "image" and display["background"] != "image"
        return with_remarks(display, ["C-Play has no background picture set."] if no_image else [])

    @tool()
    async def spin(
        self,
        direction: Literal["pitch_up", "pitch_down", "yaw_left", "yaw_right", "roll_clockwise", "roll_counterclockwise", "stop"],
        seconds: Annotated[float | None, Field(gt=0, le=60, description="How long. Left out: until you call it with stop")] = None,
    ) -> str:
        """Slowly turns the main video, when it is a dome or sphere video. Dome videos can only yaw."""
        if direction == "stop":
            for route in SPINS.values():
                await self._cplay.post(route, on=False)
            return "All spins are stopped."
        mapping = (await self._cplay.state("grid_mode"))["grid_mode"]
        if mapping < (MAPPINGS.index("dome") if direction.startswith("yaw") else MAPPINGS.index("sphere")):
            raise ToolError(f"The main video is mapped as {MAPPINGS[mapping]}, which cannot spin like that. "
                            "Yaw needs a dome or sphere video, pitch and roll a sphere video.")
        await self._cplay.post(SPINS[direction], on=True)
        if seconds is None:
            return f"Spinning ({direction}) until spin is called with stop."
        try:
            await asyncio.sleep(seconds)
        finally:  # Also when the call is cancelled, or it would spin for ever.
            await asyncio.shield(self._cplay.post(SPINS[direction], on=False))
        return f"Turned ({direction}) for {seconds:g} s."

    @tool(repeatable=True)
    async def reset_orientation(self) -> str:
        """Stops all spins and turns the main video back to its normal orientation."""
        await self._cplay.post("/orientation_reset")
        return "The orientation is reset."

    @tool()
    async def run_surface_transition(self) -> str:
        """Moves the picture between the normal and the alternative scenario of the venue (Grid & Mapping settings in C-Play)."""
        await self._cplay.post("/surface_transition")
        return "The transition has started. C-Play ignores the command while one is running."

    # The presentation

    @tool(repeatable=True)
    async def show_slide(
        self,
        slide: Annotated[int | str, Field(description="Slide number (1 = first) or name")],
        prepare_only: Annotated[bool, Field(description="Only select and preload it. Next slide then goes to it")] = False,
    ) -> dict[str, Any]:
        """Shows a slide of the presentation, with C-Play's fade from the slide that is live."""
        values = await self._cplay.state("presentation", "layerview", "layers")
        state = values["presentation"]
        index = _pick_slide(slide, state)
        if prepare_only:
            await self._cplay.post("/select_from_slides", index=index)
            values, _ = await self._cplay.wait_for(("presentation",), lambda now: now["presentation"]["selected"] == index, 3)
            return _live_slide(values["presentation"])
        # Triggering the live slide again would fade it out.
        if state["triggered"] == index and _is_visible(values["layerview"], index) is not False:
            return with_remarks(_live_slide(state), ["The slide was live already."])
        if any(layer["slideIndex"] == index and layer["visibility"] > 0 for layer in values["layers"]):
            await self._cplay.settle()  # So would a slide that is still fading out.
        await self._cplay.post("/load_from_slides", index=index)
        values, shown = await self._cplay.wait_for(("presentation",), lambda now: now["presentation"]["triggered"] == index, 5)
        if not shown:
            raise ToolError(f"C-Play did not show slide {_slide_label(index, state)}.")
        return _live_slide(values["presentation"])

    @tool()
    async def step_slides(
        self,
        step: Annotated[Literal["next", "previous", "hide", "start"], Field(
            description="hide = fade the live slide out; start = go back to before the first slide")],
    ) -> dict[str, Any]:
        """Steps through the presentation like a clicker.

        next plays the next on-click animation of the live slide if there is one, and otherwise shows the next slide
        that is not skipped, or the selected slide when another one was selected.
        """
        values = await self._cplay.state("presentation", "layerview")
        before = values["presentation"]
        if step == "hide":
            if before["triggered"] >= 0 and _is_visible(values["layerview"], before["triggered"]) is False:
                await self._cplay.settle()  # The slide may only be starting to fade in.
                values = await self._cplay.state("presentation", "layerview")
                before = values["presentation"]
            if before["triggered"] < 0 or _is_visible(values["layerview"], before["triggered"]) is False:
                return with_remarks(_live_slide(before), ["No slide is visible."])
            await self._cplay.post("/load_from_slides", index=before["triggered"])
            return with_remarks(_live_slide(before), ["This slide fades out now. show_slide brings it back."])
        await self._cplay.post({"next": "/slide_next", "previous": "/slide_previous", "start": "/slides_reset_to_start"}[step])
        values, changed = await self._cplay.wait_for(("presentation",), lambda now: _show_position(now["presentation"]) != _show_position(before), 2)
        after = values["presentation"]
        remarks = []
        if not changed:
            remarks = ["Nothing changed: there is no further slide, or a fade was brought to its end."]
        elif after["triggered"] == before["triggered"] >= 0 and step != "start":
            remarks = ["An animation step of the slide was played."]
        return with_remarks(_live_slide(after), remarks)

    @tool(overwrites=True, repeatable=True)
    async def update_slide(
        self,
        slide: Slide,
        notes: Annotated[str | None, Field(description="New speaker notes, in place of the old ones")] = None,
        skipped: Annotated[bool | None, Field(description="Whether next and previous pass over the slide")] = None,
        volume: Annotated[Percent | None, Field(description="Volume of all layers of the slide")] = None,
        fade_volume: Literal["in", "out"] | None = None,
    ) -> dict[str, Any]:
        """Changes the notes, skipping and volume of a slide in the open presentation. save_presentation stores it."""
        state = (await self._cplay.state("presentation"))["presentation"]
        index = _pick_slide(slide, state, master=True)
        if index < 0 and (notes is not None or skipped is not None):
            raise ToolError("The master slide has no notes and cannot be skipped.")
        if notes is not None:
            await self._cplay.post("/slide_notes", index=index, body=notes)
        if skipped is not None:
            await self._cplay.post("/slide_skipped", slide_idx=index, on=skipped)
        if volume is not None:
            await self._cplay.post("/slide_volume", slide_idx=index, level=volume)
        if fade_volume:
            await self._cplay.post("/slide_volume_fade_up" if fade_volume == "in" else "/slide_volume_fade_down", slide_idx=index)
        await asyncio.sleep(0.4)
        return await self._slide(index + 1 if index >= 0 else "master", layers=False)

    @tool(overwrites=True, repeatable=True)
    async def update_layer(
        self,
        slide: Slide,
        layer: Layer,
        fade: Literal["in", "out"] | None = None,
        visibility: Annotated[Percent | None, Field(description="Set at once. Use fade for a soft change")] = None,
        volume: Percent | None = None,
        placement: Annotated[Placement | None, Field(description="Only for layers with the mapping plane")] = None,
        duplicate: Annotated[int | None, Field(ge=1, description="For layers shown several times: which one")] = None,
    ) -> dict[str, Any]:
        """Fades, places or sets the volume of one layer in the open presentation. save_presentation stores placement and volume."""
        values = await self._cplay.state("layerview", "layers")
        index = _pick_slide(slide, values["layerview"], master=True, offset=1)
        rows = next(entry["layers"] for entry in values["layerview"]["slides"] if entry["index"] == index)
        row = _pick_layer(layer, rows, values["layers"])
        # A layer that is shown several times has one entry for each of its duplicates.
        copies = [entry for entry in rows if entry["row"] == row]
        found = next((entry for entry in copies if entry["sub"] == duplicate), None) if duplicate else copies[0]
        if found is None:
            raise ToolError(f"The layer has no duplicate {duplicate}.")
        if placement and found["sub"] and not duplicate:
            raise ToolError("This layer is shown several times. Say with duplicate which one to place.")
        target = {"slide": index, "row": row, "sub": duplicate}

        changes: dict[str, Any] = {"volume": volume}
        if placement:
            if found["gridMode"] != MAPPINGS.index("plane"):
                raise ToolError(f"Only flat layers have a placement. This one is mapped as {MAPPINGS[found['gridMode']]}.")
            changes |= _plane_changes(placement, found["plane"])
        if any(value is not None for value in changes.values()):
            await self._cplay.post("/layerview_layer", **target, **changes)
        if visibility is not None:
            if duplicate:
                raise ToolError("visibility is for the whole layer. Use fade for one duplicate.")
            own = _own_layer(found, values["layers"])
            await self._cplay.post("/layer_visibility", slide_idx=own["slideIndex"], layer_idx=own["index"], value=visibility)
        if fade:
            await self._cplay.post("/layerview_fade", **target, on=fade == "in")
        await asyncio.sleep(0.4)
        now = await self._slide(index + 1 if index >= 0 else "master")
        return next(entry for entry in now["layers"] if entry["number"] == row + 1 and entry.get("duplicate") == (found["sub"] or None))

    @tool(overwrites=True, repeatable=True)
    async def save_presentation(self) -> str:
        """Saves the open presentation to its file, with all changes made in C-Play and with these tools.

        Layers that are visible are stored like that, so use step_slides start first, if no show is running.
        """
        if (await self._cplay.post("/presentation_save", timeout=60, allow=(409,))).status_code == 409:
            raise ToolError("The presentation has no file yet. Save it once in C-Play itself.")
        values, saved = await self._cplay.wait_for(("presentation",), lambda now: not now["presentation"]["needsSave"], 15)
        if not saved:
            raise ToolError("C-Play still reports unsaved changes. Check in C-Play whether the file can be written.")
        state = values["presentation"]
        live = f" Slide {_slide_label(state['triggered'], state)} is live, so it will be visible when the file is opened." if state["triggered"] >= 0 else ""
        return f'The presentation "{state["name"]}" is saved.{live}'

    # Files C-Play knows

    @tool(reads=True)
    async def list_recent_files(self) -> dict[str, Any]:
        """The presentations, playlists and media files that were opened last in C-Play, newest first."""
        await self._cplay.state("presentation", "movie")  # Says so when C-Play is still starting: the answers below are empty then.
        presentations = (await self._cplay.get("/presentation_recent")).json()["files"]
        movie = (await self._cplay.get("/movie_recent")).json()
        return {"presentations": [file["path"] for file in presentations], "playlists": [file["path"] for file in movie["playlists"]],
                "media": [file["path"] for file in movie["media"]]}

    @tool(overwrites=True)
    async def open_recent_file(
        self,
        path: Annotated[str, Field(description="A path from list_recent_files")],
        discard_unsaved_changes: Annotated[bool, Field(description="Lose the changes in the open presentation")] = False,
    ) -> dict[str, Any]:
        """Opens a presentation, playlist or media file from C-Play's recent files, also to load it again after its file changed.

        C-Play opens no other files from outside. A new file has to be opened once in C-Play itself.
        """
        recent = await self.list_recent_files()
        wanted = _path_key(path)
        kind, known = next(((kind, file) for kind, files in recent.items() for file in files if _path_key(file) == wanted), (None, ""))
        if kind is None:
            raise ToolError("C-Play only opens its recent files from outside. Open this file once in C-Play itself "
                            "(File menu, or drag it into the window); after that this tool can open it.")
        if kind == "presentations":
            return await self._open_presentation(known, discard_unsaved_changes)

        before = await self._cplay.state("main_video_load", "movie")
        await self._cplay.post("/movie_open_recent", path=known)
        if kind == "playlists":
            name = _base_name(known)
            await asyncio.sleep(0.5)  # The state can still hold the old playlist, also under the same name.
            values, opened = await self._cplay.wait_for(("movie",), lambda now: now["movie"]["name"] == name and now["movie"]["items"] != [], 15)
            if not opened:
                raise ToolError("C-Play did not open the playlist. Its message is in C-Play's window.")
            return await self.get_playlist()
        load = (before["main_video_load"] or {}).get("id")
        await self._cplay.wait_for(("main_video_load",), lambda now: (now["main_video_load"] or {}).get("id") != load, 15)
        return _playback(await self._cplay.state(*VIDEO_TOPICS))

    async def _open_presentation(self, path: str, discard: bool) -> dict[str, Any]:
        before = (await self._cplay.state("presentation"))["presentation"]
        if before["needsSave"] and not discard:
            raise ToolError(f'The open presentation "{before["name"]}" has unsaved changes. C-Play also counts slides that were shown. If there '
                            "can be others, ask the user whether to save them (save_presentation) or lose them (discard_unsaved_changes).")
        name = _base_name(path)
        await self._cplay.post("/presentation_open_recent", path=path)
        # C-Play first clears the old slides, also when it loads the same file again.
        if before["slides"]:
            await self._cplay.wait_for(("presentation",), lambda now: not now["presentation"]["slides"], 10)
        values, opened = await self._cplay.wait_for(
            ("presentation",), lambda now: now["presentation"]["name"] == name and now["presentation"]["slides"] != [], 30)
        if not opened:
            raise ToolError("C-Play shows no slides from this file. It is empty, or C-Play's window says what is wrong with it.")
        await asyncio.sleep(PRESENTATION_LOAD_SECONDS)
        return await self.get_presentation()

    # Cue lists

    @tool(reads=True)
    async def get_cue_lists(self, name: Annotated[str | None, Field(description="Read the cues of this list")] = None) -> dict[str, Any]:
        """The cue lists (*.cplaycue) of the movie view, or the cues in one of them. Run a cue with load_video."""
        movie = (await self._cplay.state("movie"))["movie"]
        if name is None:
            lists = (await self._cplay.get("/movie_cuelists")).json()
            return {"folder": lists["folder"], "cue_lists": [file["name"] for file in lists["files"]]}
        reply = await self._cplay.get("/movie_cuelist", name=name, allow=(404,))
        if reply.status_code == 404:
            raise ToolError(f'There is no cue list "{name}". Call get_cue_lists without a name to see them.')
        content = reply.json()
        return compact({"name": name, "playlist": content.get("playlist"),
                        "cues": [_cue(number, cue, movie) for number, cue in enumerate(content["cues"], 1)]})

    @tool(overwrites=True, repeatable=True)
    async def save_cue_list(
        self,
        name: Annotated[str, Field(min_length=1, max_length=120, description="File name without .cplaycue")],
        cues: Annotated[list[Cue], Field(min_length=1)],
        overwrite: Annotated[bool, Field(description="Replace a cue list with this name")] = False,
    ) -> str:
        """Stores a cue list for the open playlist. The operator can run it in the movie view."""
        movie = (await self._cplay.state("movie"))["movie"]
        existing = {file["name"].casefold() for file in (await self._cplay.get("/movie_cuelists")).json()["files"]}
        if name.casefold() in existing and not overwrite:
            raise ToolError(f'There is a cue list "{name}" already. Set overwrite to replace it, or choose another name.')
        entries = []
        for cue in cues:
            index = _pick_item(cue.item, movie)
            entry = movie["items"][index]
            audio = None
            if cue.audio_track:
                tracks = await self._audio_tracks(index)
                audio = pick(cue.audio_track, tracks, "audio track")
            entries.append({"id": uuid.uuid4().hex, "name": cue.name, "file": entry["file"], "item": index,
                            "section": _pick_section(cue.section, entry["sections"]), "position": cue.position, "audio": audio,
                            "audioName": "" if audio is None else tracks[audio], "then": cue.play, "go": cue.transition})
        content = {"type": "cplaycue", "version": 1, "playlist": movie["name"], "cues": entries}
        await self._cplay.post("/movie_cuelist", name=name, body=json.dumps(content, ensure_ascii=False))
        return f'The cue list "{name}" with {len(entries)} cues is stored.'

    # Shared by the tools

    async def _slide(self, slide: int | str, layers: bool = True) -> dict[str, Any]:
        values = await self._cplay.state("presentation", "layerview", "layers")
        state = values["presentation"]
        index = _pick_slide(slide, state, master=True)
        entry = next(entry for entry in values["layerview"]["slides"] if entry["index"] == index)
        details = state["slides"][index] if index >= 0 else {}
        return compact({
            "number": index + 1 if index >= 0 else "master",
            "name": entry["name"],
            "live": index == state["triggered"] if index >= 0 else None,
            "skipped": entry["skipped"] or None,
            "volume": int((await self._cplay.get("/slide_volume", slide_idx=index)).text),
            "notes": details.get("notes"),
            "layers": [_layer(layer, _own_layer(layer, values["layers"]).get("path")) for layer in entry["layers"]] if layers else None,
        })


# The answers of the tools

def _name(names: tuple[str, ...], number: int) -> str | int:
    return names[number] if 0 <= number < len(names) else number


def _video(values: dict[str, Any]) -> dict[str, Any] | None:
    """The main video, None when no file is loaded."""
    movie = values["movie"]
    playing = movie["playing"]
    loaded = movie["loaded"] or {}
    item = movie["items"][playing] if 0 <= playing < len(movie["items"]) else {}
    file = loaded.get("file") or item.get("file")
    if not file:
        if values["duration"] <= 0:
            return None
        file = "unknown: it was loaded before this playlist was opened"
    sections = loaded.get("sections") or []
    section = movie["section"]
    return compact({
        "title": item.get("title") or loaded.get("title"),
        "file": file,
        "playlist_item": playing + 1 if item else "not in the playlist",
        "playing": not values["pause"],
        "position": round(values["position"], 2),
        "duration": round(values["duration"], 2),
        "section": f"{section + 1}. {sections[section]['title']}" if 0 <= section < len(sections) else None,
        "speed": tidy(values["speed"]),
        "at_end": _name(FILE_ENDS, values["eof_mode"]),
        "mapping": _name(MAPPINGS, values["grid_mode"]),
        "stereo": _name(STEREO_MODES, values["stereo_mode"]),
    })


def _playback(values: dict[str, Any]) -> dict[str, Any]:
    return {"video": _video(values) or "none", "picture_visibility": values["visibility"], "volume": values["volume"],
            "muted": bool(values["mute"]), "auto_play": bool(values["auto_play"])}


def _display(values: dict[str, Any]) -> dict[str, Any]:
    background = ("color" if values["background_mode"] else "image") if values["background_image"] else "off"
    return {"background": background, "background_color": values["background_color"], "foreground": bool(values["foreground_image"]),
            "force_2d": bool(values["view_mode"])}


def _item(item: dict[str, Any]) -> dict[str, Any]:
    return compact({
        "number": item["index"] + 1, "title": item["title"], "file": item["file"],
        "duration": tidy(item["duration"]) or None,  # C-Play has 0 for files that were not loaded yet.
        "starts_at": item.get("listStart"), "ends_at": item.get("listEnd"), "at_end": _name(FILE_ENDS, item["endMode"]),
        "sections": [{"number": section["index"] + 1, "title": section["title"], "start": tidy(section["start"]),
                      "end": tidy(section["end"]), "at_end": _name(SECTION_ENDS, section["endMode"])} for section in item["sections"]],
    })


def _item_label(index: int, movie: dict[str, Any]) -> str:
    return f"{index + 1}. {movie['items'][index]['title']}"


def _pick_item(item: int | str, movie: dict[str, Any]) -> int:
    return pick(item, [entry["title"] for entry in movie["items"]], "playlist item")


def _pick_section(section: int | str | None, sections: list[dict[str, Any]]) -> int | None:
    if section is None:
        return None
    if isinstance(section, str) and section.strip().casefold() == "none":
        return -1
    return pick(section, [entry["title"] for entry in sections], "section")


def _cue(number: int, cue: dict[str, Any], movie: dict[str, Any]) -> dict[str, Any]:
    items = movie["items"]
    index = cue["item"]
    # As the movie view: the item it was made with if that still has the file, else the first item with it.
    if not (0 <= index < len(items) and items[index]["file"] == cue["file"]):
        index = next((item["index"] for item in items if item["file"] == cue["file"]), -1)
    section = cue.get("section")
    audio = cue.get("audio")
    return compact({
        "number": number, "name": cue.get("name"), "file": cue["file"],
        "item": index + 1 if index >= 0 else "not in the open playlist",
        "section": "none" if section == -1 else section + 1 if section is not None else None,
        "position": cue.get("position"), "audio_track": audio + 1 if audio is not None else None,
        "play": cue.get("then", "auto"), "transition": cue.get("go", "cut"),
    })


def _slide_label(index: int, state: dict[str, Any]) -> str:
    return f"{index + 1}. {state['slides'][index]['name']}" if 0 <= index < len(state["slides"]) else "none"


def _pick_slide(slide: int | str, state: dict[str, Any], master: bool = False, offset: int = 0) -> int:
    """The index of a slide, -1 for the master slide. offset: how many entries come before the first slide."""
    if isinstance(slide, str) and slide.strip().casefold() == "master":
        if not master:
            raise ToolError("The master slide is always shown. Say which other slide you mean.")
        return -1
    return pick(slide, [entry["name"] for entry in state["slides"][offset:]], "slide")


def _presentation(state: dict[str, Any]) -> dict[str, Any]:
    if not state["slides"]:
        return {"name": state["name"], "slide_count": 0}
    return {
        "name": state["name"], "slide_count": len(state["slides"]), "live_slide": _slide_label(state["triggered"], state),
        "selected_slide": _slide_label(state["selected"], state), "next_slide": _slide_label(state["next"], state),
        "animation_steps_left": state.get("pendingSteps", 0), "unsaved_changes": state["needsSave"],
    }


def _live_slide(state: dict[str, Any]) -> dict[str, Any]:
    live = state["triggered"]
    notes = state["slides"][live]["notes"] if 0 <= live < len(state["slides"]) else None
    return compact({**_presentation(state), "live_slide_notes": notes})


def _show_position(state: dict[str, Any]) -> tuple[Any, ...]:
    return state["triggered"], state["selected"], state["pendingStep"], state.get("pendingSteps")


def _picture_of(values: dict[str, Any], index: int) -> int:
    slides = values["presentation"]["slides"]
    return slides[index]["thumbnail"] if index < len(slides) else 0


def _is_visible(layerview: dict[str, Any], index: int) -> bool | None:
    """Whether a slide shows any of its layers. None when it has no layers that can be seen."""
    layers = next(slide["layers"] for slide in layerview["slides"] if slide["index"] == index)
    pictures = [layer for layer in layers if layer["type"] not in ("Audio", "Control", "REST", "TCP", "NodeStream")]
    return any(layer["visibility"] > 0 for layer in pictures) if pictures else None


def _layer_label(layer: dict[str, Any]) -> str:
    kept = f", kept from {layer['source']}" if layer["source"] else ""
    return f"{layer['row'] + 1}. {layer['title']} ({layer['type']}{kept})"


def _layer(layer: dict[str, Any], path: str | None) -> dict[str, Any]:
    plane = layer["plane"]
    placement = None
    if layer["gridMode"] == MAPPINGS.index("plane"):
        placement = {key: tidy(plane[key]) for key in ("azimuth", "elevation", "roll", "distance", "horizontal", "vertical")}
        sizes = {1: ("height",), 2: ("width",)}.get(plane["aspectRatio"]) if _has_no_size(plane) else None
        placement |= {size: tidy(plane[f"actual{size.capitalize()}"]) for size in sizes or ("width", "height")}
        if plane.get("circular"):
            placement |= {"centre_degrees": tidy(plane["centreDegrees"]), "width_degrees": tidy(plane["widthDegrees"])}
    maximum = layer["visibilityMaximum"]
    return compact({
        "number": layer["row"] + 1, "duplicate": layer["sub"] or None, "title": layer["title"], "type": layer["type"], "path": path,
        "mapping": _name(MAPPINGS, layer["gridMode"]), "kept_from": layer["source"], "locked": layer["locked"] or None,
        "visibility": layer["visibility"], "visibility_maximum": maximum if 0 <= maximum < 100 else None,
        "volume": layer["volume"] if layer["hasAudio"] else None, "placement": placement,
    })


def _own_layer(row: dict[str, Any], layers: list[dict[str, Any]]) -> dict[str, Any]:
    """The entry in the topic layers, which knows the path of a row and the slide it belongs to."""
    return next((layer for layer in layers if layer["id"] == row["id"].split(".")[0]), {})


def _pick_layer(layer: int | str, rows: list[dict[str, Any]], layers: list[dict[str, Any]]) -> int:
    titles = {row["row"]: _own_layer(row, layers).get("title", row["title"]) for row in rows}
    return pick(layer, [titles[row] for row in sorted(titles)], "layer")


def _has_no_size(plane: dict[str, Any]) -> bool:
    """Whether C-Play does not know the proportions of the picture yet, as it was not loaded. It then reports the settings as they are."""
    return plane["aspectRatio"] in (1, 2) and (plane["actualWidth"], plane["actualHeight"]) == (plane["width"], plane["height"])


def _plane_changes(placement: Placement, plane: dict[str, Any]) -> dict[str, Any]:
    changes = placement.model_dump(exclude_none=True)
    if "centre_degrees" in changes:
        changes["centreDegrees"] = changes.pop("centre_degrees")
    if "width_degrees" in changes:
        changes["widthDegrees"] = changes.pop("width_degrees")
    # C-Play keeps the aspect ratio by using only one of the two: 1 = the height, 2 = the width.
    used, other = {1: ("height", "width"), 2: ("width", "height")}.get(plane["aspectRatio"], (None, None))
    if used and other in changes and used not in changes and _has_no_size(plane):
        raise ToolError(f"The proportions of this layer are not known before it was loaded. Give its {used} instead, or load it with "
                        "show_slide (prepare_only) first.")
    if used and other in changes:
        size = {"width": plane["actualWidth"], "height": plane["actualHeight"]}
        if used not in changes and size[other] > 0:
            changes[used] = changes[other] * size[used] / size[other]
        del changes[other]
    return changes


def _image(data: bytes) -> Image:
    return Image(data=data, format="png" if data.startswith(b"\x89PNG") else "jpeg")


def _path_key(path: str) -> str:
    return path.strip().strip('"').replace("\\", "/").casefold()


def _base_name(path: str) -> str:
    """The name C-Play shows for a file: up to the first dot."""
    return path.replace("\\", "/").rsplit("/", 1)[-1].split(".", 1)[0]
