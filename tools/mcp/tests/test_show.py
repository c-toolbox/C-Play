# SPDX-License-Identifier: GPL-3.0-or-later

"""The show tools against a small stand-in for C-Play's HTTP API."""

import json
from pathlib import Path

import httpx2
import pytest
from mcp import Client

from cplay_mcp import files, show
from cplay_mcp.client import CPlay
from cplay_mcp.server import create_server

REPOSITORY = Path(__file__).parents[3]


def layer(row, title, kind="Image", grid=1, **values):
    plane = {"azimuth": 0, "elevation": 39, "roll": 0, "distance": 740, "horizontal": 0, "vertical": 0, "width": 1480, "height": 740, "aspectRatio": 1,
             "actualWidth": 1315.5, "actualHeight": 740, "circular": False, "centreDegrees": 0, "widthDegrees": 90}
    return {"row": row, "sub": 0, "id": f"{title}-id", "title": title, "type": kind, "gridMode": grid, "source": "", "locked": False, "visibility": 100,
            "visibilityMaximum": -1, "hasAudio": False, "volume": 100, "plane": plane} | values


class FakeCPlay:
    def __init__(self):
        slide = lambda index, name: {"index": index, "name": name, "notes": f"Say {name}", "skipped": False, "thumbnail": 0}
        section = {"index": 0, "title": "Part", "start": 10, "end": 20, "endMode": 0}
        items = [{"index": 0, "title": "Stars", "file": "stars.mp4", "duration": 60, "endMode": 0, "sections": [section]},
                 {"index": 1, "title": "Moon", "file": "moon.mp4", "duration": 30, "endMode": 2, "sections": []}]
        self.calls = []
        self.later = []
        self.values = {
            "position": 5.0, "duration": 60.0, "pause": True, "speed": 1.0, "auto_play": False, "volume": 40, "mute": False,
            "visibility": 100, "grid_mode": 1, "stereo_mode": 0, "eof_mode": 0, "sync_image_volume_fade": False,
            "background_image": 0, "background_mode": 0, "background_color": "#000000", "foreground_image": 0, "view_mode": 0,
            "main_video_load": {"id": 1, "ready": True, "waiting": [], "failed": []},
            "movie": {"name": "list", "playing": 0, "section": -1, "loaded": {"title": "Stars", "file": "stars.mp4", "sections": [section]},
                      "items": items},
            "presentation": {"name": "deck", "canSave": True, "needsSave": False, "selected": -1, "triggered": -1, "next": 0,
                             "pendingStep": False, "pendingSteps": 0, "slides": [slide(0, "Intro"), slide(1, "Map")]},
            "layerview": {"slides": [{"index": index, "name": name, "skipped": False, "layers": layers} for index, name, layers in (
                (-1, "Master", []), (0, "Intro", [layer(0, "photo"), layer(1, "sky", grid=2)]), (1, "Map", [layer(0, "sky", grid=2, source="1. Intro")]))]},
            "layers": [{"id": f"{title}-id", "title": title, "slideIndex": 0, "index": index, "visibility": 100, "path": f"{title}.png"}
                       for index, title in enumerate(("photo", "sky"))],
        }

    def __call__(self, request):
        route, query = request.url.path, dict(request.url.params)
        if route == "/events":
            if any(topic not in self.values for topic in query["topics"].split(",")):
                return httpx2.Response(400)
            values = {topic: self.values[topic] for topic in query["topics"].split(",")}
            if self.later and "since" in query:
                self.values["movie"]["standby"] = self.later.pop(0)
            return httpx2.Response(200, json={"sequence": "1", "values": values, "events": [], "reset": "since" in query})
        self.calls.append((route, query))
        answers = {
            "/slide_volume": "100", "/fade_duration": "0.01", "/presentation_recent": {"files": [{"path": "D:/show/deck.cplaypres", "name": "deck"}]},
            "/movie_recent": {"playlists": [{"path": "D:/show/list.cplaylist"}], "media": []}, "/movie_media": {"tracks": [{"text": "aac "}, {"text": "swe"}]},
            "/movie_cuelists": {"folder": "D:/show", "files": [{"name": "Evening"}]}, "/movie_prepare": {"id": 7}}
        if route in answers and (route != "/slide_volume" or request.method == "GET"):
            answer = answers[route]
            if route == "/movie_prepare":
                if "standby" not in self.values["movie"]:
                    return httpx2.Response(404)
                # The state follows later, so the first look at it still finds the video that was prepared before.
                self.later = [{"id": 7, "state": "loading"}, {"id": 7, "state": "ready"}]
            return httpx2.Response(200, text=answer) if isinstance(answer, str) else httpx2.Response(200, json=answer)
        if route.startswith("/fade_"):
            topic = "volume" if "volume" in route else "visibility"
            self.values[topic] = 100 if route.endswith("_up") else 0
        elif route == "/movie_take":
            self.values["movie"] |= {"playing": 0, "standby": {"id": 7, "state": "idle"}}
        if route == "/volume":
            self.values["volume"] = int(query["level"])
        elif route in ("/play", "/pause"):
            self.values["pause"] = route == "/pause"
        elif route == "/load_from_slides":
            self.values["presentation"]["triggered"] = int(query["index"])
        elif route == "/movie_cue" and "index" in query:
            self.values["movie"]["playing"] = int(query["index"])
            self.values["main_video_load"]["id"] += 1
        return httpx2.Response(200, text="OK")


@pytest.fixture
def cplay():
    return FakeCPlay()


async def call(cplay, tool, **arguments):
    server = create_server(CPlay(transport=httpx2.MockTransport(cplay)))
    async with Client(server) as client:
        return await client.call_tool(tool, arguments)


@pytest.mark.anyio
async def test_status(cplay):
    result = await call(cplay, "get_status")
    assert not result.is_error, result.content
    assert result.structured_content["video"]["title"] == "Stars"
    assert result.structured_content["presentation"]["live_slide"] == "none"


@pytest.mark.anyio
async def test_playback(cplay):
    result = await call(cplay, "set_playback", action="play", volume=55)
    assert not result.is_error, result.content
    assert cplay.calls == [("/volume", {"level": "55"}), ("/play", {})]


@pytest.mark.anyio
async def test_numbers_start_at_one(cplay):
    result = await call(cplay, "show_slide", slide=2)
    assert result.structured_content["live_slide"] == "2. Map"
    assert cplay.calls == [("/load_from_slides", {"index": "1"})]
    result = await call(cplay, "load_video", item="moon", play=True)
    assert not result.is_error, result.content
    assert cplay.calls[-1] == ("/movie_cue", {"index": "1", "play": "1"})


@pytest.mark.anyio
async def test_live_slide_is_not_toggled_off(cplay):
    cplay.values["presentation"]["triggered"] = 0
    result = await call(cplay, "show_slide", slide="Intro")
    assert "live already" in json.dumps(result.structured_content)
    assert cplay.calls == []


@pytest.mark.anyio
async def test_errors_say_what_to_do(cplay):
    result = await call(cplay, "show_slide", slide="Mars")
    assert result.is_error and "1. Intro; 2. Map" in result.content[0].text
    result = await call(cplay, "spin", direction="yaw_left")
    assert result.is_error and "plane" in result.content[0].text
    assert cplay.calls == []


@pytest.mark.anyio
async def test_sound_does_not_go_up_by_surprise(cplay):
    # C-Play goes to 100 % when the sound was set to 0 instead of faded out.
    cplay.values |= {"volume": 0, "visibility": 0}
    result = await call(cplay, "fade", direction="in")
    assert "The sound stays off" in result.structured_content["remarks"][0]
    assert cplay.values["volume"] == 0 and cplay.values["visibility"] == 100
    await call(cplay, "fade", direction="in", what="sound")
    assert cplay.values["volume"] == 100


@pytest.mark.anyio
async def test_crossfade(cplay):
    result = await call(cplay, "load_video", item=1, transition="crossfade")
    assert result.is_error and "C-Play 2.5" in result.content[0].text
    cplay.values["movie"] |= {"playing": 1, "standby": {"id": 6, "state": "idle"}}
    result = await call(cplay, "load_video", item=1, transition="crossfade")
    assert not result.is_error, result.content
    assert cplay.calls[-1] == ("/movie_take", {"id": "7"})
    # Another controller takes the one prepared video for itself.
    cplay.values["movie"] |= {"playing": 1, "standby": {"id": 6, "state": "idle"}}
    prepare = cplay.__class__.__call__

    class Contested(FakeCPlay):
        def __call__(self, request):
            answer = prepare(self, request)
            if request.url.path == "/movie_prepare":
                self.later = [{"id": 8, "state": "loading"}]
            return answer

    contested = Contested()
    contested.values = cplay.values
    result = await call(contested, "load_video", item=1, transition="crossfade")
    assert result.is_error and "Someone else" in result.content[0].text
    assert "/movie_take" not in [route for route, _ in contested.calls]


@pytest.mark.anyio
async def test_layers(cplay):
    result = await call(cplay, "update_layer", slide=1, layer="photo", placement={"width": 657.75}, volume=20)
    assert not result.is_error, result.content
    # C-Play uses only the height here, and gets the width from the picture.
    assert ("/layerview_layer", {"slide": "0", "row": "0", "height": "370", "volume": "20"}) in cplay.calls
    # A kept layer is changed on the slide it belongs to.
    await call(cplay, "update_layer", slide=2, layer=1, visibility=40, fade="out")
    assert ("/layer_visibility", {"slide_idx": "0", "layer_idx": "1", "value": "40"}) in cplay.calls
    assert ("/layerview_fade", {"slide": "1", "row": "0", "on": "0"}) in cplay.calls
    result = await call(cplay, "update_layer", slide=1, layer="sky", placement={"azimuth": 5})
    assert result.is_error and "mapped as dome" in result.content[0].text
    plane = cplay.values["layerview"]["slides"][1]["layers"][0]["plane"]
    plane |= {"actualWidth": 1480}  # As before the picture was loaded.
    result = await call(cplay, "update_layer", slide=1, layer="photo", placement={"width": 100})
    assert result.is_error and "Give its height instead" in result.content[0].text


@pytest.mark.anyio
async def test_files_that_c_play_knows(cplay):
    result = await call(cplay, "open_recent_file", path="D:/show/other.cplaypres")
    assert result.is_error and "Open this file once in C-Play itself" in result.content[0].text
    cplay.values["presentation"]["needsSave"] = True
    result = await call(cplay, "open_recent_file", path="d:\\show\\deck.cplaypres")
    assert result.is_error and "unsaved changes" in result.content[0].text
    assert "/presentation_open_recent" not in [route for route, _ in cplay.calls]


@pytest.mark.anyio
async def test_cue_list(cplay):
    result = await call(cplay, "save_cue_list", name="evening", cues=[{"item": 1}])
    assert result.is_error and "overwrite" in result.content[0].text
    result = await call(cplay, "save_cue_list", name="Night", cues=[{"item": "Stars", "section": "Part", "audio_track": 2}, {"item": 2, "section": "none"}])
    assert not result.is_error, result.content
    assert cplay.calls[-1] == ("/movie_cuelist", {"name": "Night"})


@pytest.mark.anyio
async def test_c_play_is_not_there():
    def refuse(request):
        raise httpx2.ConnectError("refused")

    result = await call(refuse, "get_status")
    assert result.is_error and "127.0.0.1:7007" in result.content[0].text


def test_all_actions_of_c_play_are_covered():
    """Fails when C-Play gets a new action, to decide whether a tool shall have it."""
    actions = {action["path"] for action in json.loads((REPOSITORY / "data" / "TcpControlActions.json").read_text("utf-8"))["commands"]}
    left_out = {"/quit", "/tcp/connect", "/tcp/disconnect", "/tcp/trigger", "/tcp/command", "/subscribe", "/unsubscribe", "/full_update"}
    # The tools use the newer actions of the movie view and layer view instead.
    replaced = {"/rewind", "/seek", "/load_from_playlist", "/load_from_sections", "/load_from_audiotracks", "/layer_volume", "/layer_fade_in",
                "/layer_fade_out", "/layer_plane"}
    source = Path(show.__file__).read_text("utf-8")
    used = {action for action in actions if f'"{action}"' in source} | {"/play", "/pause", "/stop"}  # Sent as f"/{action}".
    assert actions - used == left_out | replaced


def test_every_tool_is_described():
    for owner in (show.ShowTools, files.FileTools):
        for name, method in vars(owner).items():
            if not name.startswith("_") and callable(method):
                assert method.__doc__, name


@pytest.mark.anyio
async def test_c_play_that_is_still_starting():
    def starting(request):
        return httpx2.Response(200, json={"sequence": "1", "values": {}} if request.url.path == "/events" else {})

    async with Client(create_server(CPlay(transport=httpx2.MockTransport(starting)))) as client:
        for tool, arguments in (("get_status", {}), ("list_recent_files", {}), ("open_recent_file", {"path": "a.cplaypres"}), ("get_cue_lists", {})):
            result = await client.call_tool(tool, arguments)
            assert result.is_error and "still starting" in result.content[0].text, tool
