# SPDX-License-Identifier: GPL-3.0-or-later

"""The tools for show files, on files in a temporary folder."""

import json
import os
import re
from pathlib import Path

import httpx2
import pytest
from mcp import Client
from PIL import Image
from pypdf import PdfWriter

from cplay_mcp.client import CPlay
from cplay_mcp.layers import ONLY_IN_CPLAY, OPERATIONS, PROPERTIES, TYPED
from cplay_mcp.server import create_server

SOURCE = Path(__file__).parents[3] / "src"


def not_running(request):
    raise httpx2.ConnectError("refused")


class LastingCPlay(CPlay):
    """Stays usable when a client leaves, as the tests connect once for each call."""

    async def close(self) -> None:
        pass


class Show:
    """A folder with media, and the server that may use it."""

    def __init__(self, folder: Path) -> None:
        self.folder = folder
        self.cplay = not_running
        (folder / "media").mkdir(parents=True)
        for name, size in (("dome.png", (64, 64)), ("pano.png", (128, 64)), ("flat2.png", (160, 90)), ("flat10.png", (160, 90))):
            Image.new("RGB", size, "red").save(folder / "media" / name)
        (folder / "media" / "stars.mp4").write_bytes(b"")
        pdf = PdfWriter()
        for _ in range(3):
            pdf.add_blank_page(100, 100)
        pdf.write(folder / "media" / "talk.pdf")
        self.server = create_server(LastingCPlay(transport=httpx2.MockTransport(lambda request: self.cplay(request))), [folder])

    async def call(self, tool, **arguments):
        async with Client(self.server) as client:
            result = await client.call_tool(tool, arguments)
        assert not result.is_error, result.content[0].text
        return result.structured_content if result.structured_content is not None else result.content

    async def error(self, tool, **arguments):
        async with Client(self.server) as client:
            result = await client.call_tool(tool, arguments)
        assert result.is_error
        return result.content[0].text

    def read(self, name="show.cplaypres"):
        return json.loads((self.folder / name).read_text("utf-8"))

    def rows(self, name="show.cplaypres"):
        """The titles of the layers that each slide shows, found like C-Play does."""
        slides = self.read(name)["slides"]
        result = []
        for index, slide in enumerate(slides):
            kept = {f"R{index - owner}:{position}": layer["title"] for owner in range(index - 1, -1, -1)
                    for position, layer in enumerate(slides[owner]["layers"]) if layer["keepVisibilityForNumSlides"] >= index - owner}
            own = {f"L{position}": layer["title"] for position, layer in enumerate(slide["layers"])}
            assert set(slide.get("renderOrder", [])) == (kept.keys() | own.keys() if kept else set())
            result.append([(kept | own)[key] for key in slide["renderOrder"]] if kept else list(own.values()))
        return result

    async def edit(self, *edits):
        return await self.call("edit_presentation", path="show.cplaypres", edits=list(edits))


@pytest.fixture
def show(tmp_path):
    return Show(tmp_path / "show")


def image(title, **values):
    return {"type": "Image", "source": "media/flat2.png", "title": title, **values}


async def three_slides(show):
    """A background and a logo kept on all slides, with a text on each."""
    slides = [{"name": "A", "layers": [image("logo", keep_for_slides="all"), image("a"), image("back", keep_for_slides="all")]},
              {"name": "B", "layers": [image("b")]}, {"name": "C", "layers": [image("c")]}]
    await show.call("create_presentation", path="show.cplaypres", slides=slides)
    assert show.rows() == [["logo", "a", "back"], ["logo", "b", "back"], ["logo", "c", "back"]]


pytestmark = pytest.mark.anyio


async def test_list_in_natural_order(show):
    result = await show.call("list_show_files", folder="media")
    assert result["files"] == {str(show.folder / "media"): [
        "dome.png (64x64, dome)", "flat2.png (160x90, plane)", "flat10.png (160x90, plane)", "pano.png (128x64, sphere)", "stars.mp4",
        "talk.pdf (3 pages)"]}
    assert list((await show.call("list_show_files", kind="pictures", search="PANO"))["files"].values()) == [["pano.png (128x64, sphere)"]]


async def test_view_picture(show):
    label, picture = await show.call("view_picture", path="media/dome.png")
    assert label.text == "dome.png (64x64, dome)" and picture.mime_type == "image/jpeg"
    assert "not a picture" in await show.error("view_picture", path="media/stars.mp4")


async def test_create(show):
    result = await show.call("create_presentation", path="show.cplaypres", master_layers=[image("logo", in_front=True, placement={"width": 100})], slides=[
        {"name": "One", "notes": "Hello å", "layers": [
            {"type": "Text", "text": "Welcome", "font_size": 120, "placement": {"elevation": 50}},
            {"type": "Image", "source": "media/dome.png"},
            {"type": "Image", "source": str(show.folder / "media" / "pano.png"), "max_visibility": 50}]},
        {"layers": [{"type": "PDF", "source": "media/talk.pdf", "page": 3, "placement": {"height": 300}},
                    {"type": "Video", "source": "media/stars.mp4", "mapping": "dome", "loop": False, "orientation": {"yaw": 90}},
                    {"type": "Control", "operation": "LoadFromPlaylist", "parameter": "Stars"}]}])
    assert result["slides"][0]["layers"] == ["1. Welcome (Text, plane)", "2. dome.png (Image, dome)", "3. pano.png (Image, sphere)"]
    document = show.read()
    assert document["master"]["layers"][0] | {"visibility": 100, "hierarchy": "front", "plane": [{"width": 100, "aspectRatio": 2}]} == document["master"]["layers"][0]
    one, two = document["slides"]
    assert (one["name"], one["notes"], two["name"]) == ("One", "Hello å", "Slide 2")
    text, dome, pano = one["layers"]
    assert text["path"] == "" and text["size"] == 120 and text["width"] > 500 and text["height"] == 368
    assert text["plane"] == [{"elevation": 50, "height": 128.8, "aspectRatio": 1}]
    assert (dome["path"], dome["grid"]) == ("media/dome.png", "dome")
    assert (pano["path"], pano["grid"], pano["visibilityMax"]) == ("media/pano.png", "sphere-eqr", 50)
    pdf, video, control = two["layers"]
    assert (pdf["page"], pdf["numPages"]) == (3, 3)
    assert (video["grid"], video["end_of_file"], video["dome"]) == ("dome", "pause", [{"yaw": 90}])
    assert (control["operation"], control["parameter"], control["title"], control["grid"]) == ("LoadFromPlaylist", "Stars", "LoadFromPlaylist", "pre-split")
    for slide in document["slides"]:
        for layer in slide["layers"]:  # Without these, C-Play 2.5 refuses the file. A visible layer would show at once.
            assert all(isinstance(layer[key], str) for key in ("type", "title", "path", "grid", "stereoscopic"))
            assert layer["visibility"] == 0


async def test_mistakes_change_nothing(show):
    await three_slides(show)
    before = show.read()
    assert "exists already" in await show.error("create_presentation", path="show.cplaypres", slides=[{}])
    for layer, text in (({"type": "Video", "source": "media/stars.mp4"}, "which mapping"), ({"type": "Image", "source": "media/none.png"}, "no file"),
                        ({"type": "Image"}, "needs a source"), ({"type": "PDF", "source": "media/talk.pdf", "page": 4}, "only 3 pages"),
                        (image("x", text="no"), "Only Text"), (image("x", mapping="dome", placement={"azimuth": 1}), "mapped as dome"),
                        (image("x", in_front=True), "master slide"), (image("x", properties={"mpvOptions": "script=x"}), "only be set in C-Play"),
                        (image("x", properties={"nonsense": 1}), "not known"), ({"type": "Control", "operation": "Explode"}, "no operation"),
                        (image("x", effects=[{"easing": "soft"}]), "no easing")):
        edits = [{"edit": "remove_slide", "slide": 1}, {"edit": "add_layer", "slide": 1, "layer": layer}]
        message = await show.error("edit_presentation", path="show.cplaypres", edits=edits)
        assert "Edit 2 (add_layer) failed, so nothing was changed" in message and text in message, message
    assert "extra" in (await show.error("edit_presentation", path="show.cplaypres", edits=[{"edit": "remove_slide", "slide": 1, "x": 1}])).lower()
    assert show.read() == before


async def test_insert_and_append(show):
    await three_slides(show)
    await show.edit({"edit": "add_slide", "position": 2, "slide": {"name": "New", "layers": [image("n")]}})
    assert show.rows() == [["logo", "a", "back"], ["logo", "n", "back"], ["logo", "b", "back"], ["logo", "c", "back"]]
    await show.edit({"edit": "add_slide", "slide": {"name": "Last", "layers": [image("z")]}})
    assert show.rows()[-1] == ["z"]


async def test_remove(show):
    await three_slides(show)
    await show.edit({"edit": "remove_slide", "slide": "B"})
    assert show.rows() == [["logo", "a", "back"], ["logo", "c", "back"]]
    assert show.read()["slides"][0]["layers"][0]["keepVisibilityForNumSlides"] == 1
    result = await show.edit({"edit": "remove_slide", "slide": 1})
    assert show.rows() == [["c"]]
    assert any("Slide 1 (C) no longer shows from earlier slides: logo, back" in remark for remark in result["remarks"])


async def test_move(show):
    await three_slides(show)
    await show.edit({"edit": "move_slide", "slide": "B", "position": 3})
    assert show.rows() == [["logo", "a", "back"], ["logo", "c", "back"], ["logo", "b", "back"]]
    result = await show.edit({"edit": "move_slide", "slide": "B", "position": 1})
    assert show.rows() == [["b"], ["logo", "a", "back"], ["logo", "c", "back"]]
    assert "no longer shows" in result["remarks"][0]


async def test_copy(show):
    await three_slides(show)
    await show.edit({"edit": "update_layer", "slide": "B", "layer": "back", "changes": {"effects": [{"preset": "zoom"}]}})
    await show.edit({"edit": "copy_slide", "slide": "B"}, {"edit": "copy_slide", "slide": "A", "position": 5, "name": "End"})
    # Kept layers stay on instead of being doubled.
    assert show.rows() == [["logo", "a", "back"], ["logo", "b", "back"], ["logo", "b", "back"], ["logo", "c", "back"], ["logo", "a", "back"]]
    slides = show.read()["slides"]
    assert [slide["name"] for slide in slides] == ["A", "B", "B copy", "C", "End"]
    assert [len(slide["layers"]) for slide in slides] == [3, 1, 1, 1, 1]
    assert slides[2]["referenceAnimations"][0]["animationEffects"] == slides[1]["referenceAnimations"][0]["animationEffects"]
    assert "referenceAnimations" not in slides[3]


async def test_layers(show):
    await three_slides(show)
    await show.edit({"edit": "add_layer", "slide": 2, "layer": image("top")}, {"edit": "move_layer", "slide": 2, "layer": "logo", "position": 4},
                    {"edit": "update_layer", "slide": 2, "layer": "b", "changes": {"placement": {"azimuth": -30}, "keep_for_slides": 1}})
    assert show.rows() == [["logo", "a", "back"], ["top", "b", "back", "logo"], ["b", "logo", "c", "back"]]
    assert "kept from slide 1" in await show.error("edit_presentation", path="show.cplaypres", edits=[
        {"edit": "update_layer", "slide": 2, "layer": "logo", "changes": {"title": "x"}}])
    # Removing a kept layer ends it before that slide.
    await show.edit({"edit": "remove_layer", "slide": 2, "layer": "logo"}, {"edit": "remove_layer", "slide": 2, "layer": "top"})
    assert show.rows() == [["logo", "a", "back"], ["b", "back"], ["b", "c", "back"]]


async def test_update_keeps_the_rest(show):
    await three_slides(show)
    document = show.read()
    document["slides"][1] |= {"future": 1, "thumbnailFile": "x.jpg"}
    document["slides"][1]["layers"][0] |= {"grid": "plane", "futureKey": {"a": [1]}, "whepAuthPassword": "secret"}
    document["future"] = "kept"
    (show.folder / "show.cplaypres").write_text(json.dumps(document), "utf-8")
    slide = await show.call("read_show_file", path="show.cplaypres", slide="B")
    assert slide["layers"][1]["properties"] == {"futureKey": {"a": [1]}, "whepAuthPassword": "(set)"}
    await show.edit({"edit": "update_layer", "slide": "B", "layer": "b", "changes": {"source": "media/dome.png", "properties": {"flipY": True}}})
    document["slides"][1]["layers"][0] |= {"path": "media/dome.png", "flipY": True}
    assert show.read() == document


async def test_effects_in_sequence(show):
    slides = [{"layers": [image("one", effects=[{"order": 3}]), image("two", effects=[{"order": 2, "start": "on_click"}, {"phase": "out"}]),
                          image("three", effects=[{"order": 1, "preset": "fly", "direction": "top"}, {"preset": "particles"}])]}]
    await show.call("create_presentation", path="show.cplaypres", slides=slides)
    await show.edit({"edit": "add_layer", "slide": 1, "position": 4, "layer": image("four", effects=[{"order": 2, "preset": "move", "move_to": {"azimuth": 90}}],
                                                                                      placement={"elevation": 10, "distance": 740})})
    layers = show.read()["slides"][0]["layers"]
    effects = sorted((effect["order"], layer["title"], effect["preset"]) for layer in layers for effect in layer["animationEffects"] if effect["phase"] == 0)
    assert effects == [(0, "three", 2), (1, "four", 10), (2, "two", 1), (3, "one", 1), (4, "three", 11)]
    assert layers[3]["animationEffects"][0]["planeTarget"] == {"azimuth": 90, "elevation": 10, "distance": 740, "roll": 0, "horizontal": 0, "vertical": 0}
    described = (await show.call("read_show_file", path="show.cplaypres", slide=1))["layers"]
    assert described[1]["effects"][0] == {"preset": "fade", "phase": "in", "start": "on_click", "order": 3, "duration_ms": 500, "easing": "out_cubic"}


async def test_text_grows(show):
    await show.call("create_presentation", path="show.cplaypres", slides=[{"layers": [{"type": "Text", "text": "Hi", "font_size": 100}]}])
    before = show.read()["slides"][0]["layers"][0]
    await show.edit({"edit": "update_layer", "slide": 1, "layer": 1, "changes": {"text": "Två\nlines of text"}})
    after = show.read()["slides"][0]["layers"][0]
    assert after["height"] > before["height"] and after["width"] > before["width"]
    # The letters stay as large as they were.
    assert after["plane"][0]["height"] / after["height"] == pytest.approx(before["plane"][0]["height"] / before["height"], rel=0.01)


async def test_remarks_on_what_needs_2_5(show):
    (show.folder / "media" / "glow.fs").write_text("")
    slides = [{"auto_advance_seconds": 5, "layers": [
        {"type": "Text", "text": "Två år \u2212 5 \u20ac \u2192 \U0001f680"}, {"type": "Text", "text": "Sjö"}, {"type": "Text", "text": "x \u2192"},
        {"type": "Shader", "source": "media/glow.fs"}]}]

    async def remarks():
        return (await show.call("create_presentation", path="show.cplaypres", slides=slides, overwrite=True))["remarks"]

    symbols = 'Most fonts lack \u2192\U0001f680 (in "Två år'
    without = await remarks()
    assert sorted(remark for remark in without if "need C-Play 2.5" in remark) == [
        "Letters outside ASCII in Text layers need C-Play 2.5.", "Shader layers need C-Play 2.5.",
        "Slides that go on to the next one by themselves need C-Play 2.5."]
    assert any(remark.startswith(symbols) for remark in without)

    movie = {}

    def running(request):
        if request.url.path != "/events":
            return httpx2.Response(200, json={"files": []})
        return httpx2.Response(200, json={"sequence": "1", "values": {"presentation": {"canSave": False, "needsSave": False}, "movie": movie}})

    show.cplay = running
    assert await remarks() == without  # C-Play 2.4.1
    movie["standby"] = {"state": "idle"}
    assert [remark for remark in await remarks() if "2.5" in remark] == []
    assert any(remark.startswith(symbols) for remark in await remarks())


async def test_backup_and_open_presentation(show):
    await three_slides(show)
    file = show.folder / "show.cplaypres"
    original = json.dumps(show.read())  # Saved by something else, as C-Play does.
    file.write_text(original, "utf-8")
    await show.edit({"edit": "remove_slide", "slide": 3})
    await show.edit({"edit": "remove_slide", "slide": 2})
    assert (show.folder / "show.cplaypres.bak").read_text("utf-8") == original
    assert not list(show.folder.glob("*.tmp"))

    state = {"canSave": True, "needsSave": True}
    show.cplay = lambda request: httpx2.Response(200, json={"files": [{"path": file.as_posix(), "name": "show"}]} if request.url.path != "/events" else {
        "sequence": "1", "values": {"presentation": state}})
    before = file.read_bytes()
    assert "discard_unsaved_changes" in await show.error("edit_presentation", path="show.cplaypres", edits=[{"edit": "add_slide", "slide": {}}])
    assert file.read_bytes() == before
    await show.call("edit_presentation", path="show.cplaypres", edits=[{"edit": "add_slide", "slide": {}}], discard_unsaved_changes=True)
    state["needsSave"] = False
    result = await show.edit({"edit": "add_slide", "slide": {}})
    assert "open_recent_file" in result["remarks"][-1]


async def test_only_inside_the_folders(show, tmp_path):
    outside = tmp_path / "secret.png"
    Image.new("RGB", (8, 8)).save(outside)
    for path in (str(outside), "../secret.png", "media/../../secret.png", r"\\server\share\a.png", "//server/share/a.png", "media/dome.png:stream"):
        for tool in ("view_picture", "read_show_file"):
            message = await show.error(tool, path=path)
            assert "outside the folders" in message or "not a valid path" in message, (path, message)
    assert "outside the folders" in await show.error("create_presentation", path="new.cplaypres", slides=[{"layers": [{"type": "Image", "source": str(outside)}]}])
    assert "outside the folders" in await show.error("write_playlist", path=str(tmp_path / "x.cplaylist"), items=[{"file": "media/stars.mp4"}])
    assert "end with .cplaypres" in await show.error("create_presentation", path="new.bat", slides=[{}])
    try:
        os.symlink(tmp_path, show.folder / "link", target_is_directory=True)
    except OSError:
        return  # Windows needs a permission for links.
    assert "outside the folders" in await show.error("view_picture", path="link/secret.png")


async def test_playlist(show):
    (show.folder / "sub").mkdir()
    await show.call("write_cplay_file", path="media/stars.cplayfile", video="stars.mp4", mapping="dome", orientation={"yaw": 5},
                    sections=[{"title": "Intro", "start": 0, "end": 9.5, "at_end": "fade_out"}])
    assert show.read("media/stars.cplayfile") == {"video": "stars.mp4", "grid": "dome", "orientation": {"yaw": 5}, "video_sections": [
        {"section_title": "Intro", "time_begin": 0, "time_end": 9.5, "transition_at_end": "fade_out"}]}
    await show.call("write_cplay_file", path="media/stars.cplayfile", mapping="plane", placement={"height": 300}, title="Stars")
    changed = show.read("media/stars.cplayfile")
    assert changed["plane"] == {"height": 300, "size_from_video": 1} and changed["title"] == "Stars" and len(changed["video_sections"]) == 1

    await show.call("write_playlist", path="list.cplaylist", items=[
        {"file": "media/stars.cplayfile", "at_end": "continue"},
        {"file": "media/stars.mp4", "title": "Part", "start": 1, "end": 2.5, "mapping": "sphere", "stereo": "top-bottom", "audio_file": "media/stars.mp4"}])
    first, second = show.read("list.cplaylist")["playlist"]
    assert first == {"file": "media/stars.cplayfile", "on_file_end": "continue"}
    assert second == {"file": "media/stars.mp4", "on_file_end": "pause", "list_title": "Part", "list_file_start": 1, "list_file_end": 2.5, "list_grid_mode": 3,
                      "list_stereo_mode": 2, "list_audio_file": (show.folder / "media" / "stars.mp4").as_posix()}
    items = (await show.call("read_show_file", path="list.cplaylist"))["items"]
    assert items[1]["mapping"] == "sphere" and items[1]["stereo"] == "top-bottom"
    assert "no file" in await show.error("write_playlist", path="other.cplaylist", items=[{"file": "media/gone.mp4"}])


async def test_no_file_tools_without_folders():
    async with Client(create_server(CPlay())) as client:
        names = {tool.name for tool in (await client.list_tools()).tools}
    assert "get_status" in names and "list_show_files" not in names


async def test_help(show):
    for topic in ("layers", "placement", "effects", "control", "slides"):
        assert len((await show.call("get_format_help", topic=topic))["result"]) > 500


async def test_keys_are_the_ones_of_cplay():
    source = (SOURCE / "layersmodel.cpp").read_text("utf-8")
    keys = set(re.findall(r'QStringLiteral\("(\w+)"\)', source))
    missing = (PROPERTIES | ONLY_IN_CPLAY | TYPED) - keys
    assert {key for key in missing if not key.startswith("shader")} <= {"layerId"}  # New in 2.5.
    controller = (SOURCE / "playercontroller.cpp").read_text("utf-8")
    assert [operation for operation in OPERATIONS if f'"{operation}"' not in controller] == []
