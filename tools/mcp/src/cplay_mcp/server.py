# SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

"""Puts the MCP server together."""

from collections.abc import AsyncIterator, Sequence
from contextlib import asynccontextmanager
from importlib.metadata import version
from pathlib import Path

from mcp.server import MCPServer

from .client import CPlay
from .common import add_tools
from .files import FileTools, Folders
from .show import ShowTools

INSTRUCTIONS = """\
C-Play is a media player for domes and other large screens. One master computer controls the nodes that draw the picture.

- The main video comes from a playlist (*.cplaylist). A presentation (*.cplaypres) has slides with layers, shown on top of
  the video. The master slide holds layers that are always there.
- Numbers of playlist items, sections, slides and layers are the ones C-Play shows: 1 is the first. Names work too.
- The show may be running in front of an audience. Read get_status first, and change only what the user asked for.
"""

FILE_INSTRUCTIONS = """\
- Presentations, playlists and C-Play files can also be made and edited as files, without C-Play running. C-Play does not notice changed
  files: load them again with open_recent_file. The other way round, changes made with update_slide and update_layer are only in C-Play until
  save_presentation.
- To check how new slides look, and only when no show is running, use show_slide and then capture_slide_picture.
"""


def create_server(cplay: CPlay, folders: Sequence[Path] = ()) -> MCPServer:
    """The server for one C-Play. The tools for files are only there with folders, and stay inside them."""

    @asynccontextmanager
    async def lifespan(_: MCPServer) -> AsyncIterator[None]:
        try:
            yield
        finally:
            await cplay.close()

    mcp = MCPServer("cplay", title="C-Play", version=version("cplay-mcp"), lifespan=lifespan,
                    website_url="https://github.com/c-toolbox/C-Play", instructions=INSTRUCTIONS + (FILE_INSTRUCTIONS if folders else ""))
    add_tools(mcp, ShowTools(cplay))
    if folders:
        add_tools(mcp, FileTools(Folders(folders), cplay))
    return mcp
