# Handoff: Kevin's MIDI Captain + MPC (from a Claude chat, Dec 19 2026)

Repo: `millennialsbandvb-max/ai`, branch `claude/mpc-live-2-vst2-t2fz7v` (folders `midicaptain/`, `looper-mpc/`, `quadrig-mpc/` = 0dd Rig).
The attached `code.py` and `config.py` are what is **on the controller now**. They supersede `midicaptain/` in the repo
(that copy is older). Commit them into `midicaptain/` first.

## 1. The MIDI Captain's state (works on the device: screen, lights, switches, MIDI out)

- **Firmware:** Paint Audio's FW5.0 was replaced with Paint Audio's recovery file `midicpPico.uf2`, which is stock
  **Adafruit CircuitPython 7.3.1** (2022-06-22, board `raspberry_pi_pico`). Flashed via RPI-RP2 (1200-baud touch on the
  CDC port). FW5.0's drive contents are backed up in `Desktop\MIDI Captain backup`; FW5.0 itself comes from paintaudio.com.
- **Drive:** CIRCUITPY shows as **D:** on Kevin's Windows PC. It also holds `mpc-looper-transport.txt` (303 KB, not
  written by the chat; origin unknown, left alone).
- **lib/** (pure .py, chosen for CircuitPython 7): `neopixel.py` 6.3.21, `adafruit_pixelbuf.py` 2.1.0,
  `adafruit_st7789.py` 1.5.18 (displayio.Display), `adafruit_display_text/__init__.py` + `label.py` 2.28.3.
  CircuitPython 7 has no `display.root_group`, so code.py falls back to `display.show(group)`.
- **Hardware pins** (PySwitch `pa_midicaptain_10.py`): switches top 1/2/3/4/UP = GP1/25/24/23/20, bottom A/B/C/D/DOWN =
  GP9/10/11/18/19; NeoPixels GP7 (3 per switch); DIN MIDI TX GP16; ST7789 240x240 on SPI1; **wheel encoder GP2/GP3
  (divisor 2), wheel push GP0**. MIDI goes out on USB and 5-pin.

## 2. What the program does now

The wheel turns pages (push = back to the first page). UP and DOWN are ordinary switches.

**SONGS page** (first): the top row picks a "song" (sends Program Change, ch 1) and the bottom row follows it.
Screen: white text; the background is the song's colour at 60% (`BG_LEVEL`); the song name big in the middle.

| Song (PC) | Colour | Top row 1 2 3 4 UP | Bottom row A B C D DOWN |
|---|---|---|---|
| DRUMS (0) | purple | Drum Bass Gtr **TC** **Open Hat** | Rec, Start, Kick, Snr, Hat |
| BASS (1) | cyan | Drum Bass Gtr Keys Vox | Rec, Play, Start, Stop, Undo/Redo |
| GUITAR (2) | green | same | same |
| KEYS (3) | orange | same | same |
| VOICE (4) | pink | same | same |

- Rec / Play / Start / Stop: **MMC** (`F0 7F 7F 06 cc F7`: 06 Record strobe, 03 Deferred Play, 01 Stop). Start = Stop,
  Locate 00:00:00:00 (`F0 7F 7F 06 44 06 01 00 00 00 00 00 F7`), Play. MPC needs Preferences > MIDI/Sync: input on,
  Receive MMC. **Start (Locate) is unconfirmed on the MPC.**
- Kick / Snr / Hat / Open Hat: **Note On while held, Note Off on release**, ch `NOTE_CHANNEL` 1. Pads via `PAD_MAP`
  ("classic" MPC map A01 37, A02 36, A03 42, A04 82; or "chromatic" from C1). Kick A01, Snr A02, Hat A03, Open Hat A04.
- Undo/Redo (DOWN, songs 2-5): **cycles**. Shows Undo (purple) and sends CC 110, then shows Redo (yellow) and sends
  CC 111. Any other switch or a song change resets it to Undo. These are MPC Looper CCs.
- TC (Drums, top 4): **CC 91 = the remote's shortcut 3**, where Kevin recorded Timing Correct. **Does not work; see 3.**
- LED colours (bottom): Drums red / green / white / yellow / orange; songs 2-5 red / green / white / dark blue / purple.

**Other pages** (wheel): MPC (MMC transport + mute CCs 101-105 for MIDI Learn), LOOPER (CC 106-113), RIG (0dd Rig
CC 25/24/26/20 + 81-84), FX + MPC (86/87/85/114 + shortcuts 89-92). Unchanged from the repo except the 5-column screen.

**config.py kinds:** press, toggle, step, mmc, mmc_start, pc, note, undo (cycling). A songs page is a dict with
`programs`, `names`, `labels`, `colours`, `bottom` {program: {switch: spec}, "default": {...}}; a song's set may also
list top switches (Drums' 4 and UP). Testing: a stand-in harness (mocked board / usb_midi / displayio) pressed every
switch and checked the MIDI bytes; worth turning into `midicaptain/pc_test.py`.

## 3. Open bug: remote shortcuts don't fire (MPC firmware side)

Kevin recorded Timing Correct into shortcut 3 with the remote's Learn buttons dialog. Pressing TC (CC 91 value 127,
ch 1, over USB from the MIDI Captain) does nothing. CLAUDE.md says: CC 89-92 (any channel, rising past 64) ->
`extmidi.c` writes the digit to `/tmp/mpc-shortcut` -> mpc-remote replays `/data/mpc-remote/shortcut<n>`; tested
offline only ("device-untested"). Check in order: does the shortcut file exist and replay when triggered by hand;
does extmidi.c see the MIDI Captain's USB MIDI port (`/tmp/mpc-buttons.log` names the raw inputs MPC opens); does the
FIFO write reach mpc-remote.

## 4. Kevin's pending MPC request (asked in chat, meant for Code)

Revamp MPC Looper (`looper-mpc/`, upstream MPC-Looper 0.7.12): **only 2 loop tracks**, and an **RC-600-style display on
the MPC**: each track a ring of segments, one per bar of the loop, lighting as it plays (red rec, amber dub, green
play). Notes from the chat: the engine supports 2 slots, but the skin and footswitch assume 4 (Cycle should go 1 > 2 > 1).
The skin is image filmstrips from `tools/make_skin.py`, and each strip has a 16384 px height limit, so a ring needs
several strips or a small size. Building firmware needs Akai's `MPC-3.11.0-Gen1-update.img`; Kevin has it in his
Downloads.
