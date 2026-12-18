# PC test of code.py: stand-ins for the board (switches, LEDs, USB / DIN MIDI); taps every switch on every page
# and checks the CCs sent. Run: python3 -I midicaptain/pc_test.py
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
PIN = {"1": 1, "2": 25, "3": 24, "4": 23, "UP": 20, "A": 9, "B": 10, "C": 11, "D": 18, "DOWN": 19}
script = []
def tap(n): script.extend([("down", n), ("wait",), ("up", n), ("wait",)])
for n in ["1", "2", "3", "4", "A", "B", "C", "D"]: tap(n)                 # LOOPER
tap("UP"); tap("1"); tap("2"); tap("3"); tap("3"); tap("4"); tap("4"); tap("A"); tap("A")   # RIG
tap("UP"); tap("4"); tap("A")                                              # FX + MPC
tap("UP"); tap("1")                                                        # wraps back to LOOPER
class Done(Exception): pass
def sleep(dt):
    clock[0] += 0.05
    if not script: raise Done
    step = script.pop(0)
    if step[0] == "down": pins[PIN[step[1]]].value = False
    elif step[0] == "up": pins[PIN[step[1]]].value = True
fake_time = types.ModuleType("time"); fake_time.monotonic = lambda: clock[0]; fake_time.sleep = sleep
sys.modules["time"] = fake_time
try:
    exec(compile(open(os.path.join(HERE, "code.py")).read(), "code.py", "exec"), {"__name__": "__main__"})
except Done:
    pass
usb = [b.hex(" ") for t, b in sent if t == "usb"]
din = [b.hex(" ") for t, b in sent if t == "din"]
want = ["b0 6a 7f", "b0 6b 7f", "b0 6c 7f", "b0 6d 7f", "b0 6e 7f", "b0 6f 7f", "b0 70 7f", "b0 71 7f",
        "b0 19 7f", "b0 18 7f", "b0 1a 7f", "b0 1a 00", "b0 14 00", "b0 14 01", "b0 51 7f", "b0 51 00",
        "b0 72 7f", "b0 59 7f", "b0 6a 7f"]
print("usb:", usb)
ok = usb == want and din == want
print("PASSED" if ok else "FAILED")
sys.exit(0 if ok else 1)
