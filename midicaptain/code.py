# MIDI Captain STD (PaintAudio, 10 switches, RP2040, CircuitPython): pages of switches that send MIDI CCs for the
# MPC (MPC Looper, 0dd Rig; see config.py). Ours, for the user's MPC Live II firmware (repo: midicaptain/).
# Pins from PySwitch's pa_midicaptain_10.py / pa_midicaptain.py (github.com/Tunetown/PySwitch): switches active-low
# with pull-ups, NeoPixels on GP7 (3 per switch), DIN MIDI UART TX GP16 / RX GP17 at 31250, ST7789 240x240 on SPI1
# (CLK GP14, MOSI GP15, CS GP13, DC GP12). MIDI goes out of both USB and the 5-pin socket.
# Pins by the board's own names (board.GPn), as the first version that worked on the user's unit; the RP2040's raw
# names (microcontroller.pin.GPIOn) only for a name the board doesn't have. The second version used the raw names
# for all and the user's switches came out scrambled (Dec 2026), so this board's names don't match the raw numbers.
import time
import board
import microcontroller
import digitalio
import busio
import usb_midi
import config

def P(n):
    pin = getattr(board, "GP%d" % n, None)
    return pin if pin is not None else getattr(microcontroller.pin, "GPIO%d" % n)

SWITCH_PINS = {"1": 1, "2": 25, "3": 24, "4": 23, "UP": 20, "A": 9, "B": 10, "C": 11, "D": 18, "DOWN": 19}
PIXELS = {"1": (0, 1, 2), "2": (3, 4, 5), "3": (6, 7, 8), "4": (9, 10, 11), "UP": (12, 13, 14),
          "A": (15, 17, 16), "B": (18, 20, 19), "C": (21, 23, 22), "D": (24, 26, 25), "DOWN": (27, 29, 28)}
NAMES = ("1", "2", "3", "4", "A", "B", "C", "D")

# ---- switches
errors = []
switches = {}
for name, n in SWITCH_PINS.items():
    try:
        io = digitalio.DigitalInOut(P(n))
        io.direction = digitalio.Direction.INPUT
        io.pull = digitalio.Pull.UP
        switches[name] = io
    except Exception as e:   # (a pin in use or missing: that switch only)
        errors.append("sw %s: %s" % (name, e))
was_down = {name: False for name in SWITCH_PINS}
last_change = {name: 0.0 for name in SWITCH_PINS}
DEBOUNCE = 0.02

# ---- MIDI out: USB and the 5-pin socket
usb_out = usb_midi.ports[1] if len(usb_midi.ports) > 1 else None
try:
    din = busio.UART(P(16), P(17), baudrate=31250, timeout=0.001)
except Exception as e:
    din = None
    errors.append("din: %s" % e)

def send_cc(cc, value):
    msg = bytes((0xB0 | ((config.CHANNEL - 1) & 15), cc & 127, value & 127))
    for port in (usb_out, din):
        if port is not None:
            try:
                port.write(msg)
            except Exception:
                pass

# ---- LEDs (optional: works without the neopixel library)
try:
    import neopixel
    leds = neopixel.NeoPixel(P(7), 30, brightness=config.BRIGHT, auto_write=False)
except Exception as e:
    leds = None
    errors.append("leds: %s" % e)

def scale(colour, k):
    return (int(((colour >> 16) & 255) * k), int(((colour >> 8) & 255) * k), int((colour & 255) * k))

# ---- screen (optional: works without the display libraries)
screen = None
try:
    import displayio
    import terminalio
    from adafruit_display_text import label
    from adafruit_st7789 import ST7789
    try:
        from fourwire import FourWire
    except ImportError:
        from displayio import FourWire
    displayio.release_displays()
    spi = busio.SPI(P(14), P(15))
    bus = FourWire(spi, command=P(12), chip_select=P(13), reset=None)
    display = ST7789(bus, width=240, height=240, rowstart=80, rotation=180)
    group = displayio.Group()
    title = label.Label(terminalio.FONT, text="", color=0xFFFFFF, scale=3, x=8, y=120)
    cells = {}
    for i, name in enumerate(NAMES):   # 1-4 on top, A-D at the bottom, as the switches sit
        x = 4 + (i % 4) * 60
        y = 24 if i < 4 else 216
        cells[name] = label.Label(terminalio.FONT, text="", color=0xFFFFFF, x=x, y=y)
        group.append(cells[name])
    group.append(title)
    display.root_group = group
    screen = (title, cells)
    if errors:   # (shown small under the title for 5 s)
        note = label.Label(terminalio.FONT, text="\n".join(errors)[:120], color=0xFF4040, x=4, y=160)
        group.append(note)
except Exception as e:
    screen = None
    errors.append("screen: %s" % e)
print("MIDI Captain for MPC:", errors or "ok")

# ---- pages
page = config.START_PAGE % len(config.PAGES)
state = {}   # (page, switch) -> toggle 0/1, or a step's value
flash = {}   # switch -> time its press flash ends

def spec(p, name):
    s = config.PAGES[p][1].get(name)
    return s

def show():
    title_text, buttons = config.PAGES[page]
    if screen:
        screen[0].text = title_text
        for name in NAMES:
            s = buttons.get(name)
            text = s[0] if s else ""
            if s and s[1] == "step":
                text = "%s %d" % (s[0], state.get((page, name), 0))
            screen[1][name].text = text[:9]
    paint()

def paint():
    if leds is None:
        return
    now = time.monotonic()
    buttons = config.PAGES[page][1]
    for name in NAMES:
        s = buttons.get(name)
        colour = s[3] if s and len(s) > 3 else 0xFFFFFF
        if not s:
            k = 0
        elif flash.get(name, 0) > now:
            k = 1.0
        elif s[1] == "toggle" and state.get((page, name), 0):
            k = 1.0
        else:
            k = 0.12
        for px in PIXELS[name]:
            leds[px] = scale(colour, k)
    for name in ("UP", "DOWN"):
        k = 1.0 if flash.get(name, 0) > now else 0.12
        for px in PIXELS[name]:
            leds[px] = scale(0xFFFFFF, k)
    leds.show()

def pressed(name):
    global page
    flash[name] = time.monotonic() + 0.15
    if name in ("UP", "DOWN"):
        page = (page + (1 if name == "UP" else -1)) % len(config.PAGES)
        show()
        return
    s = spec(page, name)
    if not s:
        return
    kind, cc = s[1], s[2]
    if kind == "press":
        send_cc(cc, 127)
    elif kind == "toggle":
        v = 1 - state.get((page, name), 0)
        state[(page, name)] = v
        send_cc(cc, 127 if v else 0)
    elif kind == "step":
        count = s[4] if len(s) > 4 else 128
        v = (state.get((page, name), -1) + 1) % count
        state[(page, name)] = v
        send_cc(cc, v)
        show()

def run():
    flashing = False
    show()
    while True:
        now = time.monotonic()
        for name, io in switches.items():
            down = not io.value
            if down != was_down[name] and now - last_change[name] > DEBOUNCE:
                was_down[name] = down
                last_change[name] = now
                if down:
                    pressed(name)
                    flashing = True
        if flashing:
            paint()
            flashing = any(t > now for t in flash.values())
        time.sleep(0.002)

while True:   # (an error shows on the screen / blinks the UP and DOWN lights red, then it carries on)
    try:
        run()
    except Exception as e:
        print("error:", e)
        try:
            if screen:
                screen[0].text = "ERR " + str(e)[:14]
            if leds is not None:
                for px in PIXELS["UP"] + PIXELS["DOWN"]:
                    leds[px] = (255, 0, 0)
                leds.show()
        except Exception:
            pass
        time.sleep(1)
