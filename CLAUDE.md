# MPC Live II custom firmware: handoff

This repo builds a custom firmware for the user's **Akai MPC Live II (Gen1, 32-bit ARM)**: their Hakai 3.10.0 image
(a modded MPC OS 3.10.0; earlier builds were on Hakai 3.9.1) plus open-source VST2 plugins with touchscreen pages, and a browser remote. MPC OS's built-in
JUCE host loads Linux VST2 `.so` files listed in `MPC.settings`; we install the plugins into the image and a boot
service adds their entries. All of it has been tested on the user's MPC.

## Working with the user

- **USB only.** They can't reach the MPC's shell, so every change ships as a **whole firmware image**, installed
  with the normal MPC USB update. They don't use SSH.
- **Deliver the whole image** (`MPC-3.10.0-Gen1-update.img`, ~196 MiB) with SendUserFile, plus its size and
  SHA-256: that works since the user moved to Max (Oct 2026). The 7 pieces `build_firmware.sh` also writes
  (`.part1` to `.part7`, under 30 MiB each, joined by the user) are the fallback if a whole-file send fails.
- **MPC OS 3.11 (Dec 2026, the user's ask: "update firmware to the new 3.11 with all of our new stuff, forget our pitch
  to midi, they have that built in"):** the base can now be Akai's official image, no Hakai:
  https://cdn.inmusicbrands.com/Software/SM11PD26AMB/MPC-3.11.0-Gen1-update.img (168,862,696 bytes, SHA-256
  `f9297e37fe2e29cf067073cf6ffe360010c96adc889afdbf8896a7132e34e685`; the release notes are in the same folder).
  `tools/build_firmware.sh <that img> <out>` builds it (AZ01 container: version from the file name; patch_image.sh's
  AZ01 branch). Its rootfs has ~21 MB free, so patch_image.sh packs /usr/bin/MPC with `upx -9` (3.11 ships it unpacked,
  119 -> 54 MB; 3.10's was packed the same way and ran on the user's MPC; upx -d of the copy must equal the original;
  packed and unpacked run the same under qemu up to the display). Akai's `az01-image --verify` (run under qemu from
  the image's own sysroot) says "file corrupt" unless the compressed rootfs is a multiple of 8 bytes: patch_image.sh
  changes a filler file (/usr/lib/nam-mpc/.align) and packs again until it is. 3.11's launcher sets no LD_PRELOAD, so
  mpc-launch exports it in the environment (Hakai's launchers still get the sed copy). Pitch to MIDI (p2m-mpc) is out
  of the build; our add-on's MIDI port is now "Other Things MIDI" (thinkin DMX's Hue CC Knob). No Hakai extras on
  3.11 (mouse cursor, its driver). fw311 = the first 3.11 image (MPC upx-packed, no HAKAI); device-untested.
  **3.11 + HAKAI, no dual boot** (the user: HAKAI supports 3.11, "i do not want dual boot"; fw311h): HAKAI
  (github.com/medampire/HAKAI, closed source; Gen1 package HAKAI_Gen1_MPC_<date>.zip from its releases, ~780 MB: drive
  root autorun.sh, Launchers/, Hakai/ with hakai-autorun-gen1.sh = its boot-menu selector (stops acvs, draws to fb0)
  and hakai-deploy-gen1.sh = the mode step (2 = full: stages into /run, writes /run/systemd/system/acvs.service.d/
  zz-hakai-gen1.conf Environment=LD_PRELOAD=customBufferSizeMPC, mpcStream, hakai_driver, mpc_cursor_devmode,
  hakai_vnc_capture_v1, hakai_menu_gen1, hakai_fileopen; daemon-reload; restarts MPC; restores its SSD copy of
  MPC.settings in mode 2)). Its add-ons read /proc/self/exe's ELF (.dynsym) and mpc_cursor checks MPC's SHA-256, so MPC
  must be Akai's exact file at /usr/bin/MPC: build_firmware.sh's AZ01 path sets MPC_KEEP=xz (patch_image.sh
  keep_mpc_xz): /usr/lib/other-things/MPC.xz (xz -9e, CRC32; busybox xzcat unpacks it, qemu-checked) + .sha256 + .size,
  /usr/bin/MPC = nam-mpc/firmware/az01/MPC (a script), other-things-mpc.service (before acvs) runs az01/mpc-unpack.sh:
  unpack once to /data/other-things/MPC (else /run, /tmp; SHA-checked, .ok marker) and mount --bind it over
  /usr/bin/MPC. az01/hakai-boot.sh (other-things-hakai.service, after acvs + nam-mpc.service): finds the drive with
  Hakai/ ("MPC SSD" first), refreshes Hakai/usr/Hakai/MPC.settings from the settings in use, writes launcher-mode 2
  (NOT .appchoice: that path calls hakai-syscontrol-ctl SAVE_SETTINGS through HAKAI's driver, not running at a fresh
  boot, fatal) and runs hakai-deploy-gen1.sh; a file hakai-off at the drive's top skips it. The drive's root autorun.sh
  (HAKAI's) must be deleted, or MPC's ScriptRunner asks and shows HAKAI's menu. Device-untested. The user tried it:
  "no good" (no details); HAKAI's 3.11 notes (12-15 release: 3.11.x official firmware only; started from 3.11's menu
  tile = Launchers/ -> the drive root autorun.sh -> selector -> Option 2; Enhancements > "Unverified controller
  scripts" on; drive "MPC SSD", exFAT) say keep autorun.sh. Then "rewrite it without the drive bs, operate like the old
  firm updates": **no drive needed** (fw311d): hakai-boot.sh downloads HAKAI's Gen1 release itself on the first boot
  with internet (HAKAI_URL + HAKAI_SHA pinned to HAKAI_V2026-12-15, our debfetch: libcurl + SHA-256, ARM-tested with
  3.11's libs) to /data/other-things/hakai (/data = the internal storage, /media/az01-internal is a bind of it; needs
  ~2.4 GB free; busybox unzip, qemu-checked identical), keeps HAKAI's own cfgs / runtime from an older copy, and binds
  it at "/media/MPC SSD" (/media is a tmpfs; HAKAI's binaries hard-code that path) unless that path already has
  HAKAI (a real drive); then mode 2 as before. Off: hakai-off at a drive's top or /data/other-things/hakai-off. A new
  HAKAI release = change HAKAI_URL / HAKAI_SHA and rebuild. other-things-report.sh (in the 3.11 image) writes
  other-things-report.txt at 1 / 3 / 7 min to every writable /media/* (internal storage too).
  **The user then dropped HAKAI** ("too many bugs", Dec 2026): back to plain 3.11 + ours (fw311p, MPC upx-packed, no
  HAKAI, no report). build_firmware.sh does HAKAI only with HAKAI=1 (MPC_KEEP=xz then); nam-mpc-boot.sh removes what
  the HAKAI image left in /data/other-things (hakai*, MPC, MPC.ok) when this firmware has no hakai-boot.sh / MPC.xz.
- **The Hakai original is not in the repo** (too big). It's in the user's Google Drive:
  https://drive.google.com/file/d/1VhMwT7Kt1D1Bia1Rm5BtfDJ2DOzDutO3/view (Hakai on MPC OS 3.10.0, 204,576,287
  bytes, SHA-256 `1776ae5e3a3eaa223e7242142c5ef10fc3cc4c4ded10599d76e9f7a6250dea9f`). Download with
  `curl -L -o MPC-3.10.0-Gen1-update.img "https://drive.usercontent.google.com/download?id=1VhMwT7Kt1D1Bia1Rm5BtfDJ2DOzDutO3&export=download&confirm=t"`
  (needs "anyone with the link" sharing; otherwise ask them to share it, or read it via the Drive connector).
  The older Hakai 3.9.1 (`1dP3Ftm3UFZw04n4BblGSErE9-G5D7HKL`, SHA-256 `e4428bb7…554d8a`) builds too.
- **Always send the firmware as soon as it's built and tested**, without being asked (the user's standing ask).
- They want short, plain answers; they decide workflows. NAM: **A2 models only** (A1 Standard is too heavy).
- Firmware images are never published to the public repo (only source); keep them in the scratchpad.

## Build everything

```
tools/build_firmware.sh <Hakai MPC-3.10.0-Gen1-update.img> <out dir>
```

About 6 minutes. It builds every plugin for ARM with its page, the remote, patches the image
(`nam-mpc/firmware/patch_image.sh`, which verifies the filesystem and reads every file back) and writes the 7 pieces.
Tools needed: arm-linux-gnueabihf-gcc/g++, cmake, ninja, qemu-arm, python3 + PIL, e2fsprogs, xz, upx, unzip.

## Layout

| Folder | What | Licence |
| --- | --- | --- |
| `nam-mpc/` | **NAM MPC** amp modeller: `src/nam_mpc.cpp`, page in `layout.conf` + `params.json`; `firmware/` = image tools (`mpcfit.py` FIT image reader/writer, `patch_image.sh`, `nam-mpc-boot.sh` boot service that adds plugin entries to MPC.settings) | MIT (NAM) |
| `sfizz-mpc/` | **SFZ MPC** sample player (the sax): `src/sfizz_mpc.cpp`, page in `page/`; `extras/Sax Lite.sfz` (one-voice Weresax) | BSD-2 (sfizz) |
| `dragonfly-mpc/` | (**not in the firmware** since Oct 2026, the user's ask) **Dragonfly** Hall/Room/Plate/Early Reflections; `build.sh` patches DPF (value text, safety net); pages generated by `pages.py` into `pages/` | GPL-3 |
| `airwindows-mpc/` | (**not in the firmware** since Oct 2026, the user's ask) 9 **Airwindows** effects (sources in `airwindows/`), `shim/` replaces Steinberg's AudioEffectX; pages by `pages.py` | MIT |
| `mpc-remote/` | `server/` browser remote (port 8080, `mpc.local`; DATA WHEEL down/up buttons above the others (Dec 2026, the user's ask): BTN_NAMES wheelup / wheeldown, learned from one click of the wheel (first message, no release), sent once a press, repeating every 90 ms after 400 ms held); `browser/` the MPC browser bundle (`build_bundle.sh` -> `MPC-Browser.tar.gz`, Debian 12 armhf Chromium pinned in `packages.txt`); `preload/` its MPC buttons (`mpc-buttons.so` preloaded into MPC by `mpc-launch`, via an `acvs.service` drop-in); `probe/` the one-time hardware probe (not in firmware) | ours |
| `duofx-mpc/` | **Duo FX**, an H90-style dual multi-effect (our own DSP, `src/duo_fx.c`): slots A and B, each one of 57 algorithms in 6 groups (delay, distortion, pitch, modulation, reverb, granular; table `ALGOS[]`), series/parallel; page in `page/` (PROGRAM, A, B tabs, Eventide-Control-like dark theme); `test/duo_test.c` | ours |
| `trichorus-mpc/` | **Tri Chorus**: a three-voice bucket-brigade chorus in the spirit of the classic tri-chorus (our own DSP, `src/tri_chorus.c`; no Eventide name/art): voices 120 degrees apart panned L/C/R, slow LFO + ensemble wobble, Chorus/Vibrato, pitch-shifted Shimmer layer; page in `page/`; `test/tri_test.c` | ours |
| `vocal-mpc/` | **Vocal plugins** (our own DSP; shared `src/vocal_core.h`: param table + params.json, biquads, FDN reverb, YIN tracker, scales/chords, held MIDI, TD-PSOLA voice): **VoxLive 3X** (`voxlive.c`, VoiceLive-3-Extreme-like: 4 voices, Scale / MIDI Chord / MIDI Notes, lead tune, double, humanize, gender, 21 styles), **HedRush Harmony** (`rush_harmony.c`, HeadRush-style 2-voice key/scale harmonizer), **Vocal Rack** (`vocal_rack.c`: gate, EQ, de-ess, comp, tune, FX, double, delay, reverb, 17 presets); pages in `page/<voxlive|rush|rack>/`; `test/vocal_test.c` | ours |
| `ambient-mpc/` | **Ambient Lab** (our own DSP, `src/ambient.c`, using `vocal-mpc/src/vocal_core.h`): 11 machines after ambient pedals (Mikrocosm granular looper with 44 effects, Moodd MK2 wet channel + micro-looper, Partikle granular delay with 8 modes, Tensr tape stretch, NiteSky sequenced-filter shimmer, Cloudbrst swell/ensemble reverb, Polym00n cascading delays, Hedr4 3-voice pitched delay in key, Aftrneath delay swarm, Rainbow Mchn warbling shifter, Data Korrupt subharmonic synth); 8 knobs per machine (`MACHINES[]`, names live via effGetParamName), Hold (freeze; MIDI CC 64), 15 presets per machine (165); `test/ambient_test.c` | ours |
| `quadrig-mpc/` | **Quad Rig**, shown as **0dd Rig** (`src/quad_rig.c`): six effect slots (since Nov 2026; was four) (each any Duo FX algorithm or Ambient Lab machine, or Off) + a NAM MPC amp at a movable position; it hosts the real engines (duo_fx.c, ambient.c, nam_mpc.cpp compiled with VSTPluginMain renamed duo_entry / amb_entry / nam_entry) and passes parameters through; page RIG / FX 1-6 / AMP; `test/quad_test.c` | ours |
| `eq-mpc/` | **EQs** (our own DSP, on `vocal-mpc/src/vocal_core.h`): **31 Smashly** (the user's name for it; files/folder key still GQ31: `graphic_eq.c`, page `gq31`; rack-graphic style, the classic light green-grey face: 31 ISO 1/3-octave constant-Q bands, Range +/-12 / +/-6, 18 dB/oct High-Pass / Low-Pass, Level, EQ, Flat; page of 31 `narrow=1` sliders) and **X-Para EQ** (`para_eq.c`, console channel EQ like the X32's: Low Cut + 4 bands of Type LCut/LShv/PEQ/VEQ/HShv/HCut, Freq, Gain +/-15, Q 0.3-10); and **Fairchyld 670** (`fair_comp.c`, a 660/670-style vari-mu compressor laid out like the X32's "fair" one: Input, Threshold 0-10, Time 1-6 (the original's constants, 5 and 6 program dependent), Bias (knee/ratio), Output, Mix, Mode Linked/Dual/Lat-Vert, a feedback detector, tube colour; read-only GR drives the page's VU needle); pages in `page/<gq31|xpara|fair>/`; `test/eq_test.c` measures the EQs' responses, `test/comp_test.c` the compressor | ours |
| `ergo-mpc/` | **Ergo EUB** (`src/ergo.c`, on `vocal-mpc/src/vocal_core.h`, hosting a NAM MPC engine like Quad Rig): the user's HeadRush "Ergo" rigs for their Ergo 5-string electric upright bass (passive piezo) in one insert, from their handoff (Nov 2026). Chain: Input -> Comp (before or after the EQ) -> EQ (HPF, hum notch 50/60 Hz + harmonics, low shelf, 8 peaks, high shelf, LPF Off/12/24 dB) -> Hall 1 -> Amp (NAM) -> Hall 2 -> Rig Volume -> Volume (log; MIDI CC 7/11). No gate anywhere. Programs PROGS[]: Simple, Arco, to Bass, to Bass 1EQ (the default), Pop Rock, Pop Rock Amp (they set NAM knobs, not its model); page MAIN / EQ / PEAKS / HALLS / AMP; `test/ergo_test.c` measures each program's EQ | ours |
| `enzo-mpc/` | **Enz0 X** (`src/enzo.c`, on `vocal-mpc/src/vocal_core.h`; the user's ask: an Enzo X-like synth, near-miss name, our own sound): Mode Mono (YIN-tracked note plays a polyBLEP saw -> square -> thin pulse + sub, glide) / Poly (the input pitch-shifted by Pitch, squared up level-independently) / Arp (tracked note + pattern Up / Up Down / Octaves / Fifths / Random at Arp Rate) / Dry; SVF filter LP / BP / HP / Ladder (two stages) moved by a Follower or Triggered envelope; Mod Vibrato / Ring Mod / Tremolo / Filter LFO; ping-pong delay, FDN reverb, Mix, Level, Hold (CC 64; PC = program); 16 programs PROGS[]; page SYNTH / FILTER / FX; `test/enzo_test.c` checks the notes it plays; tracking (Nov 2026, the user: "not tracking so great"; vocal_core's tracker landed notes in ~40 ms): its own FastTrack (YIN at half rate on the NEWEST 256 samples vs the past, a reading every ~2.7 ms, first dip under 0.15), onsets from a fast vs ~100 ms envelope, a new pick silent until two agreeing readings 3 ms+ after it, bends follow at once, jumps without a pick need 2 / 4 (over 7 st) / 6 (octaves) readings, stays while the old note's dip is clear, and ignores an octave / 12th / two octaves below while the note is there (two strings ringing); `test/track_test.c` (Karplus-Strong E2-E5 line, HARD=1: the last string ringing + weak fundamental) measures landing time and wrong-note time | ours |
| `chroma-mpc/` | **Chr0ma Console** (`src/chroma.c`, on `vocal-mpc/src/vocal_core.h`; the user's ask: a Chroma Console-like plugin, near-miss name, our own sound): four modules in series, each one of five effects + Amount + Tweak (its name follows the effect, live: TWEAKS[][]) + On: Character Drive / Sweeten / Fuzz / Howl / Swell, Movement Doubler / Vibrato / Phaser / Tremolo / Pitch, Diffusion Cascade / Reels / Space / Collage / Reverse, Texture Filter / Squash / Cassette / Broken / Interference (its noise follows the playing); Tilt, Sensitivity, Mix, Level; 16 programs; MIDI PC = program, CC 102-105 module on/off; page CONSOLE / OUTPUT; `test/chroma_test.c` plays every effect alone at min/max/random and checks it rings out | ours |
| `t3k-mpc/` | **TONE3000** (`src/t3k.c` + `t3k_json.h`, on vocal_core.h; the user's ask: a HeadRush-Cloud-style TONE3000 downloader): browse TONE3000 on the MPC (Source / Sort / Brand / Style -> Find, up to 50 tones; a tone's A2 models; Download one or all into `<drive with NAM>/NAM/Models/<tone>/` or `NAM/IRs/<tone>/`, else /sdcard/NAM; touches /tmp/t3k-downloaded, which NAM MPC's lists notice and rescan). Sign-in: OAuth Device Authorization with the user's publishable key T3K_CLIENT_ID (t3k_pub_..., made for devices; never the t3k_cs_ secret), tokens in /data/other-things/t3k-token (0600), refreshed. Networking: the MPC's libcurl (dlopen) on a worker thread. Their API terms (independent developer): "Powered by TONE3000", creator shown, per-user, download only on request. Param 0 is Source (not a button: the MPC's param-0 nudge). `test/t3k_test.c`: params, pass-through, Sign In gets a code (live); with T3K_TOKEN_FILE: Find, models, a download into T3K_DEST. Device-untested; search/download untested until the user signs in (they can't until Tuesday). Page: a copy of the HeadRush Prime editor's TONE3000 browser from the user's screenshots (Nov 2026; two earlier tries rejected): one full screen, views switched by the plugin (param view; when=view:... on every part): Library = sidebar (Cloud, Account), search pill (a `popup` word list QUERIES: no keyboard in a plugin; X clears), result count (API total), Powered by TONE3000, Sort by (`popup`: Trending / Newest / Oldest / Most Downloads), filter icon, Favorites / Browse / My Tones tabs (list style=tabs), 10 cards (style=cardx tap areas over make_art.py card backgrounds, a gear picture per card ck_1..10, readouts up_/sd_/sf_/sm_ for uploader, downloads, favorites, models), scroll arrows (scrolling past what's loaded fetches the next 25: J_MORE), bottom tabs (Featured = trending, no filters; Browse; My Content = My Tones; TONE3000 lit); Tone = the pop-up over the dimmed screen (title, gear type, uploader, date, picture, description 3 wrapped lines, makes, tags, NAM A2 (n) with 6 rows a page each with its own download button md_k, download-all mall, X); Search = the filter drawer (Gear boxes Amp Head / Full Rig / Combo / Pedal / Outboard / IR, style=check; IR alone; Reset / Done; changes search live); Account = sign-in box. Text up to 72 chars (JUCE reads 256; test tools now read 256). Kit additions in tools/page_lists.py: list button=1 fill= fills= inks= imgs= card= style=cardx|tabs|check font=, readout font= ink= just=, popup marker=0, when= steppers' arrows. Colours sampled from the screenshots (13131d, 22222e, 31303e, 00deab). Test offline: T3K_FAKE_TONES=30 | ours |
| `mpcdj-mpc/` | **MPC DJ** (not ours: github.com/bigdoodah/mpc-dj v1.1.0 by its author, a touchscreen scratch instrument for Gen2 MPCs; the user's ask, Dec 2026): `MPC-DJ-1.1.0-source.zip` at the repo root is upstream's source, `port.py` changes it for the Live II (VS_DATA_DIR: samples, banks, takes, exports, controller maps in /data/other-things/mpc-dj/samples, raw-touch.conf read there (its defaults = upstream's file); VS_MPG123: no bundled FFmpeg (theirs is 64-bit, a 32-bit one doesn't fit), MP3 through the MPC's /usr/bin/mpg123 1.32 (same 44.1 kHz stereo float32 pipe, 45 s cap; WAV built in; FLAC/M4A/MP4 not listed); **32-bit fix**: VstEvents' list is at 2*sizeof(void*) (upstream hard-codes 16: every MIDI event crashed on 32-bit, found by their test_vst2_state under qemu)). `build.sh host` runs upstream's whole suite; `test` their VST2 tests as ARM code under qemu; upstream's run_all.sh with gcc -> arm gcc and qemu passed in full (29 C tests). An instrument (plugin track; plays its own loaded sample), vendor VinylG2, uid VnRT, page from upstream's native/skin_m7g (TUI.json's pictures, png_shrink'd). Device-untested on Gen1 (upstream itself is unverified on hardware): the evdev touch reader (rotate=90 default; host XY fallback), CPU | GPL-2.0 (theirs) |
| `looper-mpc/` | **MPC Looper** (not ours: github.com/sttm/mpc-looper v0.7.12 by sttm, MIT; the user's ask, Dec 2026): a four-loop stereo looper (disk-streaming loops, tempo sync, Warp via signalsmith-stretch, undo, WAV export), an insert effect, vendor sttm, uid SnYq, upstream's own page (skins/). `MPC-Looper-0.7.12-source.zip` at the repo root = git archive of upstream c5bb1cb; `port.py`: its Content/ (Sessions, Exports) goes to /data/other-things/mpc-looper (internal storage; upstream keeps it beside the plugin on a drive, our rootfs is read-only; MPC_PLUGIN_FOLDER still wins), and drops -Werror (this glibc's nice() warning). `build.sh host` = upstream's whole `make test`; `test` = upstream's host_sim built for ARM under qemu with 3.11's libraries (passes). In fw311l. **Footswitches** (ours, port.py; the user's ask, Dec 2026; second layout, on the selected loop, MPC-like): CC 106 Cycle (selected loop 1>2>3>4>1), 107 Play, 108 Record, 109 Stop, 110 Undo (also restores a cleared loop), 111 Redo (only after an Undo), 112 Clear, 113 All Play / All Stop. Record on an empty / stopped loop only arms (ours, footArm_; nothing shows on the page), Play then records (Rec Action forced to REC > DUB, so a fixed Length goes into overdub after its cycle) or plays + overdubs; Record while recording (Free) = end into overdub, in overdub = off, playing = overdub on; Play while recording = end into play (Rec Action REC > PLAY), in overdub = off, stopped = play. Each press sends the page buttons' engine command (actions_); quantize / length as on the page. Read from the add-on ring (weak mpc_ext_midi_read) in process(); a press = 64+ after a lower value, or any 127. MIDI channel = 0dd Rig's MIDI Ch (the user: rig and looper on one channel, apart from other MIDI): picklist.h's PickLists.share (0dd Rig: /dev/shm/other-things-rig-ch, "0".."16", written on a change from process); the looper reads it every 256 blocks (LOOPER_RIG_CH for tests); no file / Omni = any channel. `test/foot_test.c` (host + ARM under qemu; note: setting a loop's Length selects that loop, as on the page). First layout (per-loop CCs for loops 1-2) was fw311f; this one fw311c. **2-loop page + direct MIDI** (Dec 2026, the user: switches still dead on 3.11 (the add-on didn't load); "revamp it for my 2 loop layout", "Roland style circle RC600 looking"): `tools/direct_midi.h` (C, used by the looper and picklist.h's pl_midi when mpc_ext_midi_read is absent): the plugin opens its own ALSA sequencer client "Other Things In" inside MPC (dlsym, no linking), an input port with WRITE|NO_EXPORT, and connects every readable exported port of clients whose name isn't mpc / akai / midi through / system / other things (so not the MPC's panel), rescanned every 2 s; a thread reads CCs into a ring; dm_read(); DM_OFF=1 stops it; `tools/test/dm_test.c` + fake_seq_dm.c (host and ARM under qemu). **Crash fix (fw311s):** the thread is detached and runs the plugin's own code, so when JUCE dlclosed the plugin (MPC deleting a track, a project closing, the startup scan) MPC crashed (the user: at startup, at random while recording, deleting tracks); dm_pin() reopens the library with RTLD_NODELETE before starting the thread. `tools/test/dm_unload_test.c` (load, read, dlclose x3; the old code segfaults) passes on host and ARM. Every other plugin thread (DMX, NAM, SFZ, TONE3000) is joined on close. The looper's LOOPS tab is ours (`looper-mpc/page/two_loop_main.py`, pasted by port.py into upstream's tools/make_skin.py, which `./build.sh skin` now runs after a host_sim params dump): two track cards, each a round display (ring0/1.png: 6 colour groups empty / armed / rec / play / stop / dub x 12 segments filling with the position, track number + state word; read-only params L1/L2 Ring 123/124 = group*12+seg, set in rings() from STATUS / PROGRESS + our footArm_) that is also the Rec/Play button (transparent ring_touch.png), Stop (mtstop), Overdub, Undo, Clear, Sync, Warp, Grid, Length, level fader; ALL PLAY / ALL STOP / MPC BUTTONS (param 122). Other tabs show loops 1-2; footswitch Cycle wraps 1-2 (upstream's Next Loop still steps 4: its test). Upstream's integration test count 125. Preview build/src/.../build/UI-preview.png. fw311q. **One looper, always synced + MPC recording + bounce** (Dec 2026, the user: "make it one single looper ... always synced to the loop length", the ring = the loop's quarter notes; "you cant overdub audio on the mpc ... overdub a single audio track using regular transport buttons, and you bounce it down when it stops recording"): the LOOPS tab is now `looper-mpc/page/one_loop_main.py` (two_loop_main.py kept, unused): one 380 px ring = a centre disc + per segment RGBA overlays (6 frames: dark / armed / rec / play / stop / dub) in four sets 4 / 8 / 16 / 32 segments shown by our Ring Layout param (IndexedEnabling); segments = the loop's beats (1 bar 4 .. 8 bars 32; 16 / 32 bars stay 32 = 2 / 4 beats each), filled up to the play position; centre readouts Looper (state, incl. footswitch arm) and Position (formatValue: "bar.beat / N BARS"); length buttons 1-32 bars (no Free), Overdub, Stop, Undo/Redo, Clear, Warp, MPC BUTTONS, level. Params after follow_mpc (122): ring_layout 123, ring_state 124, ring_pos 125, ring_seg1..32 126..157 (upstream's integration count 158). -DLOOPER_ONE (the ARM build and our host build mpc-looper-one.so for foot_test; upstream's own suite runs without it): rings() forces loop 1 selected, Sync on, Grid Bar, Length not Free (-> 4 bars); followRecording(ctx.transport) (the SDK's Transport.recording = kVstTransportRecording; no add-on): recording starts = first take (Rec Action REC > DUB, from the next bar, then overdub on) or overdub; stops = take ends into play / overdub off, then (once engine editInProgress is false, else the export refuses "Finish REC/DUB and wait for disk commit") an Export of loop 1 = the bounce, a WAV in /data/other-things/mpc-looper/Content/Exports (Internal > other-things > mpc-looper > Content > Exports; a plugin can't put audio on an MPC track). Footswitches act on loop 1; Cycle does nothing. Upstream pauses with the MPC's transport (TRANSPORT-DESIGN.md). foot_test's host answers audioMasterGetTime (playing / recording, 120 BPM) for the transport part and checks the bounced WAV. Device-untested: whether MPC sets the recording flag for an effect's track, the overlay layering. fw311r. fw311r crashed a lot on the device (the user): its 60 segment layers were full-ring 380x2280 RGBA (~208 MB decoded), now each is cropped to its segment (5.8 MB; the page's pictures ~45 MB decoded); `./build.sh skin` now always unpacks fresh (a stale build/src kept the old page). fw311s. **RC-600 ring (fw311u)**, the user: "the circle is the entire loop, and the segments are 1/4 notes of that loop divided by bars by color", the current beat flashing in tempo. Real bug found: upstream notifies the host only for params 0..127 (notify_ = 4 banks of 32), so ring pieces at 128+ never repainted on the MPC; port.py makes it 8 banks. Ring = 128 fixed pieces (seg_<k>.png, 26 frames: 0/1 dark, 2 + (bar colour*3 + level)*2 + end; level dim / lit (played) / flash (current beat's first half); 4 bar colours red / blue / green / amber in turn; end = a gap ending the beat), no show/hide rule (a 4-set IndexedEnabling version and a 32-piece version came before); rings() groups 128/beats pieces per beat, every quarter note up to 32 bars (128). Params ring_seg1..128 = 126..253 (0..25), upstream's integration count 254. foot_test: beats on the ring at 1 / 4 / 8 / 32 bars, bar colours, all 4 beats come round with the current one flashing, and the host is told about pieces past 127 (fails on the old 4 banks). Upstream's host_sim under qemu (`./build.sh test`) fails about 1 run in 4-5 on its state round-trip (File Status: "Invalid backup size", a backup file read while its worker replaces it); the fw311t-era build fails the same, so it predates us; reruns pass, and foot_test passes. **Count-in (fw311v)**, the user: "doesn't account for count in" (it recorded the MPC's count-in bar): followRecording now waits before a take / overdub (cntAct_): a negative position = start as it passes 0; a position standing still = start when it moves; a position moving forward from the start = our **Count In** param (254, after the ring, default On; COUNT IN button on LOOPS) skips one bar (MPC's count-in is one bar); Count In off = start at once. The take then starts with Quantize Off for that block (quantOff_ in rings(), Bar again the next) so it lands where the MPC records. Stopping during the count-in records nothing. Upstream's integration count 255. foot_test checks all four ways (ppqoff / tfrozen in its host). What MPC really reports during its count-in is unknown: the three cases cover it. Then (the user: "tie it to the MPC's recording mode"): Count In is a choice **MPC** (default) / On / Off (page: COUNT IN MPC / ON / OFF). MPC = the MPC's own Count-In setting, metronomeCountIn (Off / Record / Record + Play; a string in MPC 3.11's binary next to metronomePlay / Rate / Volume), read from /media/az01-internal/Settings/*/MPC.settings (LOOPER_MPC_SETTINGS for tests) by the worker thread every ~1 s (mpcCountInPoll: the first digit / Off / Rec / true / false after the key; 0 / Off = off); not found = on. Device-untested: that the MPC saves it in MPC.settings, and when (if only on exit, a change shows after a restart). fw311w on the device (MPC Count-In = Record, REC + PLAY START): the take started **a bar late**, and fw311u's started at the count-in: fits the MPC running the position forward from the start during the count-in, then jumping back to the start when recording begins. So (fw311x) a backward jump while waiting fires the take at once (before the one-bar rule). **Transport log**: from each MPC recording edge, ~16 s of ppqPos / barStart / bpm / playing / recording / looper state (every 4th block) plus marks (R / r = MPC recording on / off, F = looper starts, J = jump back) go to <first writable /media drive, not az01-internal>/mpc-looper-transport.txt (else the looper's data folder; LOOPER_LOG for tests; 400 KB cap), written by the worker thread (tlog / tlogFlush). Ask the user for it if count-in is still off. The log once landed on the MIDI Captain's CIRCUITPY drive (plugged into the MPC): `tools/drive_ok.h` (writable, not a CircuitPython drive: name CIRCUITPY or boot_out.txt / code.py / main.py at the top) now picks the drive for the looper's log and thinkin DMX's log and Save. fw311y (the add-on loading again, remote buttons back) broke the count-in on the device: panelButtons (Follow MPC Buttons' button half, fw311m) acted on the MPC's REC / PLAY START presses as footswitch Record / Play and started the take before the count-in. With -DLOOPER_ONE the panel presses now do nothing (the transport drives it); foot_test checks REC + PLAY START presses leave it EMPTY. fw311z. **Follow MPC Buttons** (the user's ask, Dec 2026: overdub with the MPC's own transport buttons; MPC's own audio recording can't be changed): our parameter 123 (follow_mpc, after the Start Recs; default On; CC 114 toggles; upstream's integration test count patched 122 -> 123). extmidi.c copies the panel's notes / CCs (no pressure) into a second ring, mpc_panel_midi_read (weak; never into the plugins' ring; `mpc-remote/preload/test/panel_test.c` with a stand-in libasound); the looper takes the codes the browser remote learned (Learn buttons) from /data/mpc-remote/buttons.conf (LOOPER_BUTTONS for tests; re-read every 4096 blocks): REC / OVERDUB = footswitch Record, PLAY / PLAY START = Play, STOP = stop all + disarm; a press = the learned on-message (a release with the same status/note is told apart by velocity 0). MPC still acts on each button itself. Unlearned buttons do nothing. fw311m. Device-untested on Gen1 (upstream tested v0.6.1 on an MPC Key 61), CPU of Warp | MIT (theirs) |
| `midicaptain/` | **MIDI Captain STD** program (ours; the user's black 10-switch PaintAudio MIDI Captain, RP2040; Dec 2026, the user's goal: loop audio with MIDI, swap rigs and effects by foot). **On the device and working** (screen, lights, switches, MIDI out): a Claude chat rewrote it (Dec 19; its notes in `docs/handoff-from-chat.md`): the unit runs Paint Audio's recovery `midicpPico.uf2` = stock CircuitPython 7.3.1 (board raspberry_pi_pico; libs neopixel, adafruit_pixelbuf, adafruit_st7789, adafruit_display_text; `display.show` fallback), CIRCUITPY = the PC's D:. `code.py`: switches GP1/25/24/23/20 top 1-4 + UP, GP9/10/11/18/19 bottom A-D + DOWN (by board.GPn names: raw GPIO names scrambled them), wheel encoder GP2/GP3 (divisor 2) turns pages, its push GP0 = back to the first page; NeoPixels GP7 x30; DIN TX GP16; ST7789 240x240 SPI1 (rowstart 80, rotation 180), 5-column labels, a songs page's colour as background. `config.py` kinds press (127 only) / toggle / step / mmc (F0 7F 7F 06 cc F7: 6 Rec, 3 Play, 1 Stop) / mmc_start (Stop, Locate 0, Play; Locate unconfirmed on the MPC) / pc / note (held; PAD_MAP classic / chromatic) / undo (cycles CC 110 then 111). Pages: SONGS (top row = Program Change 0-4 Drums / Bass / Guitar / Keys / Voice, the MPC's tracks; bottom row per song: Drums = Rec, Start, Kick, Snare, Hat + top 4 TC = CC 91 shortcut 3, top UP Open Hat; others = Rec, Play, Start, Stop, Undo/Redo), MPC (MMC Play / Stop / Rec, Tap CC 117, Undo CC 115, Redo CC 116, Start, Mute 1 CC 27; mutes were 101-105, Chr0ma Console's 102-105), songs' DOWN Undo/Redo cycle = the MPC's CC 115 / 116 (the looper's 110 / 111 before), LOOPER (CC 106-113), RIG (0dd Rig 25/24/26/20, 81-84), FX + MPC (86/87/85/114, shortcuts 89-92). `pc_test.py` (stand-in board incl. the wheel: MMC, notes, PC, undo cycle, every page; both outputs). Sends on USB and 5-pin | ours |
| `dmx-mpc/` | **thinkin DMX** (`src/thinkin_dmx.c`, ours: a C port of the DMX lighting in thinkin, the user's Logic-like DAW for PC, `daw/Source/Dmx/` on branch claude/eager-bohr-uraleq; the user's ask, Dec 2026, replacing Schéma). An instrument (plugin track, silent audio): each key (note 0..127) is a look (channel 1..512 -> value 0..255); a note lights its look scaled by velocity, looks merge highest-takes-precedence (thinkin's render/renderNotes); a quick hit is shown at least one frame; CC 120/123 = all off. 16 live faders (pages of 16 channels; bottom = released) override until released; Store Faders / Add Faders put the set faders in the selected key's look and release the faders, Clear Key, Show (thinkin's preview), Learn (the next note picks the key). Output thread ~40 Hz: Enttec DMX USB Pro packet (label 6, as thinkin) or (ours) Open DMX (250 kbaud via termios2, break); Box Auto (default) asks the box "Get Widget Parameters" (label 3) twice: a USB Pro answers, silence = Open DMX. The user's box is an **Enttec Open DMX USB** (photo, Dec 2026): fw362 found it (/dev/ttyUSB0, Auto -> Open DMX, values sent) but no light; fw363 matches Enttec's own FTD2XX setup (RTS cleared with TIOCMBIC, no flow control) and logs what the port took (termios2 speed read back, RTS/DTR) and whether TIOCSBRK worked (else a slow-byte break: a 0 at 57600): **device-proven** (the user: "the faders are working correctly now"). Same As (the user's ask, Dec 2026: several notes on one fader group): per key a link (link[], params link / link_prev / link_next, list "Same As"; resolve() follows it, no loops); a linked key plays, shows and stores into its target's look; Clear Key on a linked key unlinks. Length / Fade per look (len 0 = while held, else 0.05..30 s from the hit; fade 0..10 s linear after): render keeps ton / toff / alive per note; chunk "g ... L<len> F<fade> |name" + "l <key> <target>" (old chunks read). KEYS page (the user's ask: "a piano and I select the keys that the look activates"): a Look stepper (mirrors key), a two-octave piano (Octave stepper, NOCT 10 starts C-1..C8; params pw_1..14 white, pa/pb/pc/pd black groups, built in fill_params from PIANOKEY[]) whose keys are lit (value 1) while they play the selected look; a tap links / unlinks that note (piano_key; keys linked to it follow); Add by Playing links each note played; Keys Info lists them. Page: lists with button=1 and the kit's new `lit=RRGGBB` (tools/page_lists.py: the on-state colour; shade 1.25 hardly shows on white). Save to Drive (the user's ask, Dec 2026: keep looks on the USB drive between projects): do_save writes "<first writable /media drive>/thinkin DMX/MPC Looks NNN.thinkin" (DMX_SAVE_DIR for tests), a real thinkin project (a dmx track, dmxGroups per key; a linked key gets its look's values + "mpcLinkedTo"; "mpcLen" / "mpcFade" ours, thinkin ignores them); Load (the old Import, renamed) reads them back incl. links / Length / Fade; OUTPUT page frame SAVE / LOAD. Presets (`presets/make_presets.py <out>`, the user's ask: copy drum / keys MIDI onto the DMX track for a light show; zip for the drive's "thinkin DMX" folder, not in the firmware): the user's fixtures are RGBW, 4 channels each in groups of 4 from ch 1 (light n = ch 4n-3..4n R G B W), 4 now, 11 later; Drums (GM: kick red+white all, snare white all, hats cyan outer lights, toms amber across, crash wash with 1.6 s fade, ride blue middle, percussion a colour each round the lights; links for 35/40/44/52/57/59) and Keys (pitch class = hue, octave = light from C2..B5, held + 0.25 s fade), each for 4 and 11 lights; built into the firmware (the user's ask): build.sh skin puts them in the page folder's Presets/ (-> /usr/share/Akai/Content/Synths/Other Things - VST - thinkin DMX/Presets/), which scan_proj lists after the drives (DMX_PRESETS for tests). COLOUR page (the user's ask: "a hue so I can change the entirety of the light show"): Hue 0..360 (0 = off) turns every colour light's R/G/B round the wheel at the output (HSV, value and saturation kept, W untouched; after render, so looks, faders, everything), on the first Hue Lights fixtures (1..128, default 4) of Light Layout RGBW 4 ch / RGB 3 ch from ch 1; saved in the chunk ("hue <norm> <norm> <norm>"); automatable / Q-Link. A regular file as the port is opened O_APPEND (tests only: each new instance used to write from the file's start). Key names are standard MIDI (60 = C4) with the note number, e.g. "C4 (60)" (the user maps from MIDI; was C3 = 60). fw364: Store / Add Faders then release all faders (they overrode everything, so a stored look stayed lit instead of playing on its note). Port Auto = the first FTDI port (sysfs idVendor 0403: every Enttec), else ttyUSB, never ttyACM (the first version took the first port by name: ttyACM sorts first, a likely cause of the user's "doesn't seem to work", Dec 2026); Off; or a found one (the list shows maker/product); retried every 2 s. ftdi_sio is built into the MPC kernel (modules.builtin). A log goes to the first writable /media/<drive>/thinkin-dmx-log.txt (else /sdcard; capped 200 KB): ports seen, open/write errors, the Auto answer, status changes, notes received, the first 8 channels (DMX_LOG / DMX_DEV / DMX_SYSFS for tests). Import: .thinkin projects (plain JSON, "format": "thinkin-project") found on /media, /sdcard, /data/other-things/dmx; any object with "dmxGroups" is a DMX track ({note, name, values: [[ch, v]]}); Import replaces the looks. Looks are saved in the chunk ("TDMX1" text). Param 0 is a read-only status (the MPC's param-0 nudge). Page LOOKS / FADERS / OUTPUT; lists Keys, Fader Pages, DMX Ports, thinkin Projects, DMX Tracks. `test/dmx_test.c` (DMX_PORT = a file standing in for the box, DMX_PROJECTS = a made-up project). Device-untested: whether MPC can open /dev/ttyUSB0 (ftdi_sio is in the kernel), the box itself, thinkin's timeline lanes = MPC automation of the faders. Schéma (schema-mpc/) was removed (Dec 2026, the user: "I don't need schema"); nam-mpc-boot.sh deletes a /data/other-things/<name> package no longer carried | ours |
| `dmx-mpc/` (Light Show) | **Light Show** (`src/light_show.c`, ours; the user's ask, Dec 2026: "a plugin ... read the midi and convert it to dmx ... presets that auto map to drums bass and keys or any combination" + "program it in midi ... reads the file and writes a show"; they found copying MIDI onto thinkin DMX's track "not really a good system"). An **insert effect** (MPC gives effects no MIDI; audio passes through cleaned), uid LSHW, page `lspage/` (SHOW / MIDI FILE / LIGHTS). Source **Listen** (Listen To Full Mix / Drums / Bass / Keys: kick = 4th-order LP 110 Hz onset louder than the mids; snare vs hats decided 12 ms after the first of the mid (BP 2.2k) / high (HP 7k) onsets: mids >= 1/4 of the highs = snare, highs alone = hats, mids alone on a kick = its click (dropped); crash = highs 2.2x the hats' average still ringing 150 ms on; onsets = fast vs slow envelope, reported 10 ms later with their peak as velocity; bass = vocal_core's YIN tracker on LP 300 Hz -> pitch class + level vs its running peak; keys = 4096 FFT of a half-rate copy every frame -> 12-note chroma, cubed), **MIDI File** (a .mid on /media or /sdcard (LS_MIDI for tests); SMF 0/1, PPQ only; parts = track x channel, auto roles: ch 16 or name light/dmx/show = Lights, ch 10 or drum/kit/perc/beat... = Drums, bass/sub/808 = Bass, else note stats (GM-drum-range short notes = Drums, low & <= 2 voices = Bass), else Keys; "Part Is" overrides (saved per file); played from the host's ppqPos (audioMasterGetTime, transport flag), Loop File = the file's whole 4/4 bars repeat, a jump > 1/4 beat = all off and on from there) or **Both**. Lights track (MIDI programming): ch 16 notes C0-B0 = every light, C1 = light 1 ... C8 = light 8 (ch 15 = lights 9-16), the note's pitch class = colour (C red ... B white), velocity = brightness, held while the note is; C-1 strobe, C#-1 blackout, D-1 all white. **Shows** SHOWS[] (34: Full Band, Drums Classic, Drums + Bass, Drums + Keys, Bass + Keys, Split Three, Rock Stage, Metal Fire, Punk Chaos, Club Pulse, House Four, EDM Strobe, Hip Hop, Funk Party, Disco, Synthwave, Reggae, Latin Heat, Jazz Lounge, Ballad Warm, Gospel Glory, Ambient Wash, Ocean, Sunset, Rainbow Chase, Fire & Ice, Bass Pulse, Keys Glow, Keys Rainbow, Mono White, Candlelight, Halloween, Christmas, Kick Only; new ones at the end): per drum part (kick, snare, hat, tom (GM toms swept low->high across), crash, ride, perc) where (all / odd / even / outer / inner / left / right / centre / chase / random / sweep) + how (flash, strobe, palette step, dip) + colour + decay; bass and keys hold a colour (pitch hue, fixed, the palette, or keys one note per light) on chosen lights, eased; a background (hue drifting). **Same Show Everywhere** (default on): a show picked on one Light Show is picked on all (the bus's show / show_seq), so one per track (drums, bass, keys) makes one show. Brightness, Background, Decay, Hue, Test Lights (R G B W 1 s each), Blackout; Lights 1-32, RGBW 4 ch / RGB 3 ch, Start Channel. MIDI Ch (picklist midi=1): Program Change = show, CC 21 blackout. Chunk "LSHW1" (port, show, file path + part roles, params by key). `test/ls_test.c` (synth kick/snare/hats/bass/chord, a made-up .mid with a playing host, the bus with thinkin DMX). **Shared box** (`src/dmx_out.h`, both DMX plugins): serial/port/log code moved out of thinkin_dmx.c; each instance writes its 512 channels into a slot of `/dev/shm/other-things-dmx` (DMX_SHM for tests; mmap, 32 slots, id CAS, heartbeat), the holder of flock on `<that>.lock` opens the box and sends all live slots merged HTP; others show "Sharing the box"; a plugin with Port Off never takes it; when the sender goes, the next takes over within ~1 s. **Hue Cycle** (both DMX plugins, Dec 2026: the user found MPC didn't record automation of the Hue knob, and Rec erased the track's notes): `cycle_run` in dmx_out.h turns the hue one full turn per Off / 1/4 .. 32 bars, locked to the host's ppqPos while playing (free at its tempo when stopped), added to Hue at the output; thinkin DMX param kCycle (after the piano; chunk "hue" line's 4th value), Light Show kCycle (last). thinkin DMX: **CC 1 (mod wheel) = Hue** (track MIDI, recordable), and the **Hue CC Knob** (kHueRec, COLOUR page) sets the Hue and sends CC 1 out of our add-on's "Pitch to MIDI" sequencer port (weak mpc_p2m_send; only on a change by the knob, never echoing a CC received), so a track with that MIDI input + Overdub records the moves as MIDI; dmx_test stands in for the port (-rdynamic). The user reported the CC way still didn't record, so (their yes) **Record Hue** (thinkin DMX, COLOUR page; kLaneRec / kLanePlay (default on) / kLaneClear / kLaneInfo after kRecHelp): our own hue lane, lane_run in process(): while Record Hue is on and the host plays, each block erases the lane over [ppqPos, end of block) and keeps the Hue there (a point where it changed, at a pass's start, or every 2 beats); Play Hue sets Hue from the lane at the host's beat (each point holds until the next: linear made jumps into ramps); up to 8192 points; chunk lines "lane <rec> <play>" (recording never restored on) + "hl <beat> <value>"; dmx_test's host now answers audioMasterGetTime. Device-untested: whether MPC hands effects ppqPos / transport, detection on real mixes, the Hue CC recording path, CPU | ours |
| `p2m-mpc/` | **Pitch to MIDI** (`src/pitch_midi.c`, on vocal_core.h; the user's ask, Dec 2026: "pull audio from a certain track and convert it to midi"): an insert effect on that track (audio Thru / Mute); mono tracking = Enz0 X's FastTrack + note logic copied (not shared), range widened to ~35 Hz (FT_TMAX 700; E1 lands in ~32 ms, the rest faster). Note on once a pick's note is known (velocity from the pick's peak -48..-6 dBFS -> 1..127, or Fixed), off at the next pick / when the playing stops; slides / hammer-ons give new notes (0.6 st hysteresis); Pitch Bend Off / 2 st / 12 st follows bends (new note past the range); Sensitivity (gate dB), Lowest / Highest note, Transpose, MIDI Channel, All Notes Off (CC 123 x16). MIDI out: MPC passes no MIDI out of plugins, so `mpc-remote/preload/p2m.c` (in mpc-buttons.so) makes an ALSA sequencer client + readable port "Pitch to MIDI" the first time MPC lists its MIDI devices (hook in mpc-buttons.c's snd_seq_query_next_client; MPC lists devices from the sequencer) and the plugin sends through the weak symbol mpc_p2m_send (seq events built by hand: the 28-byte snd_seq_event_t, no alsa headers here); a MIDI track with input "Pitch to MIDI" plays / records them. `test/p2m_test.c` (stands in for the add-on, -rdynamic): plucked E1..A3, latency, quiet noise, hammer-on, transpose / channel, range, velocity, bend, slide, mute, panic. Device-untested: whether MPC lists / reads the new sequencer client, CPU | ours |
| `drumkit/` | **GM Drums** (`make_gm_kit.py <out>`; the user's ask, Dec 2026: "a drum kit that matches standard midi drum layout ... like regular mpc drum packages", no plugin; they replace the sounds): an MPC drum program `GM Drums.xpm` + 47 placeholder WAVs (synthesized, ours, 44.1 kHz mono, named "<note> <GM name>.wav") + Read me, zipped (~2.8 MB) for a drive, not in the firmware. Pads: bank A the classic MPC layout (37 36 42 39 40 38 46 44 48 47 45 43 49 55 51 53; 39 Clap in place of 82), B-C the other GM notes 35..81 in order, the remaining pads the unused notes (each note on one pad); chokes: hats 1, cuicas 2, triangles 3, whistles 4, guiros 5. XPM tags checked against strings in MPC 3.10's binary (UPX-packed: `upx -d`): Instruments/Instrument number = pad, Layers/Layer (Active, Volume, Pan, Pitch, TuneCoarse/Fine, VelStart/End, SampleStart/End, Loop, Direction, Offset, SampleName, SampleFile, SliceIndex), MuteGroup, PadNoteMap/PadNote/Note, PadGroupMap. Device-untested: MPC loading it | ours |
| `browser-mpc/` | **MPC Browser** plugin: its page's lower area is painted `OVERLAY_MARKER`; the browser shows there on the MPC's own screen (see `mpc-remote/overlay.h`) | ours |
| `tools/` | `build_firmware.sh`, `build_pages.sh` (shared page style: 1.35x text), `vst_test.c` (generic plugin test), `picklist.h` + `page_lists.py` + `pick_test.c` (full-page lists for steppers) | |
| repo root zips | source the user provided (NAM, AudioDSPTools, Eigen, DPF, Dragonfly, sfizz, mpc-vst-plugins page tools) | |

Each plugin folder's `build.sh` has modes `host` (PC test build), `arm`, `skin` (pages), `bundle`.

## Changing plugins

- **Knob ranges/defaults/names:** NAM `PARAMS[]` in `nam-mpc/src/nam_mpc.cpp` (+ `params.json`); SFZ `PARAMS[]` in
  `sfizz-mpc/src/sfizz_mpc.cpp` (+ `page/params.json`); Dragonfly and Airwindows ranges come from the plugins
  themselves, labels/layout from their `pages.py`.
- **Screen layout:** `layout.conf` per plugin (Force Shadow syntax, see `mpc-vst-plugins-main.zip` tools). Previews:
  `build/preview_*.png` after `./build.sh skin`. A page folder must be named `<vendor> - VST - <plugin name>`.
- **Presets** are only knob settings the user dials in and saves on the MPC: no build needed.

## Testing (no hardware here)

- `./build.sh host` then the plugin's own test (`nam-mpc/build/nam-test-host`, `sfizz-mpc/build/sfz-test-host` with
  `SFZ_MPC_DIR`), or `tools/vst_test.c` for any plugin.
- ARM builds run under `qemu-arm -L <sysroot>`; `build_firmware.sh` leaves the image's libraries in `<out>/work/sysroot`.
- The browser remote has a PC build (`mpc-remote/server/build/mpc-remote-test`, `MPC_REMOTE_FAKE_BMP=<bmp>`).

## Hard-won lessons (don't repeat these)

- **Never open the display device (`/dev/dri/card*`) before MPC has it.** The first opener becomes DRM master and MPC
  then hangs on the logo. The remote opens it only while a browser watches, only once another process has it open,
  and drops master at once.
- **One NaN reaching MPC's mixer silences everything until restart.** Every plugin now cleans its input, resets
  itself if its output goes bad or past +36 dB, and caps output at +12 dB. Keep that in any new plugin.
- **sfizz bugs worked around in SFZ MPC:** a note-off on the same sample as its note-on is ignored, and notes starting
  on the same sample in a mono (`off_by`) instrument don't choke (chords hung). Notes are spaced one sample apart.
- MPC renames its process: find it by its open files, not by name.
- MPC's panel (buttons, pads) is MIDI from its internal controller's "private" port, which MPC opens as raw MIDI
  `hw:<card>,0,1`; there are no Linux input devices for it. The remote's buttons work by giving MPC an ALSA virtual
  raw MIDI input fed through the sequencer (as Hakai's driver does) and sending the learned button messages to it.
  `mpc-launch` stops loading it after 3 failed starts; the page has "Button input off". **3.11 (Dec 2026): the user's /log said "MPC wasn't started with mpc-buttons.so" and no add-on log at all (footswitch CCs never reached the looper):** the count only reset when the panel input came up, so a stale count (HAKAI-era restarts, or a panel input that never comes up on 3.11) switched the add-on off for good. Now the .so's constructor (in MPC only: /proc/self/exe = .../MPC) logs "loaded into" and writes /tmp/mpc-buttons-loaded (pid); mpc-remote resets the count after a minute of that; mpc-launch resets it when mpc-buttons.so's cksum changes (a firmware update; /data/mpc-remote/launches.so) and writes /data/mpc-remote/launch.log (last 12 decisions), shown on /log ("has never run" = the acvs drop-in isn't in effect). Tested with a copy of 3.11's az01-launch-MPC. fw311o. Still off on the device (the user's /log, Dec 19: every start "failed to come up 3 times"): the count had reached 3 (most likely the fw311q-r MIDI reader crashes, fixed in fw311s) and mpc-buttons.so's cksum didn't change between builds, so nothing reset it. Now (fw311y) build_firmware.sh writes /usr/lib/nam-mpc/bin/build-stamp (cksum of the bundle's plugins + bin + time) and mpc-launch's stamp = build-stamp + the .so's cksum (every firmware update = a fresh count), and when switched off it tries once more every 10th start (/data/mpc-remote/skipped; one crash then costs one restart). Checked with a stand-in launcher. The virtual input must be
  opened as `virtual:MERGE=0`: the default leaves out repeated status bytes (running status) and MPC's panel reader
  then ignores everything (all buttons and pads dead).
- **Web In**: the remote page streams an audio file (16-bit stereo over the WebSocket, paced by the page) into a ring
  in `/dev/shm/mpc-webin` (`mpc-remote/webin.h`); `preload/webin.c` (in mpc-buttons.so) adds it to the chosen input
  pair inside MPC's `snd_pcm_readi/readn`, resampling with drift control (~0.2 s buffer). Browsers only allow mic/tab
  capture on https pages and the remote is http, so it's files only; the user declined AirPlay (shairport-sync).
- **MPC browser** (experiment): headless Chromium 150 (Debian 12 armhf) in `/data/mpc-browser`. Too big for the rootfs
  (~80 MB free; its partition size is unknown, so don't grow it) and cards are mounted noexec, so the firmware carries
  an installer instead: the page's Start (first time) runs `browser-install.sh`, which downloads the packages in
  `packages.txt` from deb.debian.org with `debfetch` (libcurl/libcrypto, SHA-256 checked) and arranges them exactly
  like `build_bundle.sh` (or unpacks `MPC-Browser.tar.gz` if one is on a card). mpc-remote starts it
  (`run.sh`, nice 10) and tunnels its DevTools at `/cdp/` (DevTools only accepts Host 127.0.0.1, ignores HTTP/1.0);
  the page shows a screencast and sends input. Its ALSA default is a `file` device piping to `webin-feed` (Web In).
  Not tested on the device yet: memory (~1.2 GB free beside MPC) and CPU are the open questions. No zram in the kernel.
- **Browser on the MPC's screen**: `preload/overlay.c` hooks `drmModeAtomicCommit` (as Hakai's mpc_cursor.so does)
  and `drmModeAtomicAddProperty` (to learn MPC's primary FB_ID); when MPC's picture shows the MPC Browser page's
  marker area (exact, uncovered), it puts mpc-remote's frame on a free overlay plane (raised by zpos if needed) over
  it; `libinput_get_event` touches starting there go to the browser (mapped with the remote's touch.conf orient).
  Any refused commit switches the layer off for the run. mpc-remote drives the tab itself (screencast at the area's
  size, libturbojpeg from the browser install, frames pre-turned for the portrait panel in `/dev/shm/mpc-overlay`).
  The plane geometry, marker search and touch mapping are unit-tested offline; the display path isn't device-tested.
  On-screen keyboard: `server/make_keyboard.py` draws it (+ `keyboard.h`, key rects) at build time; mpc-remote shows it
  under the page (the page's viewport shrinks by its height), on the plugin's KEYBOARD button or when a tap lands in
  a text box (checked with Runtime.evaluate 350 ms after the tap), and types with Input.insertText/dispatchKeyEvent.
  Lighter video: mpc-remote stays connected to the tab while the browser runs and adds a new-document script (needs
  Page.enable on that session) hiding VP9/AV1 from MediaSource/canPlayType (Debian's armhf Chromium plays H.264/AAC)
  and holding YouTube at 'tiny' quality; the MPC-screen screencast sends every 2nd frame at JPEG quality 60.
  Mouse wheel: Hakai's mpc_cursor.so (reads the mouse evdev without grabbing; clicks become virtual touches) places
  its cursor plane via drmModeAtomicAddProperty, so our hook learns the pointer from that plane's CRTC_X/Y; libinput
  SCROLL_WHEEL (404) over the browser goes to it as OV_WHEEL (AXIS/touchpad scroll there is just kept from MPC).
  Address bar: mpc-remote draws a 48 px bar on top (font atlas from make_keyboard.py, FONT_*); tapping it types into
  the bar (Enter: Page.navigate; words without a dot search Google; bare addresses get https://). It follows the page
  via Page.frameNavigated / navigatedWithinDocument.
  Netflix WORKS on the device (Oct 2026, after wvfix). History: packages.txt's last line (a full URL) is Raspberry Pi's armhf Widevine; the installer puts it in
  chromium/WidevineCdm, run.sh writes the profile's hint file and a ChromeOS user agent, and
  mv_open adds ChromeOS client hints (Emulation.setUserAgentOverride). First device try: Netflix error C7702-1003
  (Widevine registers, per a qemu test with a dummy .so in chromium/WidevineCdm, so it likely fails to load); /log now
  shows a once-per-run load check (createMediaKeys on the first https page) and the browser's cdm/widevine lines.
  Device log then said "Widevine enabled but no library found": the install had no WidevineCdm (likely from a card
  bundle), so run.sh now fetches it itself (the https line of browser-packages.txt, via debfetch) when missing, and
  logs "run.sh: Widevine files: ..."; the load check's result also shows in the MPC's address bar for 8 s.
  Then still "no library found" with the files present: Debian's widevine-locations.patch makes
  DIR_BUNDLED_WIDEVINE_CDM = $HOME/.local/lib/libwidevinecdm.so (a file, not a folder) whenever that exists, which
  breaks the lookup. Never create it (run.sh removes it); chromium/WidevineCdm alone registers (qemu-confirmed).
  Next: "DT_RELR without GLIBC_ABI_DT_RELR dependency" (ChromeOS's CDM vs glibc >= 2.36). `browser/wvfix.c` (ours,
  built into bin/) copies .dynstr + .gnu.version_r into a new PT_LOAD (the PT_NOTE slot) with a libc.so.6
  GLIBC_ABI_DT_RELR vernaux, and repoints DT_STRTAB/STRSZ/VERNEED; run.sh runs it each start (idempotent). Checked
  with the MPC's ld.so under qemu in --list mode (LD_BIND_NOW, LD_WARN): the original fails exactly like the device,
  the patched one links with no missing symbols. Widevine's own code was never run here.
  Top bar is Chrome-like (dark theme colours): back/forward/reload/home icons (drawn by make_keyboard.py, ICON_ALPHA),
  address pill with the bookmark star at its right end, a Go button; bookmarks bar (BM_H) under it, in
  /data/mpc-browser-bookmarks. The remote page's browser bar has a Go button too.
  Password saver: an injected script calls the binding mpcPw (Runtime.addBinding; needs Runtime.enable) with
  "origin user pass" (URL-encoded) on submit/click/Enter; stored 0600 in /data/mpc-browser-passwords (plain text);
  pw_fill fills on Page.domContentEventFired. The remote page's "Forget passwords" deletes the file. Every mv_send
  body must be balanced JSON: an extra brace is dropped silently by Chrome (no reply, nothing logged). Videos wait for a tap: the injected script rejects play()
  without user activation and the first play() for each new address; once one is allowed there, later play() calls
  for that address pass (YouTube restarts playback after buffering; blocking those paused videos mid-play). YouTube
  quality is only set when not already tiny (setting it every time made it rebuffer). run.sh: autoplay needs a gesture.
- **Duo FX** (v2, 57 algorithms): our own versions of the H90's algorithm types. The user asked for near-miss
  names for personal use (Blackhol3, Crystalz, UltraTp, ...; the test finds algorithms by these names). Algorithm 43
  of 58 options, TricraChrs, is the Tri Chorus plugin's sound (Vibrato forces Mix to 100%).
  Presets: 655 of our versions of the H90's factory algorithm presets (`src/presets.h`, made by
  `presets/make_presets.py` from `presets/h90_preset_names.json`, which `presets/parse_manual.py` pulled from the H90
  manual's Algorithm Guide: names only, so settings are guessed from each name over the algorithm's defaults).
  Real settings: the user's H90 backup (Eventide Control "Backup", .h90; a FlatBuffers file, base64 JSON for H9-family
  algorithms) is read by `presets/h90_backup.py` into `h90_backup.json`; `h90_convert.py` maps each H90 algorithm's
  settings onto ours (units partly worked out from the play-through video's audio: H9 delay values under 60 are
  2.45*v^2 ms; PitchFuzz pitch 25 = unison). make_presets.py (4th arg) overwrites/adds those presets and writes
  PROGRAMS[] (24 factory programs: both slots + routing; Program stepper params 48..50 on the PROGRAM tab). The
  routing flag is a guess (header byte 3 = parallel, from "Floating in Space"). The other factory programs (69) are
  guessed from the play-through video (user's MP3 on Drive): `abtest/analyze_video.py` measures each chapter
  (echoes, decay, tremolo, flatness = drive, pitch intervals) into `presets/h90_video_measures.json`,
  `make_video_programs.py` picks algorithms from that + the names (5th arg of make_presets.py; backup wins). Its
  decay measure is unreliable (tremolo, playing), so reverb choice leans on names. `abtest/make_ab_signal.py` is the
  test file for the user to record through the pedal (not done yet). That data also reshaped PtchFuzz (fuzz
  on two pitch voices + delay), Crystalz (delays to 2.5 s, a Reverb knob), Blackhol3 (Predelay), Shimmer (voices
  +4/-7 cents) and Hall/SP2O16 predelay (to 1 s).
  DrivPdls (after WeedWackr): 25 drive pedals in one algorithm (Pedal choice: Tube Scrmr, Klone, Rodent, Big Muf,
  Fuz Face, Blues Drvr, DS-l, Timmie, 0CD, Guvnr, then 15 boutique ones the user picked: Kng o Tone, Mornin Glo,
  Jan Rae, Zendrv, Swt Honey, BeeBee Pre, EP Boostr, 0DR-l, Sun Set, C0T5O, Hny Bee, Plumz, Bonzai, Plexi Drv,
  Brothrs; new ones go at the end), our own models from a table PEDAL_DEFS (input coupling, TS-style
  clean lows, gain range, op-amp bandwidth, clipper kind, tone circuit LP / scoop / tilt, Klon-style clean blend,
  level trim: all within 1 dB at Drive 50); the gain stage + clipper run at 2x. Bonzai (the 9-Tube-Screamer pedal)
  takes Knob 7 "TS Voice" (TS_VOICE_DEFS, 9 voices; only Bonzai uses it). Going from 10 to 25 pedals changed the
  Pedal knob's scale (saved projects may come back on another pedal; the user accepted that).
  P0G3 (pitch, after Octaver; the user's ask: the newest EHX POG): four grain shifters a side (-2, -1, +1, +2
  octaves) with Sub/Down/Dry/Up/Up 2 levels, Detune (+ left, - right), a resonant lowpass Filter, Attack (a swell
  restarted by each note onset); 6 presets of ours in make_presets.py; the test checks each voice's octave. make_presets adds "<pedal>" and
  "<pedal> Max" presets. Adding an algorithm shifts every later index: regenerate presets.h (make_presets.py, all
  five args) and the test's nalgo.
  Bypass (params 51..53: both, A, B; a bypassed slot hears nothing, its tail rings out, the dry passes) and MIDI
  (effProcessEvents, canDo receiveVstMidiEvent; any channel): Program Change n = program n+1, CC 80/81/82 bypass
  both/A/B (64+ = bypassed), CC 83/84 program down/up, 85/86 A preset, 87/88 B preset (on a press). Untested on the
  device: whether MPC sends MIDI to an effect plugin at all (the bypasses are also params for MPC's MIDI Learn).
  Per slot a Preset stepper (params 42..47, after Output): < > step within the algorithm and on; an exact value (a
  project loading) only restores the name, never the knobs. The test plays every preset (8 s sound, 8 s silence). Each slot = algorithm (a `popup`, 58 options incl. Off; its `__open` flag param is ours to
  clear on a pick) + Mix + 8 knobs whose meaning comes from `ALGOS[].k[]` (name, map, range, default; choosing an
  algorithm loads its defaults and reports them with audioMasterAutomate from process()). effGetParamName returns
  the algorithm's knob names: MPC draws knob names live from it (not baked), so they follow the algorithm. The
  read-only Name/Info params carry the algorithm as their value so MPC repaints them. `params.json` is written by
  the plugin itself (`-DDUO_FX_PARAMS`, in `./build.sh skin`) so the page can't drift from the table. Costly maths
  runs every 16 samples (slot_control). The pitch shifter is two Hann grains whose start is chosen by a correlation
  search (without it a steady note cancels into sidebands); a YIN tracker (4x decimated, every 512 samples) drives
  Diatonic/Quad Harmony, Pitch Arp, Vocal Shift, Pitch Correct, Pitch Synth. Every feedback loop saturates
  (tanh) and stays under unity until the top of Feedback; reverb Low boost is capped by the loop gain; Shimmer's
  Shimmer / Warp Verb pitch-shift four FDN lines inside the loop (c[16..18]): an outside pitched feedback path
  ran away at small Size (found by random settings under qemu), whereas inside the loop its gain stays under one. `test/duo_test.c` runs every algorithm at defaults/min/max/80%/random in
  both slots and routings, checks echo timing, harmonies/tuner/shifter notes (within 15 cents) and CPU. Untested on
  the device: whether MPC refreshes the live knob names on an algorithm change (if not, the n1..n8 Name params
  exist for `readout`s), and CPU (Quad Harmony, the heaviest, was 2.3% of one PC core).
  This container's /usr/local python3 needs its own Pillow (`pip install --ignore-installed pillow`) for pages; custom
  knob images need the kit's html renderer (Python Playwright), so the page uses theme colours instead.
- **Maker "Other Things"**: every plugin we wrote (NAM MPC, SFZ MPC, Duo FX, Tri Chorus, MPC Browser, the vocal ones)
  reports vendor "Other Things", so MPC lists them in one folder; Airwindows and Dragonfly keep their own. Page
  folders are "Other Things - VST - <name>". nam-mpc-boot.sh replaces an MPC.settings entry whose manufacturer=
  differs from ours, or whose name= does (reads the whole <PLUGIN/>, JUCE may wrap it over lines), so existing
  devices follow; and removes an entry of ours (file under /usr/lib/nam-mpc/plugins/) whose file isn't in the
  firmware any more (Dragonfly and Airwindows, taken out Oct 2026).
- **Vocal plugins**: TD-PSOLA (grains 2 source periods, Hann tabulated, centred at their exact fractional time:
  whole-sample placement brightened some ratios) keeps formants (test: centroid of a 3rd up ~ the same vowel sung
  at that pitch); latency ~30 ms (80 Hz lowest period x2, room for Gender x1.45). Dry lead has no latency unless
  Lead Tune is on. Harmony targets are worked out only when the tracker updates. vocal_test's pitch estimate takes
  the shortest period within 3% of the best (a periodic sound repeats at 2T; a strong 2nd harmonic fools 0.9).
  Untested on the device: CPU (about 1% of a PC core each at defaults) and real voices.
- **Ambient Lab**: every feedback loop is kept under unity by construction (NiteSky's shimmer is scaled by what
  the reverb loses each pass; Polym00n feeds back taps/Dimension, not /sqrt, plus a DC blocker; Aftrneath's tap
  weights sum to one; Rainbow's Magic is reduced with the Second voice): the random-settings test found each.
  Grains read the recording by "samples ago" (d += recording - rate). Untested on the device (CPU: 0.3-2.5% of a
  PC core per machine).
  Rework (Oct 2026, the user's ask, "factory preset copies or as close as you can get"): Mikrocosm = the Microcosm's
  11 algorithms x A-D (Effect knob, 44; Activity, Shape, Time = the beat, Repeats (feedback, divided by how loud the
  grains add up and by the filter's resonance peak), Filter, Space, Reso; an onset detector feeds Strum / Tunnel);
  Moodd MK2 = Wet (Reverb/Delay/Slip) + Loop (Env/Tape/Stretch), Clock (lo-fi), Balance; Partikle Mode (8);
  Tensr Direction (Fwd/Rev/Alt); Hedr4 Key + Scale (Off = semitones; else each voice lands on the scale note nearest
  its interval, from the tracked pitch of what that voice reads, ties toward the input). Grains can glide (r0 -> r1)
  and have a shaped envelope (smoothstep halves: 50% overlap still sums to one) and a bus. Presets: 15 per machine,
  machine-major; Polym00n's and Hedr4's are 15 of the pedals' 16 factory preset names with their tempos (settings
  guessed from the names: the sheets' knob positions are pictures), Mikrocosm's are 15 of its effects, the rest are
  ours. The preset stepper, list and < > stay within the current machine. MIDI: Program Change 0-14 = the machine's
  preset 1-15, 16-26 = the machine. Saved projects with the old Mikrocosm/Moodd/Partikle/Tensr/Hedr4 knobs come
  back with other meanings (knob indices unchanged).
- **Quad Rig** (shown as "0dd Rig" since Nov 2026, the user's name for it with six slots; "0Quad Rig" before, so it
  lists first; files and folders stay Quad-Rig / quadrig-mpc; page folder "Other Things - VST - 0dd Rig";
  nam-mpc-boot.sh replaces an MPC.settings entry whose name= changed): 4 Duo FX engines (slot A only, B Off), 4 Ambient Lab engines and 1 NAM engine per instance (~60 MB);
  only a slot's chosen engine runs. Engines report automation through engine_host (it finds the owner by AEffect
  pointer and maps the engine's index to ours: a preset that changes the algorithm/machine moves our Effect too).
  Bypass is ours (the engine hears silence, tail rings out). State = chunk: "QRIG1 <n>" + our norms (effects
  restored first, then the rest) + NAM's own chunk (model/IR paths; NAM loads in the background). params.json:
  ours + effect names asked from the engines + nam-mpc/params.json's entries as amp_* (gen-params checks NAM's
  order). Effect popup: 69 entries need cols=5 and a 240 px field (the list's column width is the field's).
  Adding a Duo algorithm or Ambient machine: update DUO_NALGO / AMB_NMACH (and the test's 68 / 69).
  Six slots (Nov 2026, the user's ask; NS 6): 6 Duo + 6 Ambient engines (~90 MB a Quad), Amp Position First /
  After FX 1-5 / Last, CC 86-87 bypass FX 5-6, RIG page two rows of three slots. set_chunk also reads the four-slot
  chunk (NS_OLD: its amp values moved after the new slots, slots 5-6 Off, amp position mapped). Amp colour: a
  read-only amp_look (after the FX looks) from words in NAM's model / folder names (AMP_WORDS: Fender silver, Marshall
  gold, Vox copper, Mesa black, ...; unknown: red), rechecked every 64 blocks; RIG and AMP tabs have
  `looks key=amp_look`. png_shrink.py now keeps identical pictures once (the six popups' option images: 1,440 files
  gone, the Quad page 19 -> 14 MB on disk; mind the ~39.6 MB bundle limit).
  A-Z (Oct 2026, the user's ask; old projects may come back on other effects, accepted): Duo's algorithm choice
  and Quad's effect choice list A-Z with Off first. The choice's value is a place in that order (Duo ALGO_AT /
  ALGO_PLACE, algo_norm(); Quad FX_AT / FX_PLACE, fx_norm(), sorted from FX_NAMES); ALGOS[], presets.h and Quad's
  fx numbers are unchanged. Quad's fx f < N_DUO is Duo's place f + 1 (Duo's Off is place 0; slot B is set to 0).
  CPU: the starting board (drive, chorus, A2 amp, tape echo, hall) ~10% of a PC core; untested on the device.
  Effect steppers (Nov 2026, to save space): each slot's effect is a stepper (FXn Effect < / > params after the rig
  params, kFxArrow0; stepping the A-Z place, wrapping) with a full-page list "FX n Effects" (lists after Rigs), not a
  pop-up; f*_fx__open stays as an unused param (indices). Saved only ~2 MB (the pop-ups' pictures were already
  shared): the page's bulk is the 192 colour-look backgrounds (8 tabs x 24 looks, ~6 MB at 64 colours; 16 colours
  saves 3 MB but washes out the labels) and the 8 base backgrounds (3.4 MB).
- **Full-page lists** (the user disliked MPC's round knob menu on a stepper's name): tapping any stepper's name
  (presets, Duo programs, NAM/Quad folders/models/IRs, SFZ instruments, VoxLive styles) opens a list over the
  whole plugin area (title, Close, < Page / Page >, 24 rows in 3 columns; the current entry marked "> "). Plugin
  side `tools/picklist.h`: `pl_wrap` puts an AEffect in front of the plugin (its host calls are re-sent under the
  wrapper's AEffect, which is the one JUCE knows via resvd2) and appends `<key>__list` flags + pick_1..24,
  pick_prev/next/close/title after the plugin's own params (indices of old params unchanged); each plugin answers
  one function (PL_COUNT/NAME/CURRENT/CHOOSE: duo_pick, amb_pick, nam_pick are also called by Quad Rig, whose
  engines are built -DPICKLIST_OFF). Rows rest at 0 (a tap's Toggle Switch makes 1; a project restore never picks)
  and are re-reported (tiny value, then 0) when their text changes so MPC repaints. Page side `tools/page_lists.py`
  patches the kit's stepper (build_pages.sh and nam-mpc's skin run it): a stepper whose `<key>__list` exists gets a
  Toggle Switch field and an on-top panel (the popup pattern), no knob overlay. Static params.json: append with
  `tools/pick_params.py`. Test: `tools/pick_test.c` (opens, pages, picks, checks the pick took; extra args
  "<param>=<text>" set things first). Choice knobs (DrivPdls' Pedal, Ambient Speed/Pitch/...): Duo, Ambient and Quad
  have a list per knob slot (PL_COUNT -1 = not a choice now: it stays shut; PL_HEADING names it, "A Pedal"); the
  kit's knob then opens it on a double tap (actions on a "List" handle mapped to `<key>__list`, instead of the knob
  overlay) and on a tap of its value text (a clear field over it). Lists share one panel picture. Device-untested:
  the panel and rows on MPC (field pattern = the device-proven popups'), the repaint of row text, and whether an
  action's handleName other than Data works (the value-text tap is the fallback).
  Data wheel (Oct 2026, the user's ask): a touch on a stepper's < or > runs Q-Link on the arrow itself (its Data;
  a first try with an action on another handle, "Step", did nothing on the MPC: actions seem to act on Data only,
  so the knob lists' double tap on "List" likely doesn't work either). picklist.h finds the plugin's arrows by name
  ("<x> <" with "<x> >") and keeps them at rest 0.45 as the host sees them: 1 = a press (the page's toggle from
  under 0.5 goes to 1; resting at 0.5 the toggle went to 0 and taps were lost), 0 = release / old saved value
  (nothing), anything else = the wheel, stepping by its direction against the value before (rest, or the last one
  sent if the host hasn't taken rest yet). Back to rest after each. The MIDI Ch arrows do the same. Preset params
  keep the "within one" nudge rule (a looser one broke Quad Rig's state restore). On the device: rest 0.5 version
  stepped with the wheel ("a little wonky") but taps didn't press; the 0.45 version is untested.
  The wheel in an open list (the user's ask: a tap on the name opened the list but the wheel did nothing): the list
  field (and a knob's value-text field) also runs Q-Link on its Data, the `<key>__list` flag. The flag has three
  places (Closed 0, Open 0.5, Open 1; the panel shows at IndexedEnabling/1/3) and rests at 0.5 while open, so the
  wheel moves it either way: picklist.h's pl_wheel takes the next / previous entry (PL_CHOOSE; its own place for
  1.5 s, as NAM loads in the background), the list stays open and its page follows; 0 closes. Static params.json
  list flags have three options (tools/pick_params.py).
  Select first (the user's ask): a first tap on the field only selects (flag rests at PL_SEL 0.2, place 0: shut;
  the wheel then steps through the entries with the list shut); a second tap within 8 s of the last touch / turn
  (the toggle from 0.2 goes to 1) opens it; a tap on the open field (toggle to 0) or a pick / Close shuts it and
  leaves it selected. On the device: "kinda works", then the user found the wheel only worked after tapping < or >,
  not the name, and the wheel in the open list misbehaved. So (Nov 2026) the field is built like the arrows: a
  button over its own cropped background (sh_field_<tab>_<key>.png) on a "<title> Sel" parameter (picklist.h appends
  one per list after everything else; momentary, rest 0.45, arrow-like: pl_arrow), with Enter Toggle + a single
  Mouse Down Q-Link action (two Mouse Down actions on one component: the second, Q-Link, never ran). First tap
  selects (the wheel steps the entries, list shut), a second within 8 s opens, a tap on the open list shuts it; no
  wheel in the open list (removed). The "<title> List" flag is back to Closed / Open (ours; IndexedEnabling/1/2).
  Knob value-text fields still toggle the List flag directly (the knob itself takes the wheel).
  "It stops on certain folders and won't move" (the other way still worked): pl_wheel asked the plugin where it
  was, and NAM shows a folder pick only after loading its model (seconds), so the next click picked the same folder
  again. pl_wheel now keeps its own place for a run of turns while the plugin shows what it showed before the run
  or one of our recent picks (wstale, wpicks; 30 s); test: a stand-in plugin that shows picks late.
- **Pedal look** (Oct 2026, the user's pick): our pages (not Airwindows/Dragonfly: PEDAL_LOOK=0 in their build.sh)
  are drawn by the kit's browser renderer (html_art.py) with `tools/pedal_look.css`: an enclosure in the page's
  colour (theme_plate_hi / theme_plate_lo, a hammertone filter on the base background), recessed frames, metal knob
  faces with a glowing value arc. `tools/pedal_look.py` patches html_art (plate class, defs, PW_CHROMIUM). Needs
  Python Playwright for /usr/bin/python3 (here: pip install --break-system-packages playwright; Chromium at
  /opt/pw-browsers/chromium); without it build_pages.sh falls back to the plain renderer. `tools/png_shrink.py`
  turns the pages' PNGs into 256-colour ones (shaded filmstrips were ~2.4 MB each; ~10x smaller). Per-effect
  colours: Duo FX (a_look/b_look) and Quad Rig (f1_look..f4_look, outside its state chunk) report a read-only
  "look" (tools/pedal_looks.h: the palette and, in the plugins, which look each algorithm / DrivPdls pedal /
  Ambient machine takes; duo_look, amb_look); a tab's `looks key=<param>` line becomes one full-page art line per
  look with when=<param>:<n> (tools/pedal_looks.py, which also patches shadow_skin to draw mode images in layout
  order so the colour lies under frames). Look backgrounds are smooth (texture doesn't compress; 64 colours).
  **Space:** the Hakai 3.10.0 rootfs has 85.4 MB free and patch_image.sh wants twice what it adds, so the bundle
  (work/extra: plugins + pages) must stay under ~39.6 MB; the pedal look first came to 43 MB and failed.
  png_shrink.py also writes TUI.json unindented (Quad Rig's 5.5 MB -> 1.5 MB). Our pages have no Q-Link frame (MPC's
  orange box with a "Q"; the user asked): qlinkBoundsData [] as Akai's SP1200/MPC3000/MPC60 pages have it
  (pedal_looks.py patch, which also fixes the kit's preview for it). Device-untested: the look switching live (when= is device-proven for popups/modes).
- **MIDI from controllers to our effects** (Oct 2026): the user found MPC doesn't pass MIDI to insert effects (MIDI
  Learn works but is tedious). `mpc-remote/preload/extmidi.c` (in mpc-buttons.so) hooks snd_rawmidi_read and
  snd_seq_event_input, never the panel's input (mpc-buttons.c registers it), and keeps Control Changes in a
  ring (Program Change no longer, Dec 2026: MPC OS switches tracks with it and the user wants only that; the plugins' PC handling stays but gets nothing from controllers); `mpc_ext_midi_read` is found by the plugins as a weak symbol (no dlsym, no -ldl). picklist.h with
  PickLists.midi=1 (Duo FX, Ambient Lab, Quad Rig) reads it each block and sends the plugin those on its MIDI Ch
  (midi_ch: Omni / 1..16, a stepper with its own list; saved as a parameter, or as a 16-byte "PLWMIDI NN" trailer
  on a chunk plugin's chunk). The CCs are the plugins' own (Duo 80-88 + PC, Quad 81-85 + 64, Ambient 64 + PC 0-14 preset / 16-26 machine).
  Test: `tools/midi_test.c` (stands in for the add-on; steps set/send/expect/reload). Device-untested: which read
  path MPC uses for 5-pin/USB MIDI (both are hooked; /tmp/mpc-buttons.log names the raw MIDI inputs MPC opens).
- **Shortcuts** (Oct 2026; MPC's Tuner has no key or MIDI command, the user found no shortcut): the remote's Learn
  buttons dialog records up to 4 shortcuts (Record, do it on the MPC: panel MIDI from the controller's port + the
  touchscreen's raw evdev events, unGRABbed, pauses capped at 0.7 s; Stop) into /data/mpc-remote/shortcut<n>;
  MIDI CC 89-92 (any channel; a press = 64+ after a lower value, or any 127: the MIDI Captain's press switches send 127 only, and the old rising-only rule took just the first press, so the shortcuts worked from the page but not the footswitch, Dec 2026; panel_test checks it with MPC_SHORTCUT_FIFO) replays 1-4: extmidi.c writes the digit to mpc-remote's FIFO
  /tmp/mpc-shortcut. **MPC buttons by CC** (Dec 2026, the user: Undo / Redo and Tap Tempo on the footswitch): CC 115 / 116 / 117 (same press rule) write u / r / t to the FIFO and mpc-remote presses the learned UNDO, SHIFT + UNDO, TAP TEMPO (btn_tap: held in order, let go in reverse, 8 ms apart; logs "buttons: ... (from a MIDI CC)"). "tap" is a new learnable button (BTN_NAMES' end; the page has a TAP TEMPO button). panel_test checks the letters; the fake build's log the presses. Device-untested: the TAP TEMPO button's learning. Tested offline with the fake build (fakesc / faketouch hooks); device-untested.
- **Narrow sliders** (`slider_v ... narrow=1`, tools/page_lists.py): the kit's slider is a 130+ px component (square
  filmstrip, live name/value under it), so GQ31's 31 bands side by side would overlap and a touch could move the next
  band. A narrow one is exactly its own size, with its own filmstrip (`fader_strip`: a fader drawn with PIL, frames
  w x h). The first try hung a square filmstrip over a narrow component: it looked wrong on the MPC. Akai's own
  strips hold exactly numFrames frames of any shape (e.g. 152 x 128), so ours have 127 frames for numFrames 127
  (the kit's own strips have 128 for 127). The kit's preview assumes square frames (it can't draw these).
  `vu=1` on one: a VU needle (`vu_strip`, no touch actions) over a face printed with an `art` line
  (`tools/vu_meter.py face`, run with VU_FONT=<TitilliumWeb-SemiBold.ttf>; same geometry in both).
- `server/test_page.js` (run by build.sh) loads the page and fails on script errors: a top-level error once shipped
  and stopped the whole page from connecting.
- The remote's typing is a virtual USB keyboard (uinput, "MPC Remote Keyboard"), made the first time the page types;
  MPC reads keyboards through libinput + xkb (US layout assumed by the page's character map).
- `pkill -f <pattern>` kills your own shell when the pattern appears in the command line: use `pgrep -x` + `kill`.
- Hidden `._` files (macOS) on the card must be skipped (NAM used to error on them).
- NAM's Size knob is capped at 49%: slimmable A2 models switch to full size at 50%.
- **NAM Presence** (Nov 2026, the user's ask): param 21 (kPresence, at the end), a 4.5 kHz peak +-8 dB after Treble;
  AMP page knobs re-spaced to seven. 0dd Rig's NAM_N is 22 (amp_presence); its set_chunk still reads six-slot
  chunks with 21 NAM values and four-slot ones (NAM's own values come from NAM's key=value chunk either way).
- **0dd Rig rig presets** (Nov 2026, the user's ask: "20ish, some real rigs some crazy rigs"): `quadrig-mpc/src/rigs.h`,
  78 whole boards (22, then 29 more, then 27 for noodling: everyday + ambient, on the user's asks; six slots by effect + preset name, compared by letters/digits; mix and knob overrides; amp position,
  NAM Input/Gate/Bass/Middle/Treble/Presence, Output; amp/cab words: NAM's `nam_find` (Nov 2026, the user's ask:
  "the presets don't have any amp changing") loads the first of the user's models / IRs whose folder + name has one
  of the words, in order (none: the amp stays); Ergo EUB's programs use it for their captures ("ultra lo,svt", "bethel")). A Rig stepper (params after
  amp_look: rig, rig_prev, rig_next; not in the state chunk) on the RIG page where the amp folder stepper was (the
  folder is on AMP), with a full-page list "Rigs" (the last list); exact value = name only (a restore), a nudge or
  arrow loads; MIDI Program Change n = rig n+1. quad_test loads every rig and checks names; new rigs go at the end.
  Banks (Nov 2026, the user's ask: live rigs kept apart from the factory ones): rigs.h BANKS = Factory (RIGS) and Live
  (LIVE_RIGS, 8 starters, a Compressor first; more on the user's word, at the end). Params kBank / Bank < / Bank > after
  the FX arrows; the Rig stepper, its list (Rigs), arrows and Program Change work within the bank; a bank change by < > or
  the Banks list loads its first rig (the user found "nothing happens" confusing; CC 20 / a restore load nothing); a "Banks" list (the last); MIDI CC 20 = bank. RIG page: Bank stepper above MIDI Ch.
  Setlist banks (Nov 2026, the user's Hoochie_Daddy_Setlist.xlsx, "I need tones for that"): `quadrig-mpc/setlist/make_setlist.py`
  writes `src/rigs_setlist.h` (SET_0..6, SETLIST_BANKS, included at the end of rigs.h): banks A Grunge Core .. G Slow
  Ones, two rigs per song in sheet order, the signature tone then "<song> Rhy" (the rhythm: same amp + reverb, clean /
  acoustic ones keep chorus / trem; a signature with nothing more gets a boost + delay, +1 dB; BANKS[].pairs = 1); each rig = a base sound (clean / edge /
  crunch / heavy / fuzz / acoustic) + touches (chorus, wah, whammy at Bend 0, delays, reverbs ...). Bank numbers: 0 Factory, 1 Live, 2..8 A..G, 9 Maskarade (the user's other band, from their
  "Maskarade Rep List" Claude sheet: 59 songs, a song's 4th field = the rhythm's own base, ska-punk: clean upstroke rhythm).
  Rig CCs (the user: Program Change doesn't work well with MPC; their foot controller sends exact CCs; undefined CCs
  MPC doesn't use): CC 20 = bank (value = number above), 21 = rig n (value n, from 1), 22 / 23 = song n's signature /
  rhythm, 24 / 25 = Rig > / < (every value 64+: the user's switch sends 127 only), 26 = this song's rhythm (64+) or signature (rig_cc; quad_test checks).
  CC 0 bank select was dropped (MPC uses it).
  Voicing pass (the user: "more volume and clarity, the metal ones too bright"): every rig +3 dB Output (max 9),
  Presence +1, Treble +0.5, Bass -0.5 from 5.5 up, Input no lower than -3; Modern Metal / Djent Machine / Drop Tune
  Metal: Treble -1.5, Presence -2, Output +1.
- **Compressor + Acoustic Sim** (Nov 2026, the user's ask after comparing with the HeadRush Prime): Duo FX algorithms
  A_COMP ("Compressor", group Dynamics: Type Ross / Dyna / Studio / Opto / Squash / Limiter, Sustain = threshold 0..-50
  dB, Attack, Release, Ratio, Level, Tone; soft knee, linked, OTA kinds saturate a little, Opto releases slower the
  more it squeezes) and A_ACOUSTIC ("Acoustic Sim", group Tone: Body Dreadnought / Jumbo / Parlor / Concert / Nylon /
  Resonator = two body resonances, a pickup-honk cut and a string-top shelf, Pick bell at 3.5 kHz, Low Cut, Width of
  a short wood ambience, Level; louder body/top settings are levelled down). Appended before A_OFF so presets keep
  their numbers (Off is 59 now); 8 + 7 presets of ours in make_presets.py; Duo 60 options, Quad DUO_NALGO 60, 71 effects.
- **Choruses sounded like tremolos** (Nov 2026, the user): the H90 backup's TriceraChorus presets (Lush Life, Chorus
  Lap) were converted with ldep as our Depth and mix 50: Lush Life became a 3.7 ms sweep at 5 Hz. h90_convert.py now
  takes the sweep as ddep us x ldep % (ours: Depth 100% = 3.5 ms) and the mix from preset_mix. TricraChrs (Duo and the
  Tri Chorus plugin): the fast ensemble wobble is 0.12 (was 0.35) of the sweep, the centre voice 0.45 (was 0.7: two
  voices alike on one side cancel and swell), the sweep 3.5 ms (was 4.5).
- **Akai's MPC plugin SDK** (Nov 2026, github.com/inmusic-software/mpc-plugin-builder-sdk; read, not vendored): MPC OS
  3.10.1+ loads plugins from `<drive>/VST2 Plugins/<Maker> - VST - <Name>/` (plugin.json: name, manufacturer, uid,
  format vst2, file32, kind, inputs/outputs; version.xml; Plugin Skins/) once Preferences > Enhancements (Beta) >
  External Plugin Support is on. The user is on Hakai 3.10.0 (no card loading) and waits for Hakai 3.10.1.
  `tools/card_packages.py` (run by build_firmware.sh) writes `<out>/card/VST2 Plugins/...` + a zip of all 16 from the
  firmware's own bundle (entries/*.xml give the names and uids). Its host-contract.md: effects get NO MIDI (so the
  firmware's extmidi add-on stays the way CCs reach our effects; card plugins find mpc_ext_midi_read the same way);
  processing is in place; on every prepare parameter 0 is nudged to 1.0 / 0.0 and straight back: that reset Duo FX
  (A algorithm), Ambient Lab (machine) and Vocal Rack (preset), so picklist.h holds a 0.0 / 1.0 write to parameter 0
  until the next call (a return to the old value drops both; any other call, a process or asking its text lets it
  through). `tools/host_contract_test.c` checks resvd2, the nudge (random settings) and in-place output for any plugin.
  **MPC OS 3.10.1 + the new HAKAI (Nov 2026; Akai works with HAKAI now, github.com/medampire/HAKAI releases):** no
  more firmware images. The user installs Akai's official 3.10.1 (MPC-3.10.1-Gen1-update.img from
  cdn.inmusicbrands.com/Software/MPC/MOPN4PCOPEN/, a new "AZ01" container: the rootfs is the xz stream at 0x154,
  glibc 2.39, `az01-launch-MPC` no longer sets LD_PRELOAD); HAKAI is now a drive folder (Hakai/ + autorun.sh, a
  "KEY" stick's autorun.sh calls /media/MPC SSD/autorun.sh) that MPC's own ScriptRunner runs (it asks first; root);
  it stages to /run, adds LD_PRELOAD by an acvs drop-in (/run/systemd/system/acvs.service.d/zz-hakai-gen1.conf) and
  restarts MPC; a reboot is stock. Ours works the same way: `mpc-remote/runtime/` = autorun.sh (runs HAKAI's
  hakai-autorun-gen1.sh first when a Hakai folder is on the same drive, so it can replace HAKAI's root autorun.sh),
  other-things-deploy.sh (stage: OtherThings/bin -> /run/other-things/bin, drop-in zz-other-things.conf with
  ExecStart= our mpc-launch; start: restart MPC unless our lib is already mapped, then mpc-remote via systemd-run
  unit other-things-remote) and mpc-launch (appends mpc-buttons.so to whatever LD_PRELOAD HAKAI's drop-in set: order
  independent; the 3-failed-starts and no-buttons rules kept). mpc-remote finds its own folder from /proc/self/exe
  (bin_path(); MPCB_BIN for the browser scripts). card_packages.py writes the whole drive: autorun.sh, OtherThings/,
  VST2 Plugins/, Other-Things-drive.zip. Checked: all 16 plugins and mpc-remote load under qemu with 3.10.1's
  libraries; the deploy scripts with stub systemctl. Device-untested: all of the runtime path, and mpc-buttons.so
  next to HAKAI's hakai_driver.so / mpc_cursor_devmode.so (both hook MIDI / DRM).
  The user wants to boot straight into HAKAI (no stock Akai): autorun.sh now leaves HAKAI's launcher choice (Option 2:
  /run/Hakai/launcher-mode "2" + launcher-mode.appchoice), so HAKAI's selector goes straight to its deploy (a file
  `hakai-ask` at the drive's top brings the screen back); one "YES" to MPC's script prompt remains. 3.10.1's MPC has
  an Enhancements option "Load Untrusted OS" (secure boot off) and a Developer Mode (SSH, unsigned autorun); a
  persistent image for it was looked into but inspecting the image's signing was blocked here: ask the user first.
  **Our 3.10.1 image** (Nov 2026, the user's ask, approved; they left auto mode for the inspection):
  `tools/build_3101_image.sh <Akai MPC-3.10.1-Gen1-update.img> <out> [sysroot]` (~1 min) = Akai's image + one boot
  service (`/usr/lib/other-things/boot.sh`, `other-things-boot.service`, enabled in /etc multi-user.target.wants):
  after acvs is up it finds a drive with `OtherThings/start.sh` ("MPC SSD" first; 3 min) and runs it (HAKAI's full
  mode + our add-on, no prompt); `OtherThings/no-boot` on the drive skips it. Runtime layout: start.sh is the real
  starter (in OtherThings/), the drive's root autorun.sh only calls it (for stock Akai; delete it with our image, or
  the ScriptRunner asks too). Container: `nam-mpc/firmware/az01img.py` (info / extract / build / selftest, byte-exact
  round trip): strings are u32 length + text + NUL padded to 4, partition length u64 at 0x110, SHA-1 at 0x140, data
  at 0x154 (xz, CRC32, 24 MiB blocks), 20-byte EOF tail; no signature; Akai's az01-image --verify (qemu) passes.
  rootfs ext4, ~21 MB free, /bin/sh is busybox (boot.sh tested under it). Device-untested; fallback: the Hakai
  3.10.0 image.
  Then (Nov 2026) the user wanted one image that does everything with just Update: back to the Hakai 3.10.0 full
  image (build_firmware.sh as before; fw357). The new HAKAI is 1.28 GB (Chrome, videos, Python) and can't go in an
  image, and 3.10.1's rootfs has ~21 MB free vs our ~39 MB. 3.10.1's az01-image reads the old v1 (FIT) format and
  verifies our 3.10.0 image (qemu). The user then installed the full 3.10.0 image and reported it working (Nov 2026;
  fw358, with the HeadRush-copy TONE3000 page, came after and isn't device-tested yet).
- MPC drives: `/sdcard` is an internal SD card; the user's cards mount as `/media/<label>`.
- Debugging only on the device needs a firmware round trip: write reports to every drive (see `mpc-remote/probe/`).
- Blocked in this environment: publishing the image via Git LFS, running third-party tools cloned from the
  internet, and an image check once flagged as persistence. Ask the user rather than working around a block.

## User-facing guide

The shareable setup guide (SD card layout, A2-only NAM, plugin list, remote) is a Claude doc:
https://claude.ai/code/artifact/bfce821e-6f5f-4e6e-838b-35ecb873c39d
