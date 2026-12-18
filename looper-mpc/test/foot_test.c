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
static intptr_t host(AEffect *e, int32_t op, int32_t i, intptr_t v, void *p, float o) {
    (void)e; (void)i; (void)v; (void)p; (void)o;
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
    /* (no quantize, free length on loops 1-2: each press acts at once, as with Quantize Off on the page) */
    for (int l = 0; l < 4; l++) { fx->setParameter(fx, 110 + l, 0); fx->setParameter(fx, 18 + 10 * l, 0); }
    fx->setParameter(fx, 51, 0);   /* (setting a loop's Length selects it, as on the page: back to loop 1) */
    run(0.5);
    enum { CYCLE = 106, PLAY, REC, STOP, UNDO, REDO, CLEAR, ALL };
    expect(0, "EMPTY", "start");
    press(1, REC); press(1, PLAY); run(0.3); expect(0, "EMPTY", "Record + Play on ch 1 (rig is on ch 5)");
    press(5, PLAY); run(0.3); expect(0, "EMPTY", "Play alone on an empty loop");
    press(5, REC); run(0.3); expect(0, "EMPTY", "Record (armed: nothing starts)");
    ringis(0, 1, "Record (armed)");
    press(5, PLAY); run(1.0); expect(0, "REC", "Play on the armed loop (records)");
    ringis(0, 2, "recording");
    press(5, REC); run(0.5); expect(0, "DUB", "Record while recording (end the take into overdub)");
    ringis(0, 5, "overdub");
    press(5, REC); run(0.5); expect(0, "PLAY", "Record in overdub (overdub off)");
    press(5, REC); run(0.5); expect(0, "DUB", "Record while playing (overdub on)");
    press(5, PLAY); run(0.5); expect(0, "PLAY", "Play in overdub (overdub off)");
    press(5, STOP); run(0.3); expect(0, "STOP", "Stop");
    ringis(0, 4, "stopped"); ringis(1, 0, "loop 2 empty");
    press(5, PLAY); run(0.3); expect(0, "PLAY", "Play on a stopped loop");
    press(5, UNDO); run(0.5); expect(0, "PLAY", "Undo (the overdub taken back)");
    press(5, REDO); run(0.5); expect(0, "PLAY", "Redo");
    press(5, CYCLE); run(0.3); selected(1, "Cycle");
    press(5, REC); press(5, PLAY); run(1.0); expect(1, "REC", "Record + Play on loop 2");
    expect(0, "PLAY", "loop 2 recording (loop 1 untouched)");
    press(5, PLAY); run(0.5); expect(1, "PLAY", "Play while recording (end the take into play)");
    press(5, CYCLE); run(0.3); selected(0, "Cycle (two loops: back to 1)");
    press(5, CLEAR); run(0.5); expect(0, "EMPTY", "Clear loop 1 (for the 1-bar take)");
    fx->setParameter(fx, 18, 1.0f / 6);   /* loop 1: Length 1 bar (120 BPM: 2 s) */
    run(0.3);
    press(5, REC); press(5, PLAY); run(1.0); expect(0, "REC", "Record + Play on loop 1 (1 bar)");
    run(2.0); expect(0, "DUB", "after the bar's cycle (overdub)");
    press(5, REC); run(0.5); expect(0, "PLAY", "Record in overdub (off)");
    press(5, CLEAR); run(0.5); expect(0, "EMPTY", "Clear");
    press(5, UNDO); run(0.5); expect(0, "PLAY", "Undo after Clear (the loop back, playing)");
    press(5, ALL); run(0.5); expect(0, "STOP", "All (something playing: all stop)"); expect(1, "STOP", "All");
    press(5, ALL); run(0.5); expect(0, "PLAY", "All again (all play)"); expect(1, "PLAY", "All again");
    press(5, CYCLE); press(5, CYCLE); run(0.3); selected(0, "Cycle twice (2, then back to 1)");
    press(5, CLEAR); run(0.5); expect(0, "EMPTY", "Clear loop 1");
    f = fopen(path, "w"); fprintf(f, "0\n"); fclose(f);   /* 0dd Rig on Omni: any channel */
    run(1.6);
    press(9, REC); press(9, PLAY); run(0.5); expect(0, "REC", "Record + Play on ch 9 with the rig on Omni");
    /* MPC's own transport buttons (Follow MPC Buttons, on by default) */
    panel(0xb0, 0x51, 0x7f); panel(0xb0, 0x51, 0); run(0.5); expect(0, "STOP", "MPC STOP (all loops stop)");
    press(9, CLEAR); run(0.5); expect(0, "EMPTY", "Clear");
    panel(0x90, 0x49, 0x7f); panel(0x90, 0x49, 0); run(0.3); expect(0, "EMPTY", "MPC REC (armed)");
    panel(0x90, 0x52, 0x7f); panel(0x80, 0x52, 0); run(1.0); expect(0, "REC", "MPC PLAY (records)");
    panel(0x90, 0x4a, 0x7f); panel(0x90, 0x4a, 0); run(0.5); expect(0, "DUB", "MPC OVERDUB while recording (into overdub)");
    panel(0x90, 0x4a, 0x7f); panel(0x90, 0x4a, 0); run(0.5); expect(0, "PLAY", "MPC OVERDUB again (off)");
    panel(0x90, 0x49, 0x7f); panel(0x90, 0x49, 0); run(0.5); expect(0, "DUB", "MPC REC while playing (overdub)");
    panel(0xb0, 0x51, 0x7f); panel(0xb0, 0x51, 0); run(0.5); expect(0, "STOP", "MPC STOP");
    panel(0x90, 0x53, 0x7f); panel(0x80, 0x53, 0); run(0.5); expect(0, "PLAY", "MPC PLAY START");
    panel(0x90, 0x10, 0x7f); panel(0x90, 0x10, 0); run(0.3); expect(0, "PLAY", "MPC MENU (not ours: nothing)");
    press(9, 114); run(0.3);   /* Follow MPC Buttons off */
    panel(0xb0, 0x51, 0x7f); panel(0xb0, 0x51, 0); run(0.5); expect(0, "PLAY", "MPC STOP with Follow off (nothing)");
    press(9, 114); run(0.3);   /* on again */
    panel(0xb0, 0x51, 0x7f); panel(0xb0, 0x51, 0); run(0.5); expect(0, "STOP", "MPC STOP with Follow on again");
    fx->dispatcher(fx, effMainsChanged, 0, 0, 0, 0);
    fx->dispatcher(fx, effClose, 0, 0, 0, 0);
    printf("%s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
    return fails ? 1 : 0;
}
