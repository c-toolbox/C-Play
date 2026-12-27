# SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

"""The command cplay-mcp, which an MCP client such as Claude starts and talks to over stdin and stdout."""

import argparse
import logging
import os
from pathlib import Path

from .client import DEFAULT_URL, CPlay
from .server import create_server


def main() -> None:
    parser = argparse.ArgumentParser(prog="cplay-mcp", description="MCP server for C-Play. It is started by an MCP client, such as Claude.")
    parser.add_argument("--url", default=os.environ.get("CPLAY_URL", DEFAULT_URL),
                        help="address of the web server of the C-Play master (default: CPLAY_URL, or %(default)s)")
    parser.add_argument("--folder", action="append", type=Path, default=[], metavar="FOLDER",
                        help="folder with show files and media that Claude may read and write, with everything in it. "
                             "Can be given several times. Without it, there are only the tools for the running show")
    options = parser.parse_args()
    for folder in options.folder:
        if not folder.is_dir():
            parser.error(f"there is no folder {folder}")
    logging.getLogger("httpx2").setLevel(logging.WARNING)  # It would write a line to the client's log for every request.
    create_server(CPlay(options.url), options.folder).run()


if __name__ == "__main__":
    main()
