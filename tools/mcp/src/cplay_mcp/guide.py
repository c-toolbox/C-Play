# SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

"""The texts of the tool get_format_help, for what is too long for the descriptions of the tools."""

LAYERS = """\
LAYER TYPES
Image, PDF, Video, MultiVideo (*.cplaymulti), Audio, Shader (C-Play 2.5): source is a file. The nodes need it at the same place too.
Text: text, font, font_size, color, align. Characters that the font lacks are left out: use a picture for emoji, arrows and symbols.
  C-Play 2.4 leaves out all letters outside ASCII, such as å, ä and ö.
Web, Stream, YouTube, WebRTC (WHEP): source is a URL. NDI, OMT, Spout: source is the name of the sender.
Control: a command to C-Play itself when the slide is shown, see get_format_help control.
REST: an HTTP request when the slide is shown. properties: url, method (0 GET, 1 POST, 2 PUT, 3 DELETE, 4 WS, 5 WSS), parameters
  (a string with a JSON array of {"name", "value"}).
TCP: a command that is set up in C-Play. properties: tcpCommandId.
DirectShow, Capture, NodeStream: depend on the hardware of the venue. Add them in C-Play.

PROPERTIES (raw keys of the file, only when needed)
All: locked, flipY, eye_mode (left, right, both), existOnMasterOnly, receiveOnNodesOnly, roi [{enabled, xpos, ypos, width, height}] with
  0 to 1, postEffects, timelineKeyframes (needs hasTimeline of the slide), textureDuplicateCount, textureDivisionMode.
Web: width, height (pixels of the page, default 2048 x 2048), maxFps, slideStepKeys (next and previous slide press keys in the page first).
Text: width, height (pixels of the drawing; set to fit the text by themselves).
Video, Audio, Stream, NDI: audioId, audioToMaster, jackAudio, audioMapping, spatialAudio.
Shader: width, height, shaderSpeed, shaderRestart, shaderInputs {name: value}, shaderSound, shaderEffect, shaderTargets, shaderReduction.
mpvOptions, noSignalImage and passwords can only be set in C-Play.
"""

PLACEMENT = """\
MAPPING
dome: a round fisheye picture (square file) covers the whole dome. The front is at the bottom of the picture, the zenith in its centre.
sphere: a 360 x 180 degree panorama (2:1 file) all around. sphere-eac: the same as a cube map. pre-split: every node shows the picture as it is.
plane: a flat picture that hangs in the dome or room, at a placement.
A picture without mapping and placement gets dome when it is square, sphere when it is exactly 2:1, and plane otherwise. For stereo pictures
the size for one eye counts. A square logo needs mapping plane, or it fills the dome.

PLACEMENT OF PLANES
azimuth: degrees around the audience. 0 is the front, 90 right, -90 left, 180 behind. elevation: degrees above the horizon, 90 is the zenith.
distance: cm from the centre. Usually the dome radius, which is the venue's default. All planes face the centre.
height or width in cm: give one, and the other follows the picture. Both together can distort it.
How large something looks: a width of W cm at a distance of D cm covers 2 * atan(W / 2 / D). In a dome of 7.4 m radius, 740 cm wide is 53
degrees, 400 cm is 30 degrees, and 130 cm is 10 degrees.
Without values, the venue's default is used, typically 740 cm high in front at 39 degrees elevation, so two such layers cover each other.

GOOD PLACES IN A DOME
Most audiences look at the front, between 10 and 60 degrees elevation. Example of a slide: title at elevation 55, picture (height 400) at
elevation 28, text at elevation 5. Side by side: azimuth -30 and 30 with 400 cm wide pictures. All around: azimuth 0, 90, 180 and -90.
Text: a font_size of 120 for titles and 80 for text gives letters of about 40 and 28 cm, when no height is given. One line of text takes
three times the letter height, and each further line 1.6 times.
On a flat screen or power wall, azimuth and elevation 0 with horizontal and vertical offsets are easier.
"""

EFFECTS = """\
Without effects, the layers of a slide fade in and out together with the slide. Effects are only needed for something else.

phase in plays when the slide is shown, phase out when it is left. Within a phase the effects play in one sequence over all layers of the
slide: in the order of the list, unless order says something else.
start: with_previous = together with the effect before it. after_previous = when that is finished. on_click = at the next "next slide"
command, such as revealing one point after the other. In phase out, on_click acts as after_previous.
delay_ms is counted from there. duration_ms is 500 when left out, for particles 1500.

PRESETS
appear: at once. fade. fly and float: from the side in direction (float: shorter, and fading). zoom, spin: grows, or turns while fading.
wipe (direction), iris, clock, dissolve: uncover the layer with a moving edge, softness 0 to 1.
particles: the picture is put together from, or falls apart into, particles.
move: moves a flat layer to another placement. It does not show or hide the layer, and the layer stays there on the next slides that keep it.

EXAMPLES
Points that come one by one: give each Text layer {"preset": "fade", "start": "on_click"}.
A picture that flies in after the title: {"preset": "fly", "direction": "right", "start": "after_previous", "duration_ms": 1000}.
A kept layer can have its own effects on each slide that shows it: update_layer with its number on that slide and only effects.
Layers of the master slide have no effects.
"""

CONTROL = """\
A Control layer operates C-Play when its slide is shown. operation and parameter (always a text):

Play, Pause, Stop, Rewind: no parameter. Stop and Rewind pause at the start.
Seek: seconds to jump, also negative. SetPosition: seconds. SetSpeed: 1 is normal. SetVolume: 0 to 100.
LoadFromPlaylist, LoadFromSections, LoadFromAudioTracks, LoadFromSlides: the name of the item, or its number, which here starts at 0 for the
  first. Use names: C-Play does not change the number when the list is changed.
SetSlideVolume: "slide:level", such as "2:50". FadeSlideVolumeDown, FadeSlideVolumeUp: the slide, by name or number from 0; -1 is the master.
FadeVolumeDown, FadeVolumeUp, FadeImageDown, FadeImageUp: the main volume and main video. SetSyncVolumeVisibilityFading: true or false.
SpinPitchUp, SpinPitchDown, SpinYawLeft, SpinYawRight, SpinRollCW, SpinRollCCW: true starts and false stops. OrientationAndSpinReset.
RunSurfaceTransition. SetBackgroundVisibility, SetForegroundVisibility: true or false. SetBackgroundMode: image or color.
SetBackgroundColor: #RRGGBB. SetNodeWindowsOpacity: 0 to 1.

Example: a slide that starts a video of the playlist has {"type": "Control", "operation": "LoadFromPlaylist", "parameter": "Stars"}. The
main video is behind the slides, so it is only seen where no layer covers it, and with C-Play's Auto Play on it starts by itself.
"""

SLIDES = """\
Layers: the first in the list is in front, the last at the back. Backgrounds come last.
Master slide: its layers are there all the time. They lie behind the main video and fade with it, or with in_front above all slides, such as a
logo. Slide layers lie above the main video.
keep_for_slides: a layer stays on for that many slides after its own, without fading, such as a background for a chapter. "all" keeps it to the
end. The following slides then list it too, behind their own layers when it was at the very back, and otherwise in front of them. move_layer
changes its place on one slide.
A layer that is kept is stored once, on its first slide. When that slide is removed, the layer is gone from the others as well.

Slides are changed with next and previous, by a presenter or clicker, unless auto_advance_seconds is set (C-Play 2.5).
notes are shown in C-Play's presenter view.
hasTimeline (with timelineDuration and timelineOutroStart in ms) is for keyframe animations, which are easier to make in C-Play itself.
"""

TOPICS = {"layers": LAYERS, "placement": PLACEMENT, "effects": EFFECTS, "control": CONTROL, "slides": SLIDES}
