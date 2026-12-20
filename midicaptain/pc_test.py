# PC test of code.py: stand-ins for the board (switches, wheel, LEDs, USB / DIN MIDI); presses switches on every page
# (songs page: MMC, notes, Program Change, Undo / Redo) and checks the MIDI sent on both outputs. Run: python3 -I midicaptain/pc_test.py
import sys, types
import os
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sent = []
class Pin:
    def __init__(s, n): s.n = n
board = types.ModuleType("board")
for n in range(30):
    setattr(board, "GP%d" % n, Pin(n))
microcontroller = types.ModuleType("microcontroller")
microcontroller.pin = types.SimpleNamespace(**{"GPIO%d" % n: Pin(n) for n in range(30)})
pins = {}
class DIO:
    def __init__(s, pin): s.pin = pin; s.value = True; pins[pin.n] = s
digitalio = types.ModuleType("digitalio")
digitalio.DigitalInOut = DIO
digitalio.Direction = types.SimpleNamespace(INPUT=0)
digitalio.Pull = types.SimpleNamespace(UP=1)
class Port:
    def __init__(s, tag): s.tag = tag
    def write(s, b): sent.append((s.tag, bytes(b)))
busio = types.ModuleType("busio")
busio.UART = lambda *a, **k: Port("din")
usb_midi = types.ModuleType("usb_midi"); usb_midi.ports = [None, Port("usb")]
class NP(list):
    def __init__(s, pin, n, **k): super().__init__([(0, 0, 0)] * n)
    def show(s): pass
neopixel = types.ModuleType("neopixel"); neopixel.NeoPixel = NP
for name, m in (("board", board), ("microcontroller", microcontroller), ("digitalio", digitalio), ("busio", busio), ("usb_midi", usb_midi), ("neopixel", neopixel)):
    sys.modules[name] = m
import time as _t
clock = [0.0]
PIN = {"1": 1, "2": 25, "3": 24, "4": 23, "UP": 20, "A": 9, "B": 10, "C": 11, "D": 18, "DOWN": 19, "WHEEL": 0}
class Wheel:   # rotaryio stand-in: the script turns it
    position = 0
    def __init__(s, *a, **k): pass
rotaryio = types.ModuleType("rotaryio"); rotaryio.IncrementalEncoder = Wheel
sys.modules["rotaryio"] = rotaryio
script = []
def tap(n): script.extend([("down", n), ("wait",), ("up", n), ("wait",)])
def turn(k=1): script.extend([("turn", k), ("wait",)])
# SONGS page, Drums (PC 0) starts in the songs' layout; tap Drum: its pads page: Rec (MMC), Start (MMC stop + locate + play),
# Kick (note on / off), TC (CC 91)
tap("1")
tap("A"); tap("B"); tap("C"); tap("4")
tap("2"); tap("3")                         # Drums' pads page: top 2 / 3 = shortcuts 1 / 2 (CC 89 / 90)
tap("1")                                   # Drum again: back to the songs' layout (PC 0 again)
tap("2")                                   # Bass (PC 1): the bottom row changes
tap("2"); tap("UP"); tap("2")              # Bass again: its mode 2, Short 1 on UP (CC 89), Bass again: back
tap("DOWN"); tap("DOWN"); tap("A")         # Undo (CC 110), then Redo (CC 111), then Rec (MMC)
tap("3"); tap("3")                         # Guitar (PC 2), then Gtr again: its mode 2
tap("1"); tap("4"); tap("DOWN")            # Rig < (CC 25), FX1 on (CC 81), Clear (CC 112)
tap("3")                                   # Gtr again: back to mode 1
tap("UP"); tap("UP")                       # Voice (PC 4), then Vox again: its inserts
tap("1"); tap("1"); tap("4")               # Insert 1 off (CC 16 = 0), on again (127), Insert 4 off (CC 19 = 0)
tap("UP")                                  # Vox again: back to mode 1
turn(); tap("4")                           # MPC page: Mute 5 toggle (CC 101)
turn(); tap("1")                           # LOOPER: Cycle (CC 106)
turn(); tap("4")                           # RIG: Bank step (CC 20 = 0)
turn(); tap("C")                           # FX + MPC: shortcut 3 (CC 91)
tap("WHEEL"); tap("1")                     # the wheel's push: back to SONGS; 1 = Drums (PC 0)
class Done(BaseException): pass            # (code.py's loop catches Exception)
def sleep(dt):
    clock[0] += 0.05
    if not script: raise Done
    step = script.pop(0)
    if step[0] == "down": pins[PIN[step[1]]].value = False
    elif step[0] == "up": pins[PIN[step[1]]].value = True
    elif step[0] == "turn": Wheel.position += step[1]
fake_time = types.ModuleType("time"); fake_time.monotonic = lambda: clock[0]; fake_time.sleep = sleep
sys.modules["time"] = fake_time
try:
    exec(compile(open(os.path.join(HERE, "code.py")).read(), "code.py", "exec"), {"__name__": "__main__"})
except Done:
    pass
usb = [b.hex(" ") for t, b in sent if t == "usb"]
din = [b.hex(" ") for t, b in sent if t == "din"]
want = ["c0 00",                                                              # Drum: its pads page
        "f0 7f 7f 06 06 f7",                                                   # Rec (MMC)
        "f0 7f 7f 06 01 f7", "f0 7f 7f 06 44 06 01 00 00 00 00 00 f7", "f0 7f 7f 06 03 f7",   # Start
        "90 25 7f", "90 25 00",                                                     # Kick held, released (A01 = 37)
        "b0 5b 7f",                                                                 # TC = shortcut 3
        "b0 59 7f", "b0 5a 7f",                                                     # Short 1, Short 2
        "c0 00",                                                                    # Drum again: the songs' layout
        "c0 01",                                                                    # Bass
        "c0 01", "b0 59 7f", "c0 01",                                               # Bass again, Short 1, Bass again
        "b0 6e 7f", "b0 6f 7f", "f0 7f 7f 06 06 f7",                                # Undo, Redo, Rec
        "c0 02", "c0 02",                                                           # Guitar, Gtr again (mode 2)
        "b0 19 7f", "b0 51 7f", "b0 70 7f",                                         # Rig <, FX1 on, Clear
        "c0 02",                                                                    # Gtr again (mode 1)
        "c0 04", "c0 04",                                                           # Voice, Vox again (mode 2)
        "b0 10 00", "b0 10 7f", "b0 13 00",                                         # Insert 1 off, on, Insert 4 off
        "c0 04",                                                                    # Vox again (mode 1)
        "b0 1f 7f", "b0 6a 7f", "b0 14 00", "b0 5b 7f",                             # Mute 5, Cycle, Bank 0, Short 3
        "c0 00"]                                                                    # back on SONGS: Drums
print("usb:", usb)
if usb != want: print("want:", want)
ok = usb == want and din == want
print("PASSED" if ok else "FAILED")
sys.exit(0 if ok else 1)
