# MIDI Captain STD (10 switches) for the MPC: what each switch sends. Edit freely (it's read at power-up).
# Switches: top row 1 2 3 4, bottom row A B C D; UP / DOWN change the page.
# A switch is (label, kind, cc[, colour]):
#   "press"  sends CC value 127 on each press (the MPC side acts on every press)
#   "toggle" sends 127 / 0 on alternate presses, its LEDs bright while 127 (e.g. an effect's bypass); a 5th item 1 = starts on
#   "step"   sends 0, 1, 2 ... (wraps at the 4th item) on each press (0dd Rig's bank)
#   "mmc"    MIDI Machine Control, the MPC's own transport (no 0dd Rig needed): 3 Play, 1 Stop, 6 Record
#   "mmc_start" the MPC's Play Start (stop, back to the start, play)
#   "pc"     Program Change: the number is the program (0-127)
#   "note"   a MIDI note while held (velocity 127, or a 5th item), on NOTE_CHANNEL: e.g. a drum program's pad
#   "undo"   cycles: its CC (Undo), then the 5th item's CC (Redo, shown in the 6th item's colour); other switches reset it
# MPC buttons by CC (the firmware presses them, with the codes learned on the remote page's Learn buttons):
#   CC 115 Undo, 116 Redo (SHIFT + UNDO), 117 Tap Tempo; CC 89-92 = the remote's recorded shortcuts 1-4: 1 Clear Track, 2 TC Do, 3 TC (Timing Correct), 4 Tap
#   None     nothing on that switch

# Drum pads: the MPC drum program's pad note map. "classic" = a new drum program's default (A01 37, A02 36, A03 42,
# A04 82); "chromatic" = Chromatic C1 (A01 36, A02 37, A03 38, A04 39: newer kits). If the wrong pad sounds, flip it.
PAD_MAP = "classic"
PADS = {"classic": {"A01": 37, "A02": 36, "A03": 42, "A04": 82},
        "chromatic": {"A01": 36, "A02": 37, "A03": 38, "A04": 39}}
def pad(name):
    return PADS[PAD_MAP][name]

NOTE_CHANNEL = 1     # the channel the "note" switches play on (the drum plugin's track)
CHANNEL = 1          # MIDI channel 1-16: set 0dd Rig's MIDI Ch to the same (the looper follows 0dd Rig)
BRIGHT = 0.25        # LED brightness 0..1
START_PAGE = 0
BG_LEVEL = 0.6       # a track's screen background: its colour at this brightness
ALT_BG_LEVEL = 0.35  # a track's second page (DRUMS 2 ...): darker, to tell it's swapped
ALT_PALE = 0.15      # ... and its switch lights mixed this much toward white (0 = same as the first page)

RED, GREEN, BLUE, AMBER, WHITE, CYAN, PURPLE = 0xFF0000, 0x00FF00, 0x0040FF, 0xFF8000, 0xFFFFFF, 0x00FFFF, 0xA000FF
PINK = 0xFF2080
YELLOW, ORANGE, BROWN, DARK_BLUE = 0xFFC000, 0xFF5000, 0x702008, 0x0000A0   # (as the LEDs show them)

PAGES = [
    ("TRACKS", {    # one page a track: 1 / A step through the tracks (PC 0-5, cycling; the Jamstik does Play / Start / Stop);
                   # the other 8 switches are the track's own
        "programs": [0, 1, 2, 3, 4, 5],
        "names": ["DRUMS", "BASS", "GUITAR", "KEYS", "VOICE", "EXTRA"],   # shown big on the screen
        "labels": ["Drum", "Bass", "Gtr", "Keys", "Vox", "Xtra"],           # on the Prev / Next switches (4 letters fit)
        "colours": [PURPLE, CYAN, GREEN, AMBER, PINK, BLUE],   # each track's colour (the screen's background; Prev / Next light
                                                               # in the colour of the track they go to)
        "nav": {"A": -1, "1": 1},   # 1 (top row) = PC up, A (bottom row) = PC down
        "modes": {2: [2, "guitar2"]},   # Guitar has 2 pages (PC^ / PCv step through them; the 2nd is darker)
        "bottom": {
            # Undo on every track but Guitar = the MPC's own UNDO / REDO, pressed by the firmware on CC 115 / 116 (no
            # recorded shortcut needed: learn UNDO and SHIFT on the remote page); one switch, cycling Undo (purple) / Redo (yellow).
            # Guitar's Undo / Redo / Clear are the looper's (CC 110-112).
            "default": {   # every track not listed below: Rec (MMC) and the MPC's Undo / Redo
                "B": ("Rec", "mmc", 6, RED),
                "C": ("Undo", "undo", 115, PURPLE, 116, YELLOW),
            },
            0: {           # Drums: Kick, Snare, Hat on the bottom row (C, D, DOWN), Open Hat on UP (pads A01-A04, PAD_MAP);
                           # Undo, TC (shortcut 3), shortcut 1 on top (2, 3, 4); Rec on B
                "2": ("Undo", "undo", 115, PURPLE, 116, YELLOW),
                "3": ("TC", "press", 91, CYAN),               # the remote's shortcut 3 (Timing Correct is recorded into it)
                "4": ("Clr Trk", "press", 89, CYAN),          # the remote's shortcut 1
                "UP": ("Open Hat", "note", pad("A04"), PINK),
                "B": ("Rec", "mmc", 6, RED),
                "C": ("Kick", "note", pad("A01"), WHITE),
                "D": ("Snr", "note", pad("A02"), YELLOW),
                "DOWN": ("Hat", "note", pad("A03"), ORANGE),
            },
            1: {           # Bass
                "UP": ("Clr Trk", "press", 89, CYAN),
                "B": ("Rec", "mmc", 6, RED),
                "C": ("Undo", "undo", 115, PURPLE, 116, YELLOW),
            },
            2: {           # Guitar: 0dd Rig's FX 1-4 on / off on top; Rec and the looper's Undo, Redo, Clear (one switch each)
                "2": ("FX1", "toggle", 81, RED),
                "3": ("FX2", "toggle", 82, RED),
                "4": ("FX3", "toggle", 83, RED),
                "UP": ("FX4", "toggle", 84, RED),
                "B": ("Rec", "mmc", 6, RED),
                "C": ("Undo", "press", 110, PURPLE),
                "D": ("Redo", "press", 111, YELLOW),
                "DOWN": ("Clear", "press", 112, WHITE),
            },
            "guitar2": {   # Guitar 2 (PC^ from Guitar): 0dd Rig's Rig < / >, Tap (shortcut 4), Clear Track (shortcut 1)
                           # above the looper's Clear; the same bottom row
                "2": ("Rig <", "press", 25, BLUE),
                "3": ("Rig >", "press", 24, BLUE),
                "4": ("Tap", "press", 92, CYAN),
                "UP": ("Clr Trk", "press", 89, CYAN),
                "B": ("Rec", "mmc", 6, RED),
                "C": ("Undo", "press", 110, PURPLE),
                "D": ("Redo", "press", 111, YELLOW),
                "DOWN": ("Clear", "press", 112, WHITE),
            },
            3: {           # Keys
                "UP": ("Clr Trk", "press", 89, CYAN),
                "B": ("Rec", "mmc", 6, RED),
                "C": ("Undo", "undo", 115, PURPLE, 116, YELLOW),
            },
            4: {           # Voice: the track's inserts 1-4 on / off (MIDI Learn each on the MPC: CC 16-19, 127 on / 0 off;
                           # they start lit = on, so the first press turns one off)
                "2": ("Ins 1", "toggle", 16, CYAN, 1),
                "3": ("Ins 2", "toggle", 17, CYAN, 1),
                "4": ("Ins 3", "toggle", 18, CYAN, 1),
                "UP": ("Ins 4", "toggle", 19, CYAN, 1),
                "B": ("Rec", "mmc", 6, RED),
                "C": ("Undo", "undo", 115, PURPLE, 116, YELLOW),
            },
            5: {           # Extra: the remote's 4 recorded shortcuts (CC 89-92; 3 = Timing Correct)
                "2": ("Clr Trk", "press", 89, CYAN),
                "3": ("TC Do", "press", 90, CYAN),
                "4": ("TC", "press", 91, CYAN),
                "UP": ("Tap", "press", 92, CYAN),
                "B": ("Rec", "mmc", 6, RED),
                "C": ("Undo", "undo", 115, PURPLE, 116, YELLOW),
            },
        },
    }),
    ("MPC", {      # the MPC itself: transport by MMC (Preferences > MIDI/Sync: this input on, Receive MMC ticked);
                   # Undo / Redo / Tap Tempo by CC 115 / 116 / 117 = the MPC's own buttons, pressed by the firmware
                   # (learn UNDO, SHIFT and TAP TEMPO once on the remote page: Learn buttons)
        "1": ("Play", "mmc", 3, GREEN),
        "2": ("Stop", "mmc", 1, WHITE),
        "3": ("Rec", "mmc", 6, RED),
        "4": ("Tap", "press", 117, CYAN),
        "A": ("Undo", "press", 115, PURPLE),
        "B": ("Redo", "press", 116, YELLOW),
        "C": ("Start", "mmc_start", 0, GREEN),
        "D": ("Mute 1", "toggle", 27, AMBER),     # (MIDI Learn it to a track's mute, or ignore it)
    }),
    ("LOOPER", {   # MPC Looper (CC 106-113)
        "1": ("Cycle", "press", 106, CYAN),
        "2": ("Play", "press", 107, GREEN),
        "3": ("Rec", "press", 108, RED),
        "4": ("Stop", "press", 109, WHITE),
        "A": ("Undo", "press", 110, AMBER),
        "B": ("Redo", "press", 111, AMBER),
        "C": ("Clear", "press", 112, PURPLE),
        "D": ("All", "press", 113, BLUE),
    }),
    ("RIG", {      # 0dd Rig (CC 20-26, 81-84 = FX 1-4 bypass)
        "1": ("Rig <", "press", 25, BLUE),
        "2": ("Rig >", "press", 24, BLUE),
        "3": ("Rhythm", "toggle", 26, AMBER),     # 127 = this track's rhythm rig, 0 = its signature rig
        "4": ("Bank", "step", 20, PURPLE, 10),    # 0 Factory, 1 Live, 2-8 A-G, 9 Maskarade
        "A": ("FX1 Off", "toggle", 81, RED),
        "B": ("FX2 Off", "toggle", 82, RED),
        "C": ("FX3 Off", "toggle", 83, RED),
        "D": ("FX4 Off", "toggle", 84, RED),
    }),
    ("FX + MPC", {
        "1": ("FX5 Off", "toggle", 86, RED),
        "2": ("FX6 Off", "toggle", 87, RED),
        "3": ("Amp Off", "toggle", 85, RED),
        "4": ("MPC Btns", "press", 114, WHITE),   # the looper's Follow MPC Buttons on / off
        "A": ("Clr Trk", "press", 89, CYAN),      # the remote's recorded shortcuts 1-4
        "B": ("TC Do", "press", 90, CYAN),
        "C": ("TC", "press", 91, CYAN),
        "D": ("Tap", "press", 92, CYAN),
    }),
]
