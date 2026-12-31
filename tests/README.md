# C-Play regression tests

Run these commands from the repository root. The fast `check-cplay` suites use synthetic inputs, temporary files and the bundled shader library. They run without a display, media library, audio device or live cluster.

## Standalone build

Use CMake 3.25 or newer, a C++23 compiler with `std::format`, Qt 6.6 or newer (Core and build tools), GLM and nlohmann/json. Set `CMAKE_PREFIX_PATH` if CMake cannot find those packages.

```sh
cmake -S tests -B build/tests -DCMAKE_BUILD_TYPE=Release
cmake --build build/tests --config Release --target check-cplay --parallel 2
```

The [GitHub Actions workflow](../.github/workflows/tests.yml) runs the portable suites on Ubuntu for pushes and pull requests. It saves the JUnit XML report as the `cplay-test-results` artifact, including when a test fails.

## Existing player build

With `BUILD_TESTING=ON`, replace `<build-dir>` and the configuration with those of your player build.

```sh
cmake --build <build-dir> --config RelWithDebInfo --target check-cplay
ctest --test-dir <build-dir> -C RelWithDebInfo -L cplay --rerun-failed --output-on-failure
```

The first command builds and runs the fast suites and writes `<build-dir>/cplay-results.xml`. Use the second to rerun failures without rebuilding. To run only the playback logic suite, replace `--rerun-failed` with `-R cplay-playback-test`.

In Visual Studio, expand the **Tests** solution folder to build individual test executables or run a check target. Both the player solution and the standalone test solution use this folder. When playback tests are enabled, the player solution adds the cluster targets and `check-cplay` also tests the Python verifier with synthetic traces. Run those checks directly with `python -B tests/test_clusterplayback.py`.

| Build | Coverage |
| --- | --- |
| Both | Frame sync decisions, cue selection, numeric input from remote controls, playlist and presentation validation, autosave names, media paths, image sequences and show packaging |
| Both | Shader library, sound analysis, layer arrangement, transitions, effect pasting and show rehearsal, including lighting cues when `BUILD_CPLAY_WITH_CLUX` is enabled |
| Player build with SGCT | Cluster frame exchange and rejoin, dome pointer rendering, per-node media folders and multi-video routing |
| Windows | Explorer file types, icons and forwarding a document to a running master |

To add a suite, place its C++ entry point in this directory and register the production sources and libraries with `cplay_test` in [CMakeLists.txt](CMakeLists.txt). Return a nonzero exit code on failure. The `CHECK` macro in [check.h](check.h) works inside `main` even in release builds.

## Local cluster integration tests

Beta 29 updates the cluster sync format from 2 to 3. It carries the master's timing, loop settings and shared speed command with a playback identifier so the master can discard old timing reports. The local launcher runs all three processes from one build. Keep the same build on all machines when testing a real cluster.

Run this on one desktop with a working OpenGL 4.6 player build, Python 3.9 or newer and FFmpeg. On Windows the launcher expects matching deployed Qt plugins, QML modules and runtime DLLs in `<install-prefix>/bin`. If they are elsewhere, pass `-DCPLAY_PLAYBACK_RUNTIME="<path-to-bin>"` when configuring. FFmpeg can also be on `PATH`.

Enable the tests in your existing player build. The option defaults to off. The test target builds the player without reinstalling it.

```sh
cmake -S . -B <build-dir> -DBUILD_TESTING=ON -DCPLAY_BUILD_PLAYBACK_TESTS=ON
cmake --build <build-dir> --config RelWithDebInfo --target check-cluster
```

The 23 scenarios run serially. Use `--target check-playback` for just the first scenario. Both targets are separate from the fast tests and require an active desktop session.

The default is the 8K preset. The `continuous-sync` scenario checks the actual startup values before it moves the target. For individual speed correction, `frame-sync` and `frame-offset` explicitly set a positive seek threshold. For position threshold correction, `loop-check` and `slide-section` turn frame sync off. The shorter-copy scenarios deliberately use invalid media to test recovery and warnings.

| Scenario | What the test checks |
| --- | --- |
| `playback` | On Windows a temporary Qt driver rule simulates a failed desktop OpenGL probe. C-Play must select desktop OpenGL without a launcher override. Both nodes report ready. Playback advances at normal speed, pauses, seeks to 4.25 seconds and back two seconds, resumes, loops once and pauses again. |
| `loop-sync` | A two-second clip loops six times without further commands. The test compares each restart with the master, measures the time spent on the last frame and checks for stalls and drift throughout playback. |
| `loop-sound` | The same with a sound track, which only the master plays. It then needs longer to start again than the nodes. They may wait for it in the first half second of a turn, but must not get ahead turn by turn or jump back. |
| `loop-ahead`, `loop-ahead-2`, `loop-ahead-3` | The master loops a silent 60-frame clip. Both nodes play copies from their `_NODES` folders with 59, 58 or 57 frames respectively. Each node must show its last frame and restart exactly six times. It may wait once per restart on the first three frames. A continuous pause beginning while the last picture is still visible counts as one wait. |
| `section-loop` | The test starts playback and immediately seeks to a section from 2.003 to 4 seconds. It repeats twice with each file end mode (pause, continue and loop). The first picture is frame 60. Each restart must stay within 100 ms of the master by default. |
| `frame-sync` | With frame sync correction enabled, the first node is put 250 ms ahead of the master and the second 250 ms behind. Both must come back within three frames by changing their speed, without a jump. |
| `continuous-sync` | With a 3% speed limit, move the target three frames ahead and back to the master while playing. Require identical mpv speed commands at identical master positions on both nodes. Check the rendered frame numbers, the agreement between nodes, uninterrupted playback, mpv seek events and the final pause. |
| `frame-offset` | Both nodes have a deliberate 200 ms lead. After four seconds to settle, the test checks that they maintain this lead across two restarts of a six-second clip with audio on the master. |
| `loop-check` | A node is put 400 ms ahead of the master and the other 400 ms behind, in the middle of a looping clip where nodes do not check for drift. When the master raises *Time to check threshold after loop*, both must follow the setting and seek back. |
| `slide-section` | A slide repeats its own section from 1 to 5 seconds. With one node put 400 ms ahead and the other 400 ms behind, all three players must wrap from the end of that section to its start. The test measures each restart and limits both first- and last-frame holds to 150 ms. The master does not draw this video, so the test uses its position. |
| `slide-pause` | A video in a slide is paused while a node is 200 ms ahead of the master and the other 200 ms behind. Both must seek to the picture on which the master stands. They then go on with the master, and a second pause must end on the same picture again. |
| `rejoin` | The launcher terminates its second node while the master and first node keep playing. The master changes video visibility and adds a foreground image while the node is absent. The restarted node has five seconds to catch up and restore both layers. The test checks alignment before and after the operator pauses and resumes playback. |
| `rejoin-loop` | The second node restarts during a one-second loop with sound. It has five seconds to resume and restore the changed layers. Every sample from the first unpaused picture through the end of playback must stay within three frames of the first node. The test also measures restart timing on complete turns and checks the final pause. |
| `rejoin-shorter` | The second node restarts near the end of its 4.5-second copy of a 7.5-second loop. It must finish its copy, hold frame zero during the missing three seconds, and resume with the master. The test checks the entire visible interval for rewinds and jumps, then verifies the final pause. |
| `rejoin-shorter-sound` | The same with a sound track, which only the master plays, and with the shorter copy on both nodes. The master then stays on its first picture for longer. Both nodes must hold theirs until it goes on, and the restarted node must not pause a second time. |
| `rejoin-shorter-both` | Both nodes have the shorter silent copy. They must hold frame zero while the master finishes and leave pause less than a frame apart, even after the last peer report has expired. |
| `rejoin-shorter-frame` | The master and node 1 have 136 frames and the replacement has 135. Check each picture across two wraps, including the first second after the replacement rejoins. This scenario disables web page warm-up so the replacement can join before the first wrap. |
| `load-failure` | Only the second node gets a corrupt MP4 via its `_NODES` folder. The master identifies that node and plays with the healthy node. A new valid clip clears the failure and plays on all three. |
| `timing-mismatch` | Only the second node gets a 25 fps copy with the same duration as the 30 fps original. It must play, the master must warn about that node, and a matching replacement must clear the warning. Shorter-copy tests also check for duration warnings. |
| `transition` | The master prepares a second clip while the first plays, waits for standby readiness, then dissolves to it. The test checks the master's blended video, both source textures and the incoming opacity on each node, and playback after the transition. |
| `rapid` | The master alternates play, pause and seeks, switches clips three times and issues three consecutive seeks. All players must pause on the last clip at 2.5 seconds and resume together. |

Each scenario starts fresh C-Play processes with loopback addresses, temporary working directories and dynamically chosen ports. The node windows render while hidden and the master window is moved offscreen. The launcher stops its child processes if a player fails or times out.

To exercise the 8K case, use a test build, a GPU that can encode and decode 8K HEVC and an FFmpeg build with `hevc_nvenc` support.

```sh
python tests/clusterplayback.py <player> <runtime-bin> continuous-sync --nvdec-8k <path-to-ffmpeg>
```

This generates two matching 7680×4320 HEVC copies with 90-frame GOPs and a 320×180 software-decoded master. All have 480 pictures at 30 fps. The test confirms NVDEC on each node and checks the frame markers from the input textures. Node windows are 1920×1080. A single host cannot test physical genlock. Reading textures back for this test can lower render throughput, so use separate runs without readback for performance measurements.

FFmpeg generates 30 fps clips with a frame number encoded in black and white bars. The `loop-sound`, `frame-offset`, `rejoin-loop` and `rejoin-shorter-sound` clips contain a silent AAC track. The master plays it with mpv's `null` output, so no audio device is needed. Each clip uses a different half of the image for its bars so the test can identify both clips during a dissolve. The test reads the bars from the OpenGL video textures and pairs samples using the machine's monotonic clock. On nodes it reads only layers submitted for that draw, since the decoder can prepare a texture before the layer appears.

The default limits allow 350 ms for commands to settle. During playback, at least 95% of paired samples must be within three frames, with a maximum difference of seven frames. `loop-check` and `slide-section` allow four frames, as nodes only seek when they are 100 ms or more away. In `rejoin`, the restarted node must stay within one frame of the first node from the first moving picture after catch-up. Paused pictures must stay within one frame of their starting position and within two frames of the master. In `slide-pause`, the test checks the pause flags, the stop position, exact agreement at the end of both pauses and continuity when playback resumes.

All loop tests allow up to 100 ms of error in each node's first observed frame after the wrap relative to the master. Only `frame-offset` subtracts a deliberate lead from the measurement. The three `loop-ahead` cases allow two frames more than the usual restart and drift limits because the copies end early. Set `CPLAY_PLAYBACK_MAX_LOOP_SKEW_MS` to change the base limit. A negative offset means the node restarted first.

Each player must leave its last frame within 150 ms. The repeated loop tests also reject gaps of more than 150 ms between samples, even if all players stall together. For a shorter copy, the speed check excludes only the time the node reports being paused, up to the duration of the missing frames per turn. Restart timing always uses the original timestamps. The master samples its latest rendered texture every 25 ms and nodes sample after drawing, so differences of a few milliseconds are subject to sampling error.

The targets write `<build-dir>/cluster-results.xml` and `<build-dir>/playback-results.xml` respectively. The latest logs, load reports and CSV traces for each scenario are in `<build-dir>/src/tests/<scenario>-traces/`. The rejoin test keeps the original node's trace as `node2-frames.csv` and the replacement's as `restarted-frames.csv`.

Each CSV row contains monotonic milliseconds, phase, zero-based frame number (`-1` for no readable picture), pause flag (also set while a node waits for the master), second clip contribution, video visibility and foreground visibility. The final three values are percentages. To repeat an individual scenario and see the measured differences without rebuilding, run

```sh
ctest --test-dir <build-dir> -C RelWithDebInfo -R cplay-cluster-loop-sync -V --repeat until-fail:3
```

### Comparing software and hardware decoding

On a release test machine with NVDEC and an FFmpeg build that includes `libx264`, run

```sh
cmake --build <build-dir> --config RelWithDebInfo --target check-playback-decoders
```

This runs `playback`, `loop-sync`, `loop-sound`, all three `loop-ahead` cases and all six rejoin cases first in software and then with NVDEC, using the same H.264 encoding settings. The build directory receives `cluster-h264-software.xml` and `cluster-h264-nvdec.xml`. Equal-length silent loops must play continuously in both modes. Keep both reports with the regular `check-cluster` results.

The default test clip uses MPEG-4 Part 2 and software decoding. Some GPU decoders fall back to software for this codec. For a matched comparison, use the same H.264 clips for both runs. This requires FFmpeg with `libx264`. The following PowerShell commands run the `playback` and `loop-sync` scenarios on one machine with software decoding and then NVIDIA NVDEC.

```powershell
$build = '<build-dir>'
foreach ($decoder in 'no', 'nvdec') {
    cmake -E env CPLAY_PLAYBACK_CODEC=h264 "CPLAY_PLAYBACK_HWDEC=$decoder" -- `
        ctest --test-dir $build -C RelWithDebInfo -R '^cplay-cluster-(playback|loop-sync)$' -V `
        --no-tests=error --output-junit "loops-$decoder.xml"
}
```

Set `CPLAY_PLAYBACK_HWDEC` to another mpv hardware decoder name if needed. When this variable is set, the launcher checks mpv's decoder messages on the master and both nodes. Missing confirmation or a fallback to software fails a hardware run. The settings apply only to the test processes.

Compare absolute restart offsets for synchronization and last-frame holds for pauses affecting all players together. Each run replaces the scenario traces, so copy them before the next run if you need the raw samples. Verify network timing, display scanout and audio separately on the target installation.
