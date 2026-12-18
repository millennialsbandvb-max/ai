# MIDI Captain STD (10 switches) for the MPC: what each switch sends. Edit freely (it's read at power-up).
# Switches: top row 1 2 3 4, bottom row A B C D; UP / DOWN change the page.
# A switch is (label, kind, cc[, colour]):
#   "press"  sends CC value 127 on each press (the MPC side acts on every press)
#   "toggle" sends 127 / 0 on alternate presses, its LEDs bright while 127 (e.g. an effect's bypass)
#   "step"   sends 0, 1, 2 ... (wraps at the 4th item) on each press (0dd Rig's bank)
#   "pc"     sends Program Change n (n = the 3rd item, 0 = the first) on TRACK_CHANNEL: MPC OS picks track n + 1;
#            the last one pressed stays lit
#   None     nothing on that switch

CHANNEL = 1          # MIDI channel 1-16: set 0dd Rig's MIDI Ch to the same (the looper follows 0dd Rig)
TRACK_CHANNEL = 16   # Program Changes for MPC tracks go out here. Keep it apart from CHANNEL: 0dd Rig loads a rig on a
                     # Program Change on its channel (and Duo FX / Ambient Lab / Light Show do too when on Omni)
BRIGHT = 0.25        # LED brightness 0..1
START_PAGE = 0

RED, GREEN, BLUE, AMBER, WHITE, CYAN, PURPLE = 0xFF0000, 0x00FF00, 0x0040FF, 0xFF8000, 0xFFFFFF, 0x00FFFF, 0xA000FF

PAGES = [
    ("TRACKS", {   # Program Change 0-7 = MPC tracks 1-8 (on TRACK_CHANNEL)
        "1": ("Track 1", "pc", 0, GREEN),
        "2": ("Track 2", "pc", 1, GREEN),
        "3": ("Track 3", "pc", 2, GREEN),
        "4": ("Track 4", "pc", 3, GREEN),
        "A": ("Track 5", "pc", 4, CYAN),
        "B": ("Track 6", "pc", 5, CYAN),
        "C": ("Track 7", "pc", 6, CYAN),
        "D": ("Track 8", "pc", 7, CYAN),
    }),
    ("LOOPER", {   # MPC Looper (CC 106-113)
        "1": ("Cycle", "press", 106, CYAN),
        "2": ("Play", "press", 107, GREEN),
        "3": ("Record", "press", 108, RED),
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
