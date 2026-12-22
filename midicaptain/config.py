# MIDI Captain STD (10 switches) for the MPC: what each switch sends. Edit freely (it's read at power-up).
# Switches: top row 1 2 3 4, bottom row A B C D; UP / DOWN change the page.
# A switch is (label, kind, cc[, colour]):
#   "press"  sends CC value 127 on each press (the MPC side acts on every press)
#   "toggle" sends 127 / 0 on alternate presses, its LEDs bright while 127 (e.g. an effect's bypass)
#   "step"   sends 0, 1, 2 ... (wraps at the 4th item) on each press (0dd Rig's bank)
#   "mmc"    MIDI Machine Control, the MPC's own transport (no 0dd Rig needed): 3 Play, 1 Stop, 6 Record
#   "mmc_start" the MPC's Play Start (stop, back to the start, play)
#   "pc"     Program Change: the number is the program (0-127)
#   "note"   a MIDI note while held (velocity 127, or a 5th item), on NOTE_CHANNEL: e.g. a drum program's pad
#   "undo"   cycles: its CC (Undo), then the 5th item's CC (Redo, shown in the 6th item's colour); other switches reset it
# MPC buttons by CC (the firmware presses them, with the codes learned on the remote page's Learn buttons):
#   CC 115 Undo, 116 Redo (SHIFT + UNDO), 117 Tap Tempo; CC 89-92 = the remote's recorded shortcuts 1-4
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

RED, GREEN, BLUE, AMBER, WHITE, CYAN, PURPLE = 0xFF0000, 0x00FF00, 0x0040FF, 0xFF8000, 0xFFFFFF, 0x00FFFF, 0xA000FF
PINK = 0xFF2080
YELLOW, ORANGE, BROWN, DARK_BLUE = 0xFFC000, 0xFF5000, 0x702008, 0x0000A0   # (as the LEDs show them)

PAGES = [
    ("SONGS", {    # top row 1 2 3 4 UP: Program Change 0-4 (the chosen one lit); the bottom row A B C D DOWN follows it
        "programs": [0, 1, 2, 3, 4],
        "names": ["DRUMS", "BASS", "GUITAR", "KEYS", "VOICE"],   # shown big on the screen
        "labels": ["Drum", "Bass", "Gtr", "Keys", "Vox"],        # over the switches (4 letters fit)
        "colours": [PURPLE, CYAN, GREEN, AMBER, PINK],   # each song's colour (its switch's light, the screen's background)
        "bottom": {
            "default": {   # every program but those listed below: the MPC's transport (MMC) and the looper's Undo / Redo
                "A": ("Rec", "mmc", 6, RED),
                "B": ("Play", "mmc", 3, GREEN),
                "C": ("Start", "mmc_start", 0, WHITE),
                "D": ("Stop", "mmc", 1, DARK_BLUE),
                "DOWN": ("Undo", "undo", 115, PURPLE, 116, YELLOW),   # cycles: the MPC's Undo (CC 115), then its Redo (CC 116)
                # (the looper's own Undo / Redo instead: 110, 111)
            },
            0: {           # PC 0 (Drums): record, play from the start, drum pads A01 / A02 / A03 / A04, Timing Correct (a top switch can be listed too)
                "A": ("Rec", "mmc", 6, RED),
                "B": ("Start", "mmc_start", 0, GREEN),
                "C": ("Kick", "note", pad("A01"), WHITE),
                "D": ("Snr", "note", pad("A02"), YELLOW),
                "DOWN": ("Hat", "note", pad("A03"), ORANGE),
                "4": ("TC", "press", 91, CYAN),               # top 4 on Drums: the remote's shortcut 3 (Timing Correct is recorded into it)
                "UP": ("Open Hat", "note", pad("A04"), PINK),  # top UP on Drums: open hi-hat (Keys / Voice: from Bass or Guitar)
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
        "3": ("Rhythm", "toggle", 26, AMBER),     # 127 = this song's rhythm rig, 0 = its signature rig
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
        "A": ("Short 1", "press", 89, CYAN),      # the remote's recorded shortcuts 1-4
        "B": ("Short 2", "press", 90, CYAN),
        "C": ("Short 3", "press", 91, CYAN),
        "D": ("Short 4", "press", 92, CYAN),
    }),
]
