# Effects we made: handoff for porting to HeadRush

This repository (github.com/millennialsbandvb-max/ai, branch `claude/mpc-live-2-vst2-t2fz7v`) holds everything we built
for an Akai MPC Live II. This file lists every effect of ours and where its code is, for a Claude porting them to a
HeadRush.

## For the Claude doing the port

- Read `CLAUDE.md` (the full project handoff: history, every design decision, the user's preferences) before changing
  anything. The user wants short, plain answers.
- **Check first how custom code can run on the user's HeadRush model.** Don't assume the MPC's way works there: the
  MPC loads Linux VST2 plugins through its JUCE host, which is how all of this runs.
- The sound code is our own plain C (C++ only for NAM), with no MPC dependency. What is MPC-specific: the VST2 wrapper at the
  bottom of each plugin file (`VSTPluginMain`, dispatcher, parameters), the touchscreen pages (`page/`, `layout.conf`,
  TUI.json skins), `tools/picklist.h` (MPC list pages), `tools/direct_midi.h` (ALSA MIDI inside MPC) and everything in
  `mpc-remote/` and `nam-mpc/firmware/`. Keep the DSP, replace those.
- Shared DSP: `vocal-mpc/src/vocal_core.h` (biquads, FDN reverb, YIN pitch tracker, scales/chords, TD-PSOLA voice
  shifter, parameter table). Most effects below include it.
- Every plugin has a test in its `test/` folder (built by `./build.sh host`) that plays signals through it and checks
  the result; reuse them to confirm a port sounds the same.
- Safety rules every effect follows (keep them): clean NaN/inf from the input, reset if the output goes bad or past
  +36 dB, cap output at +12 dB, every feedback loop saturates and stays under unity.
- Names are near-misses of real pedals for the user's personal use (Blackhol3, P0G3, Klone...); the sounds are ours.

## Multi-effect plugins

**Duo FX**: `duofx-mpc/src/duo_fx.c` (table `ALGOS[]`, one shared engine). Two slots, series or parallel, each one of
the 59 algorithms below, 8 knobs + Mix each. 655 presets (`src/presets.h`, made by `presets/make_presets.py`, some from
the user's real H90 backup) and 24+69 two-slot programs. MIDI CCs 80-88. Test `test/duo_test.c`.

**Delay**

- Band Delay: Repeats through a swept resonant band, can be pitched
- Bouqet Delay: Bucket-brigade: dark, chorused, saturating repeats
- Digital Delay: Clean, exact repeats
- Ducked Delay: Repeats duck while you play, swell up in the gaps
- FiltrPong: Repeats bounce L-R through sweeping resonant filters
- HeadSpce: Tape echo with three playback heads
- Mod Delay: Delay with a modulated, chorusing line
- MultiTp: Up to 10 taps: even, speeding up or slowing down
- Reverse: The input played backwards, then repeated
- Tape Echo: Saturating tape loop with wow, flutter and hiss
- UltraTp: Up to 32 taps: rhythms, smears, reverbs, textures
- Vintage Delay: Early digital delay: fewer bits, lower sample rate

**Distortion**

- Aggravat3: Fuzz with an octave up, tremolo and envelope filter
- CrushStatn: Drive into compression, with power-supply sag
- PtchFuzz: Fuzz on two pitch-shifted voices, with a delay
- Sculpt3: Lows and highs driven separately, then blended
- DrivPdls: 25 drive and fuzz pedals, classic and boutique
- WeedWackr: Mid-hump overdrive in the classic green-pedal style

**Pitch**

- Crystalz: Reversed, pitch-shifted delays into a reverb
- Diatonik: Two voices that follow your notes in a key and scale
- H91O: Early rack harmonizer: raw splices, delay, feedback
- HarModulatr: Two shifted voices with pitch vibrato and delay
- HarPeggiatr: Steps a shifted voice through a pattern in your key
- MicroPtch: Slightly detuned, delayed copies for width
- Octaver: Octaves below and above your playing
- P0G3: Polyphonic octaves: 2 down, 2 up, detune, filter, swell
- PitchFlx: Bend between two intervals (a Q-Link makes a pedal)
- PolyFlx: Two voices bending in opposite directions
- Polyphny: Two independent pitch voices for chords
- PolySynt: A synth voice that follows the note you play
- PrismShft: A pitch sequence of four steps, with delay
- Quadravx: Four voices in key (Unison on voice 4: off)
- Resonator: Four tuned resonators ringing on a chord
- VocalShft: Shifts a voice and pulls it towards the scale
- VocalTun: Tunes a voice or instrument to the key and scale

**Modulation**

- Chorus: Three voices of modulated delay
- Flanger: Short swept delay with resonance
- Tremolo: Level modulation, smooth to choppy, mono to panning
- Phaser: Swept allpass stages with feedback
- Even-Vib3: Photocell phase-shifter wobble, chorus or vibrato
- InstFlangr: Tape-style flanging that can pass through zero
- InstPhasr: Smooth multi-stage studio phasing
- TricraChrs: Three BBD voices, ensemble wobble and shimmer

**Reverb**

- Hall: Large, smooth concert hall
- Room: A small to medium room
- Plate: Bright, dense plate
- Spring: Amp-style spring tank, drip and all
- ShimmrVerb: Reverb whose tail climbs in pitch
- Blackhol3: Enormous dark space; full Decay holds forever
- SP2O16: 80s studio reverb: early reflections, smooth tail
- MangldVerb: Reverb pushed into distortion
- TremoloVrb: Reverb with a pulsing tremolo
- Wormhol3: A heavily bent, pitch-warping space

**Granular**

- CosmicWb: Two pitched grain voices, reversing and feeding back
- Glitch: Stutters, clock jumps and bit-crushing at random
- GrainMd: Grain delay moved by four slow LFOs
- Stutter: Catches a slice and repeats it, with tape-stop

**Dynamics**

- Compressor: A compressor pedal: six kinds, from squashy to clean

**Tone**

- Acoustic Sim: Makes an electric guitar sound like an acoustic one

DrivPdls' 25 pedals (table `PEDAL_DEFS`): Tube Scrmr, Klone, Rodent, Big Muf, Fuz Face, Blues Drvr, DS-l, Timmie, 0CD,
Guvnr, Kng o Tone, Mornin Glo, Jan Rae, Zendrv, Swt Honey, BeeBee Pre, EP Boostr, 0DR-l, Sun Set, C0T5O, Hny Bee, Plumz,
Bonzai (9 TS voices), Plexi Drv, Brothrs.

**Ambient Lab**: `ambient-mpc/src/ambient.c` (table `MACHINES[]`). 11 machines, 8 knobs each, Hold (freeze),
15 presets per machine. Test `test/ambient_test.c`.

- Mikrocosm: Granular looper: 44 effects (11 kinds x A-D) of loops, grains, glitches, arps
- Moodd MK2: Wet channel (reverb, delay, slip) beside an always-listening micro-looper
- Partikle: Granular delay: eight ways to scatter, pitch and reverse grains
- Tensr: Tape time: varispeed, reverse, stretch, stutter
- NiteSky: Shimmer reverb through a sequenced, resonant filter
- Cloudbrst: Huge ensemble reverb that swells into pads
- Polym00n: Cascading modulated delays, phaser and flanger in repeats
- Hedr4: Three pitch-shifted voices in a rhythmic delay, in key (a scale) or free
- Aftrneath: A swarm of short delays smeared into a strange reverb
- Rainbow Mchn: A pitch shifter that warbles, smears, tracks badly
- Data Korrupt: Square-wave synth on your notes, with subharmonics

**0dd Rig** (Quad Rig): `quadrig-mpc/src/quad_rig.c`. A full board: six slots (any Duo FX algorithm or Ambient Lab
machine) + a NAM amp at any position. 78 factory rigs + Live bank + the user's setlist banks (Hoochie Daddy A-G,
Maskarade) in `src/rigs.h` / `src/rigs_setlist.h` (made by `setlist/make_setlist.py`). Rig CCs 20-26. The best
starting point for a HeadRush-style rig. Test `test/quad_test.c`.

**Chr0ma Console**: `chroma-mpc/src/chroma.c`. Four modules in series, five effects each + Amount / Tweak:
Character (Drive, Sweeten, Fuzz, Howl, Swell), Movement (Doubler, Vibrato, Phaser, Tremolo, Pitch), Diffusion
(Cascade, Reels, Space, Collage, Reverse), Texture (Filter, Squash, Cassette, Broken, Interference); Tilt,
Sensitivity, Mix, 16 programs. Test `test/chroma_test.c`.

## Single effects

- **NAM MPC** (amp modeller): `nam-mpc/src/nam_mpc.cpp`, Neural Amp Modeler (A2 models only; NAM's own code is MIT,
  sources in the repo-root zips) + IR cab, gate, Bass/Middle/Treble/Presence, Size (capped 49%).
- **Tri Chorus**: `trichorus-mpc/src/tri_chorus.c`. Three bucket-brigade voices panned L/C/R, chorus/vibrato, shimmer.
- **Enz0 X** (guitar synth): `enzo-mpc/src/enzo.c`. Mono / Poly / Arp from your playing (fast pitch tracker
  FastTrack), filter with envelope, mod, delay, reverb, 16 programs. Tests `test/enzo_test.c`, `test/track_test.c`.
- **Ergo EUB**: `ergo-mpc/src/ergo.c`. The user's HeadRush "Ergo" upright-bass rigs rebuilt (comp, 12-band EQ, two halls, NAM
  amp), six programs. Came from HeadRush, so it maps back directly.
- **31 Smashly**: `eq-mpc/src/graphic_eq.c`. 31-band graphic EQ with HPF/LPF.
- **X-Para EQ**: `eq-mpc/src/para_eq.c`. Console channel EQ (low cut + 4 bands).
- **Fairchyld 670**: `eq-mpc/src/fair_comp.c`. Vari-mu compressor.
- **VoxLive 3X**: `vocal-mpc/src/voxlive.c`. Vocal harmonizer, 4 voices, scale or MIDI chords, double, 21 styles.
- **HedRush Harmony**: `vocal-mpc/src/rush_harmony.c`. 2-voice key/scale harmonizer.
- **Vocal Rack**: `vocal-mpc/src/vocal_rack.c`. Gate, EQ, de-ess, comp, tune, double, delay, reverb, 17 presets.

## Not effects (MPC only; skip for HeadRush)

thinkin DMX and Light Show (DMX lighting, `dmx-mpc/`), TONE3000 downloader (`t3k-mpc/`), SFZ MPC sampler
(`sfizz-mpc/`), MPC Browser, the browser remote (`mpc-remote/`), MIDI Captain program (`midicaptain/`), GM drum kit.
MPC Looper and MPC DJ are other people's projects we ported (`looper-mpc/`, `mpcdj-mpc/`).
