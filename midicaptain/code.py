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
NAMES = ("1", "2", "3", "4", "UP", "A", "B", "C", "D", "DOWN")   # as they sit: top row, bottom row
TOP = NAMES[:5]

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
# ---- the wheel (PySwitch's pa_midicaptain_10.py: encoder GP2 / GP3, its push button GP0): turning it changes the page
WHEEL_STEP = getattr(config, "WHEEL_STEP", 1)        # pages per click of the wheel (-1 reverses the direction)
wheel = None
try:
    import rotaryio
    try:
        wheel = rotaryio.IncrementalEncoder(P(2), P(3), divisor=2)
    except TypeError:   # (an older CircuitPython without divisor)
        wheel = rotaryio.IncrementalEncoder(P(2), P(3))
except Exception as e:
    errors.append("wheel: %s" % e)
try:
    io = digitalio.DigitalInOut(P(0))
    io.direction = digitalio.Direction.INPUT
    io.pull = digitalio.Pull.UP
    switches["WHEEL"] = io
    SWITCH_PINS["WHEEL"] = 0
except Exception as e:
    errors.append("wheel button: %s" % e)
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

def send_raw(msg):
    for port in (usb_out, din):
        if port is not None:
            try:
                port.write(msg)
            except Exception:
                pass

def send_mmc(command):   # MIDI Machine Control (the MPC: Preferences > MIDI/Sync > Receive MMC): 1 Stop, 3 Play, 6 Record
    send_raw(bytes((0xF0, 0x7F, 0x7F, 0x06, command & 127, 0xF7)))

def send_pc(program):   # Program Change 0-127 on CHANNEL
    send_raw(bytes((0xC0 | ((config.CHANNEL - 1) & 15), program & 127)))

def send_mmc_start():   # MMC Stop, Locate to the start (00:00:00:00), Play: the MPC's Play Start
    send_mmc(1)
    send_raw(bytes((0xF0, 0x7F, 0x7F, 0x06, 0x44, 0x06, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF7)))
    send_mmc(3)

def send_note(note, velocity):   # Note On (velocity 0 = Note Off) on NOTE_CHANNEL, e.g. a drum plugin's kick
    ch = getattr(config, "NOTE_CHANNEL", config.CHANNEL)
    send_raw(bytes((0x90 | ((ch - 1) & 15), note & 127, velocity & 127)))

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
    bg_palette = displayio.Palette(1)   # the background: a track's colour on a tracks page, else black
    bg_palette[0] = 0x000000
    bg = displayio.Group(scale=10)      # (a 24 x 24 bitmap at 10x: the whole 240 x 240 screen, 72 bytes)
    bg.append(displayio.TileGrid(displayio.Bitmap(24, 24, 1), pixel_shader=bg_palette))
    group.append(bg)
    title = label.Label(terminalio.FONT, text="", color=0xFFFFFF, scale=4, x=8, y=120)   # (24 x 48 px letters)
    cells = {}
    for i, name in enumerate(NAMES):   # 1 2 3 4 UP on top, A B C D DOWN at the bottom, as the switches sit
        x = 1 + (i % 5) * 48   # (2x letters, 12 x 24 px: 4 to a line, 2 lines a switch)
        y = 16 if i < 5 else 194
        cells[name] = label.Label(terminalio.FONT, text="", color=0xFFFFFF, scale=2, x=x, y=y, line_spacing=1.1)
        group.append(cells[name])
    group.append(title)
    try:
        display.root_group = group   # (CircuitPython 8+)
    except AttributeError:
        display.show(group)          # (CircuitPython 7: Paint Audio's recovery firmware is 7.3.1)
    screen = (title, cells, bg_palette)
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
held = {}    # switch -> time it went down (for tap / hold switches)
playing = {} # switch -> the note it's sounding (so its Note Off is right even if the page changed meanwhile)
program = getattr(config, "START_PROGRAM", 0)   # the track page's chosen Program Change (its top row)
CYAN_PC = 0x00FFFF
BG_LEVEL = getattr(config, "BG_LEVEL", 0.6)   # a track's background: its colour at this brightness (white text reads on it)
ALT_BG_LEVEL = getattr(config, "ALT_BG_LEVEL", 0.35)   # a track's second page: the same colour, darker
ALT_PALE = getattr(config, "ALT_PALE", 0.4)            # ... and every switch's light mixed this much toward white

def second_page():   # a tracks page showing a track's second mode (DRUMS 2 ...)
    return is_songs(page) and mode.get(program, 0) > 0

def pale(colour, k):   # colour mixed k of the way toward white
    r, g, b = (colour >> 16) & 255, (colour >> 8) & 255, colour & 255
    return (int(r + (255 - r) * k) << 16) | (int(g + (255 - g) * k) << 8) | int(b + (255 - b) * k)
undo_next_redo = False   # an "undo" switch cycles: Undo, then Redo, then Undo...
mode = {}                # program -> its mode (0 = the first); tapping the track you're on flips it

def skey(name):   # a switch's toggle / step state: per page, and on a tracks page per track and mode too
    if is_songs(page):
        return (page, name, program, mode.get(program, 0))
    return (page, name)

def toggled(name, s):   # a toggle's state; its 5th item 1 = starts on (lit; the first press sends 0)
    return state.get(skey(name), s[4] if len(s) > 4 else 0)

def is_songs(p):   # a page whose top row picks a Program Change and whose bottom row follows it
    return isinstance(config.PAGES[p][1], dict) and "programs" in config.PAGES[p][1]

def spec(p, name):
    buttons = config.PAGES[p][1]
    if is_songs(p):
        mine = current_set(buttons)
        nav = buttons.get("navs", {}).get(program, buttons.get("nav"))   # ("navs": a track's own PC up / down switches)
        if nav:   # two switches step through the tracks (the rest are the track's own); the others are never track pickers
            if name in nav:
                n, m = step_page(buttons, nav[name])
                labels = buttons.get("labels", ())
                k = buttons["programs"].index(n)
                word = "PC^" if nav[name] > 0 else "PCv"   # (nav +1 = PC up, -1 = PC down)
                label = (labels[k] if k < len(labels) else "%d" % n) + (str(m + 1) if m else "")   # (a 2nd page: "Gtr2")
                return ("%s %s" % (word, label), "song", nav[name], song_colour(n))
            return cycle_view(mine.get(name))
        if name in TOP and name in mine:   # (a track's own use of a top switch, e.g. Drums' 4 and UP; the other tracks reach those)
            return cycle_view(mine[name])
        if name in TOP:
            i = TOP.index(name)
            n = buttons["programs"][i] if i < len(buttons["programs"]) else None
            labels = buttons.get("labels", ())
            name_ = labels[i] if i < len(labels) else "%d" % (i + 1)
            return None if n is None else (name_, "pc", n, song_colour(n))   # (its label, sends PC n)
        return cycle_view(mine.get(name))   # (each with its own light colour)
    return cycle_view(buttons.get(name))

def current_set(buttons):   # the track's switches in its current mode ("modes": {program: [set, set]}; one mode by default)
    sets = buttons["bottom"]
    modes = buttons.get("modes", {}).get(program)
    if modes:
        return sets.get(modes[mode.get(program, 0) % len(modes)], sets["default"])
    return sets.get(program, sets["default"])

def mode_count(buttons, n):
    return len(buttons.get("modes", {}).get(n, ())) or 1

def step_page(buttons, d):   # PC up / down: the next / previous track, on its first page (a "swap" switch turns its pages)
    progs = buttons["programs"]
    return progs[((progs.index(program) if program in progs else 0) + d) % len(progs)], 0

def cycle_view(s):   # an "undo" switch shows its next press: (Undo, colour) or, after an Undo, (Redo, its 6th item's colour)
    if s and s[1] == "undo" and undo_next_redo:
        return ("Redo", "undo", s[4], s[5] if len(s) > 5 else s[3])
    return s


def song_colour(n):   # PC n's colour on a tracks page (its "colours", in "programs" order)
    buttons = config.PAGES[page][1]
    cols = buttons.get("colours", ())
    progs = buttons["programs"]
    return cols[progs.index(n) % len(cols)] if cols and n in progs else CYAN_PC

def fit(text, width=4):   # a switch's name in 2 lines of 4 (the big letters)
    lines = []
    for w in text.split():
        if len(w) > width:   # too long: drop its vowels (Start > Strt), else cut it to 3 (Rhythm > Rhy)
            v = w[0] + "".join(ch for ch in w[1:] if ch.lower() not in "aeiou")
            w = v if len(v) <= width else w[:3]
        if lines and len(lines[-1]) + 1 + len(w) <= width:
            lines[-1] += " " + w
        else:
            lines.append(w)
    return "\n".join(lines[:2])

def show():
    title_text = config.PAGES[page][0]
    big = 4
    if is_songs(page):
        progs = config.PAGES[page][1]["programs"]
        names = config.PAGES[page][1].get("names", ())
        i = progs.index(program) if program in progs else -1
        title_text = (names[i] if 0 <= i < len(names) else "%d" % (i + 1)) if i >= 0 else "PC %d" % program
        if mode.get(program, 0):   # (a track's second mode: "DRUMS 2")
            title_text += " %d" % (mode[program] + 1)
        big = max(2, min(7, 240 // (6 * max(1, len(title_text)))))   # (as big as fits: GUITAR at 6x, 36 x 72 px letters)
    if screen:
        for name in NAMES:
            s = spec(page, name)
            text = s[0] if s else ""
            if s and s[1] == "step":
                text = "%s %d" % (s[0], state.get(skey(name), 0))
            screen[1][name].text = fit(text)
            screen[1][name].color = 0xFFFFFF
        screen[0].text = title_text
        screen[0].color = 0xFFFFFF
        screen[0].scale = big
        screen[0].x = max(0, (240 - 6 * big * len(title_text)) // 2)

        screen[2][0] = scale(song_colour(program), ALT_BG_LEVEL if second_page() else BG_LEVEL) if is_songs(page) else 0x000000
    paint()

def paint():
    if leds is None:
        return
    now = time.monotonic()
    for name in NAMES:
        s = spec(page, name)
        colour = s[3] if s and len(s) > 3 else 0xFFFFFF
        if not s:
            k = 0
        elif flash.get(name, 0) > now:
            k = 1.0
        elif s[1] == "toggle" and toggled(name, s):
            k = 1.0
        elif s[1] == "pc" and is_songs(page) and s[2] == program:   # (the chosen track lit)
            k = 1.0
        else:
            k = 0.12
        for px in PIXELS[name]:
            leds[px] = scale(pale(colour, ALT_PALE) if second_page() else colour, k)
    leds.show()

def pressed(name):
    global page, program, undo_next_redo
    flash[name] = time.monotonic() + 0.15
    held[name] = time.monotonic()
    if name == "WHEEL":   # pushing the wheel: back to the first page
        page = config.START_PAGE % len(config.PAGES)
        show()
        return
    s = spec(page, name)
    if not s:
        return
    kind, cc = s[1], s[2]
    if kind != "undo" and undo_next_redo:   # (any other switch, a track change too: back to Undo)
        undo_next_redo = False
        show()
    if kind == "undo":
        send_cc(cc, 127)   # (cycle_view gave Redo's CC after an Undo)
        undo_next_redo = not undo_next_redo
        show()
    elif kind == "song":   # step to the next / previous page (cycling; a track's 2nd page comes after its 1st)
        buttons = config.PAGES[page][1]
        n, m = step_page(buttons, cc)
        if n != program:   # (another track: its Program Change; within a track only the page changes)
            program = n
            send_pc(program)
        mode[program] = m
        show()
    elif kind == "swap":   # this track's other page (Guitar / Guitar 2); no Program Change
        buttons = config.PAGES[page][1]
        mode[program] = (mode.get(program, 0) + 1) % mode_count(buttons, program)
        show()
    elif kind == "mmc":
        send_mmc(cc)
    elif kind == "mmc_start":
        send_mmc_start()
    elif kind == "pc":
        send_pc(cc)
        if is_songs(page) and name in TOP:   # the bottom row changes with the track
            buttons = config.PAGES[page][1]
            if cc == program and mode_count(buttons, cc) > 1:   # the track you're on again: its next mode
                mode[cc] = (mode.get(cc, 0) + 1) % mode_count(buttons, cc)
            else:                                               # another track: in its first mode
                program = cc
                mode[cc] = 0
            show()
    elif kind == "note":   # sounds while held (released() ends it)
        send_note(cc, s[4] if len(s) > 4 else 127)
        playing[name] = s
    elif kind == "press":
        send_cc(cc, 127)
    elif kind == "toggle":
        v = 1 - toggled(name, s)
        state[skey(name)] = v
        send_cc(cc, 127 if v else 0)
    elif kind == "step":
        count = s[4] if len(s) > 4 else 128
        v = (state.get(skey(name), -1) + 1) % count
        state[skey(name)] = v
        send_cc(cc, v)
        show()

def released(name):   # a "note" switch's Note Off
    held.pop(name, None)
    s = playing.pop(name, None)
    if s and s[1] == "note":
        send_note(s[2], 0)

def turn_pages(steps):
    global page
    page = (page + steps) % len(config.PAGES)
    show()

def run():
    flashing = False
    show()
    last_wheel = wheel.position if wheel else 0
    while True:
        now = time.monotonic()
        if wheel:
            pos = wheel.position
            if pos != last_wheel:
                turn_pages((pos - last_wheel) * WHEEL_STEP)
                last_wheel = pos
        for name, io in switches.items():
            down = not io.value
            if down != was_down[name] and now - last_change[name] > DEBOUNCE:
                was_down[name] = down
                last_change[name] = now
                if down:
                    pressed(name)
                else:
                    released(name)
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
