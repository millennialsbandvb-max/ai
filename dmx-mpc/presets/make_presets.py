#!/usr/bin/env python3
"""thinkin DMX presets: look sets for copying a drum or keys part's MIDI onto a thinkin DMX track (the user's ask,
Dec 2026). The user's fixtures: RGBW, 4 channels each in groups of 4 from channel 1 (light n = channels 4n-3..4n:
R, G, B, W); 4 lights now, 11 later. Written as thinkin projects (.thinkin, a dmx track's dmxGroups + our
mpcLinkedTo / mpcLen / mpcFade), loaded on the MPC with OUTPUT > SAVE / LOAD > LOAD.

    make_presets.py <out dir>   -> <out>/thinkin DMX/*.thinkin and <out>/thinkin-DMX-presets.zip

Drums (General MIDI notes, as GM Drums / any GM drum part): kick red + white punch on all, snare white on all,
claps / side stick the middle lights, hats cyan on the outer lights (open hat rings), toms amber stepping across the
lights low to high, crashes a blue-white wash that fades, rides blue on the middle lights, the percussion notes a
colour each around the lights. Short flashes (Length) with fades, velocity = brightness.
Keys: every note a colour by its pitch (C red round the colour wheel to B), on a light by its octave (low notes left,
high right), on while held with a short fade."""
import colorsys
import json
import os
import sys
import zipfile


def light_ch(light):   # 1-based light -> its R channel
    return 4 * (light - 1) + 1


def rgbw(light, r=0, g=0, b=0, w=0):
    c = light_ch(light)
    return [[c, r], [c + 1, g], [c + 2, b], [c + 3, w]]


def group(note, name, values, length=0.0, fade=0.0):
    return {"note": note, "name": name, "values": values, "mpcLen": round(length, 3), "mpcFade": round(fade, 3)}


def drums(n_lights):
    L = list(range(1, n_lights + 1))
    mid = L[1:-1] if n_lights > 2 else L
    outer = [L[0], L[-1]]
    g, links = {}, {}

    def put(note, name, lights, rgbw_, length, fade):
        vals = []
        for l in lights: vals += rgbw(l, *rgbw_)
        g[note] = group(note, name, vals, length, fade)

    put(36, "Kick", L, (255, 0, 0, 120), 0.06, 0.30); links[35] = 36
    put(38, "Snare", L, (0, 0, 0, 255), 0.05, 0.22); links[40] = 38
    put(37, "Side Stick", mid, (0, 0, 0, 160), 0.03, 0.10)
    put(39, "Clap", mid, (255, 0, 160, 200), 0.05, 0.25)
    put(42, "Closed Hat", outer, (0, 150, 255, 0), 0.03, 0.08); links[44] = 42
    put(46, "Open Hat", outer, (0, 200, 255, 60), 0.10, 0.60)
    toms = [41, 43, 45, 47, 48, 50]   # low to high: across the lights
    for k, n in enumerate(toms):
        l = L[min(len(L) - 1, k * len(L) // len(toms))]
        put(n, "Tom %d" % (k + 1), [l], (255, 110, 0, 40), 0.06, 0.35)
    put(49, "Crash", L, (60, 120, 255, 255), 0.08, 1.60)
    links[57] = 49; links[52] = 49
    put(55, "Splash", L, (0, 200, 255, 200), 0.05, 0.80)
    put(51, "Ride", mid, (0, 40, 255, 40), 0.04, 0.40); links[59] = 51
    put(53, "Ride Bell", mid, (0, 220, 255, 120), 0.04, 0.60)
    palette = [(255, 0, 200), (255, 220, 0), (0, 255, 80), (160, 0, 255), (255, 90, 0), (0, 255, 220)]
    for k, n in enumerate([54, 56, 58] + list(range(60, 82))):
        r, gg, b = palette[k % len(palette)]
        put(n, "Perc %d" % n, [L[k % len(L)]], (r, gg, b, 0), 0.04, 0.30)
    return g, links


def keys(n_lights):
    g = {}
    names = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
    for n in range(128):
        r, gg, b = colorsys.hsv_to_rgb((n % 12) / 12.0, 1.0, 1.0)
        light = 1 + min(n_lights - 1, max(0, (n - 36) * n_lights // 48))   # C2 .. B5 spread across the lights
        g[n] = group(n, "%s%d" % (names[n % 12], n // 12 - 1), rgbw(light, int(r * 255), int(gg * 255), int(b * 255), 0), 0.0, 0.25)
    return g, {}


def project(name, groups, links):
    out = []
    for n in sorted(set(groups) | set(links)):
        if n in links:
            t = groups[links[n]]
            out.append({"note": n, "name": t["name"], "values": t["values"], "mpcLinkedTo": links[n]})
        else:
            out.append(groups[n])
    return {"format": "thinkin-project", "version": 1, "name": name,
            "tracks": [{"id": "mpc-dmx", "type": "dmx", "name": name, "dmxUniverse": 1, "dmxGroups": out}], "auxes": []}


def main():
    out = sys.argv[1]
    d = os.path.join(out, "thinkin DMX")
    os.makedirs(d, exist_ok=True)
    files = []
    for n_lights in (4, 11):
        for kind, fn in (("Drums", drums), ("Keys", keys)):
            name = "Preset %s %d RGBW" % (kind, n_lights)
            g, links = fn(n_lights)
            p = os.path.join(d, name + ".thinkin")
            with open(p, "w") as f: json.dump(project(name, g, links), f, indent=1)
            files.append(p)
    z = os.path.join(out, "thinkin-DMX-presets.zip")
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED) as zf:
        for p in files: zf.write(p, "thinkin DMX/" + os.path.basename(p))
    print("wrote %s (%d presets)" % (z, len(files)))


if __name__ == "__main__":
    main()
