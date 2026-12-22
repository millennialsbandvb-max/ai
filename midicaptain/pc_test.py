# PC test of code.py: stand-ins for the board (switches, wheel, LEDs, USB / DIN MIDI); presses switches on every page
# (tracks page: MMC, notes, Program Change, Undo / Redo) and checks the MIDI sent on both outputs. Run: python3 -I midicaptain/pc_test.py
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
# TRACKS page: 1 / A = PC up / down. Drums (PC 0): Kick (note on / off), Rec (MMC), TC (CC 91), the MPC's Undo then Redo
tap("C"); tap("B"); tap("3"); tap("2"); tap("2")
tap("1")                                   # next: Bass (PC 1)
tap("UP")                                  # Short 1 (CC 89)
tap("1")                                   # next: Guitar (PC 2)
tap("3"); tap("UP"); tap("C"); tap("D"); tap("DOWN")   # FX1 on (CC 81), FX3 on (CC 83), Undo, Redo, Clear (110 / 111 / 112)
tap("2"); tap("3"); tap("UP"); tap("2")   # Swap to Guitar 2 (no PC): Rig < (CC 25), Clear Track (CC 89); Swap back
tap("1"); tap("1")                         # Keys (PC 3), Voice (PC 4)
tap("2"); tap("2"); tap("UP")              # Insert 1 off (CC 16 = 0), on again (127), Insert 4 off (CC 19 = 0)
tap("1"); tap("1")                         # Extra (PC 5), then round to Drums (PC 0)
tap("A")                                   # previous: Extra (PC 5)
turn(); tap("4")                           # MPC page: Tap Tempo (CC 117)
turn(); tap("1")                           # LOOPER: Cycle (CC 106)
turn(); tap("4")                           # RIG: Bank step (CC 20 = 0)
turn(); tap("C")                           # FX + MPC: shortcut 3 (CC 91)
tap("WHEEL"); tap("1")                     # the wheel's push: back to TRACKS (on Extra); next = Drums (PC 0)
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
want = ["90 25 7f", "90 25 00",                                              # Kick held, released (A01 = 37)
        "f0 7f 7f 06 06 f7",                                                   # Rec (MMC)
        "b0 5b 7f",                                                            # TC = shortcut 3
        "b0 73 7f", "b0 74 7f",                                                # the MPC's Undo, then Redo (CC 115 / 116)
        "c0 01", "b0 59 7f",                                                   # Bass, Short 1
        "c0 02", "b0 51 7f", "b0 53 7f", "b0 6e 7f", "b0 6f 7f", "b0 70 7f",   # Guitar, FX1, FX3, Undo, Redo, Clear
        "b0 19 7f", "b0 59 7f",                                                     # Guitar 2: Rig <, Clear Track
        "c0 03", "c0 04",                                                      # Keys, Voice
        "b0 10 00", "b0 10 7f", "b0 13 00",                                    # Insert 1 off, on, Insert 4 off
        "c0 05", "c0 00", "c0 05",                                             # Extra, round to Drums, back to Extra
        "b0 75 7f", "b0 6a 7f", "b0 14 00", "b0 5b 7f",                             # Tap, Cycle, Bank 0, Short 3
        "c0 00"]                                                                    # back on TRACKS: Drums
print("usb:", usb)
if usb != want: print("want:", want)
ok = usb == want and din == want
print("PASSED" if ok else "FAILED")
sys.exit(0 if ok else 1)
