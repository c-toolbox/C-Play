# SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

"""Client for the HTTP API of a running C-Play (docs/docs/remote-control/api.md)."""

import asyncio
import time
from collections.abc import Callable
from typing import Any

import httpx2
from mcp.server.mcpserver.exceptions import ToolError

DEFAULT_URL = "http://127.0.0.1:7007"


class CPlay:
    """A running C-Play master.

    Everything that goes wrong is raised as a ToolError, the only kind of exception whose
    text reaches the model, so the texts say what to do.
    """

    def __init__(self, url: str = DEFAULT_URL, transport: httpx2.AsyncBaseTransport | None = None) -> None:
        self.url = url.rstrip("/")
        # Without trust_env, a proxy setting of the computer cannot catch this local traffic.
        self._http = httpx2.AsyncClient(base_url=self.url, transport=transport, trust_env=False)

    async def close(self) -> None:
        await self._http.aclose()

    async def get(self, route: str, /, *, timeout: float = 15, allow: tuple[int, ...] = (), **params: Any) -> httpx2.Response:
        """Reads from C-Play. Replies with a status in `allow` are returned instead of raised."""
        for attempt in range(3):
            reply = await self._send("GET", route, params, None, timeout)
            if reply.status_code != 503 or attempt == 2:
                break
            await asyncio.sleep(1)  # C-Play's user interface was busy, e.g. loading a file.
        return self._checked(reply, route, allow)

    async def post(self, route: str, /, *, body: str | None = None, timeout: float = 15, allow: tuple[int, ...] = (), **params: Any) -> httpx2.Response:
        """Sends a command to C-Play. It is not repeated when C-Play is busy, as it can still run later."""
        return self._checked(await self._send("POST", route, params, body, timeout), route, allow)

    async def _send(self, method: str, route: str, params: dict[str, Any], body: str | None, timeout: float) -> httpx2.Response:
        query = {key: _text(value) for key, value in params.items() if value is not None}
        try:
            return await self._http.request(method, route, params=query, content=body.encode() if body is not None else None,
                                            timeout=httpx2.Timeout(timeout, connect=5))
        except (httpx2.ConnectError, httpx2.ConnectTimeout):
            raise ToolError(
                f"C-Play does not answer at {self.url}. Check that C-Play runs on the master computer and that its web "
                'server is on ("run" and "port" in data/http-server-conf.json).') from None
        except httpx2.TimeoutException:
            raise ToolError(f"C-Play did not finish {route} within {timeout:g} s. Check its state before trying again.") from None
        except httpx2.HTTPError as error:
            raise ToolError(f"The connection to C-Play at {self.url} failed: {error or type(error).__name__}") from None

    @staticmethod
    def _checked(reply: httpx2.Response, route: str, allow: tuple[int, ...]) -> httpx2.Response:
        status = reply.status_code
        if status < 400 or status in allow:
            return reply
        if status == 503:
            raise ToolError("C-Play was too busy to answer. The command can still run, so check the state before trying again.")
        if status == 404:
            raise ToolError(f"This C-Play does not know {route}. The MCP server needs C-Play 2.4.1 or newer, built with the web views.")
        text = reply.text.strip()
        raise ToolError(f"C-Play refused {route}: {text if text and not text.startswith('{') else f'error {status}'}")

    # The state feed

    async def _events(self, topics: tuple[str, ...], since: str | None = None, wait: float = 0) -> dict[str, Any]:
        reply = await self.get("/events", topics=",".join(topics), since=since, wait=int(wait * 1000) if since else None,
                               timeout=wait + 15, allow=(400, 404))
        if reply.status_code == 404:
            raise ToolError("This C-Play has no state feed. The MCP server needs C-Play 2.4.1 or newer.")
        if reply.status_code == 400:
            raise ToolError("This C-Play was built without the web views (BUILD_CPLAY_WEB_VIEWS), which the MCP server needs "
                            "to see the playlist, slides and layers.")
        return reply.json()

    async def _snapshot(self, topics: tuple[str, ...]) -> tuple[dict[str, Any], str]:
        reply = await self._events(topics)
        if any(topic not in reply["values"] for topic in topics):
            raise ToolError(f"C-Play at {self.url} has no show state. It is still starting, or it is a node: only the master has it.")
        return reply["values"], reply["sequence"]

    async def state(self, *topics: str) -> dict[str, Any]:
        """The current values of these topics of the event feed."""
        return (await self._snapshot(topics))[0]

    async def is_2_5(self) -> bool:
        """Whether a C-Play 2.5 or newer runs. The prepared second video is new in it."""
        try:
            return "standby" in (await self.state("movie"))["movie"]
        except ToolError:
            return False

    async def wait_for(self, topics: tuple[str, ...], done: Callable[[dict[str, Any]], bool], timeout: float) -> tuple[dict[str, Any], bool]:
        """Follows topics until done(values). Returns the last values, and False when the time ran out."""
        end = time.monotonic() + timeout
        values, sequence = await self._snapshot(topics)
        while not done(values):
            remaining = end - time.monotonic()
            if remaining <= 0:
                return values, False
            reply = await self._events(topics, sequence, min(remaining, 10))
            sequence = reply["sequence"]
            if reply["reset"]:
                values = reply["values"]
            for event in reply["events"]:
                values[event["topic"]] = event["value"]
            if not reply["events"]:
                await asyncio.sleep(0.05)  # C-Play answers at once, without events, while it quits.
        return values, True

    async def settle(self, quiet: float = 0.8, timeout: float = 10) -> bool:
        """Waits until no layer changes any more, so that no slide is fading. False when they keep changing.

        quiet: how long nothing may change. While C-Play loads media, a fade can pause for half a second.
        """
        end = time.monotonic() + timeout
        _, sequence = await self._snapshot(("layers",))
        while time.monotonic() < end:
            reply = await self._events(("layers",), sequence, quiet)
            if not reply["events"] and not reply["reset"]:
                return True
            sequence = reply["sequence"]
        return False


def _text(value: Any) -> str:
    if isinstance(value, bool):
        return "1" if value else "0"
    if isinstance(value, float):
        return f"{value:.6f}".rstrip("0").rstrip(".")
    return str(value)
