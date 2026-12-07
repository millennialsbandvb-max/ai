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
  split, repeat, mute, delete; snap to bar, beat, 1/8, 1/16 or off; pointer,
  pencil, scissors and eraser tools; cycle range and markers in the ruler;
  drag-and-drop of audio, MIDI, AAF files and folders; undo and redo.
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
  and effects (*Settings > Plug-in Manager* scans for them). Plugin state is
  saved with the project.
- **Projects**: saved as `<Name>/<Name>.thinkin` (JSON) with an `Audio Files`
  folder. Audio dropped in from elsewhere is copied into it on save.
- **Bounce**: mix to a 24-bit WAV (Ctrl+B).

## Multichannel interfaces (Behringer X18 / XR18 and similar)

Windows' own audio drivers usually give programs only the first two inputs
of a USB mixer. To record every channel:

1. Install the interface maker's ASIO driver (for the X18/XR18, Behringer's
   X-AIR USB driver from behringer.com) and restart the PC.
2. In thinkin: *Settings > Audio Settings*, set **Audio device type** to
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

1. *Settings > Audio Settings*, tab **Device 2 (Headphones)**: choose
   **Windows Audio** and the Realtek output.
2. Either click the **Stereo Out** strip's output slot and tick *Also play on
   Device 2*, for the whole mix, or pick *Device 2* > *Output 1-2* in any
   channel or aux strip's Output slot (a headphone cue mix from a bus, say).

thinkin keeps the two devices in step by resampling the second one very
slightly as their clocks drift, so there are no clicks. The second device
lags the interface by a few milliseconds, which is fine for listening but not
for monitoring while you play.

## Key commands

| Key | Action | Key | Action |
| --- | --- | --- | --- |
| Space | Play / Stop | R | Record |
| C | Cycle | K | Metronome |
| Return | Go to beginning | , / . | Back / forward one bar |
| I | Inspector | X | Mixer |
| P | Piano Roll | Esc | Pointer tool |
| M / S | Mute / Solo track | Alt+R | Record-enable track |
| Ctrl+T | Split at playhead | Ctrl+R | Repeat regions |
| Ctrl+M | Mute regions | Ctrl+U | Cycle to selection |
| Ctrl+Alt+A | New audio track | Ctrl+Alt+S | New instrument track |
| Ctrl+Z / Ctrl+Shift+Z | Undo / Redo | Ctrl+B | Bounce |
| Shift+Ctrl+E | Export all tracks | Shift+Ctrl+I | Import audio |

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
