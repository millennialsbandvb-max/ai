/* dmx_test: thinkin DMX offline. A file stands in for the box (DMX_PORT), a made-up thinkin project for a drive
 * (DMX_PROJECTS). Checks: the import of a .thinkin's dmxGroups, notes lighting their look scaled by velocity
 * (highest takes precedence), a quick hit still shown, note off, Show, live faders overriding and released, Store
 * Faders, the chunk round trip, the Enttec USB Pro packet and the Open DMX frame.
 *   dmx_test <plugin.so> <scratch dir>     exit 0 = PASSED */
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../nam-mpc/src/vst2.h"

typedef struct { int32_t type, byteSize, deltaFrames, flags, noteLength, noteOffset; unsigned char midiData[4];
                 char detune, noteOffVelocity, reserved1, reserved2; } VstMidiEvent;
typedef struct { int32_t numEvents; intptr_t reserved; VstMidiEvent *events[2]; } VstEvents;

static int failures;
/* stands in for our MPC add-on's MIDI port (found by the plugin as a weak symbol: build with -rdynamic) */
static unsigned char sent_cc[3];
__attribute__((visibility("default"))) int mpc_p2m_send(const unsigned char *m, int len) { if (len >= 3) memcpy(sent_cc, m, 3); return 1; }
#define CHECK(c, ...) do { if (!(c)) { printf("  FAIL  "); printf(__VA_ARGS__); printf("\n"); failures++; } else { printf("  ok    "); printf(__VA_ARGS__); printf("\n"); } } while (0)
typedef struct { double samplePos, sampleRate, nanoSeconds, ppqPos, tempo, barStartPos, cycleStartPos, cycleEndPos;
                 int32_t timeSigNumerator, timeSigDenominator, smpteOffset, smpteFrameRate, samplesToNextClock, flags; } VstTimeInfo;
static VstTimeInfo ti = {.sampleRate = 44100, .tempo = 120, .flags = (1 << 9) | (1 << 10)};   /* (stopped; flags | 2 = playing) */
static intptr_t host(AEffect *e, int32_t op, int32_t i, intptr_t v, void *p, float o) { (void)e; (void)i; (void)v; (void)p; (void)o; return op == 7 ? (intptr_t)&ti : op == 1 ? 2400 : 0; }
static AEffect *fx;
static char port[512];
static int param(const char *want) {
    for (int i = 0; i < fx->numParams; i++) { char t[64] = {0}; fx->dispatcher(fx, effGetParamName, i, 0, t, 0); if (!strcmp(t, want)) return i; }
    printf("no parameter %s\n", want);
    exit(1);
}
static void disp(const char *name, char *t) { char b[256] = {0}; fx->dispatcher(fx, effGetParamDisplay, param(name), 0, b, 0); snprintf(t, 128, "%s", b); }
static void run(void) { static float c[64], d[64]; float *out[2] = {c, d}; fx->processReplacing(fx, NULL, out, 64); if (ti.flags & 2) ti.ppqPos += 64 * ti.tempo / 60.0 / 44100; }
static void play_to(double beat) { while (ti.ppqPos < beat) run(); }
static void press(const char *name) { fx->setParameter(fx, param(name), 1); run(); fx->setParameter(fx, param(name), 0); }
static void note(int on, int n, int vel) {
    VstMidiEvent ev = {1, sizeof ev, 0, 0, 0, 0, {(unsigned char)(on ? 0x90 : 0x80), (unsigned char)n, (unsigned char)vel, 0}, 0, 0, 0, 0};
    VstEvents evs = {1, 0, {&ev, NULL}};
    fx->dispatcher(fx, 25, 0, 0, &evs, 0);
}
static void wait_frames(void) { usleep(150000); }
/* the last whole packet written to the file */
static int last_packet(int box, unsigned char *ch) {   /* the newest whole packet in the file (searched from the end) */
    FILE *f = fopen(port, "rb");
    if (!f) return 0;
    static unsigned char b[1 << 21];
    fseek(f, 0, SEEK_END);
    const long len = ftell(f), st = len > (long)sizeof b ? len - (long)sizeof b : 0;
    fseek(f, st, SEEK_SET);
    const long n = (long)fread(b, 1, sizeof b, f);
    fclose(f);
    if (box) { const long size = 513; if (n < size) return 0; const long at = ((len / size) - 1) * size - st; if (at < 0 || b[at] != 0) return 0; memcpy(ch, b + at + 1, 512); return 1; }
    for (long p = n - 518; p >= 0; p--)
        if (b[p] == 0x7E && b[p + 1] == 6 && b[p + 2] == (513 & 255) && b[p + 3] == (513 >> 8) && b[p + 4] == 0 && b[p + 517] == 0xE7) { memcpy(ch, b + p + 5, 512); return 1; }
    return 0;
}
static AEffect *load(const char *so) {
    void *h = dlopen(so, RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("%s\n", dlerror()); exit(1); }
    AEffect *(*entry)(audioMasterCallback) = (AEffect * (*)(audioMasterCallback)) dlsym(h, "VSTPluginMain");
    AEffect *e = entry ? entry(host) : NULL;
    if (!e) { printf("no plugin\n"); exit(1); }
    e->dispatcher(e, effOpen, 0, 0, NULL, 0);
    return e;
}

int main(int argc, char **argv) {
    if (argc < 3) { printf("usage: dmx_test <plugin.so> <scratch dir>\n"); return 2; }
    char dir[512], proj[600];
    snprintf(dir, sizeof dir, "%s/projects/Shows", argv[2]);
    char cmd[1200];
    snprintf(cmd, sizeof cmd, "rm -rf '%s' && mkdir -p '%s'", argv[2], dir);
    if (system(cmd)) return 1;
    snprintf(port, sizeof port, "%s/box.bin", argv[2]);
    snprintf(proj, sizeof proj, "%s/Gig.thinkin", dir);
    FILE *f = fopen(proj, "w");
    /* (as thinkin's ProjectFile::save writes it: tracks with type dmx and dmxGroups) */
    fprintf(f, "{\"format\": \"thinkin-project\", \"version\": 1, \"name\": \"Gig\", \"tracks\": ["
               "{\"id\": \"a1\", \"type\": \"audio\", \"name\": \"Vox\"},"
               "{\"id\": \"d1\", \"type\": \"dmx\", \"name\": \"Stage Lights\", \"dmxUniverse\": 1, \"dmxGroups\": ["
               "{\"note\": 60, \"name\": \"Red wash\", \"values\": [[1, 255], [2, 0], [3, 40]]},"
               "{\"note\": 62, \"name\": \"Blue\", \"values\": [[1, 100], [3, 200], [512, 7]]}]},"
               "{\"id\": \"d2\", \"type\": \"dmx\", \"name\": \"Strobes\", \"dmxGroups\": [{\"note\": 36, \"name\": \"Hit\", \"values\": [[10, 255]]}]}],"
               "\"auxes\": []}");
    fclose(f);
    char root[600];
    snprintf(root, sizeof root, "%s/projects", argv[2]);
    setenv("DMX_PROJECTS", root, 1);
    setenv("DMX_SAVE_DIR", root, 1);
    { char pre[700]; snprintf(pre, sizeof pre, "%s/presets-none", argv[2]); setenv("DMX_PRESETS", pre, 1); }   /* (Save to Drive writes where Load looks) */
    setenv("DMX_PORT", port, 1);
    fclose(fopen(port, "w"));
    /* a /dev with the MPC's own ACM device and an Enttec (FTDI) one, and their sysfs */
    snprintf(cmd, sizeof cmd, "cd '%s' && mkdir -p dev sys/class/tty/ttyUSB0 sys/class/tty/ttyACM0 sys/devices/u/1-1/1-1:1.0/ttyUSB0 "
             "sys/devices/u/1-2/1-2:1.0 && : > dev/ttyUSB0 && : > dev/ttyACM0 && echo 0403 > sys/devices/u/1-1/idVendor && "
             "echo ENTTEC > sys/devices/u/1-1/manufacturer && echo 'DMX USB PRO' > sys/devices/u/1-1/product && "
             "echo 1234 > sys/devices/u/1-2/idVendor && ln -s ../../../devices/u/1-1/1-1:1.0/ttyUSB0 sys/class/tty/ttyUSB0/device && "
             "ln -s ../../../devices/u/1-2/1-2:1.0 sys/class/tty/ttyACM0/device", argv[2]);
    if (system(cmd)) return 1;
    char dev[600], sys[600];
    snprintf(dev, sizeof dev, "%s/dev", argv[2]); snprintf(sys, sizeof sys, "%s/sys", argv[2]);
    setenv("DMX_DEV", dev, 1); setenv("DMX_SYSFS", sys, 1); setenv("DMX_LOG", argv[2], 1);
    { char bus[700]; snprintf(bus, sizeof bus, "%s/bus", argv[2]); setenv("DMX_SHM", bus, 1); }   /* (the shared DMX bus) */

    fx = load(argv[1]);
    fx->setParameter(fx, param("Box"), 0.5f);   /* USB Pro (a file can't answer the Auto question) */
    char t[128];
    CHECK(fx->flags & (1 << 8), "an instrument (effFlagsIsSynth)");
    /* the port: step until it's our file */
    for (int k = 0; k < 8; k++) { disp("Port", t); if (!strncmp(t, port, 72)) break; press("Port >"); }
    disp("Port", t);
    CHECK(!strncmp(t, port, 72), "port picked: %s", t);
    /* import */
    press("Project >");
    disp("Project", t); CHECK(!strcmp(t, "Gig.thinkin"), "project: %s", t);
    disp("DMX Track", t); CHECK(!strcmp(t, "Stage Lights"), "first DMX track: %s", t);
    press("Load Looks");
    disp("Import", t); CHECK(strstr(t, "Loaded 2 keys") != NULL, "%s", t);
    disp("Key", t); CHECK(!strcmp(t, "C4 (60)  Red wash"), "key: %s", t);
    disp("Look Values", t); CHECK(!strcmp(t, "1=255 2=0 3=40"), "look values: %s", t);

    unsigned char ch[512];
    wait_frames();
    CHECK(last_packet(0, ch) && ch[0] == 0 && ch[2] == 0, "dark with no notes (Enttec packet ok)");
    for (int k = 0; k < 30; k++) { disp("Status", t); if (strstr(t, "Sending to")) break; usleep(100000); }   /* (slow under qemu) */
    CHECK(strstr(t, "Sending to") != NULL, "status: %s", t);
    note(1, 60, 127); wait_frames();
    CHECK(last_packet(0, ch) && ch[0] == 255 && ch[1] == 0 && ch[2] == 40, "C3 lights Red wash: %d %d %d", ch[0], ch[1], ch[2]);
    note(1, 62, 127); wait_frames();
    CHECK(last_packet(0, ch) && ch[0] == 255 && ch[2] == 200 && ch[511] == 7, "highest takes precedence: %d %d %d", ch[0], ch[2], ch[511]);
    note(0, 60, 0); note(0, 62, 0);
    note(1, 62, 64); wait_frames();
    CHECK(last_packet(0, ch) && ch[0] == 50 && ch[2] == 101, "velocity 64 scales: %d %d", ch[0], ch[2]);
    note(0, 62, 0); wait_frames();
    CHECK(last_packet(0, ch) && ch[0] == 0 && ch[2] == 0, "note off: dark");
    note(1, 60, 127); note(0, 60, 0); usleep(60000);
    { FILE *g = fopen(port, "rb"); int seen = 0; unsigned char p[518];
      while (g && fread(p, 1, 518, g) == 518) if (p[5] == 255) seen = 1;
      if (g) fclose(g);
      CHECK(seen, "a quick hit (on and off at once) is still sent"); }
    /* faders */
    fx->setParameter(fx, param("Fader 1"), 31.0f / 256);   /* value 30 on channel 1 */
    note(1, 60, 127); wait_frames();
    CHECK(last_packet(0, ch) && ch[0] == 30 && ch[2] == 40, "live fader overrides: %d", ch[0]);
    disp("Fader 1 Value", t); CHECK(!strcmp(t, "30"), "fader text %s", t);
    press("Release Faders"); wait_frames();
    CHECK(last_packet(0, ch) && ch[0] == 255, "released: %d", ch[0]);
    note(0, 60, 0);
    press("Fader Page >");
    disp("Fader 1 Ch", t); CHECK(!strcmp(t, "17"), "page 2 starts at channel %s", t);
    fx->setParameter(fx, param("Fader 4"), 201.0f / 256);   /* channel 20 = 200 */
    press("Key >");   /* C#3 */
    press("Store Faders");
    disp("Look Values", t); CHECK(!strcmp(t, "20=200"), "stored: %s", t);
    wait_frames();
    CHECK(last_packet(0, ch) && ch[19] == 0, "after Store the faders let go: dark until the note (%d)", ch[19]);
    disp("Fader 4 Value", t); CHECK(!strcmp(t, "--"), "fader 4 released: %s", t);
    press("Release Faders");
    note(1, 61, 127); wait_frames();
    CHECK(last_packet(0, ch) && ch[19] == 200, "the stored look plays: %d", ch[19]);
    note(0, 61, 0);
    fx->setParameter(fx, param("Show Look"), 1); run(); wait_frames();
    CHECK(last_packet(0, ch) && ch[19] == 200, "Show lights the key being edited");
    fx->setParameter(fx, param("Show Look"), 0);
    /* learn */
    fx->setParameter(fx, param("Learn Key"), 1);
    note(1, 62, 100); note(0, 62, 0);
    disp("Key", t); CHECK(!strcmp(t, "D4 (62)  Blue"), "learned key: %s", t);
    /* Same As: C#4 plays C4's look; Length / Fade */
    for (int k = 0; k < 130; k++) { disp("Key", t); if (!strncmp(t, "D#4 (63)", 8)) break; press("Key >"); }
    for (int k = 0; k < 140; k++) { disp("Same As", t); if (!strcmp(t, "Same as C4 (60)")) break; press("Same As >"); }
    disp("Same As", t); CHECK(!strcmp(t, "Same as C4 (60)"), "D#4 linked: %s", t);
    disp("Key", t); CHECK(!strcmp(t, "D#4 (63)  Red wash"), "D#4 shows the shared look: %s", t);
    note(1, 63, 127); wait_frames();
    CHECK(last_packet(0, ch) && ch[0] == 255 && ch[2] == 40, "D#4 lights Red wash: %d %d", ch[0], ch[2]);
    note(0, 63, 0); wait_frames();
    CHECK(last_packet(0, ch) && ch[0] == 0, "off with its note (Length: Note)");
    fx->setParameter(fx, param("Length"), 0.5f);   /* 0.05 * 600^0.5 = 1.22 s */
    disp("Length", t); CHECK(!strcmp(t, "1.22 s"), "length %s", t);
    note(1, 63, 127); note(0, 63, 0); usleep(600000);
    CHECK(last_packet(0, ch) && ch[0] == 255, "a short hit stays on for its Length (0.6 s in: %d)", ch[0]);
    usleep(900000);
    CHECK(last_packet(0, ch) && ch[0] == 0, "and goes dark after it (%d)", ch[0]);
    fx->setParameter(fx, param("Fade"), 0.5f);   /* 2.5 s */
    fx->setParameter(fx, param("Length"), 0.0f);
    note(1, 63, 127); note(0, 63, 0); usleep(1300000);
    CHECK(last_packet(0, ch) && ch[0] > 60 && ch[0] < 220, "fading out after the note: %d at ~1.25 s of 2.5", ch[0]);
    usleep(1600000);
    CHECK(last_packet(0, ch) && ch[0] == 0, "faded out (%d)", ch[0]);
    fx->setParameter(fx, param("Fade"), 0.0f);
    fx->setParameter(fx, param("Length"), 0.5f);   /* (kept for the chunk check) */
    for (int k = 0; k < 130; k++) { disp("Key", t); if (!strncmp(t, "D4 (62)", 7)) break; press("Key >"); }
    /* the KEYS page: the piano (C3..B4 by default) */
    for (int k = 0; k < 130; k++) { disp("Look", t); if (!strncmp(t, "C4 (60)", 7)) break; press("Look >"); }
    disp("Octave", t); CHECK(!strcmp(t, "C3 (48) to B4 (71)"), "piano range: %s", t);
    disp("pw_8", t); CHECK(!strcmp(t, "C4"), "white key 8 is C4: %s", t);
    CHECK(fx->getParameter(fx, param("pw_8")) > 0.5f, "C4 lit (the look's own key)");
    CHECK(fx->getParameter(fx, param("pw_11")) < 0.5f, "F4 not lit");
    CHECK(fx->getParameter(fx, param("pc_2")) > 0.5f, "D#4 lit (linked by Same As before)");
    fx->setParameter(fx, param("pw_10"), 1);   /* E4 joins */
    CHECK(fx->getParameter(fx, param("pw_10")) > 0.5f, "E4 lit after a tap");
    note(1, 64, 127); wait_frames();
    CHECK(last_packet(0, ch) && ch[0] == 255 && ch[2] == 40, "E4 plays Red wash: %d %d", ch[0], ch[2]);
    note(0, 64, 0);
    fx->setParameter(fx, param("Add by Playing"), 1);
    note(1, 70, 100); note(0, 70, 0); note(1, 72, 100); note(0, 72, 0);
    disp("Keys Info", t); CHECK(strstr(t, "C4") && strstr(t, "D#4") && strstr(t, "E4") && strstr(t, "A#4") && strstr(t, "C5"), "keys on the look: %s", t);
    fx->setParameter(fx, param("Add by Playing"), 0);
    fx->setParameter(fx, param("pw_10"), 0);   /* E4 leaves */
    usleep(1500000);   /* (the look's 1.22 s Length from the notes played) */
    note(1, 64, 127); wait_frames();
    CHECK(last_packet(0, ch) && ch[0] == 0, "E4 back on its own (empty) look: %d", ch[0]);
    note(0, 64, 0);
    press("Octave >");
    disp("Octave", t); CHECK(!strcmp(t, "C4 (60) to B5 (83)"), "octave up: %s", t);
    CHECK(fx->getParameter(fx, param("pw_1")) > 0.5f && fx->getParameter(fx, param("pw_8")) > 0.5f, "C4 and C5 lit after the octave move");
    press("Octave <");
    for (int k = 0; k < 130; k++) { disp("Key", t); if (!strncmp(t, "D4 (62)", 7)) break; press("Key >"); }
    /* Record Hue: moves recorded against the beats, played back with the sequence */
    fx->setParameter(fx, param("Hue"), 0);
    fx->setParameter(fx, param("Record Hue"), 1);
    ti.ppqPos = 0; ti.flags |= 2;
    play_to(1.0); fx->setParameter(fx, param("Hue"), 90.0f / 360);
    play_to(2.0); fx->setParameter(fx, param("Hue"), 180.0f / 360);
    play_to(3.0);
    ti.flags &= ~2; run();
    fx->setParameter(fx, param("Record Hue"), 0);
    disp("Hue Lane", t); CHECK(strstr(t, "Hue lane:") != NULL, "lane: %s", t);
    fx->setParameter(fx, param("Hue"), 0);
    ti.ppqPos = 0; ti.flags |= 2;
    play_to(0.5); disp("Hue", t); CHECK(!strcmp(t, "Off"), "beat 1: hue %s", t);
    play_to(1.5); disp("Hue", t); CHECK(!strcmp(t, "90 deg"), "beat 2: hue %s", t);
    play_to(2.5); disp("Hue", t); CHECK(!strcmp(t, "180 deg"), "beat 3: hue %s", t);
    ti.flags &= ~2; run();
    /* the chunk */
    void *data = NULL;
    const int len = (int)fx->dispatcher(fx, effGetChunk, 0, 0, &data, 0);
    char *copy = malloc((size_t)len);
    memcpy(copy, data, (size_t)len);
    CHECK(len > 20, "chunk %d bytes", len);
    fx->dispatcher(fx, effClose, 0, 0, NULL, 0);
    fx = load(argv[1]);
    fx->dispatcher(fx, effSetChunk, 0, len, copy, 0);
    disp("Key", t); CHECK(!strcmp(t, "D4 (62)  Blue"), "restored key: %s", t);
    for (int k = 0; k < 130; k++) { disp("Key", t); if (!strncmp(t, "D#4 (63)", 8)) break; press("Key >"); }
    disp("Same As", t); CHECK(!strcmp(t, "Same as C4 (60)"), "restored link: %s", t);
    disp("Length", t); CHECK(!strcmp(t, "1.22 s"), "restored length: %s", t);
    disp("Hue Lane", t); CHECK(strstr(t, "Hue lane:") != NULL, "restored lane: %s", t);
    fx->setParameter(fx, param("Hue"), 0);
    ti.ppqPos = 1.2; ti.flags |= 2; run(); run(); disp("Hue", t); CHECK(!strcmp(t, "90 deg"), "restored lane plays: hue %s", t);
    ti.flags &= ~2; run();
    fx->setParameter(fx, param("Play Hue"), 0); fx->setParameter(fx, param("Hue"), 0);
    for (int k = 0; k < 130; k++) { disp("Key", t); if (!strncmp(t, "D4 (62)", 7)) break; press("Key >"); }
    disp("Port", t); CHECK(!strncmp(t, port, 72), "restored port");
    press("Key <");
    disp("Look Values", t); CHECK(!strcmp(t, "20=200"), "restored look: %s", t);
    /* Hue: red Red wash (1=255 3=40 on light 1: ch 1 R, ch 3 B) turned 120 degrees -> green */
    fx->setParameter(fx, param("Hue"), 120.0f / 360);
    note(1, 60, 127); usleep(500000);   /* (slow under qemu) */
    CHECK(last_packet(0, ch) && ch[0] < 60 && ch[1] > 240 && ch[2] < 10 && ch[3] == 0, "hue 120: red -> green (%d %d %d, W %d)", ch[0], ch[1], ch[2], ch[3]);
    note(0, 60, 0);
    fx->setParameter(fx, param("Hue"), 0);
    /* the mod wheel (CC 1) sets the Hue: 43 of 127 = 122 degrees, red -> green */
    { VstMidiEvent ev = {1, sizeof ev, 0, 0, 0, 0, {0xB0, 1, 43, 0}, 0, 0, 0, 0}; VstEvents evs = {1, 0, {&ev, NULL}}; fx->dispatcher(fx, 25, 0, 0, &evs, 0); }
    note(1, 60, 127); usleep(500000);
    CHECK(last_packet(0, ch) && ch[0] < 60 && ch[1] > 240, "mod wheel = hue: %d %d", ch[0], ch[1]);
    note(0, 60, 0);
    fx->setParameter(fx, param("Hue"), 0);
    /* the Hue CC Knob sets the Hue and sends CC 1 out of the MIDI port */
    fx->setParameter(fx, param("Hue CC Knob"), 50.0f / 127);
    disp("Hue CC Knob", t); CHECK(strstr(t, "142 deg (CC 1 out)") != NULL, "hue cc knob: %s", t);
    disp("Hue", t); CHECK(strstr(t, "142") != NULL, "it moves the Hue: %s", t);
    CHECK(sent_cc[0] == 0xB0 && sent_cc[1] == 1 && sent_cc[2] == 50, "CC 1 = 50 sent out of the MIDI port (%02x %d %d)", sent_cc[0], sent_cc[1], sent_cc[2]);
    fx->setParameter(fx, param("Hue"), 0);
    /* Hue Cycle (stopped: free at 120 bpm, a turn per 1/4 bar = 0.5 s): the colour keeps changing */
    fx->setParameter(fx, param("Hue Cycle"), 1.0f / 8);
    note(1, 60, 127);
    { int seen_g = 0, seen_b = 0; for (int k = 0; k < 40; k++) { for (int j = 0; j < 30; j++) run(); usleep(20000); if (last_packet(0, ch)) { if (ch[1] > 200) seen_g = 1; if (ch[2] > 200) seen_b = 1; } }
      CHECK(seen_g && seen_b, "hue cycle turns the colour (green %d, blue %d)", seen_g, seen_b); }
    note(0, 60, 0);
    fx->setParameter(fx, param("Hue Cycle"), 0);
    note(1, 60, 127); usleep(500000);
    CHECK(last_packet(0, ch) && ch[0] == 255 && ch[2] == 40, "hue off: back to red (%d %d)", ch[0], ch[2]);
    note(0, 60, 0);
    /* Save to Drive, then Load in a fresh plugin */
    press("Save to Drive");
    disp("Import", t); CHECK(strstr(t, "Saved") && strstr(t, "MPC Looks 001.thinkin"), "%s", t);
    { AEffect *keep = fx; fx = load(argv[1]);
      for (int k = 0; k < 8; k++) { disp("Project", t); if (!strcmp(t, "MPC Looks 001.thinkin")) break; press("Project >"); }
      disp("Project", t); CHECK(!strcmp(t, "MPC Looks 001.thinkin"), "the saved file is listed: %s", t);
      press("Load Looks");
      disp("Import", t); CHECK(strstr(t, "Loaded") != NULL, "%s", t);
      for (int k = 0; k < 130; k++) { disp("Key", t); if (!strncmp(t, "D#4 (63)", 8)) break; press("Key >"); }
      disp("Same As", t); CHECK(!strcmp(t, "Same as C4 (60)"), "link back from the file: %s", t);
      disp("Length", t); CHECK(!strcmp(t, "1.22 s"), "length back from the file: %s", t);
      disp("Look Values", t); CHECK(!strcmp(t, "1=255 2=0 3=40"), "values back: %s", t);
      fx->dispatcher(fx, effClose, 0, 0, NULL, 0); fx = keep; }
    /* Open DMX */
    fx->setParameter(fx, param("Box"), 1);   /* Open DMX */
    fclose(fopen(port, "w"));
    note(1, 60, 127); usleep(300000);
    CHECK(last_packet(1, ch) && ch[0] == 255 && ch[2] == 40, "Open DMX frame: %d %d", ch[0], ch[2]);
    /* Off */
    for (int k = 0; k < 8; k++) { disp("Port", t); if (!strcmp(t, "Off")) break; press("Port <"); }   /* (backwards: never through ttyACM0) */
    usleep(300000);
    disp("Status", t); CHECK(!strcmp(t, "Output off"), "off: %s", t);
    fx->dispatcher(fx, effClose, 0, 0, NULL, 0);
    /* Auto: picks the FTDI (Enttec) port, not the ACM one; a box that doesn't answer is taken as Open DMX */
    fx = load(argv[1]);
    usleep(1500000);   /* (it asks twice, ~300 ms each) */
    char want[700];
    snprintf(want, sizeof want, "Sending to %s/ttyUSB0 (Open DMX)", dev);
    disp("Status", t); CHECK(!strncmp(t, want, 72), "auto: %s", t);
    { char acm[700]; snprintf(acm, sizeof acm, "%s/ttyACM0", dev); FILE *g = fopen(acm, "rb"); fseek(g, 0, SEEK_END);
      CHECK(ftell(g) == 0, "nothing sent to the ACM device"); fclose(g); }
    fx->dispatcher(fx, effClose, 0, 0, NULL, 0);
    { char lp[700], all[20000] = ""; snprintf(lp, sizeof lp, "%s/thinkin-dmx-log.txt", argv[2]); FILE *g = fopen(lp, "r");
      size_t n = g ? fread(all, 1, sizeof all - 1, g) : 0; all[n] = 0; if (g) fclose(g);
      CHECK(strstr(all, "ttyUSB0 [ENTTEC DMX USB PRO]") != NULL, "the log names the ports");
      CHECK(strstr(all, "notes received") != NULL, "the log counts notes"); }
    printf(failures ? "FAILED (%d)\n" : "PASSED\n", failures);
    return failures != 0;
}
