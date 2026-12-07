# thinkin: a Logic-style DAW for Windows

thinkin is a music production app for PC laid out the way Logic users expect:
control bar and LCD on top, inspector on the left, track headers and regions in
the middle, and the mixer or piano roll at the bottom. The key commands are
Logic's, with Ctrl in place of Cmd. Projects move between thinkin and Logic
through formats both programs read and write.

![Tracks area](docs/arrange.png)

| Mixer (X) | Piano Roll (P) |
| --- | --- |
| ![Mixer](docs/mixer.png) | ![Piano roll](docs/piano-roll.png) |

## Getting it on your PC

Every push that changes `daw/` builds Windows x64 on GitHub Actions
("Build thinkin DAW" workflow). Download **thinkin-Windows-x64** from the run's
artifacts, unzip it, and run `thinkin.exe`. It is a single file with no installer.

Building yourself (Visual Studio 2022 with C++, CMake 3.22+, Git):

```
cmake -S daw -B build -A x64
cmake --build build --config Release
build\ThinkinDAW_artefacts\Release\thinkin.exe
```

CMake downloads JUCE 8.0.4 and LibAAF. The same steps work on Linux and macOS.

## Moving projects between Logic and thinkin

Logic's own `.logicx` format is private and undocumented, and it changes between
Logic versions. No other program can open it reliably. thinkin therefore moves
projects through the formats Logic already imports and exports:

| What | Logic → thinkin | thinkin → Logic |
| --- | --- | --- |
| Audio tracks | Export All Tracks as Audio Files → **Import > Logic Export Folder** | **Export > All Tracks as Audio Files** → drag into Logic at bar 1 |
| MIDI / instrument parts | Export Selection as MIDI File (same folder) | Written into the same export folder as one `.mid` |
| Tempo, signature, key, markers | From the MIDI file | In the MIDI file and `Project Info.txt` |
| Audio edits: region positions, trims, fades, clip gain, volume, pan | Export Project as AAF File → **Import > AAF File** | not yet (see below) |
| A `.logicx` copied from the Mac | **Import > Logic Project Package** (experimental) | – |

**Logic → thinkin, step by step**

1. In Logic: *File > Export > All Tracks as Audio Files*. Choose WAV, 24-bit,
   and a new folder.
2. Select the MIDI regions, then *File > Export > Selection as MIDI File* into
   the same folder.
3. Copy the folder to the PC. In thinkin: *File > Import > Logic Export Folder*.
   Tempo, time signature and key come from the MIDI file, and every audio track
   starts at bar 1.

For a session with edited audio, use *File > Export > Project as AAF File* in
Logic instead and *File > Import > AAF File* in thinkin. Clips keep their
positions, trims, fades and gain, and tracks keep their volume and pan.
Embedded audio is extracted into the project's `Audio Files` folder.

**thinkin → Logic, step by step**

1. *File > Export > All Tracks as Audio Files* (Shift+Ctrl+E). Every track,
   instruments included, becomes a WAV that starts at bar 1. The folder also
   gets one MIDI file with the instrument parts and a `Project Info.txt` with
   the tempo, signature and key.
2. In Logic: make a project at that tempo, drag all the WAV files into the
   Tracks area at bar 1, and use *File > Import > MIDI File* for the instrument
   parts.

**About the `.logicx` import.** It reads the tempo, signature, key and sample
rate from `MetaData.plist`, and the audio recorded into the package
(`Media/Audio Files`). Files are grouped into tracks by Logic's
`Name#01.wav` naming and placed by their record time stamps. MIDI, edits,
plugins and the mix live in Logic's binary `ProjectData` file, which this does
not read. The test fixture for this import was built to match the expected
package layout, not taken from a real Logic project. Treat it as a quick way to
pull audio off a Mac project, not as a full transfer.

## What is in this version

- **Tracks area**: audio and software-instrument tracks; regions with waveforms
  and note overviews; move (Alt to copy, between tracks too), trim either edge,
  split, join, repeat, mute, cut, copy, paste, nudge, transpose, delete; snap
  to bar, beat, 1/8, 1/16 or off; pointer, pencil, scissors and eraser tools
  (with Logic's T tool menu); cycle range and markers in the ruler;
  drag-and-drop of audio, MIDI, AAF files and folders; undo and redo.
- **Zoom**: horizontal zoom from the whole song down to single samples,
  vertical zoom for all tracks or one track at a time (drag a header's bottom
  edge), waveform zoom, zoom to fit, and Logic's zoom keys.
- **Inspector**: region gain, fades and quantize, plus the selected track's
  channel strip next to Stereo Out.
- **Mixer**: input or instrument slot, six audio effect slots, eight sends
  to 64 buses with Aux channel strips, output slot
  (Stereo Out or any mono or stereo interface output, with output channel
  strips), pan, fader with meters, mute, solo, record and input monitoring.
- **Piano roll**: draw, move, resize, delete and transpose notes, set velocity,
  quantize, and click the keyboard to hear notes.
- **Audio engine**: playback with cycle, metronome, audio recording to
  24-bit WAV (in `Audio Files`, named `Track#01.wav` like Logic, with latency
  compensation), MIDI recording from any MIDI input, and input monitoring.
  Audio runs through ASIO, WASAPI or DirectSound. Every input of a newly
  chosen interface is switched on, so a multichannel interface shows all of
  its inputs in the channel strips' input menus.
- **Instruments and effects**: a built-in polyphonic synth, and VST3 instruments
  and effects (*thinkin > Settings > Plug-in Manager* scans for them). Plugin state is
  saved with the project.
- **Projects**: saved as `<Name>/<Name>.thinkin` (JSON) with an `Audio Files`
  folder. Audio dropped in from elsewhere is copied into it on save.
- **Bounce**: mix to a 24-bit WAV (Ctrl+B).

## Multichannel interfaces (Behringer X18 / XR18 and similar)

Windows' own audio drivers usually give programs only the first two inputs
of a USB mixer. To record every channel:

1. Install the interface maker's ASIO driver (for the X18/XR18, Behringer's
   X-AIR USB driver from behringer.com) and restart the PC.
2. In thinkin: *thinkin > Settings > Audio and MIDI*, set **Audio device type** to
   **ASIO** and pick the interface. All of its inputs are switched on.
3. On each audio track, choose the input in the channel strip's input menu
   (Input 1 to Input 18, or a stereo pair).

**Sending tracks to other outputs** (monitor mixes, in-ears, playing tracks
live) works as in Logic. Click the **Output** slot of a channel strip and
choose *Stereo Out*, *No Output*, or *Output* > a mono output (Output 1 to 18)
or a stereo pair (Output 3-4 and up). Output 1-2 is the Stereo Out. Every
output in use gets its own channel strip ("Output 3-4", "Output 5") next to
the Stereo Out in the Mixer, with a fader, balance and mute, and the
inspector shows the selected track next to the strip it plays into.
Right-click the metronome button to send the click to its own output.
A bounce contains the Stereo Out only, as in Logic; *Export All Tracks*
still exports every track.

## Sends, buses and auxes

As in Logic: click an empty **Send** slot on a channel strip and choose a bus
(*Bus* > *Bus 1*...). thinkin makes an **Aux** channel strip that takes that
bus as its input, with its own effect slots, sends, output, pan, fader, mute
and solo. Drag the small knob in the send slot to set the level (Shift for
fine steps, double-click for 0 dB). The send menu also switches between
**Pre Fader** and **Post Pan**, and mutes the send. Choosing a bus in a
channel's **Output** slot sends the whole channel to that aux. Auxes appear
after the tracks in the Mixer; double-click an aux's name to rename it, and
click its input slot to change its bus. When nothing sends to a bus any more,
its aux is removed (undo brings it back). Soloing a track keeps the auxes it
feeds audible, and soloing an aux keeps its sources audible. An aux can feed
a higher-numbered bus but not its own or a lower one, so there are no
feedback loops.

## Headphones on a second device (Realtek next to an X18)

ASIO drives one interface at a time, so to hear thinkin on the computer's own
headphone jack while recording through an interface:

1. *thinkin > Settings > Audio and MIDI*, tab **Device 2 (Headphones)**: choose
   **Windows Audio** and the Realtek output.
2. Either click the **Stereo Out** strip's output slot and tick *Also play on
   Device 2*, for the whole mix, or pick *Device 2* > *Output 1-2* in any
   channel or aux strip's Output slot (a headphone cue mix from a bus, say).

thinkin keeps the two devices in step by resampling the second one very
slightly as their clocks drift, so there are no clicks. The second device
lags the interface by a few milliseconds, which is fine for listening but not
for monitoring while you play.

## Menus

The menu bar follows Logic's: **thinkin** (Logic's app menu: Settings, Key
Commands, Quit), **File** (with Movie, Import, Export and Bounce submenus),
**Edit**, **Track**, **Navigate**, **Record**, **Mix**, **View**, **Window**
(Open Main Window Ctrl+1, Open Mixer Ctrl+2, Open Piano Roll Ctrl+4, the
Movie window and MainStage) and **Help**.

## DMX lighting tracks

*Track > New DMX Lighting Track* makes a track whose regions hold lighting cues: one
lane per DMX channel (1-512), with points drawn in the **DMX Editor**
(double-click a DMX region, or *View > Show DMX Editor*). Values ramp between
points and hold after the last one, so a cue sits on the timeline like any
region: move, copy, split, loop and mute it.

- **DMX piano roll** (the editor's *Piano Roll* tab): every key is a
  **group of faders** (a look). Pick a key on the left, set the live faders,
  press **Store Faders** (or *Add Faders* to add channels), and name it
  (double-click the key). Then draw notes on that key: while a note plays,
  its group is on, and the note's velocity is its intensity. Groups belong to
  the track, so every region on it shares them; notes and lanes merge
  highest-takes-precedence. Hold a key on the left to see its look on the
  lights, and with the DMX track selected, play the keys on a MIDI keyboard
  to fire the looks live. *Lanes* is the per-channel view.
- Output: an **Enttec DMX USB Pro** (or a compatible "USB Pro" widget), picked
  under *thinkin > Settings > DMX Output...*. Windows sees it as a COM port once FTDI's
  **VCP driver** is installed (Device Manager > Ports should list "USB Serial
  Port (COMn)").
- Overlapping DMX tracks merge highest-takes-precedence; mute and solo work as
  on audio tracks. The editor's live faders override the timeline while you
  set a look up.

## Video tracks

*Track > New Video Track* (or *File > Open Movie...*, Ctrl+Alt+O), or drop a movie on the tracks area: each video
track shows thumbnails, and plays in sync with the playhead (scrubbing,
cycle and jumps included). Several video tracks can play at once:

- **Scoring to picture**: every video track has its **own movie window**,
  titled with the track's name, that you can move and size on its own. Close
  one and it stays closed until you double-click one of the track's regions,
  press *Show Movie Window* in its inspector, or choose *View > Show Movie
  Windows* (which shows or hides them all).
- **Live show screens**: in the track's inspector choose *Display 2*, *3*...
  and it plays full screen on that monitor or projector. Tracks on the same
  display stack, using their opacity.
- Movies are decoded with Windows Media Foundation (MP4/H.264, MOV, WMV,
  AVI...). The movie's own sound is not played; import it as an audio file
  if you need it.

## MainStage mode

*Window > MainStage Mode* (Ctrl+Alt+M) turns thinkin into a live rig, as in
MainStage. A **concert** holds **sets** and **patches**; each patch has its
own channel strips (software instruments, or audio strips that hear a live
input), and the project's tracks play behind them as backing tracks.

- **Layout** (*Window > MainStage > Layout*): place knobs, faders, buttons and
  the keyboard; right-click a control and choose *Learn Hardware Assignment*,
  then move a knob on your controller.
- **Edit**: the Patch List (+ for a new patch or set; right-click to rename,
  duplicate, delete or give it a program change number), the screen controls,
  the **layers** bar (drag the ends of a strip's bar to split the keyboard,
  right-click to transpose) and the patch's channel strips. Map a screen
  control to a strip's volume, pan or any instrument or effect parameter, the
  master volume, a DMX channel, Play/Stop, or Next/Previous Patch, for every
  patch or (*This patch only*) for one.
- Each patch can **set the tempo, jump to a marker and start or stop the
  tracks**, which is how a song's backing track starts when you pick its patch.
- **Perform**: full screen with the patch name large and the next patch shown.
  Arrow keys, the Next/Previous buttons or MIDI program changes step through
  the patches; notes you hold keep sounding (and release) on the patch you
  played them with. Esc goes back to Edit.

## Key commands

thinkin uses Logic's default key commands. On a PC, Command becomes **Ctrl** and
Option becomes **Alt**. Logic's Control key also becomes Ctrl, except where Logic
already uses Command with the same key; then it becomes **Ctrl+Alt** (Control-R,
Record Enable, is Ctrl+Alt+R because Ctrl+R is Repeat). Open
*thinkin > Key Commands > Edit Assignments* (Alt+K) to see every command or
change a key. Your changes are kept in `%APPDATA%\thinkin\KeyCommands.xml`.

**Transport**

| Key | Action | Key | Action |
| --- | --- | --- | --- |
| Space | Play or Stop | Shift+Space | Play from selection |
| R | Record | Numpad * | Record toggle |
| Numpad 0 | Stop | Numpad . | Pause |
| , / . | Rewind / Forward one bar | Shift+, / Shift+. | Fast rewind / forward |
| Return | Go to beginning | Alt+Return | Go to end of last region |
| / | Go to position | Ctrl+Home / Ctrl+End | Go to selection start / end |
| C | Cycle | K | Metronome |
| Ctrl+U / U | Locators by regions (rounded with U) | Ctrl+Shift+, / . | Move locators by cycle length |
| Ctrl+Alt+Shift+, / . | Halve / double cycle | | |

**Markers**

| Key | Action | Key | Action |
| --- | --- | --- | --- |
| Alt+' | Create marker | Alt+Backspace | Delete marker |
| Shift+' | Rename marker | Alt+, / Alt+. | Previous / next marker and set locators |
| Ctrl+Alt+C | Set locators by marker | Ctrl+Alt+, / . | Locators by previous / next marker |
| Numpad 1-9 | Go to marker 1-9 | Alt+/ | Go to marker number |

**Tracks and selection**

| Key | Action | Key | Action |
| --- | --- | --- | --- |
| Up / Down | Select previous / next track | Left / Right | Select previous / next region |
| Shift+Left / Right | Add or remove region from selection | Ctrl+A / Shift+D / Shift+I | Select all / Deselect all / Invert |
| M / S | Mute / Solo track | Alt+S | Clear solo (press again to bring it back) |
| Ctrl+Alt+R | Record enable track | Ctrl+Alt+I | Input monitoring |
| Ctrl+Shift+M | Mute off for all | Shift+Return | Rename track |
| Ctrl+Alt+A | New audio track | Ctrl+Alt+S | New software instrument track |
| Ctrl+D | New track with duplicate settings | Ctrl+Alt+Shift+D | ... and content |
| Ctrl+Backspace | Delete track | Shift+L | Select all inside locators |

**Editing**

| Key | Action | Key | Action |
| --- | --- | --- | --- |
| Ctrl+X / C / V | Cut / Copy / Paste (at the playhead, on the selected track) | Backspace or Delete | Delete |
| Ctrl+Z / Ctrl+Shift+Z | Undo / Redo | Ctrl+T | Split at playhead |
| Ctrl+Alt+T | Split at locators | Ctrl+J | Join MIDI regions |
| Ctrl+R | Repeat | Ctrl+M | Mute regions |
| Q | Quantize | Alt+Left / Right | Nudge by 1/16 |
| Alt+Up / Down | Transpose +1 / -1 | Alt+Shift+Up / Down | Transpose +12 / -12 |
| ; | Move region to playhead | Ctrl+G | Snap on / off |
| T or Esc | Tool menu (then T, P, E or I) | | |

**Zoom and view**

| Key | Action | Key | Action |
| --- | --- | --- | --- |
| Ctrl+Left / Right | Zoom horizontal | Ctrl+Up / Down | Zoom vertical (all tracks) |
| Ctrl+Alt+Up / Down | Zoom selected track | Ctrl+Alt+Backspace | Reset track zoom (add Shift: all tracks) |
| Z | Zoom to fit selection or everything (again to go back) | Ctrl+Alt+Shift+Z | Zoom to fit locators |
| Ctrl+= / Ctrl+- | Waveform zoom | Home / End | Page left / right |
| Page Up / Down | Page up / down | ` | Catch playhead on / off |
| I / X / P | Inspector / Mixer / Piano Roll | Ctrl+2 / Ctrl+4 | Open Mixer / Piano Roll |

**Files**: Ctrl+N new, Ctrl+O open, Ctrl+S save, Ctrl+Shift+S save as,
Ctrl+I import, Ctrl+Shift+I import audio, Ctrl+E export track, Ctrl+Shift+E
export all tracks, Ctrl+Alt+E export MIDI, Ctrl+B bounce, Ctrl+, settings.

With the mouse: Ctrl+wheel (or Alt+wheel) zooms around the pointer, and
Ctrl+Shift+wheel zooms vertically. Drag the bottom edge of a track header to
resize just that track; double-click the edge to reset it. The **W** button
zooms waveforms (right-click to reset). Zoom in far enough and audio is drawn
sample by sample.

Differences from a Mac, because Windows owns or lacks the key:

- Ctrl+Alt+Delete belongs to Windows, so track zoom reset is on Ctrl+Alt+Backspace only.
- PC keyboards send the same code for Return and numpad Enter, so numpad Enter is Go to Beginning, not Play.
- Go to Left / Right Locator (Logic: Control-Shift-, and .) would clash with
  Move Locators (Ctrl+Shift+, and .). It has no key, but you can give it one
  under Alt+K.
- Count-in (Shift-K) is not in thinkin yet.

## Not done yet

- **AAF export** (thinkin → Logic with edits intact). Stems plus MIDI carry
  everything across today, but each track arrives as one long file rather
  than separate regions.
- Automation, tempo changes within a song, flex time, a
  loop and sample browser, and Logic's built-in instruments and effects.
- Audio files are loaded into memory, so very long projects use a lot of RAM.
- The app has been built and run on Linux here. The Windows build is made by
  CI, but this version has not yet been tried by hand on a Windows machine
  with real audio hardware.

## Tests

`ThinkinTests` (built alongside the app) checks the parts that need no screen:
undo, project save and load (plugin state included), MIDI round trips, stem
export and re-import, mix bounce, the plist reader, the `.logicx` reader
against a fixture, and AAF import against LibAAF's sample files (clip positions
compared with LibAAF's expected output). The app also has a screenshot mode used
by CI: `thinkin --screenshot out.png --view mixer` (add `--exercise` to run the
editing commands on a demo song first).

## Licences

thinkin is built on [JUCE](https://juce.com) (AGPLv3 or a commercial licence)
and [LibAAF](https://github.com/agfline/LibAAF) (GPL-2.0-or-later). If you
distribute thinkin builds, the AGPLv3 applies unless you hold a JUCE commercial
licence. Build with `-DTHINKIN_WITH_AAF=OFF` to leave LibAAF out. The Windows
build uses Steinberg's [ASIO SDK](https://www.steinberg.net/asiosdk) under its
GPL-3.0 option; build with `-DTHINKIN_WITH_ASIO=OFF` to leave it out. ASIO is
a trademark of Steinberg Media Technologies GmbH.
"Logic" and "Logic Pro" are trademarks of Apple Inc. thinkin is not affiliated
with Apple.
