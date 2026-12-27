# MCP server for C-Play

Lets Claude, or another MCP client, control a running C-Play and make show files. How to set it up and use it is in the
documentation of C-Play: [docs/docs/remote-control/mcp.md](../../docs/docs/remote-control/mcp.md).

    uv --directory <C-Play>/tools/mcp run --no-dev cplay-mcp [--url http://127.0.0.1:7007] [--folder <show files>]

## Development

`uv run pytest` runs the tests. They need no C-Play.

| File | Content |
| --- | --- |
| `client.py` | The HTTP API and state feed of C-Play |
| `show.py` | The tools for the running show |
| `files.py` | The tools for show files, and the folders they may use |
| `presentation.py` | Slides and kept layers of a presentation file, with the rules of C-Play |
| `layers.py` | Layers and effects of a presentation file, and how the tools describe them |
| `guide.py` | The texts of `get_format_help` |

When C-Play changes, look at these places:

- A new action in `data/TcpControlActions.json` makes a test fail, to decide whether a tool shall have it.
- New layer settings in `src/layersmodel.cpp` go into `PROPERTIES` in `layers.py`. Settings that hold secrets, read files or run scripts go
  into `ONLY_IN_CPLAY`.
- New operations of Control layers in `src/playercontroller.cpp` go into `OPERATIONS` in `layers.py`, and into `guide.py`.
