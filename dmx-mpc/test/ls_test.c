/* ls_test: Light Show offline. A file stands in for the box (DMX_PORT), made-up drums / bass / keys sounds for a track,
 * a made-up MIDI file for a drive (LS_MIDI), a host that plays (ppqPos). Checks: kick / snare / hats heard and lighting
 * the show's lights, the bass's note colour, the keys' notes, a MIDI file's parts sorted and played in time (drums,
 * bass, a lights track), the shared bus with thinkin DMX (merged, one sender), "same show everywhere", the chunk.
 *   ls_test <Light-Show.so> <thinkin-DMX.so> <scratch dir>     exit 0 = PASSED */
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../nam-mpc/src/vst2.h"

typedef struct { double samplePos, sampleRate, nanoSeconds, ppqPos, tempo, barStartPos, cycleStartPos, cycleEndPos;
                 int32_t timeSigNumerator, timeSigDenominator, smpteOffset, smpteFrameRate, samplesToNextClock, flags; } VstTimeInfo;
static VstTimeInfo ti;
static int failures;
#define CHECK(c, ...) do { if (!(c)) { printf("  FAIL  "); printf(__VA_ARGS__); printf("\n"); failures++; } else { printf("  ok    "); printf(__VA_ARGS__); printf("\n"); } } while (0)
static intptr_t host(AEffect *e, int32_t op, int32_t i, intptr_t v, void *p, float o) {
    (void)e; (void)i; (void)v; (void)p; (void)o;
    if (op == 7) return (intptr_t)&ti;
    return op == 1 ? 2400 : 0;
}
static AEffect *fx;
static char port[512];
static int param_of(AEffect *x, const char *want) {
    for (int i = 0; i < x->numParams; i++) { char t[64] = {0}; x->dispatcher(x, effGetParamName, i, 0, t, 0); if (!strcmp(t, want)) return i; }
    printf("no parameter %s\n", want);
    exit(1);
}
static int param(const char *want) { return param_of(fx, want); }
static void disp_of(AEffect *x, const char *name, char *t) { char b[256] = {0}; x->dispatcher(x, effGetParamDisplay, param_of(x, name), 0, b, 0); snprintf(t, 160, "%s", b); }
static void disp(const char *name, char *t) { disp_of(fx, name, t); }
#define SR 44100
#define BL 256
static float inl[BL], inr[BL], ol[BL], orr[BL];
static void block(const float *x) {   /* one block of the track's sound */
    for (int i = 0; i < BL; i++) inl[i] = inr[i] = x ? x[i] : 0;
    float *in[2] = {inl, inr}, *out[2] = {ol, orr};
    fx->processReplacing(fx, in, out, BL);
    if (ti.flags & 2) ti.ppqPos += BL * ti.tempo / 60.0 / SR;
}
static void play(const float *x, int n) { for (int k = 0; k + BL <= n; k += BL) block(x + k); }
static void silence(double secs) { for (int k = 0; k < (int)(secs * SR / BL); k++) block(NULL); }
static void press(const char *name) { fx->setParameter(fx, param(name), 1); block(NULL); fx->setParameter(fx, param(name), 0); }
static int last_packet(unsigned char *ch) {   /* the newest whole Enttec packet in the file */
    FILE *f = fopen(port, "rb");
    if (!f) return 0;
    static unsigned char b[1 << 20];
    fseek(f, 0, SEEK_END);
    const long len = ftell(f), st = len > (long)sizeof b ? len - (long)sizeof b : 0;
    fseek(f, st, SEEK_SET);
    const long n = (long)fread(b, 1, sizeof b, f);
    fclose(f);
    for (long p = n - 518; p >= 0; p--)
        if (b[p] == 0x7E && b[p + 1] == 6 && b[p + 2] == (513 & 255) && b[p + 3] == (513 >> 8) && b[p + 4] == 0 && b[p + 517] == 0xE7) { memcpy(ch, b + p + 5, 512); return 1; }
    return 0;
}
static int max_since(long from, int c) {   /* the brightest channel c got in the packets written since byte from */
    FILE *f = fopen(port, "rb");
    if (!f) return -1;
    fseek(f, from, SEEK_SET);
    unsigned char p[518];
    int m = -1;
    while (fread(p, 1, 1, f) == 1) {
        if (p[0] != 0x7E) continue;
        if (fread(p + 1, 1, 517, f) != 517) break;
        if (p[1] == 6 && p[517] == 0xE7 && p[5 + c] > m) m = p[5 + c];
    }
    fclose(f);
    return m;
}
static long port_size(void) { struct stat st; return stat(port, &st) == 0 ? (long)st.st_size : 0; }
static AEffect *load(const char *so) {
    void *h = dlopen(so, RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("%s\n", dlerror()); exit(1); }
    AEffect *(*entry)(audioMasterCallback) = (AEffect * (*)(audioMasterCallback)) dlsym(h, "VSTPluginMain");
    AEffect *e = entry ? entry(host) : NULL;
    if (!e) { printf("no plugin\n"); exit(1); }
    e->dispatcher(e, effOpen, 0, 0, NULL, 0);
    e->dispatcher(e, 10, 0, 0, NULL, SR);
    return e;
}
static void pick_show(const char *name) {
    char t[160];
    for (int k = 0; k < 40; k++) { disp("Show", t); if (strstr(t, name)) return; press("Show >"); }
    printf("no show %s\n", name); exit(1);
}
static void set_opt(AEffect *x, const char *name, int idx, int n) { x->setParameter(x, param_of(x, name), (float)idx / (float)(n - 1)); }
static unsigned rng = 1;
static float noise(void) { rng = rng * 1664525u + 1013904223u; return (float)(rng >> 8) / 8388608.0f - 1; }

/* the sounds */
static float snd[SR * 2];
static int fade(int n) { for (int i = 0; i < n; i++) snd[i] *= fminf(1, (float)(n - i) / (0.03f * SR)); return n; }   /* (no click at the end) */
static int kick(void) { int n = (int)(0.4 * SR); for (int i = 0; i < n; i++) { const float t = (float)i / SR; snd[i] = 0.8f * sinf(2 * (float)M_PI * (50 + 60 * expf(-t / 0.03f)) * t) * expf(-t / 0.12f); } return fade(n); }
static int snare(void) {
    int n = (int)(0.4 * SR);
    for (int i = 0; i < n; i++) { const float t = (float)i / SR; snd[i] = 0.5f * noise() * expf(-t / 0.08f) + 0.3f * sinf(2 * (float)M_PI * 190 * t) * expf(-t / 0.04f); }
    return fade(n);
}
static int hat(void) {
    int n = (int)(0.3 * SR);
    float a = 0, b = 0, c = 0;
    for (int i = 0; i < n; i++) {   /* white noise differenced three times: mostly above 8 kHz */
        const float w = noise(), d1 = w - a, d2 = d1 - b, d3 = d2 - c; a = w; b = d1; c = d2;
        snd[i] = 0.08f * d3 * expf(-(float)i / SR / 0.03f);
    }
    return fade(n);
}
static int tones(const float *hz, int k, float secs, float amp) {
    int n = (int)(secs * SR);
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SR;
        float v = 0;
        for (int j = 0; j < k; j++) v += sinf(2 * (float)M_PI * hz[j] * t) + 0.4f * sinf(4 * (float)M_PI * hz[j] * t) + 0.2f * sinf(6 * (float)M_PI * hz[j] * t);
        snd[i] = amp * v / (float)k * fminf(1, t / 0.01f);
    }
    return n;
}

/* a MIDI file: tempo track; Drums (ch 10) kick beat 1, snare beat 2; Bass E2 beats 1-2; Lights (ch 16) C1 = light 1 red, beat 3 */
static unsigned char mf[4096]; static int mn;
static void b8(int v) { mf[mn++] = (unsigned char)v; }
static void b32(int v) { b8(v >> 24); b8(v >> 16); b8(v >> 8); b8(v); }
static void var(unsigned v) { unsigned char t[4]; int k = 0; do { t[k++] = v & 0x7f; v >>= 7; } while (v); while (k--) b8(t[k] | (k ? 0x80 : 0)); }
static int trk_start(void) { b8('M'); b8('T'); b8('r'); b8('k'); b32(0); return mn; }
static void trk_end(int at) { var(0); b8(0xFF); b8(0x2F); b8(0); const int L = mn - at; mf[at - 4] = (unsigned char)(L >> 24); mf[at - 3] = (unsigned char)(L >> 16); mf[at - 2] = (unsigned char)(L >> 8); mf[at - 1] = (unsigned char)L; }
static void name(const char *s) { var(0); b8(0xFF); b8(0x03); b8((int)strlen(s)); for (; *s; s++) b8(*s); }
static void write_mid(const char *path) {
    mn = 0;
    b8('M'); b8('T'); b8('h'); b8('d'); b32(6); b8(0); b8(1); b8(0); b8(4); b8(480 >> 8); b8(480 & 255);
    int a = trk_start(); var(0); b8(0xFF); b8(0x51); b8(3); b8(0x07); b8(0xA1); b8(0x20); trk_end(a);   /* 120 bpm */
    a = trk_start(); name("Drums");
    var(0); b8(0x99); b8(36); b8(127); var(60); b8(0x89); b8(36); b8(0);
    var(420); b8(0x99); b8(38); b8(127); var(60); b8(0x89); b8(38); b8(0); trk_end(a);
    a = trk_start(); name("Bass");
    var(0); b8(0x90); b8(40); b8(127); var(960); b8(0x80); b8(40); b8(0); trk_end(a);
    a = trk_start(); name("Lights");
    var(960); b8(0x9F); b8(24); b8(127); var(480); b8(0x8F); b8(24); b8(0); trk_end(a);
    FILE *f = fopen(path, "wb"); fwrite(mf, 1, (size_t)mn, f); fclose(f);
}

int main(int argc, char **argv) {
    if (argc < 4) { printf("usage: ls_test <Light-Show.so> <thinkin-DMX.so> <scratch dir>\n"); return 2; }
    const char *dir = argv[3];
    char cmd[1200], p[700];
    snprintf(cmd, sizeof cmd, "rm -rf '%s' && mkdir -p '%s/dev' '%s/sys' '%s/midi/Songs' '%s/proj'", dir, dir, dir, dir, dir);
    if (system(cmd)) return 1;
    snprintf(port, sizeof port, "%s/box.bin", dir);
    fclose(fopen(port, "w"));
    setenv("DMX_PORT", port, 1);
    snprintf(p, sizeof p, "%s/dev", dir); setenv("DMX_DEV", p, 1);
    snprintf(p, sizeof p, "%s/sys", dir); setenv("DMX_SYSFS", p, 1);
    setenv("DMX_LOG", dir, 1);
    snprintf(p, sizeof p, "%s/bus", dir); setenv("DMX_SHM", p, 1);
    snprintf(p, sizeof p, "%s/midi", dir); setenv("LS_MIDI", p, 1);
    snprintf(p, sizeof p, "%s/proj", dir); setenv("DMX_PROJECTS", p, 1); setenv("DMX_PRESETS", p, 1);
    snprintf(p, sizeof p, "%s/midi/Songs/Groove.mid", dir); write_mid(p);
    ti.sampleRate = SR; ti.tempo = 120; ti.flags = (1 << 9) | (1 << 10);

    fx = load(argv[1]);
    char t[160];
    CHECK(!(fx->flags & (1 << 8)) && fx->numInputs == 2, "an effect (2 in, 2 out)");
    for (int k = 0; k < 8; k++) { disp("Port", t); if (!strncmp(t, port, 72)) break; press("Port >"); }
    disp("Port", t); CHECK(!strncmp(t, port, 72), "port: %s", t);
    set_opt(fx, "Box", 1, 3);   /* USB Pro (a file can't answer the Auto question) */
    for (int k = 0; k < 40; k++) { disp("Status", t); if (strstr(t, "Sending to")) break; usleep(100000); }
    CHECK(strstr(t, "Sending to") != NULL, "status: %s", t);
    disp("Show Info", t); CHECK(strlen(t) > 10, "show info: %s", t);

    /* listening: drums */
    pick_show("Drums Classic");
    set_opt(fx, "Source", 0, 3); set_opt(fx, "Listen To", 1, 4);
    unsigned char ch[512];
    silence(0.5); usleep(150000);
    CHECK(last_packet(ch) && ch[0] == 0 && ch[1] == 0 && ch[3] == 0, "dark before anything plays (%d %d %d %d)", ch[0], ch[1], ch[2], ch[3]);
    long at = port_size();
    play(snd, kick()); usleep(120000);
    int r = max_since(at, 0), w = max_since(at, 3), g = max_since(at, 1);
    CHECK(r > 150 && w > 50 && g < 30, "kick: red + white on light 1 (R %d W %d G %d)", r, w, g);
    CHECK(max_since(at, 12) > 150, "kick: every light (light 4 R %d)", max_since(at, 12));
    silence(0.6); usleep(400000);
    at = port_size();
    play(snd, snare()); usleep(120000);
    w = max_since(at, 3); g = max_since(at, 1);
    CHECK(w > 150 && g < 30, "snare: white (W %d, G %d)", w, g);
    silence(0.6); usleep(400000);
    at = port_size();
    play(snd, hat()); usleep(120000);
    g = max_since(at, 1); { const int b = max_since(at, 2), g2 = max_since(at, 5);
    CHECK(g > 60 && b > 60 && g2 < 20, "hats: cyan on the outer lights (light 1 G %d B %d, light 2 G %d)", g, b, g2); }
    if (getenv("LS_DEBUG")) {
        int (*sounds[3])(void) = {kick, snare, hat};
        for (int k = 0; k < 3; k++) { usleep(5300000); play(snd, sounds[k]()); silence(0.3); usleep(600000); block(NULL); disp("Heard", t); printf("sound %d: %s\n", k, t); }
    }
    silence(0.3); usleep(600000); block(NULL);
    disp("Heard", t); CHECK(strstr(t, "kick 1") && strstr(t, "snare 1") && strstr(t, "hat 1"), "heard: %s", t);
    usleep(5000000);
    for (int k = 0; k < 4; k++) { play(snd, kick()); silence(0.1); play(snd, snare()); silence(0.1); play(snd, hat()); silence(0.15); }
    usleep(600000); block(NULL);
    disp("Heard", t); CHECK(strstr(t, "kick 4") && strstr(t, "snare 4") && strstr(t, "hat 4"), "a beat: %s", t);

    /* listening: bass E2 -> green (E's hue) on every light */
    pick_show("Bass Pulse");
    set_opt(fx, "Listen To", 2, 4);
    { const float hz[1] = {82.41f}; const int n = tones(hz, 1, 1.5f, 0.5f); play(snd, n); }
    usleep(300000);
    CHECK(last_packet(ch) && ch[1] > 120 && ch[0] < 60 && ch[2] < 60, "bass E: green (%d %d %d)", ch[0], ch[1], ch[2]);
    usleep(400000); block(NULL);
    disp("Heard", t); CHECK(strstr(t, "bass E") != NULL, "heard: %s", t);
    silence(1); usleep(900000);
    CHECK(last_packet(ch) && ch[1] < 20, "bass stops: dark (%d)", ch[1]);

    /* listening: keys C E G */
    pick_show("Keys Glow");
    set_opt(fx, "Listen To", 3, 4);
    { const float hz[3] = {261.63f, 329.63f, 392.0f}; const int n = tones(hz, 3, 1.5f, 0.5f); play(snd, n); }
    usleep(300000);
    CHECK(last_packet(ch), "keys frame");
    { int lit = 0; for (int l = 0; l < 4; l++) if (ch[l * 4] > 60 || ch[l * 4 + 1] > 60 || ch[l * 4 + 2] > 60) lit++;
      CHECK(lit >= 3, "keys: a light per note (%d lit: %d %d %d | %d %d %d | %d %d %d)", lit, ch[0], ch[1], ch[2], ch[4], ch[5], ch[6], ch[8], ch[9], ch[10]); }
    usleep(400000); block(NULL);
    disp("Heard", t); CHECK(strstr(t, "keys C E G") != NULL, "heard: %s", t);
    silence(1);

    /* the MIDI file, played with the host's beats */
    pick_show("Drums + Bass");
    set_opt(fx, "Source", 1, 3);
    press("MIDI File >");
    disp("MIDI File", t); CHECK(!strcmp(t, "Groove.mid"), "file: %s", t);
    disp("File Info", t); CHECK(strstr(t, "1 drums, 1 bass, 0 keys, 1 lights") != NULL, "parts: %s", t);
    disp("Part", t); CHECK(strstr(t, "Drums (ch 10): Drums (auto)") != NULL, "first part: %s", t);
    usleep(600000);
    at = port_size();
    ti.ppqPos = 0; ti.flags |= 2;   /* play */
    block(NULL); block(NULL); usleep(150000);
    r = max_since(at, 0); { const int r4 = max_since(at, 12), g2 = max_since(at, 5), r2 = max_since(at, 4);
    CHECK(r > 150 && r4 > 150 && r2 < 40, "beat 1: kick red on the outer lights (1: %d, 4: %d, 2: %d)", r, r4, r2);
    CHECK(g2 > 100, "beat 1: bass E green on the inner lights (light 2 G %d)", g2); }
    while (ti.ppqPos < 2.1) block(NULL);
    usleep(500000);
    CHECK(last_packet(ch) && ch[0] > 200 && ch[1] < 20 && ch[5] < 45, "beat 3: the lights track's C1 = light 1 red (%d %d), bass over (%d)", ch[0], ch[1], ch[5]);
    while (ti.ppqPos < 3.2) block(NULL);
    usleep(300000);
    CHECK(last_packet(ch) && ch[0] < 30, "beat 4: light 1 off with its note (%d)", ch[0]);
    at = port_size();
    while (ti.ppqPos < 4.05) block(NULL);   /* the loop: the file's 1 bar again */
    usleep(150000);
    CHECK(max_since(at, 12) > 150, "the file loops: beat 5 is its beat 1 again (light 4 R %d)", max_since(at, 12));
    ti.flags &= ~2; block(NULL);
    /* part roles: Bass made Off */
    press("Part >");
    disp("Part", t); CHECK(strstr(t, "Bass") != NULL, "part 2: %s", t);
    set_opt(fx, "Part Is", 5, 6);
    disp("File Info", t); CHECK(strstr(t, "0 bass") != NULL, "bass off: %s", t);
    /* Hue Cycle, 1 bar a turn: at beat 2 (a quarter of the bar) red has turned 90 degrees */
    set_opt(fx, "Hue Cycle", 3, 9);
    ti.ppqPos = 1.0; ti.flags |= 2; block(NULL); ti.flags &= ~2;
    disp("Hue Cycle", t); CHECK(!strcmp(t, "1 Bar"), "hue cycle: %s", t);
    press("Test Lights"); usleep(200000);
    CHECK(last_packet(ch) && ch[4] > 100 && ch[4] < 160 && ch[5] > 240 && ch[6] < 15, "beat 2: red turned a quarter (%d %d %d)", ch[4], ch[5], ch[6]);
    set_opt(fx, "Hue Cycle", 0, 9);
    usleep(4200000);   /* (the test colours end) */

    /* the chunk */
    void *data = NULL;
    const int len = (int)fx->dispatcher(fx, effGetChunk, 0, 0, &data, 0);
    char *copy = malloc((size_t)len);
    memcpy(copy, data, (size_t)len);
    AEffect *a = fx;
    fx = load(argv[1]);
    fx->dispatcher(fx, effSetChunk, 0, len, copy, 0);
    disp("Show", t); CHECK(strstr(t, "Drums + Bass") != NULL, "restored show: %s", t);
    disp("MIDI File", t); CHECK(!strcmp(t, "Groove.mid"), "restored file: %s", t);
    disp("File Info", t); CHECK(strstr(t, "0 bass") != NULL, "restored part roles: %s", t);
    /* same show everywhere: the second Light Show follows the first */
    { AEffect *b = fx; fx = a;
      pick_show("Sunset");
      usleep(300000);
      disp_of(b, "Show", t); CHECK(strstr(t, "Sunset") != NULL, "the other Light Show follows: %s", t);
      disp_of(b, "Status", t); CHECK(strstr(t, "Sharing") != NULL, "one sender: %s", t);
      b->dispatcher(b, effClose, 0, 0, NULL, 0); }

    /* thinkin DMX's lights merged in (it sends nothing itself) */
    pick_show("Kick Only");
    AEffect *tk = load(argv[2]);
    usleep(300000);
    tk->setParameter(tk, param_of(tk, "Fader 3"), 201.0f / 256);   /* channel 3 = 200 */
    usleep(400000);
    CHECK(last_packet(ch) && ch[2] == 200, "thinkin DMX's fader merged into Light Show's frame (%d)", ch[2]);
    disp_of(tk, "Status", t); CHECK(strstr(t, "Sharing") != NULL, "thinkin DMX shares: %s", t);
    /* Light Show goes: thinkin DMX takes the box */
    fx->dispatcher(fx, effClose, 0, 0, NULL, 0);
    for (int k = 0; k < 40; k++) { disp_of(tk, "Status", t); if (strstr(t, "Sending to")) break; usleep(100000); }
    CHECK(strstr(t, "Sending to") != NULL, "thinkin DMX takes over: %s", t);
    usleep(300000);
    CHECK(last_packet(ch) && ch[2] == 200, "still lit (%d)", ch[2]);
    tk->dispatcher(tk, effClose, 0, 0, NULL, 0);
    printf(failures ? "FAILED (%d)\n" : "PASSED\n", failures);
    return failures != 0;
}
