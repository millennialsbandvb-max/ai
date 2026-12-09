#!/usr/bin/env python3
"""GM Drums: an MPC drum program (.xpm) whose pads play the General MIDI drum notes (35 Acoustic Bass Drum ..
81 Open Triangle), with a placeholder sample for every one (synthesized here, our own; replace them with real ones:
keep the file names, or load new samples onto the pads on the MPC and save the program).

    make_gm_kit.py <out dir>      -> <out>/GM Drums/GM Drums.xpm + 47 WAVs, and <out>/GM-Drums.zip

Pads: bank A = the classic MPC layout of the common kit pieces (A01 Side Stick 37, A02 Kick 36, A03 Closed Hat 42,
A04 Clap 39, ...), banks B-C = the rest of the GM notes in order; each pad's note is its GM note, so MIDI from any
GM drum part plays the right sound. Hats choke each other (mute group 1), as do the cuicas, triangles, whistles,
guiros. The .xpm follows MPC's drum program format (tag names checked against MPC 3.10's own reader); one
instrument per pad, sample referenced by name, in the program's folder."""
import io
import math
import os
import sys
import wave
import zipfile

import numpy as np

SR = 44100
rng = np.random.default_rng(35)

GM = {
    35: "Acoustic Bass Drum", 36: "Bass Drum 1", 37: "Side Stick", 38: "Acoustic Snare", 39: "Hand Clap",
    40: "Electric Snare", 41: "Low Floor Tom", 42: "Closed Hi-Hat", 43: "High Floor Tom", 44: "Pedal Hi-Hat",
    45: "Low Tom", 46: "Open Hi-Hat", 47: "Low-Mid Tom", 48: "Hi-Mid Tom", 49: "Crash Cymbal 1", 50: "High Tom",
    51: "Ride Cymbal 1", 52: "Chinese Cymbal", 53: "Ride Bell", 54: "Tambourine", 55: "Splash Cymbal",
    56: "Cowbell", 57: "Crash Cymbal 2", 58: "Vibraslap", 59: "Ride Cymbal 2", 60: "Hi Bongo", 61: "Low Bongo",
    62: "Mute Hi Conga", 63: "Open Hi Conga", 64: "Low Conga", 65: "High Timbale", 66: "Low Timbale",
    67: "High Agogo", 68: "Low Agogo", 69: "Cabasa", 70: "Maracas", 71: "Short Whistle", 72: "Long Whistle",
    73: "Short Guiro", 74: "Long Guiro", 75: "Claves", 76: "Hi Wood Block", 77: "Low Wood Block",
    78: "Mute Cuica", 79: "Open Cuica", 80: "Mute Triangle", 81: "Open Triangle",
}
BANK_A = [37, 36, 42, 39, 40, 38, 46, 44, 48, 47, 45, 43, 49, 55, 51, 53]   # (the classic MPC bank A, clap for 82)
CHOKE = {42: 1, 44: 1, 46: 1, 78: 2, 79: 2, 80: 3, 81: 3, 71: 4, 72: 4, 73: 5, 74: 5}


# ---- the sounds ------------------------------------------------------------------------------------------------
def t(sec): return np.arange(int(SR * sec)) / SR
def dec(sec, d): return np.exp(-t(sec) / d)
def noise(sec): return rng.standard_normal(int(SR * sec))
def band(x, lo, hi):   # brick-wall band in the spectrum (fine for noise)
    X = np.fft.rfft(x); f = np.fft.rfftfreq(len(x), 1 / SR)
    X[(f < lo) | (f > hi)] = 0
    return np.fft.irfft(X, len(x))
def sweep(sec, f0, f1, tau, d, amp=1.0):   # a sine gliding f0 -> f1, decaying
    x = t(sec); f = f1 + (f0 - f1) * np.exp(-x / tau)
    return amp * np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-x / d)
def partials(sec, freqs, d, amps=None):
    x = t(sec); out = np.zeros_like(x)
    for i, f in enumerate(freqs): out += (amps[i] if amps else 1) * np.sin(2 * np.pi * f * x + i)
    return out * np.exp(-x / d)
def metal(sec, d, lo=3000, hi=16000, base=330):   # square-wave cluster (cymbals / hats), filtered
    x = t(sec); out = np.zeros_like(x)
    for r in (1.0, 1.4471, 1.6170, 1.9265, 2.5028, 2.6637):
        out += np.sign(np.sin(2 * np.pi * base * r * x + rng.uniform(0, 6)))
    return band(out + 0.5 * noise(sec), lo, hi) * np.exp(-x / d)
def fin(x, peak=0.9):
    n = int(SR * 0.005); x = x.copy(); x[-n:] *= np.linspace(1, 0, n)
    m = np.max(np.abs(x)); return x / m * peak if m else x

def kick(deep):
    s = 0.7
    return fin(np.tanh(1.5 * (sweep(s, 150 if deep else 170, 48 if deep else 55, 0.04, 0.3 if deep else 0.22) +
                              0.4 * sweep(s, 420, 160, 0.01, 0.02) + 0.3 * band(noise(s), 2500, 8000) * dec(s, 0.004))))
def snare(electric):
    s = 0.45
    body = sweep(s, 260, 185, 0.02, 0.07) + 0.5 * sweep(s, 340, 330, 1, 0.05)
    wires = band(noise(s), 1500 if not electric else 2500, 11000) * dec(s, 0.15 if not electric else 0.1)
    return fin((0.7 * body + wires) if not electric else np.tanh(2 * (0.5 * body + 1.2 * wires)))
def tom(f):
    s = 0.8
    return fin(sweep(s, f * 1.45, f, 0.03, 0.28) + 0.3 * sweep(s, f * 2.7, f * 2.3, 0.02, 0.06) +
               0.1 * band(noise(s), 300, 4000) * dec(s, 0.01))
def clap():
    s = 0.4; x = np.zeros(int(SR * s)); nz = band(noise(s), 900, 5000)
    for k, at in enumerate((0, 0.011, 0.022, 0.034)):
        i = int(at * SR); e = np.exp(-np.arange(len(x) - i) / SR / (0.007 if k < 3 else 0.14))
        x[i:] += nz[i:] * e
    return fin(x)
def side_stick(): s = 0.15; return fin(partials(s, [1650, 2300, 520], 0.015, [1, .5, .6]) + 0.4 * band(noise(s), 2000, 9000) * dec(s, 0.005))
def hat(sec, d): return fin(metal(sec, d, 6000, 16000))
def cymbal(sec, d, lo=3500, base=330): return fin(metal(sec, d, lo, 16000, base))
def ride(bell=False):
    s = 2.0 if not bell else 1.4
    ping = partials(s, [2900, 3620, 5100] if not bell else [740, 1110, 1660, 2490], 0.4 if not bell else 0.6)
    return fin((0.25 if not bell else 0.1) * metal(s, 0.9, 4000) / 3 + ping * (0.35 if not bell else 1.0))
def tambourine():
    s = 0.35; x = np.zeros(int(SR * s)); j = band(noise(s), 5000, 15000)
    for at in (0, 0.02, 0.05): i = int(at * SR); x[i:] += j[i:] * np.exp(-np.arange(len(x) - i) / SR / 0.06)
    return fin(x)
def cowbell(): s = 0.5; return fin(np.tanh(2 * band(np.sign(np.sin(2 * np.pi * 562 * t(s))) + np.sign(np.sin(2 * np.pi * 845 * t(s))), 400, 4000)) * dec(s, 0.12))
def vibraslap():
    s = 1.0; x = t(s); rate = 28 * np.exp(-x / 0.6) + 8
    clicks = (np.sin(2 * np.pi * np.cumsum(rate) / SR) > 0.97).astype(float)
    return fin(band(clicks * np.exp(-x / 0.45), 1500, 9000) + 0.2 * partials(s, [3100, 4500], 0.3))
def drum(f, d, slap=0.0): s = 0.5; return fin(sweep(s, f * 1.25, f, 0.015, d) + 0.25 * sweep(s, f * 2.1, f * 1.95, 0.01, d * 0.5) + slap * band(noise(s), 1500, 7000) * dec(s, 0.008))
def timbale(f): s = 0.6; return fin(sweep(s, f * 1.1, f, 0.01, 0.2) + 0.6 * partials(s, [f * 2.3, f * 3.6], 0.12) + 0.4 * band(noise(s), 2000, 8000) * dec(s, 0.02))
def agogo(f): s = 0.6; return fin(partials(s, [f, f * 2.4, f * 3.9], 0.18, [1, .4, .15]))
def shaker(lo, hi, d): s = 0.2; e = np.minimum(1, t(s) / 0.01) * dec(s, d); return fin(band(noise(s), lo, hi) * e)
def whistle(sec):
    x = t(sec); f = 2350 + 120 * np.sin(2 * np.pi * 30 * x)
    e = np.minimum(1, x / 0.01) * np.minimum(1, (sec - x) / 0.02)
    return fin((np.sin(2 * np.pi * np.cumsum(f) / SR) + 0.1 * band(noise(sec), 2000, 3000)) * e)
def guiro(sec, n):
    x = t(sec); out = np.zeros_like(x)
    for k in range(n):
        i = int(k * sec / n * SR); m = min(len(x), i + int(0.006 * SR))
        out[i:m] += 1
    return fin(band(out + 0.05 * noise(sec), 1500, 7000) * np.minimum(1, (sec - x) / 0.02 + 0.001))
def claves(): s = 0.25; return fin(partials(s, [2500, 6600], 0.04, [1, .2]))
def woodblock(f): s = 0.2; return fin(partials(s, [f, f * 2.9], 0.03, [1, .3]) + 0.2 * band(noise(s), 1000, 6000) * dec(s, 0.003))
def cuica(open_):
    s = 0.6 if open_ else 0.25; x = t(s); f = (520 if open_ else 700) + (380 if open_ else 150) * np.sin(np.pi * x / s)
    return fin(np.sin(2 * np.pi * np.cumsum(f) / SR) * np.minimum(1, x / 0.015) * np.exp(-x / (0.25 if open_ else 0.07)))
def triangle(open_): s = 2.5 if open_ else 0.25; return fin(partials(s, [4700, 6900, 9700, 12500], 0.9 if open_ else 0.05, [1, .5, .35, .2]))

SOUNDS = {
    35: lambda: kick(True), 36: lambda: kick(False), 37: side_stick, 38: lambda: snare(False), 39: clap,
    40: lambda: snare(True), 41: lambda: tom(82), 42: lambda: hat(0.12, 0.03), 43: lambda: tom(98),
    44: lambda: hat(0.15, 0.04), 45: lambda: tom(110), 46: lambda: hat(0.9, 0.3), 47: lambda: tom(131),
    48: lambda: tom(147), 49: lambda: cymbal(2.6, 0.75), 50: lambda: tom(175), 51: lambda: ride(False),
    52: lambda: cymbal(2.0, 0.5, 1500, 260), 53: lambda: ride(True), 54: tambourine,
    55: lambda: cymbal(1.2, 0.3, 4500, 420), 56: cowbell, 57: lambda: cymbal(3.0, 0.9, 3000, 300), 58: vibraslap,
    59: lambda: ride(False), 60: lambda: drum(420, 0.08, 0.2), 61: lambda: drum(290, 0.1, 0.2),
    62: lambda: drum(330, 0.03, 0.6), 63: lambda: drum(330, 0.18, 0.2), 64: lambda: drum(220, 0.22, 0.15),
    65: lambda: timbale(390), 66: lambda: timbale(270), 67: lambda: agogo(960), 68: lambda: agogo(640),
    69: lambda: shaker(4000, 14000, 0.05), 70: lambda: shaker(5000, 15000, 0.03), 71: lambda: whistle(0.12),
    72: lambda: whistle(0.55), 73: lambda: guiro(0.12, 6), 74: lambda: guiro(0.45, 22), 75: claves,
    76: lambda: woodblock(1600), 77: lambda: woodblock(1100), 78: lambda: cuica(False), 79: lambda: cuica(True),
    80: lambda: triangle(False), 81: lambda: triangle(True),
}


def sample_name(n): return "%d %s" % (n, GM[n])
def wav(x):
    b = io.BytesIO()
    with wave.open(b, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes())
    return b.getvalue()


def pad_notes():   # 128 pads: bank A classic, then the rest of GM, then every other note (each note on one pad)
    order = BANK_A + [n for n in sorted(GM) if n not in BANK_A]
    order += [n for n in range(128) if n not in order]
    return order


def xpm(lengths):
    notes = pad_notes()
    o = ['<?xml version="1.0" encoding="UTF-8"?>', "", "<MPCVObject>", "  <Version>",
         "    <File_Version>2.1</File_Version>", "    <Application>MPC-V</Application>",
         "    <Application_Version>3.10.0.49</Application_Version>", "    <Platform>Linux</Platform>", "  </Version>",
         '  <Program type="Drum">', "    <ProgramName>GM Drums</ProgramName>", "    <Instruments>"]
    for pad, n in enumerate(notes, 1):
        o.append('      <Instrument number="%d">' % pad)
        o.append("        <MuteGroup>%d</MuteGroup>" % CHOKE.get(n, 0))
        o.append("        <Layers>")
        for layer in range(1, 5):
            has = layer == 1 and n in GM
            o += ['          <Layer number="%d">' % layer,
                  "            <Active>%s</Active>" % ("True" if has else "False"),
                  "            <Volume>1.000000</Volume>", "            <Pan>0.500000</Pan>",
                  "            <Pitch>0.000000</Pitch>", "            <TuneCoarse>0</TuneCoarse>",
                  "            <TuneFine>0</TuneFine>", "            <VelStart>%d</VelStart>" % (0 if has else 0),
                  "            <VelEnd>127</VelEnd>", "            <SampleStart>0</SampleStart>",
                  "            <SampleEnd>%d</SampleEnd>" % (lengths.get(n, 0) if has else 0),
                  "            <Loop>False</Loop>", "            <Direction>0</Direction>", "            <Offset>0</Offset>",
                  "            <SampleName>%s</SampleName>" % (sample_name(n) if has else ""),
                  "            <SampleFile></SampleFile>", "            <SliceIndex>128</SliceIndex>",
                  "          </Layer>"]
        o += ["        </Layers>", "      </Instrument>"]
    o.append("    </Instruments>")
    o.append("    <PadNoteMap>")
    for pad, n in enumerate(notes, 1):
        o += ['      <PadNote number="%d">' % pad, "        <Note>%d</Note>" % n, "      </PadNote>"]
    o.append("    </PadNoteMap>")
    o.append("    <PadGroupMap>")
    for pad in range(1, 129):
        o += ['      <PadGroup number="%d">' % pad, "        <Group>0</Group>", "      </PadGroup>"]
    o += ["    </PadGroupMap>", "  </Program>", "</MPCVObject>", ""]
    return "\n".join(o)


def main():
    out = sys.argv[1]
    d = os.path.join(out, "GM Drums")
    os.makedirs(d, exist_ok=True)
    lengths = {}
    for n in sorted(GM):
        x = SOUNDS[n]()
        assert np.all(np.isfinite(x)) and np.max(np.abs(x)) > 0.1, n
        lengths[n] = len(x)
        with open(os.path.join(d, sample_name(n) + ".wav"), "wb") as f: f.write(wav(x))
    with open(os.path.join(d, "GM Drums.xpm"), "w", newline="\r\n") as f: f.write(xpm(lengths))
    with open(os.path.join(d, "Read me.txt"), "w") as f:
        f.write("GM Drums: an MPC drum program on the General MIDI drum notes.\n\n"
                "Copy the folder 'GM Drums' to your drive and load 'GM Drums.xpm' on the MPC.\n"
                "Bank A: the main kit (A01 Side Stick 37, A02 Kick 36, A03 Closed Hat 42, A04 Clap 39, A05 Electric\n"
                "Snare 40, A06 Snare 38, A07 Open Hat 46, A08 Pedal Hat 44, A09-A12 toms 48 47 45 43, A13 Crash 49,\n"
                "A14 Splash 55, A15 Ride 51, A16 Ride Bell 53). Banks B-C: the rest of the GM notes in order.\n"
                "Every pad plays on its GM note, so MIDI from any General MIDI drum part lands right.\n"
                "The sounds are placeholders: replace a WAV with your own under the same name, or load new samples\n"
                "onto the pads on the MPC and save the program.\n\nNotes:\n" +
                "".join("  %d  %s\n" % (n, GM[n]) for n in sorted(GM)))
    z = os.path.join(out, "GM-Drums.zip")
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED) as zf:
        for name in sorted(os.listdir(d)): zf.write(os.path.join(d, name), "GM Drums/" + name)
    print("wrote %s (%d bytes, %d sounds)" % (z, os.path.getsize(z), len(GM)))


if __name__ == "__main__":
    main()
