# Vendored GPU vendor SDK headers

Used by `telemetry/displaysync.cpp` to read the frame lock / genlock state of the cluster
computers for the master's "Display and sync" check (Settings > Log and Measurements, node
telemetry). Only headers: the libraries are loaded at runtime from the drivers
(`nvapi64.dll`, `atiadlxx.dll`), so a computer without one simply reports it as unavailable.

| Folder | Source | Commit | License |
|---|---|---|---|
| `nvapi/` | https://github.com/NVIDIA/nvapi (`nvapi.h`, `nvapi_interface.h`, `nvapi_lite_*.h`) | 51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e (2026-11-10) | MIT, see `nvapi/License.txt` and the file headers |
| `adl/` | https://github.com/GPUOpen-LibrariesAndSDKs/display-library (`include/`) | 84c881cb2136f04287eb3af12de00a9e2867aa9e (2025-04-11) | MIT, see the file headers |

Copied unchanged. To update, copy the same files from a newer checkout.
