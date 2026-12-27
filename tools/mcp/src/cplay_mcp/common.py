# SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

"""What the tools for the running show and the tools for show files share."""

from collections.abc import Callable, Sequence
from inspect import getdoc
from typing import Annotated, Any, Literal, TypeVar

from mcp.server import MCPServer
from mcp.server.mcpserver.exceptions import ToolError
from mcp.types import ToolAnnotations
from pydantic import BaseModel, ConfigDict, Field

# In the order of C-Play's numbers. The words are also the ones of the show files, apart from
# "sphere", which the files call "sphere-eqr".
MAPPINGS = ("pre-split", "plane", "dome", "sphere", "sphere-eac")
STEREO_MODES = ("no", "side-by-side", "top-bottom", "top-bottom-flip")
FILE_ENDS = ("pause", "continue", "loop")
SECTION_ENDS = ("pause", "fade_out", "continue", "next", "loop")

Mapping = Literal["pre-split", "plane", "dome", "sphere", "sphere-eac"]
Stereo = Literal["no", "side-by-side", "top-bottom", "top-bottom-flip"]
FileEnd = Literal["pause", "continue", "loop"]
SectionEnd = Literal["pause", "fade_out", "continue", "next", "loop"]

Seconds = Annotated[float, Field(ge=0)]
Percent = Annotated[int, Field(ge=0, le=100)]
Centimetres = Annotated[float, Field(ge=0, le=100_000)]
Offset = Annotated[float, Field(ge=-100_000, le=100_000)]
Degrees = Annotated[float, Field(ge=-3600, le=3600)]


class Arguments(BaseModel):
    """Base of the objects in tool arguments. A misspelled field is an error, not ignored."""

    model_config = ConfigDict(extra="forbid")


class Placement(Arguments):
    """Position and size of a flat layer (mapping "plane"). Fields left out keep their value, or get the venue's default."""

    azimuth: Degrees | None = Field(None, description="Degrees around the audience: 0 front, 90 right, -90 left, 180 behind")
    elevation: Degrees | None = Field(None, description="Degrees above the horizon: 0 horizon, 90 zenith")
    roll: Degrees | None = None
    distance: Centimetres | None = Field(None, description="Centimetres from the centre, normally the dome radius")
    horizontal: Offset | None = Field(None, description="Extra offset to the right in cm")
    vertical: Offset | None = Field(None, description="Extra offset upwards in cm")
    width: Centimetres | None = Field(None, description="Centimetres. With only width or height, the other follows the picture")
    height: Centimetres | None = Field(None, description="Centimetres")
    centre_degrees: Degrees | None = Field(None, description="Only for a circular screen: where the layer's centre is")
    width_degrees: Annotated[float, Field(ge=0.01, le=360)] | None = Field(None, description="Only for a circular screen: how much of it the layer covers")


def pick(value: int | str, names: Sequence[str], what: str) -> int:
    """The index of the item with this number (1 = first, as C-Play shows it) or name."""
    if isinstance(value, str):
        text = value.strip()
        labels = [f"{number}. {name}" for number, name in enumerate(names, 1)]
        for texts, form in ((names, str), (names, str.casefold), (labels, str.casefold)):
            found = [index for index, name in enumerate(texts) if form(name.strip()) == form(text)]
            if len(found) == 1:
                return found[0]
            if found:
                numbers = ", ".join(str(index + 1) for index in found)
                raise ToolError(f'More than one {what} is called "{text}". Use the number instead: {numbers}.')
        if not text.isdecimal():
            raise ToolError(f'There is no {what} called "{text}". {choices(names, what)}')
        value = int(text)
    if not 1 <= value <= len(names):
        raise ToolError(f"There is no {what} {value}. {choices(names, what)}")
    return value - 1


def choices(names: Sequence[str], what: str) -> str:
    if not names:
        return f"There is no {what} at all."
    shown = "; ".join(f"{index}. {name}" for index, name in enumerate(names[:60], 1))
    return f"Choose from: {shown}{'; ...' if len(names) > 60 else ''}"


def compact(values: dict[str, Any]) -> dict[str, Any]:
    """Without the values that say nothing, so that results stay short."""
    return {key: value for key, value in values.items() if value is not None and value != "" and value != [] and value != {}}


def with_remarks(result: dict[str, Any], remarks: list[str]) -> dict[str, Any]:
    """Adds what the caller should know besides the result, without repetitions."""
    return {**result, "remarks": list(dict.fromkeys(remarks))} if remarks else result


def tidy(value: float) -> float | int:
    """A number without the noise of single precision, e.g. 75.9 for 75.9000015258789."""
    rounded = round(value, 3)
    return int(rounded) if rounded == int(rounded) else rounded


Method = TypeVar("Method", bound=Callable[..., Any])


def tool(*, reads: bool = False, overwrites: bool = False, repeatable: bool = False) -> Callable[[Method], Method]:
    """Marks a method as an MCP tool. Its docstring is the description that the model sees.

    reads: changes nothing. overwrites: can replace stored work. repeatable: doing it twice
    is the same as doing it once.
    """

    def mark(method: Method) -> Method:
        method.annotations_for_mcp = ToolAnnotations(  # type: ignore[attr-defined]
            read_only_hint=reads, destructive_hint=overwrites, idempotent_hint=reads or repeatable, open_world_hint=False)
        return method

    return mark


def add_tools(mcp: MCPServer, owner: object) -> None:
    """Adds the methods of owner that are marked with @tool, in the order they are written."""
    for name, function in vars(type(owner)).items():
        annotations = getattr(function, "annotations_for_mcp", None)
        if annotations:
            mcp.add_tool(getattr(owner, name), description=getdoc(function), annotations=annotations)
