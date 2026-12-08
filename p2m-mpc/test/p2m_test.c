/* p2m_test: Pitch to MIDI offline. This program stands in for the MPC add-on (it defines mpc_p2m_send, which the
 * plugin finds as a weak symbol: build with -rdynamic) and plays the plugin plucked strings, a slide, vibrato, quiet
 * noise and loud / soft picks, then checks the notes, how fast they land, transpose, channel, range, velocity, bend,
 * panic and the audio passing through.   p2m_test <plugin.so>   exit 0 = PASSED */
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../nam-mpc/src/vst2.h"

#define FS 48000
#define BLK 128
static int failures;
#define CHECK(c, ...) do { if (!(c)) { printf("  FAIL  "); failures++; } else printf("  ok    "); printf(__VA_ARGS__); printf("\n"); } while (0)

typedef struct { long t; unsigned char m[3]; } Ev;
static Ev evs[4096];
static int nev;
static long now;   /* the sample the current block starts at */
__attribute__((visibility("default"))) int mpc_p2m_send(const unsigned char *m, int len) {
    if (nev < 4096 && len >= 3) { evs[nev].t = now; memcpy(evs[nev].m, m, 3); nev++; }
    return 1;
}
__attribute__((visibility("default"))) int mpc_p2m_client(void) { return 130; }

static intptr_t host(AEffect *e, int32_t op, int32_t i, intptr_t v, void *p, float o) { (void)e; (void)i; (void)v; (void)p; (void)o; return op == 1 ? 2400 : 0; }
static AEffect *fx;
static int param(const char *want) {
    for (int i = 0; i < fx->numParams; i++) { char t[64] = {0}; fx->dispatcher(fx, effGetParamName, i, 0, t, 0); if (!strcmp(t, want)) return i; }
    printf("no parameter %s\n", want); exit(1);
}
/* set by its own units: the plugin's ranges */
static void set(const char *name, float norm) { fx->setParameter(fx, param(name), norm); }
static void disp(const char *name, char *t) { char b[256] = {0}; fx->dispatcher(fx, effGetParamDisplay, param(name), 0, b, 0); snprintf(t, 100, "%s", b); }

static float *sig;
static long siglen;
static float maxdiff;
static void run(const float *x, long len, int check_thru) {
    static float a[BLK], b[BLK], c[BLK], d[BLK];
    for (long at = 0; at < len; at += BLK) {
        const int n = (int)(len - at < BLK ? len - at : BLK);
        for (int k = 0; k < n; k++) a[k] = b[k] = x[at + k];
        float *in[2] = {a, b}, *out[2] = {c, d};
        fx->processReplacing(fx, in, out, n);
        if (check_thru) for (int k = 0; k < n; k++) { const float df = fabsf(c[k] - a[k]); if (df > maxdiff) maxdiff = df; }
        now += n;
    }
}
static void reset_sig(void) { siglen = 0; }
static void add(float v) { sig[siglen++] = v; }
static void silence(double sec) { for (long i = 0; i < (long)(sec * FS); i++) add(0); }
static unsigned rng = 1;
static float rnd(void) { rng = rng * 1664525u + 1013904223u; return (float)(rng >> 8) / 16777216.0f * 2 - 1; }
static void pluck(int note, double sec, float amp) {   /* Karplus-Strong */
    const double hz = 440 * pow(2, (note - 69) / 12.0);
    const int L = (int)(FS / hz);
    float *line = calloc((size_t)L + 1, sizeof(float));
    for (int i = 0; i < L; i++) line[i] = rnd() * amp;
    int p = 0;
    for (long i = 0; i < (long)(sec * FS); i++) {
        const float y = line[p];
        const int q = (p + 1) % L;
        line[p] = 0.996f * 0.5f * (line[p] + line[q]);
        p = q;
        add(y);
    }
    free(line);
}
static void tone(double hz0, double hz1, double sec, float amp, double vib_st, double vib_hz) {   /* sine, glide or vibrato */
    static double ph;
    for (long i = 0; i < (long)(sec * FS); i++) {
        const double t = (double)i / FS, f = (hz0 + (hz1 - hz0) * t / sec) * pow(2, vib_st * sin(2 * M_PI * vib_hz * t) / 12);
        ph += f / FS;
        add(amp * (float)sin(2 * M_PI * ph));
    }
}
static void step(int note0, int note1, double sec_each, float amp) {   /* one sine, the pitch jumping without a gap */
    static double ph;
    for (int j = 0; j < 2; j++) {
        const double f = 440 * pow(2, ((j ? note1 : note0) - 69) / 12.0);
        for (long i = 0; i < (long)(sec_each * FS); i++) { ph += f / FS; add(amp * (float)sin(2 * M_PI * ph)); }
    }
}
static void play(int thru) { nev = 0; now = 0; run(sig, siglen, thru); run(sig, 0, 0); }
static void list(void) {
    for (int i = 0; i < nev; i++) printf("      %6.3f %02x %3d %3d\n", (double)evs[i].t / FS, evs[i].m[0], evs[i].m[1], evs[i].m[2]);
}
static int count(int type) { int c = 0; for (int i = 0; i < nev; i++) if ((evs[i].m[0] & 0xf0) == type && (type != 0x90 || evs[i].m[2])) c++; return c; }

int main(int argc, char **argv) {
    if (argc < 2) { printf("usage: p2m_test <plugin.so>\n"); return 2; }
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("%s\n", dlerror()); return 1; }
    AEffect *(*entry)(audioMasterCallback) = (AEffect * (*)(audioMasterCallback)) dlsym(h, "VSTPluginMain");
    fx = entry(host);
    fx->dispatcher(fx, effOpen, 0, 0, NULL, 0);
    fx->dispatcher(fx, effSetSampleRate, 0, 0, NULL, FS);
    fx->dispatcher(fx, effMainsChanged, 0, 1, NULL, 0);
    sig = malloc(sizeof(float) * FS * 60);
    char t[128];
    disp("Status", t); CHECK(strstr(t, "Pitch to MIDI") != NULL, "status: %s", t);

    /* 1. picked notes across a bass / guitar range */
    static const int NOTES[] = {28, 33, 38, 43, 47, 52, 57, 64, 69};
    const int NN = (int)(sizeof NOTES / sizeof *NOTES);
    reset_sig();
    long starts[16];
    for (int i = 0; i < NN; i++) { starts[i] = siglen; pluck(NOTES[i], 0.6, 0.5f); silence(0.15); }
    play(1);
    CHECK(maxdiff < 1e-6f, "the audio passes through unchanged");
    int ok = 1, ons = 0;
    double worst = 0;
    for (int i = 0; i < nev; i++) if ((evs[i].m[0] & 0xf0) == 0x90 && evs[i].m[2]) {
        if (ons < NN) {
            const double lat = (double)(evs[i].t - starts[ons]) / FS;
            if (evs[i].m[1] != NOTES[ons] || lat > 0.04 || lat < 0) ok = 0;
            if (lat > worst) worst = lat;
        }
        ons++;
    }
    CHECK(ok && ons == NN, "%d picks -> %d notes, right notes, slowest %.1f ms", NN, ons, worst * 1000);
    if (!ok || ons != NN) list();
    /* every on has its off before the next on */
    int open = -1, balanced = 1;
    for (int i = 0; i < nev; i++) {
        const int st = evs[i].m[0] & 0xf0, on = st == 0x90 && evs[i].m[2];
        if (on) { if (open >= 0) balanced = 0; open = evs[i].m[1]; }
        else if (st == 0x80 || st == 0x90) { if (open != evs[i].m[1]) balanced = 0; open = -1; }
    }
    CHECK(balanced && open < 0, "every note ends before the next, none left hanging");

    /* 2. quiet noise under the sensitivity: nothing */
    reset_sig();
    for (long i = 0; i < FS * 2; i++) add(rnd() * 0.001f);
    play(0);
    CHECK(nev == 0, "quiet noise: no notes (%d events)", nev);

    /* 3. a jump without a pick (a hammer-on): a new note */
    reset_sig(); step(57, 60, 0.5, 0.3f); silence(0.2);
    play(0);
    CHECK(count(0x90) == 2 && evs[0].m[1] == 57 && nev >= 3 && evs[2].m[1] == 60, "hammer-on A2 -> C3: two notes");
    if (!(count(0x90) == 2)) list();

    /* 4. transpose +12, channel 5 */
    set("Transpose", (12.0f + 24) / 48); set("MIDI Channel", 4.0f / 15);
    reset_sig(); pluck(45, 0.6, 0.5f); silence(0.2);
    play(0);
    CHECK(nev >= 2 && evs[0].m[0] == 0x94 && evs[0].m[1] == 57, "transpose +12 on channel 5: %02x %d", nev ? evs[0].m[0] : 0, nev ? evs[0].m[1] : 0);
    set("Transpose", 0.5f); set("MIDI Channel", 0);

    /* 5. range: under the lowest note, nothing */
    set("Lowest Note", 40.0f / 127);
    reset_sig(); pluck(33, 0.6, 0.5f); silence(0.2);
    play(0);
    CHECK(count(0x90) == 0, "A0 under the Lowest Note (E1): no note");
    set("Lowest Note", 28.0f / 127);

    /* 6. velocity follows how hard */
    reset_sig(); pluck(52, 0.6, 0.6f); silence(0.2); pluck(52, 0.6, 0.03f); silence(0.2);
    play(0);
    int v1 = 0, v2 = 0;
    for (int i = 0; i < nev; i++) if ((evs[i].m[0] & 0xf0) == 0x90 && evs[i].m[2]) { if (!v1) v1 = evs[i].m[2]; else if (!v2) v2 = evs[i].m[2]; }
    CHECK(v1 > v2 + 20 && v2 > 0, "loud pick velocity %d, soft %d", v1, v2);
    set("Velocity", 1); set("Fixed Velocity", (90.0f - 1) / 126);
    reset_sig(); pluck(52, 0.6, 0.03f); silence(0.2);
    play(0);
    CHECK(nev && evs[0].m[2] == 90, "fixed velocity 90: %d", nev ? evs[0].m[2] : 0);
    set("Velocity", 0);

    /* 7. vibrato with bend on: one note, bends */
    set("Pitch Bend", 0.5f);   /* 2 st */
    reset_sig(); tone(220, 220, 1.0, 0.3f, 0.4, 5); silence(0.2);
    play(0);
    int lo = 8192, hi = -8192;
    for (int i = 0; i < nev; i++) if ((evs[i].m[0] & 0xf0) == 0xe0) { const int v = ((evs[i].m[2] << 7) | evs[i].m[1]) - 8192; if (v < lo) lo = v; if (v > hi) hi = v; }
    CHECK(count(0x90) == 1 && count(0xe0) > 10 && lo < -800 && hi > 800, "vibrato +-0.4 st: 1 note, %d bends from %d to %d", count(0xe0), lo, hi);
    /* a slide over more than the bend range: new notes */
    reset_sig(); tone(220, 440, 1.0, 0.3f, 0, 0); silence(0.2);
    play(0);
    CHECK(count(0x90) >= 2, "a slide up an octave with 2 st bend: %d notes", count(0x90));
    set("Pitch Bend", 0);

    /* 8. mute, panic */
    set("Audio", 1);
    reset_sig(); pluck(52, 0.2, 0.5f);
    { static float a[BLK], b[BLK], c[BLK], d[BLK]; for (int k = 0; k < BLK; k++) a[k] = b[k] = sig[k]; float *in[2] = {a, b}, *out[2] = {c, d};
      fx->processReplacing(fx, in, out, BLK); float m = 0; for (int k = 0; k < BLK; k++) m = fmaxf(m, fabsf(c[k])); CHECK(m == 0, "Audio Mute: silent out"); }
    set("Audio", 0);
    nev = 0; set("All Notes Off", 1);
    run(sig, BLK, 0);
    CHECK(count(0xb0) == 16, "All Notes Off: CC 123 on 16 channels");

    fx->dispatcher(fx, effClose, 0, 0, NULL, 0);
    printf(failures ? "FAILED (%d)\n" : "PASSED\n", failures);
    return failures != 0;
}
