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
BG_LEVEL = 0.6       # a song's screen background: its colour at this brightness
ALT_BG_LEVEL = 0.35  # a song's second page (DRUMS 2 ...): darker, to tell it's swapped
ALT_PALE = 0.15      # ... and its switch lights mixed this much toward white (0 = same as the first page)

RED, GREEN, BLUE, AMBER, WHITE, CYAN, PURPLE = 0xFF0000, 0x00FF00, 0x0040FF, 0xFF8000, 0xFFFFFF, 0x00FFFF, 0xA000FF
PINK = 0xFF2080
YELLOW, ORANGE, BROWN, DARK_BLUE = 0xFFC000, 0xFF5000, 0x702008, 0x0000A0   # (as the LEDs show them)

PAGES = [
    ("SONGS", {    # top row 1 2 3 4 UP: Program Change 0-4 (the chosen one lit); the bottom row A B C D DOWN follows it
        "programs": [0, 1, 2, 3, 4],
        "names": ["DRUMS", "BASS", "GUITAR", "KEYS", "VOICE"],   # shown big on the screen
        "labels": ["Drum", "Bass", "Gtr", "Keys", "Vox"],        # over the switches (4 letters fit)
        "colours": [PURPLE, CYAN, GREEN, AMBER, PINK],   # each song's colour (its switch's light, the screen's background)
        # Two modes a song: tap the song you're on to flip (its title shows "2"); picking a song starts it in its first.
        # Drums: the songs' layout first, then (tap Drum) its own: pads, shortcuts, TC.
        "modes": {0: ["default", 0], 1: ["default", "short1"], 2: ["default", "gtr2"], 3: ["default", "short1"], 4: ["default", "vox2"]},   # Guitar: its rig page; Voice: inserts
        "bottom": {
            "default": {   # every program but those listed below: the MPC's transport (MMC) and the looper's Undo / Redo
                "A": ("Rec", "mmc", 6, RED),
                "B": ("Play", "mmc", 3, GREEN),
                "C": ("Start", "mmc_start", 0, WHITE),
                "D": ("Stop", "mmc", 1, DARK_BLUE),
                "DOWN": ("Undo", "undo", 110, PURPLE, 111, YELLOW),   # cycles: Undo (CC 110, purple), then Redo (CC 111, yellow)
            },
            "short1": {    # Bass's and Keys' mode 2: the songs' layout with the remote's shortcut 1 on top UP (where Vox is;
                           # Voice is reached from Guitar)
                "UP": ("Short 1", "press", 89, CYAN),
                "A": ("Rec", "mmc", 6, RED),
                "B": ("Play", "mmc", 3, GREEN),
                "C": ("Start", "mmc_start", 0, WHITE),
                "D": ("Stop", "mmc", 1, DARK_BLUE),
                "DOWN": ("Undo", "undo", 110, PURPLE, 111, YELLOW),
            },
            "gtr2": {      # Guitar's mode 2: 0dd Rig's rig and FX 1 / 2 on top (Gtr stays, to flip back), transport + Clear below
                "1": ("Rig <", "press", 25, BLUE),
                "2": ("Rig >", "press", 24, BLUE),
                "4": ("FX1", "toggle", 81, RED),
                "UP": ("FX2", "toggle", 82, RED),
                "A": ("Rec", "mmc", 6, RED),
                "B": ("Play", "mmc", 3, GREEN),
                "C": ("Start", "mmc_start", 0, WHITE),
                "D": ("Stop", "mmc", 1, DARK_BLUE),
                "DOWN": ("Clear", "press", 112, PURPLE),   # the looper's Clear
            },
            "vox2": {      # Voice's mode 2: the track's inserts 1-4 on / off (MIDI Learn each on the MPC: CC 16-19, 127 on / 0 off;
                           # they start lit = on, so the first press turns one off); Vox stays, to flip back
                "1": ("Ins 1", "toggle", 16, CYAN, 1),
                "2": ("Ins 2", "toggle", 17, CYAN, 1),
                "3": ("Ins 3", "toggle", 18, CYAN, 1),
                "4": ("Ins 4", "toggle", 19, CYAN, 1),
                "A": ("Rec", "mmc", 6, RED),
                "B": ("Play", "mmc", 3, GREEN),
                "C": ("Start", "mmc_start", 0, WHITE),
                "D": ("Stop", "mmc", 1, DARK_BLUE),
                "DOWN": ("Undo", "undo", 110, PURPLE, 111, YELLOW),
            },
            0: {           # PC 0 (Drums): record, play from the start, drum pads A01 / A02 / A03 / A04, Timing Correct (a top switch can be listed too)
                "A": ("Rec", "mmc", 6, RED),
                "B": ("Start", "mmc_start", 0, GREEN),
                "C": ("Kick", "note", pad("A01"), WHITE),
                "D": ("Snr", "note", pad("A02"), YELLOW),
                "DOWN": ("Hat", "note", pad("A03"), ORANGE),
                "2": ("Short 1", "press", 89, CYAN),          # top 2 / 3 on Drums: the remote's shortcuts 1 and 2
                "3": ("Short 2", "press", 90, CYAN),
                "4": ("TC", "press", 91, CYAN),               # top 4 on Drums: the remote's shortcut 3 (Timing Correct is recorded into it)
                "UP": ("Open Hat", "note", pad("A04"), PINK),  # top UP on Drums: open hi-hat
            },
        },
    }),
    ("MPC", {      # the MPC itself (Preferences > MIDI/Sync: this input on, Receive MMC ticked); mutes by MIDI Learn on CC 27-31
                   # (free: none of our plugins use them; 102-105 were Chr0ma Console's module switches)
        "1": ("Play", "mmc", 3, GREEN),
        "2": ("Stop", "mmc", 1, WHITE),
        "3": ("Rec", "mmc", 6, RED),
        "4": ("Mute 5", "toggle", 31, AMBER),
        "A": ("Mute 1", "toggle", 27, AMBER),
        "B": ("Mute 2", "toggle", 28, AMBER),
        "C": ("Mute 3", "toggle", 29, AMBER),
        "D": ("Mute 4", "toggle", 30, AMBER),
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
