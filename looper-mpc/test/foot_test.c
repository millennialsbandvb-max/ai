/* MPC Looper's footswitch CCs (ours, port.py): this program stands in for the MPC add-on (mpc_ext_midi_read, built
 * with -rdynamic so the plugin's weak reference finds it) and for 0dd Rig's MIDI Ch file (LOOPER_RIG_CH).
 *   foot_test <plugin.so> <scratch dir>     (MPC_PLUGIN_FOLDER = <scratch>/data, the looper's Content/) */
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../../nam-mpc/src/vst2.h"

static unsigned char ring[256][3];
static unsigned head;
__attribute__((visibility("default"))) int mpc_ext_midi_read(unsigned *pos, unsigned char msg[3]) {
    if (*pos == 0xffffffffu) { *pos = head; return 0; }
    if (*pos == head) return 0;
    memcpy(msg, ring[*pos % 256], 3);
    (*pos)++;
    return 1;
}
/* the panel's ring (MPC's own buttons), as the add-on's mpc_panel_midi_read */
static unsigned char pring[256][3];
static unsigned phead;
__attribute__((visibility("default"))) int mpc_panel_midi_read(unsigned *pos, unsigned char msg[3]) {
    if (*pos == 0xffffffffu) { *pos = phead; return 0; }
    if (*pos == phead) return 0;
    memcpy(msg, pring[*pos % 256], 3);
    (*pos)++;
    return 1;
}
static void panel(int st, int d1, int d2) { pring[phead % 256][0] = (unsigned char)st; pring[phead % 256][1] = (unsigned char)d1;
                                            pring[phead % 256][2] = (unsigned char)d2; phead++; }
static void cc(int ch, int num, int val) { ring[head % 256][0] = (unsigned char)(0xb0 | (ch - 1)); ring[head % 256][1] = (unsigned char)num;
                                           ring[head % 256][2] = (unsigned char)val; head++; }
/* the MPC's transport (VstTimeInfo), answered only once the test turns it on: playing / recording at 120 BPM */
typedef struct { double samplePos, sampleRate, nanoSeconds, ppqPos, tempo, barStartPos, cycleStartPos, cycleEndPos;
                 int32_t timeSigNumerator, timeSigDenominator, smpteOffset, smpteFrameRate, samplesToNextClock, flags; } TimeInfo;
static TimeInfo ti;
static int timeon, tplaying, trecording, tfrozen;
static double ppqoff;   /* added to the position: a negative count-in */
static volatile int told_high;   /* the host was told about a ring piece past parameter 127 (upstream told only 0..127) */
static intptr_t host(AEffect *e, int32_t op, int32_t i, intptr_t v, void *p, float o) {
    if (op == 0 && i >= 160 && i < 254) told_high = 1;   /* audioMasterAutomate */
    (void)e; (void)i; (void)v; (void)p; (void)o;
    if (op == 7 && timeon) {   /* audioMasterGetTime */
        ti.sampleRate = 44100; ti.tempo = 120; ti.ppqPos = ti.samplePos / 44100 * 2 + ppqoff; ti.barStartPos = floor(ti.ppqPos / 4) * 4;
        ti.timeSigNumerator = 4; ti.timeSigDenominator = 4;
        ti.flags = (tplaying ? 2 : 0) | (trecording ? 8 : 0) | 512 | 1024 | 2048 | 8192;
        return (intptr_t)&ti;
    }
    return op == 1 ? 2400 : 0;   /* audioMasterVersion */
}
static AEffect *fx;
static float bl[256], br[256], ol[256], orr[256];
static double ph;
static void run(double sec) {   /* a tone in, real time-ish (the looper's disk worker runs beside) */
    float *in[2] = {bl, br}, *out[2] = {ol, orr};
    for (int b = 0; b < (int)(sec * 44100 / 256); b++) {
        for (int k = 0; k < 256; k++) { bl[k] = br[k] = 0.3f * (float)sin(ph); ph += 2 * M_PI * 220 / 44100; }
        fx->processReplacing(fx, in, out, 256);
        if (tplaying && !tfrozen) ti.samplePos += 256;
        usleep(2000);
    }
}
static const char *ST[] = {"EMPTY", "ARMED", "REC", "PLAY", "STOP", "DUB", "FINISH", "BUSY", "TOO LONG", "PAUSED",
                           "RAM LIMIT", "DISK ERROR", "SET NORMAL"};
static const char *state(int loop) { int s = (int)lrintf(fx->getParameter(fx, 19 + 10 * loop) * 12); return s >= 0 && s <= 12 ? ST[s] : "?"; }
static int fails;
static void expect(int loop, const char *want, const char *what) {
    const char *s = state(loop);
    int ok = !strcmp(s, want);
    if (!ok) fails++;
    printf("%s  L%d %s after %s\n", ok ? "PASS" : "FAIL", loop + 1, s, what);
}
static void waitfor(const char *want, double timeout, const char *what) {   /* (the bar grid: takes start on a bar) */
    for (double t = 0; t < timeout && strcmp(state(0), want); t += 0.05) run(0.05);
    expect(0, want, what);
}
static int param_int(int i, int max) { return (int)lrintf(fx->getParameter(fx, i) * max); }
static void selected(int want, const char *what) {
    int n = (int)lrintf(fx->getParameter(fx, 51) * 3), ok = n == want;
    if (!ok) fails++;
    printf("%s  selected loop %d after %s\n", ok ? "PASS" : "FAIL", n + 1, what);
}
static void ringis(int loop, int group, const char *what) {   /* the round display: colour group = frame / 12 */
    int f = (int)lrintf(fx->getParameter(fx, 123 + loop) * 71), ok = f / 12 == group;
    if (!ok) fails++;
    printf("%s  ring %d group %d (want %d, frame %d) after %s\n", ok ? "PASS" : "FAIL", loop + 1, f / 12, group, f, what);
}
static void press(int ch, int num) { cc(ch, num, 127); run(0.05); }

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: foot_test <plugin.so> <scratch dir>\n"); return 2; }
    char path[1024];
    snprintf(path, sizeof path, "%s/data", argv[2]); setenv("MPC_PLUGIN_FOLDER", path, 1);
    static char settings[1024];   /* the MPC's settings file (no Count-In entry until the MPC test) */
    snprintf(settings, sizeof settings, "%s/MPC.settings", argv[2]); setenv("LOOPER_MPC_SETTINGS", settings, 1); unlink(settings);
    snprintf(path, sizeof path, "%s/transport.txt", argv[2]); setenv("LOOPER_LOG", path, 1); unlink(path);
    snprintf(path, sizeof path, "%s/rig-ch", argv[2]); setenv("LOOPER_RIG_CH", path, 1);
    FILE *f = fopen(path, "w"); fprintf(f, "5\n"); fclose(f);   /* 0dd Rig on MIDI Ch 5 */
    /* MPC's buttons as the remote learned them (made-up codes: notes with a 0-velocity release, a CC, a note-off) */
    snprintf(path, sizeof path, "%s/buttons.conf", argv[2]); setenv("LOOPER_BUTTONS", path, 1);
    f = fopen(path, "w");
    fprintf(f, "menu 90 10 7f 90 10 00\nrec 90 49 7f 90 49 00\noverdub 90 4a 7f 90 4a 00\nstop b0 51 7f b0 51 00\n"
               "play 90 52 7f 80 52 00\nplaystart 90 53 7f 80 53 00\n");
    fclose(f);
    snprintf(path, sizeof path, "%s/rig-ch", argv[2]);
    void *so = dlopen(argv[1], RTLD_NOW);
    if (!so) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    AEffect *(*entry)(audioMasterCallback) = (AEffect * (*)(audioMasterCallback)) dlsym(so, "VSTPluginMain");
    fx = entry(host);
    fx->dispatcher(fx, effOpen, 0, 0, 0, 0);
    fx->dispatcher(fx, effSetSampleRate, 0, 0, 0, 44100);
    fx->dispatcher(fx, effSetBlockSize, 0, 256, 0, 0);
    fx->dispatcher(fx, effMainsChanged, 0, 1, 0, 0);
    /* one looper, always synced: 1-bar takes (2 s at 120 BPM), starting on the bar */
    fx->setParameter(fx, 18, 1.0f / 6);
    run(0.5);
    enum { CYCLE = 106, PLAY, REC, STOP, UNDO, REDO, CLEAR, ALL };
    enum { LSTATE = 124, POS = 125, SEG = 126 };
    expect(0, "EMPTY", "start");
    if (param_int(110, 2) != 2 || param_int(102, 1) != 1) { fails++; printf("FAIL  not synced (quantize / sync)\n"); }
    press(1, REC); press(1, PLAY); run(0.3); expect(0, "EMPTY", "Record + Play on ch 1 (rig is on ch 5)");
    press(5, PLAY); run(0.3); expect(0, "EMPTY", "Play alone on an empty loop");
    press(5, REC); run(0.3); expect(0, "EMPTY", "Record (armed: nothing starts)");
    if (param_int(LSTATE, 5) != 1) { fails++; printf("FAIL  Looper readout %d (want 1 ARMED)\n", param_int(LSTATE, 5)); }
    press(5, PLAY); waitfor("REC", 3, "Play on the armed loop (records from the bar)");
    if (param_int(LSTATE, 5) != 2) { fails++; printf("FAIL  Looper readout %d (want 2 REC)\n", param_int(LSTATE, 5)); }
    waitfor("DUB", 3, "the 1-bar take (into overdub)");
    press(5, REC); run(0.5); expect(0, "PLAY", "Record in overdub (overdub off)");
    run(0.6);
    { int lit = 0, ends = 0, bad = 0;   /* 1 bar: 4 beats of 32 pieces; frame 2 + (colour*3 + level)*2 + end */
      for (int k = 0; k < 128; k++) { int v = param_int(SEG + k, 25); ends += v % 2;
        if (v >= 2) { lit += (v - 2) / 2 % 3 >= 1; if ((v - 2) / 6 != 0) bad++; } }
      printf("%s  1 bar playing: %d of 128 pieces lit, %d beats on the ring (want 4), %d not in bar 1's colour\n",
             lit >= 32 && ends == 4 && !bad ? "PASS" : "FAIL", lit, ends, bad);
      if (lit < 32 || ends != 4 || bad) fails++; }
    { int seen[4] = {0}, flash = 0, steady = 0;   /* over one bar: every beat comes round, the current one flashes */
      for (int i = 0; i < 40; i++) { run(0.05); int b = param_int(POS, 127); if (b < 4) seen[b] = 1;
        int v = param_int(SEG + b * 32, 25); if (v >= 2) { int l = (v - 2) / 2 % 3; flash += l == 2; steady += l == 1; } }
      int n = seen[0] + seen[1] + seen[2] + seen[3];
      printf("%s  beats seen %d of 4, current beat flashing %d / steady %d samples\n", n == 4 && flash && steady ? "PASS" : "FAIL", n, flash, steady);
      if (n != 4 || !flash || !steady) fails++; }
    printf("%s  the host is told when ring pieces past parameter 127 change\n", told_high ? "PASS" : "FAIL"); if (!told_high) fails++;
    press(5, REC); run(0.5); expect(0, "DUB", "Record while playing (overdub on)");
    press(5, PLAY); run(0.5); expect(0, "PLAY", "Play in overdub (overdub off)");
    press(5, STOP); run(0.3); expect(0, "STOP", "Stop");
    press(5, PLAY); run(0.3); expect(0, "PLAY", "Play on a stopped loop");
    press(5, UNDO); run(0.5); expect(0, "PLAY", "Undo");
    press(5, REDO); run(0.5); expect(0, "PLAY", "Redo");
    press(5, CYCLE); run(0.3); selected(0, "Cycle (one looper: stays on 1)");
    press(5, CLEAR); run(0.5); expect(0, "EMPTY", "Clear");
    press(5, UNDO); run(0.5); expect(0, "PLAY", "Undo after Clear (the loop back, playing)");
    press(5, ALL); run(0.5); expect(0, "STOP", "All (something playing: all stop)");
    press(5, ALL); run(0.5); expect(0, "PLAY", "All again (all play)");
    fx->setParameter(fx, 18, 4.0f / 6); run(0.3);   /* 8 bars: 32 segments */
    { int ends = 0, c1 = param_int(SEG + 16, 25); for (int k = 0; k < 128; k++) ends += param_int(SEG + k, 25) % 2;
      int ok = ends == 32 && (c1 < 2 || (c1 - 2) / 6 == 1);   /* 4 pieces a beat; bar 2 (piece 16) in colour 2 */
      printf("%s  8 bars: %d beats on the ring (want 32), bar 2 colour ok %d\n", ok ? "PASS" : "FAIL", ends, ok); if (!ok) fails++; }
    fx->setParameter(fx, 18, 1.0f); run(0.3);   /* 32 bars: 128 beats */
    { int ends = 0; for (int k = 0; k < 128; k++) ends += param_int(SEG + k, 25) % 2;
      printf("%s  32 bars: %d beats on the ring (want 128)\n", ends == 128 ? "PASS" : "FAIL", ends); if (ends != 128) fails++; }
    fx->setParameter(fx, 18, 0); run(0.3);   /* Free is not offered: back to 4 bars */
    if (param_int(18, 6) != 3) { fails++; printf("FAIL  Length %d after Free (want 3: 4 bars)\n", param_int(18, 6)); }
    else printf("PASS  Free length turned into 4 bars\n");
    { int ends = 0; for (int k = 0; k < 128; k++) ends += param_int(SEG + k, 25) % 2;
      printf("%s  4 bars: %d beats on the ring (want 16)\n", ends == 16 ? "PASS" : "FAIL", ends); if (ends != 16) fails++; }
    fx->setParameter(fx, 18, 1.0f / 6); run(0.3);
    press(5, CLEAR); run(0.5); expect(0, "EMPTY", "Clear loop 1");
    f = fopen(path, "w"); fprintf(f, "0\n"); fclose(f);   /* 0dd Rig on Omni: any channel */
    run(1.6);
    press(9, REC); press(9, PLAY); waitfor("REC", 3, "Record + Play on ch 9 with the rig on Omni");
    /* MPC's own transport buttons (Follow MPC Buttons, on by default) */
    panel(0xb0, 0x51, 0x7f); panel(0xb0, 0x51, 0); run(0.5); expect(0, "STOP", "MPC STOP (all loops stop)");
    press(9, CLEAR); run(0.5); expect(0, "EMPTY", "Clear");
    panel(0x90, 0x49, 0x7f); panel(0x90, 0x49, 0); run(0.3); expect(0, "EMPTY", "MPC REC (armed)");
    panel(0x90, 0x52, 0x7f); panel(0x80, 0x52, 0); waitfor("REC", 3, "MPC PLAY (records)");
    waitfor("DUB", 3, "the take (into overdub)");
    panel(0x90, 0x4a, 0x7f); panel(0x90, 0x4a, 0); run(0.5); expect(0, "PLAY", "MPC OVERDUB in overdub (off)");
    panel(0x90, 0x49, 0x7f); panel(0x90, 0x49, 0); run(0.5); expect(0, "DUB", "MPC REC while playing (overdub)");
    panel(0xb0, 0x51, 0x7f); panel(0xb0, 0x51, 0); run(0.5); expect(0, "STOP", "MPC STOP");
    panel(0x90, 0x53, 0x7f); panel(0x80, 0x53, 0); run(0.5); expect(0, "PLAY", "MPC PLAY START");
    panel(0x90, 0x10, 0x7f); panel(0x90, 0x10, 0); run(0.3); expect(0, "PLAY", "MPC MENU (not ours: nothing)");
    press(9, 114); run(0.3);   /* Follow MPC Buttons off */
    panel(0xb0, 0x51, 0x7f); panel(0xb0, 0x51, 0); run(0.5); expect(0, "PLAY", "MPC STOP with Follow off (nothing)");
    press(9, 114); run(0.3);   /* on again */
    panel(0xb0, 0x51, 0x7f); panel(0xb0, 0x51, 0); run(0.5); expect(0, "STOP", "MPC STOP with Follow on again");
    /* the MPC's transport: recording starts the take / overdub, stopping it bounces the loop to a WAV */
    press(9, CLEAR); run(0.5); expect(0, "EMPTY", "Clear (for the transport test)");
    timeon = 1; tplaying = 1; run(0.5);
    trecording = 1; waitfor("REC", 5, "MPC recording starts (first take, after its count-in bar)");
    waitfor("DUB", 4, "the take (overdubbing while the MPC records)");
    trecording = 0; waitfor("PLAY", 3, "MPC recording stops (overdub off)");
    {   char cmd[1200]; int found = 0;
        for (int t = 0; t < 100 && !found; t++) {
            run(0.05);
            snprintf(cmd, sizeof cmd, "find '%s/Content/Exports' -name '*.wav' 2>/dev/null | grep -q .", getenv("MPC_PLUGIN_FOLDER"));
            found = system(cmd) == 0;
        }
        printf("%s  bounced to a WAV in Content/Exports\n", found ? "PASS" : "FAIL"); if (!found) fails++; }
    trecording = 1; waitfor("DUB", 5, "MPC recording again (overdub, after its count-in bar)");
    trecording = 0; run(1.0);
    /* count-in: the MPC's position during it is unknown, so three ways; the take must start where the MPC records */
    #define CNT_START(what, want) { double q = ti.ppqPos; int ok = fabs(q - (want)) < 0.3; \
        printf("%s  %s: take starts at beat %.2f (want %.2f)\n", ok ? "PASS" : "FAIL", what, q, (double)(want)); if (!ok) fails++; }
    press(9, CLEAR); run(0.5); expect(0, "EMPTY", "Clear (count-in tests)");
    tplaying = 0; run(0.1); ti.samplePos = 88200.0 * 8; tplaying = 1;   /* at bar 9 (beat 32), moving forward */
    trecording = 1; run(1.0); expect(0, "EMPTY", "half way through the count-in bar (nothing recorded yet)");
    waitfor("REC", 2, "the count-in bar (forward position)"); CNT_START("forward position, Count In on", 36);
    trecording = 0; run(0.6); press(9, CLEAR); run(0.5); expect(0, "EMPTY", "Clear");
    tplaying = 0; run(0.1); ti.samplePos = 88200.0 * 12; ppqoff = -4 - 88200.0 * 12 / 44100 * 2; tplaying = 1;   /* -4 .. 0 */
    trecording = 1; waitfor("REC", 3, "a count-in before 0 (negative position)"); CNT_START("negative position", 0);
    trecording = 0; run(0.6); press(9, CLEAR); run(0.5); ppqoff = 0;
    tplaying = 0; run(0.1); ti.samplePos = 88200.0 * 16; tplaying = 1; tfrozen = 1;   /* position stands still */
    trecording = 1; run(2.0); expect(0, "EMPTY", "a count-in with the position standing still");
    tfrozen = 0; waitfor("REC", 1, "the position moving again"); CNT_START("frozen position", 64);
    trecording = 0; run(0.6); press(9, CLEAR); run(0.5);
    ti.samplePos = 88200.0 * 20; trecording = 1; run(0.8); trecording = 0; run(2.0);
    expect(0, "EMPTY", "MPC stopped during the count-in (nothing recorded)");
    fx->setParameter(fx, 254, 1.0f); run(0.2);   /* Count In Off: the take starts at once */
    ti.samplePos = 88200.0 * 24; trecording = 1; waitfor("REC", 0.5, "Count In off"); CNT_START("Count In off", 96);
    trecording = 0; run(0.6); press(9, CLEAR); run(0.5);
    /* Count In = MPC: follows the MPC's own setting in MPC.settings (metronomeCountIn) */
    fx->setParameter(fx, 254, 0.0f);
    { FILE *g = fopen(settings, "w"); fprintf(g, "<PROPERTIES>\n  <VALUE name=\"metronomeCountIn\" val=\"0\"/>\n</PROPERTIES>\n"); fclose(g); }
    run(4.0); ti.samplePos = 88200.0 * 28; trecording = 1; waitfor("REC", 0.5, "MPC's Count-In Off"); CNT_START("Count In = MPC, MPC's Off", 112);
    trecording = 0; run(0.6); press(9, CLEAR); run(0.5);
    { FILE *g = fopen(settings, "w"); fprintf(g, "<PROPERTIES>\n  <VALUE name=\"metronomeCountIn\" val=\"2\"/>\n</PROPERTIES>\n"); fclose(g); }
    run(4.0); ti.samplePos = 88200.0 * 32; trecording = 1; run(1.0); expect(0, "EMPTY", "MPC's Count-In Record + Play (waiting)");
    waitfor("REC", 2, "MPC's Count-In Record + Play"); CNT_START("Count In = MPC, MPC's Record + Play", 132);
    trecording = 0; run(0.6); press(9, CLEAR); run(0.5);
    /* the count-in runs forward from the start, then the position jumps back to the start (the device, fw311w) */
    ti.samplePos = 88200.0 * 36; trecording = 1; run(1.9); expect(0, "EMPTY", "a count-in running forward from the start");
    { double back = ti.ppqPos; for (int i = 0; i < 40 && ti.ppqPos + 2 * 256.0 / 44100 * 2 < 148; i++) run(0.006); back = ti.ppqPos;
      ppqoff -= 4; printf("INFO  position jumps back %.2f -> %.2f\n", back, back - 4); }
    waitfor("REC", 0.3, "the position jumping back to the start"); CNT_START("count-in, then jump back", 144);
    printf("INFO  loop length %d bar(s)\n", 1 << (param_int(18, 6) - 1));
    waitfor("DUB", (1 << (param_int(18, 6) - 1)) * 2.0 + 0.6, "the take after the jump (into overdub)");
    trecording = 0; tplaying = 0; run(1.0);
    { char cmd[1200]; snprintf(cmd, sizeof cmd, "grep -q 'jumped back' '%s'", getenv("LOOPER_LOG"));
      int ok = system(cmd) == 0; printf("%s  transport log written\n", ok ? "PASS" : "FAIL"); if (!ok) fails++; }
    fx->dispatcher(fx, effMainsChanged, 0, 0, 0, 0);
    fx->dispatcher(fx, effClose, 0, 0, 0, 0);
    printf("%s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
    return fails ? 1 : 0;
}
