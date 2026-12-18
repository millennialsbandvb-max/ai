MIDI Captain STD (black, 10 switches) for the MPC
==================================================

1. Plug the MIDI Captain into a computer while holding switch 1 (top left): its drive (MIDICAPTAIN / CIRCUITPY)
   opens writable.
2. Copy EVERYTHING on that drive to a folder on your computer first (to go back to Paint Audio's own program).
3. Copy code.py and config.py from this folder onto the drive (replace code.py). Keep the drive's lib folder.
4. Unplug, plug it into the MPC (USB) or use a 5-pin MIDI cable to the MPC's MIDI In.
5. On the MPC: set 0dd Rig's MIDI Ch to the channel in config.py (CHANNEL = 1). The looper follows 0dd Rig's channel.

UP / DOWN change the page; the screen shows the page and what each switch does.
  LOOPER   1 Cycle  2 Play  3 Record  4 Stop  /  A Undo  B Redo  C Clear  D All Play-Stop
  RIG      1 Rig <  2 Rig >  3 Rhythm/Signature  4 Bank  /  A-D FX 1-4 bypass
  FX + MPC 1-2 FX 5-6 bypass  3 Amp bypass  4 Looper follows MPC buttons on/off  /  A-D remote shortcuts 1-4

Change anything in config.py (labels, CCs, colours, pages). The screen and LEDs need the drive's lib folder
(neopixel, adafruit_st7789, adafruit_display_text: Paint Audio's own program uses them); without them the switches
still send MIDI.
