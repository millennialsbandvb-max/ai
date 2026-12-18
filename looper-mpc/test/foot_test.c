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
static void press(int ch, int num) { cc(ch, num, 127); run(0.05); }

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: foot_test <plugin.so> <scratch dir>\n"); return 2; }
    char path[1024];
    snprintf(path, sizeof path, "%s/data", argv[2]); setenv("MPC_PLUGIN_FOLDER", path, 1);
    snprintf(path, sizeof path, "%s/rig-ch", argv[2]); setenv("LOOPER_RIG_CH", path, 1);
    FILE *f = fopen(path, "w"); fprintf(f, "5\n"); fclose(f);   /* 0dd Rig on MIDI Ch 5 */
    void *so = dlopen(argv[1], RTLD_NOW);
    if (!so) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    AEffect *(*entry)(audioMasterCallback) = (AEffect * (*)(audioMasterCallback)) dlsym(so, "VSTPluginMain");
    fx = entry(host);
    fx->dispatcher(fx, effOpen, 0, 0, 0, 0);
    fx->dispatcher(fx, effSetSampleRate, 0, 0, 0, 44100);
    fx->dispatcher(fx, effSetBlockSize, 0, 256, 0, 0);
    fx->dispatcher(fx, effMainsChanged, 0, 1, 0, 0);
    /* (no quantize, free length: each press acts at once, as with Quantize Off on the page) */
    for (int l = 0; l < 2; l++) { fx->setParameter(fx, 110 + l, 0); fx->setParameter(fx, 18 + 10 * l, 0); }
    run(0.5);
    expect(0, "EMPTY", "start");
    press(1, 106); run(0.3); expect(0, "EMPTY", "CC 106 on ch 1 (rig is on ch 5)");
    press(5, 106); run(1.0); expect(0, "REC", "CC 106 on ch 5 (record)");
    press(5, 106); run(0.5); expect(0, "DUB", "CC 106 again (REC > DUB)");
    press(5, 106); run(0.3); expect(0, "PLAY", "CC 106 again (play)");
    press(5, 107); run(0.3); expect(0, "DUB", "CC 107 (overdub)");
    press(5, 107); run(0.3); expect(0, "PLAY", "CC 107 again");
    press(5, 108); run(0.3); expect(0, "STOP", "CC 108 (stop)");
    press(5, 106); run(0.3); expect(0, "PLAY", "CC 106 on a stopped loop (play)");
    press(5, 110); run(1.0); expect(1, "REC", "CC 110 (loop 2 record)");
    expect(0, "PLAY", "loop 2 recording (loop 1 untouched)");
    press(5, 110); run(0.3); expect(1, "DUB", "CC 110 again");
    press(5, 111); run(0.3); expect(1, "PLAY", "CC 111 (overdub off)");
    press(5, 112); run(0.3); expect(1, "STOP", "CC 112 (stop)");
    press(5, 109); run(0.5); expect(0, "EMPTY", "CC 109 (clear loop 1)");
    expect(1, "STOP", "clearing loop 1 (loop 2 kept)");
    press(5, 113); run(0.5); expect(1, "EMPTY", "CC 113 (clear loop 2)");
    f = fopen(path, "w"); fprintf(f, "0\n"); fclose(f);   /* 0dd Rig on Omni: any channel */
    run(1.6);
    press(9, 106); run(0.5); expect(0, "REC", "CC 106 on ch 9 with the rig on Omni");
    fx->dispatcher(fx, effMainsChanged, 0, 0, 0, 0);
    fx->dispatcher(fx, effClose, 0, 0, 0, 0);
    printf("%s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
    return fails ? 1 : 0;
}
