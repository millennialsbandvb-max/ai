/* thinkin DMX: the DMX lighting of thinkin (the user's Logic-like DAW for PC, daw/Source/Dmx/ on the
 * claude/eager-bohr-uraleq branch) as an MPC instrument plugin. Put it on a plugin track and the track's notes switch
 * on "looks", exactly as thinkin's DMX piano roll does:
 *   - every key (MIDI note 0..127) is a group of channel values (channel 1..512, value 0..255): a look;
 *   - while a note plays, its look is on, scaled by velocity; looks merge highest-takes-precedence;
 *   - 16 live faders (pages of 16 channels) override everything until released; Store Faders puts the set faders
 *     into the selected key's look (Add Faders adds them to it), Show lights the selected key's look while editing;
 *   - the frame goes out about 40 times a second to an Enttec DMX USB Pro (thinkin's box; label 6 "Output Only Send
 *     DMX Packet", FTDI serial: /dev/ttyUSB*), or (ours) a plain FTDI "Open DMX" cable (250 kbaud, break, raw);
 *     unplugged boxes are picked up again every 2 s.
 * Looks come from thinkin itself: Import reads a .thinkin project (plain JSON, "format": "thinkin-project") from any
 * drive and takes a DMX track's "dmxGroups" ({note, name, values: [[ch, v], ...]}). The looks are saved with the
 * MPC project (the plugin's chunk). The timeline lanes of thinkin are MPC's own automation of the 16 faders.
 * Our own code (C port of thinkin's DmxOutput). Silent audio out (an instrument with no sound). */
#include <dirent.h>
#include <limits.h>
#include <stdarg.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "vocal_core.h"
#include "dmx_out.h"

/* our MPC add-on's MIDI port ("Other Things MIDI", mpc-remote/preload/p2m.c): the Hue CC Knob sends CC 1 out of it, so a
 * track whose MIDI input is that port records the hue moves as MIDI (absent: the knob just sets the Hue) */
extern int mpc_p2m_send(const unsigned char *m, int len) __attribute__((weak, visibility("default")));
#include "../../t3k-mpc/src/t3k_json.h"

#define NKEYS 128
#define NFAD 16
#define NPAGES (NCH / NFAD)
#define MAXPROJ 200
#define MAXTRK 32

static const char *const LAYOUTS[] = {"RGBW (4 ch)", "RGB (3 ch)"};
enum {
    kStatus, kKey, kKeyPrev, kKeyNext, kLearn, kShow, kStore, kAdd, kClear, kInfo1, kInfo2,
    kPage, kPagePrev, kPageNext, kRelease, kFad0, kFc0 = kFad0 + NFAD, kFv0 = kFc0 + NFAD,
    kPort = kFv0 + NFAD, kPortPrev, kPortNext, kBox, kSent1, kSent2,
    kProj, kProjPrev, kProjNext, kTrack, kTrackPrev, kTrackNext, kImport, kIStat, kLink, kLinkPrev, kLinkNext, kLen, kFade, kLook, kLookPrev, kLookNext, kOct, kOctPrev, kOctNext, kAddPlay, kPInfo, kSave, kHue, kHueLights, kHueLayout, kPiano0, kCycle = kPiano0 + 24, kHueRec, kRecHelp, kLaneRec, kLanePlay, kLaneClear, kLaneInfo, kNumParams
};
#define RO(k, n) PRESET(k, n)   /* a read-only text (the page's readouts) */
static ParamDef P[kNumParams] = {
    [kStatus] = RO("status", "Status"),
    [kKey] = PRESET("key", "Key"), [kKeyPrev] = BUTTON("key_prev", "Key <"), [kKeyNext] = BUTTON("key_next", "Key >"),
    [kLearn] = TOGGLE("learn", "Learn Key", 0), [kShow] = TOGGLE("show", "Show Look", 0),
    [kStore] = BUTTON("store", "Store Faders"), [kAdd] = BUTTON("add", "Add Faders"), [kClear] = BUTTON("clear", "Clear Key"),
    [kInfo1] = RO("info1", "Look"), [kInfo2] = RO("info2", "Look Values"),
    [kPage] = PRESET("page", "Fader Page"), [kPagePrev] = BUTTON("page_prev", "Fader Page <"),
    [kPageNext] = BUTTON("page_next", "Fader Page >"), [kRelease] = BUTTON("release", "Release Faders"),
    [kPort] = PRESET("port", "Port"), [kPortPrev] = BUTTON("port_prev", "Port <"), [kPortNext] = BUTTON("port_next", "Port >"),
    [kBox] = OPT("box", "Box", BOXES, 0), [kSent1] = RO("sent1", "Out 1-8"), [kSent2] = RO("sent2", "Out 9-16"),
    [kProj] = PRESET("proj", "Project"), [kProjPrev] = BUTTON("proj_prev", "Project <"), [kProjNext] = BUTTON("proj_next", "Project >"),
    [kTrack] = PRESET("track", "DMX Track"), [kTrackPrev] = BUTTON("track_prev", "DMX Track <"),
    [kTrackNext] = BUTTON("track_next", "DMX Track >"), [kImport] = BUTTON("import", "Load Looks"), [kSave] = BUTTON("save", "Save to Drive"),
    [kHue] = LIN("hue", "Hue", 0, 360, 0, ""), [kHueLights] = INTP("hue_lights", "Hue Lights", 1, 128, 4, ""),
    [kHueLayout] = OPT("hue_layout", "Light Layout", LAYOUTS, 0), [kCycle] = OPT("cycle", "Hue Cycle", CYCLES, 0),
    [kHueRec] = INTP("hue_rec", "Hue CC Knob", 0, 127, 0, ""), [kRecHelp] = RO("hue_rec_help", "Hue CC Help"),
    [kLaneRec] = TOGGLE("lane_rec", "Record Hue", 0), [kLanePlay] = TOGGLE("lane_play", "Play Hue", 1),
    [kLaneClear] = BUTTON("lane_clear", "Clear Hue"), [kLaneInfo] = RO("lane_info", "Hue Lane"), [kIStat] = RO("istat", "Import"),
    [kLink] = PRESET("link", "Same As"), [kLinkPrev] = BUTTON("link_prev", "Same As <"), [kLinkNext] = BUTTON("link_next", "Same As >"),
    [kLen] = LIN("len", "Length", 0, 1, 0, ""), [kFade] = LIN("fade", "Fade", 0, 1, 0, ""),
    [kLook] = PRESET("look", "Look"), [kLookPrev] = BUTTON("look_prev", "Look <"), [kLookNext] = BUTTON("look_next", "Look >"),
    [kOct] = PRESET("oct", "Octave"), [kOctPrev] = BUTTON("oct_prev", "Octave <"), [kOctNext] = BUTTON("oct_next", "Octave >"),
    [kAddPlay] = TOGGLE("addplay", "Add by Playing", 0), [kPInfo] = RO("pinfo", "Keys Info"),
};
static char PKEYS[3][NFAD][8], PNAMES[3][NFAD][16];
/* the KEYS page's piano: two octaves; white keys one row (pw_1..14), black keys in groups over them (C#/D#: pa, pc;
 * F#/G#/A#: pb, pd), each a lit tile while that key plays the selected look */
#define NPIANO 24
#define NOCT 10   /* the piano starts at C-1, C0, ... C8 (it shows two octaves) */
static char PIANOKEY[NPIANO][8];
static int piano_semi_is_black(int st) { const int r = st % 12; return r == 1 || r == 3 || r == 6 || r == 8 || r == 10; }
static void piano_keys(void) {
    static const int WHITE[7] = {0, 2, 4, 5, 7, 9, 11};
    for (int o = 0; o < 2; o++) {
        for (int w = 0; w < 7; w++) snprintf(PIANOKEY[o * 12 + WHITE[w]], 8, "pw_%d", o * 7 + w + 1);
        snprintf(PIANOKEY[o * 12 + 1], 8, "p%c_1", o ? 'c' : 'a'); snprintf(PIANOKEY[o * 12 + 3], 8, "p%c_2", o ? 'c' : 'a');
        snprintf(PIANOKEY[o * 12 + 6], 8, "p%c_1", o ? 'd' : 'b'); snprintf(PIANOKEY[o * 12 + 8], 8, "p%c_2", o ? 'd' : 'b');
        snprintf(PIANOKEY[o * 12 + 10], 8, "p%c_3", o ? 'd' : 'b');
    }
}
static void fill_params(void) {   /* the faders, their channel numbers and values; the piano keys */
    piano_keys();
    for (int k = 0; k < NPIANO; k++) P[kPiano0 + k] = (ParamDef)TOGGLE(PIANOKEY[k], PIANOKEY[k], 0);
    for (int k = 0; k < NFAD; k++) {
        snprintf(PKEYS[0][k], 8, "f_%d", k + 1); snprintf(PNAMES[0][k], 16, "Fader %d", k + 1);
        snprintf(PKEYS[1][k], 8, "fc_%d", k + 1); snprintf(PNAMES[1][k], 16, "Fader %d Ch", k + 1);
        snprintf(PKEYS[2][k], 8, "fv_%d", k + 1); snprintf(PNAMES[2][k], 16, "Fader %d Value", k + 1);
        P[kFad0 + k] = (ParamDef)LIN(PKEYS[0][k], PNAMES[0][k], 0, 1, 0, "");
        P[kFc0 + k] = (ParamDef)RO(PKEYS[1][k], PNAMES[1][k]);
        P[kFv0 + k] = (ParamDef)RO(PKEYS[2][k], PNAMES[2][k]);
    }
}
static int is_text(int i) {
    return i == kRecHelp || i == kLaneInfo || i == kStatus || i == kInfo1 || i == kInfo2 || i == kSent1 || i == kSent2 || i == kIStat || i == kPInfo || (i >= kFc0 && i < kPort);
}

#define LANE_MAX 8192
/* a look; len: how long it stays on after its note (0 = while the note is held), fade: how long it then takes to go dark */
typedef struct { char name[48]; int n; unsigned short ch[NCH]; unsigned char v[NCH]; float len, fade; } Look;
static float len_secs(float norm) { return norm <= 0.0005f ? 0 : 0.05f * powf(600.0f, norm); }   /* 0.05 .. 30 s */
static float len_norm(float secs) { return secs <= 0 ? 0 : clampf(logf(secs / 0.05f) / logf(600.0f), 0.001f, 1); }
static float fade_secs(float norm) { return 10 * norm * norm; }                                     /* 0 .. 10 s */
static float fade_norm(float secs) { return clampf(sqrtf(secs / 10), 0, 1); }
typedef struct { char name[48]; int node, nlooks; } DTrack;

typedef struct {
    AEffect fx;
    audioMasterCallback master;
    float norm[kNumParams];
    volatile unsigned char automate[kNumParams], repaint[kNumParams];
    volatile int update_display;
    pthread_mutex_t mu;          /* looks, live, ports, texts, the import */
    pthread_t th;
    volatile int run, started;
    Look looks[NKEYS];
    int live[NCH];               /* -1 released, else 0..255 */
    volatile float held[NKEYS];  /* velocity 0..1 while the note is down */
    volatile unsigned char hit[NKEYS];   /* a note that went on (shown at least once even if it's already off) */
    volatile float hitv[NKEYS];
    volatile double ton[NKEYS], toff[NKEYS];   /* the note's last on, its off (0: still held) */
    volatile unsigned char alive[NKEYS];       /* on, or still in its length / fade */
    int link[NKEYS];
    int oct;                                   /* the KEYS page's piano starts at note oct * 12 */                           /* "Same As": the key whose look this key plays (-1: its own) */
    int key, page;
    float fs;
    volatile float cphase;        /* Hue Cycle: where it is round the wheel */
    int cc_sent;                  /* the Hue CC Knob's last CC 1 value */
    /* the hue lane: Hue moves recorded against the sequence's beats (Record Hue), played back with it (Play Hue) */
    int nlane, lane_rep;
    double lane_b[LANE_MAX], lane_prev;
    float lane_v[LANE_MAX];
    DmxOut o;                     /* the box (dmx_out.h: ports, log, the bus shared with our other DMX plugins) */
    volatile unsigned nnotes;     /* notes received (the log) */
    char status[200], sent[2][96], istat[200];
    unsigned char frame[NCH];
    /* the import */
    char proj[MAXPROJ][256];
    int nproj, cur_proj;
    double proj_at;
    char *text; JDoc doc;
    DTrack trk[MAXTRK];
    int ntrk, cur_trk;
} Plugin;

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9; }
static void note_name(int n, char *t, int max) {
    static const char *const N[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    snprintf(t, (size_t)max, "%s%d (%d)", N[(n & 127) % 12], (n & 127) / 12 - 1, n & 127);   /* standard MIDI names (the user's ask): 60 = C4, with the note number */
}
static void text_changed(Plugin *s, int i) { s->repaint[i] = 2; s->update_display = 1; }
static void look_text(Plugin *s) { text_changed(s, kInfo1); text_changed(s, kInfo2); s->automate[kKey] = 1; }
static void set_stepper(Plugin *s, int i, int idx, int n) {
    s->norm[i] = n > 1 ? (float)idx / (float)(n - 1) : 0;
    s->automate[i] = 1;
    s->update_display = 1;
}
static void faders_show(Plugin *s) {   /* the 16 faders follow the page (mu held) */
    for (int k = 0; k < NFAD; k++) {
        const int v = s->live[s->page * NFAD + k];
        s->norm[kFad0 + k] = v < 0 ? 0 : (float)(v + 1) / 256.0f;
        s->automate[kFad0 + k] = 1;
        text_changed(s, kFc0 + k); text_changed(s, kFv0 + k);
    }
    set_stepper(s, kPage, s->page, NPAGES);
}
static int resolve(const Plugin *s, int n) {   /* the key whose look note n plays ("Same As", followed a few steps) */
    for (int hop = 0; hop < 8 && s->link[n] >= 0 && s->link[n] != n; hop++) n = s->link[n];
    return n;
}
static void piano_show(Plugin *s) {   /* the KEYS page follows the selected look and octave */
    const int target = resolve(s, s->key);
    for (int k = 0; k < NPIANO; k++) {
        const int n = s->oct * 12 + k;
        const float v = n < NKEYS && resolve(s, n) == target ? 1.0f : 0.0f;
        s->norm[kPiano0 + k] = v; s->repaint[kPiano0 + k] = 2;
    }
    set_stepper(s, kLook, s->key, NKEYS);
    set_stepper(s, kOct, s->oct, NOCT);
    s->repaint[kPInfo] = 2;
}
static void key_controls(Plugin *s) {   /* Same As, Length, Fade, the piano follow the selected key */
    const Look *g = &s->looks[resolve(s, s->key)];
    piano_show(s);
    set_stepper(s, kLink, s->link[s->key] + 1, NKEYS + 1);
    s->norm[kLen] = len_norm(g->len); s->automate[kLen] = 1;
    s->norm[kFade] = fade_norm(g->fade); s->automate[kFade] = 1;
}
static void set_key(Plugin *s, int k) {
    if (k < 0 || k >= NKEYS) return;
    s->key = k;
    set_stepper(s, kKey, k, NKEYS);
    key_controls(s);
    look_text(s);
}
static void piano_key(Plugin *s, int k, int on) {   /* (mu held) a piano key tapped: it plays the selected look, or its own */
    const int n = s->oct * 12 + k, target = resolve(s, s->key);
    if (n >= NKEYS) { piano_show(s); return; }
    if (on && resolve(s, n) != target && n != target) { s->link[n] = target; for (int q = 0; q < NKEYS; q++) if (s->link[q] == n) s->link[q] = target; }
    else if (!on && n != target && s->link[n] >= 0 && resolve(s, n) == target) s->link[n] = -1;
    key_controls(s);
    look_text(s);
}
static void piano_key_note(Plugin *s, int n) {   /* (mu held) note n joins the selected look */
    const int target = resolve(s, s->key);
    s->link[n] = target;
    for (int q = 0; q < NKEYS; q++) if (s->link[q] == n) s->link[q] = target;
    key_controls(s);
    look_text(s);
}
static void set_link(Plugin *s, int target) {   /* -1: its own look */
    if (target == s->key || (target >= 0 && resolve(s, target) == s->key)) target = -1;   /* (no loops) */
    s->link[s->key] = target;
    key_controls(s);
    look_text(s);
}

/* ---- the frame: thinkin's render + renderNotes + preview + live faders ---------------------------------------- */
static void render(Plugin *s, unsigned char *out) {   /* (mu held) */
    memset(out, 0, NCH);
    const double now = now_s();
    for (int n = 0; n < NKEYS; n++) {
        if (!s->alive[n] && !s->hit[n]) continue;
        const Look *g = &s->looks[resolve(s, n)];
        float vel = 0;
        if (s->alive[n]) {   /* on while held (Length "Note") or for its Length from the hit, then its Fade */
            const double end = g->len > 0 ? s->ton[n] + g->len : s->toff[n] > 0 ? s->toff[n] : now + 1;
            if (now < end) vel = s->hitv[n];
            else if (g->fade > 0 && now - end < g->fade) vel = s->hitv[n] * (float)(1 - (now - end) / g->fade);
            else s->alive[n] = 0;
        }
        if (s->hit[n]) { if (s->hitv[n] > vel) vel = s->hitv[n]; s->hit[n] = 0; }   /* (a quick hit: at least one frame) */
        if (vel <= 0) continue;
        for (int k = 0; k < g->n; k++) {
            const int v = (int)lrintf((float)g->v[k] * vel), c = g->ch[k] - 1;
            if (c >= 0 && c < NCH && v > out[c]) out[c] = (unsigned char)(v > 255 ? 255 : v);
        }
    }
    if (s->norm[kShow] > 0.5f) {   /* the selected key's look while editing (thinkin's preview) */
        const Look *g = &s->looks[resolve(s, s->key)];
        for (int k = 0; k < g->n; k++) { const int c = g->ch[k] - 1; if (c >= 0 && c < NCH && g->v[k] > out[c]) out[c] = g->v[k]; }
    }
    for (int c = 0; c < NCH; c++) if (s->live[c] >= 0) out[c] = (unsigned char)s->live[c];
}
static void hue_turn(Plugin *s, unsigned char *frame) {   /* (mu held) */
    {   /* Hue: every colour light's red / green / blue turned round the colour wheel (white and brightness kept);
         * lights in groups of 4 (RGBW) or 3 (RGB) channels from channel 1, the first Hue Lights of them */
        const float h0 = pv(&P[kHue], s->norm[kHue]) / 360.0f + (option_of(s->norm[kCycle], 9) ? s->cphase : 0), hue = h0 - floorf(h0);   /* (+ the Hue Cycle) */
        const int stride = option_of(s->norm[kHueLayout], 2) ? 3 : 4, nl = (int)pv(&P[kHueLights], s->norm[kHueLights]);
        for (int l = 0; hue > 0.0005f && hue < 0.9995f && l < nl && l * stride + 2 < NCH; l++) {
            unsigned char *c = frame + l * stride;
            const float r = c[0] / 255.0f, g = c[1] / 255.0f, b = c[2] / 255.0f;
            const float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), d = mx - mn;
            if (d <= 0) continue;   /* (no colour: white or dark stays) */
            float h = mx == r ? (g - b) / d : mx == g ? 2 + (b - r) / d : 4 + (r - g) / d;
            h = h / 6 + hue; h -= floorf(h);
            const float sat = d / mx, h6 = h * 6, f = h6 - floorf(h6);
            const float p_ = mx * (1 - sat), q = mx * (1 - sat * f), t_ = mx * (1 - sat * (1 - f));
            float o[3];
            switch ((int)h6 % 6) {
            case 0: o[0] = mx; o[1] = t_; o[2] = p_; break;
            case 1: o[0] = q; o[1] = mx; o[2] = p_; break;
            case 2: o[0] = p_; o[1] = mx; o[2] = t_; break;
            case 3: o[0] = p_; o[1] = q; o[2] = mx; break;
            case 4: o[0] = t_; o[1] = p_; o[2] = mx; break;
            default: o[0] = mx; o[1] = p_; o[2] = q; break;
            }
            for (int k = 0; k < 3; k++) c[k] = (unsigned char)lrintf(clampf(o[k], 0, 1) * 255);
        }
    }
}
static void *out_thread(void *arg) {
    Plugin *s = (Plugin *)arg;
    double texts = 0;
    unsigned notes_logged = 0;
    dmx_log(&s->o, "thinkin DMX started");
    while (s->run) {
        unsigned char frame[NCH], sent[NCH];
        pthread_mutex_lock(&s->mu);
        render(s, frame);
        hue_turn(s, frame);
        memcpy(s->frame, frame, NCH);
        char want[128], ports[600];
        dmx_want(&s->o, want, ports, sizeof ports);
        const int box = option_of(s->norm[kBox], 3);
        pthread_mutex_unlock(&s->mu);
        char st[200];
        dmx_io(&s->o, "thinkin DMX", want, box, ports, frame, sent, st, sizeof st, s->nnotes, &notes_logged);
        const double t = now_s();
        if (t - texts > 0.2) {   /* the readouts, 5 times a second at most */
            texts = t;
            char a[96], b[96];
            int n = snprintf(a, sizeof a, "1-8:");
            for (int c = 0; c < 8; c++) n += snprintf(a + n, sizeof a - (size_t)n, " %d", sent[c]);
            n = snprintf(b, sizeof b, "9-16:");
            for (int c = 8; c < 16; c++) n += snprintf(b + n, sizeof b - (size_t)n, " %d", sent[c]);
            pthread_mutex_lock(&s->mu);
            if (strcmp(st, s->status)) { snprintf(s->status, sizeof s->status, "%s", st); text_changed(s, kStatus); }
            if (strcmp(a, s->sent[0])) { snprintf(s->sent[0], sizeof s->sent[0], "%s", a); text_changed(s, kSent1); }
            if (strcmp(b, s->sent[1])) { snprintf(s->sent[1], sizeof s->sent[1], "%s", b); text_changed(s, kSent2); }
            pthread_mutex_unlock(&s->mu);
        }
        usleep(25000);   /* about 40 frames a second, as thinkin */
    }
    bus_detach(&s->o);
    return NULL;
}

/* ---- the import: .thinkin projects on the drives -------------------------------------------------------------- */
static void find_proj(Plugin *s, const char *dir, int depth) {
    if (depth > 4 || s->nproj >= MAXPROJ) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && s->nproj < MAXPROJ) {
        if (e->d_name[0] == '.') continue;   /* (also macOS's "._" files) */
        char p[256];
        if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p) continue;
        const size_t l = strlen(e->d_name);
        struct stat st;
        if (stat(p, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) find_proj(s, p, depth + 1);
        else if (l > 8 && !strcasecmp(e->d_name + l - 8, ".thinkin")) memcpy(s->proj[s->nproj++], p, 256);
    }
    closedir(d);
}
static void scan_proj(Plugin *s) {   /* (mu held) */
    if (now_s() - s->proj_at < 3 && s->proj_at > 0) return;
    char cur[256] = "";
    if (s->cur_proj >= 0 && s->cur_proj < s->nproj) memcpy(cur, s->proj[s->cur_proj], 256);
    s->nproj = 0;
    const char *root = getenv("DMX_PROJECTS");   /* (tests) */
    if (root) find_proj(s, root, 0);
    else { find_proj(s, "/media", 0); find_proj(s, "/sdcard", 1); find_proj(s, "/data/other-things/dmx", 1); }
    /* the presets that come with the firmware (in the plugin's page folder; build.sh skin makes them) */
    const char *pre = getenv("DMX_PRESETS");
    find_proj(s, pre ? pre : "/usr/share/Akai/Content/Synths/Other Things - VST - thinkin DMX/Presets", 4);
    for (int a = 0; a < s->nproj; a++) for (int b = a + 1; b < s->nproj; b++)
        if (strcasecmp(strrchr(s->proj[b], '/'), strrchr(s->proj[a], '/')) < 0) { char t[256]; memcpy(t, s->proj[a], 256); memcpy(s->proj[a], s->proj[b], 256); memcpy(s->proj[b], t, 256); }
    s->cur_proj = -1;
    for (int i = 0; i < s->nproj; i++) if (cur[0] && !strcmp(cur, s->proj[i])) s->cur_proj = i;
    s->proj_at = now_s();
}
static void collect_tracks(Plugin *s, int node, int depth) {   /* every object with a "dmxGroups" array */
    if (node < 0 || depth > 8 || s->ntrk >= MAXTRK) return;
    const JNode *n = &s->doc.n[node];
    if (n->type == JT_OBJ) {
        const int g = jp_get(&s->doc, node, "dmxGroups");
        if (g >= 0 && s->doc.n[g].type == JT_ARR) {
            DTrack *t = &s->trk[s->ntrk++];
            jp_str(&s->doc, jp_get(&s->doc, node, "name"), t->name, sizeof t->name);
            if (!t->name[0]) snprintf(t->name, sizeof t->name, "DMX %d", s->ntrk);
            t->node = node; t->nlooks = jp_len(&s->doc, g);
            return;
        }
    }
    if (n->type == JT_OBJ || n->type == JT_ARR)
        for (int k = n->first; k >= 0; k = s->doc.n[k].next) collect_tracks(s, k, depth + 1);
}
static const char *base_name(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }
static void open_proj(Plugin *s, int i) {   /* (mu held) */
    if (i < 0 || i >= s->nproj) return;
    jp_free(&s->doc); free(s->text); s->text = NULL; s->ntrk = 0; s->cur_trk = -1;
    s->cur_proj = i;
    FILE *f = fopen(s->proj[i], "rb");
    long len = 0;
    if (f && fseek(f, 0, SEEK_END) == 0 && (len = ftell(f)) > 0 && len < 64L << 20 && fseek(f, 0, SEEK_SET) == 0) {
        s->text = malloc((size_t)len + 1);
        if (s->text && fread(s->text, 1, (size_t)len, f) == (size_t)len) s->text[len] = 0;
        else { free(s->text); s->text = NULL; }
    }
    if (f) fclose(f);
    if (!s->text || jp_parse(&s->doc, s->text, (int)len) < 0) snprintf(s->istat, sizeof s->istat, "Could not read %s", base_name(s->proj[i]));
    else {
        collect_tracks(s, 0, 0);
        if (!s->ntrk) snprintf(s->istat, sizeof s->istat, "%s has no DMX looks", base_name(s->proj[i]));
        else { s->cur_trk = 0; snprintf(s->istat, sizeof s->istat, "%s: %d DMX track%s. Pick one, then Import", base_name(s->proj[i]), s->ntrk, s->ntrk > 1 ? "s" : ""); }
    }
    set_stepper(s, kProj, i, s->nproj);
    set_stepper(s, kTrack, s->cur_trk < 0 ? 0 : s->cur_trk, s->ntrk);
    text_changed(s, kIStat);
}
static void do_import(Plugin *s) {   /* (mu held) thinkin's readTrackFields for dmxGroups */
    if (s->cur_trk < 0 || s->cur_trk >= s->ntrk) { snprintf(s->istat, sizeof s->istat, "Pick a thinkin project first"); text_changed(s, kIStat); return; }
    const DTrack *t = &s->trk[s->cur_trk];
    const int arr = jp_get(&s->doc, t->node, "dmxGroups");
    int got = 0;
    memset(s->looks, 0, sizeof s->looks);
    for (int q = 0; q < NKEYS; q++) s->link[q] = -1;
    for (int k = 0; k < jp_len(&s->doc, arr); k++) {
        const int gv = jp_at(&s->doc, arr, k);
        long note = jp_num(&s->doc, jp_get(&s->doc, gv, "note"));
        note = note < 0 ? 0 : note > 127 ? 127 : note;
        Look *g = &s->looks[note];
        /* (ours, from Save to Drive; thinkin ignores them) a key on another key's look; Length / Fade */
        const int lk = jp_get(&s->doc, gv, "mpcLinkedTo");
        if (lk >= 0) { const long to = jp_num(&s->doc, lk); if (to >= 0 && to < NKEYS && to != note) { s->link[note] = (int)to; got++; continue; } }
        { char f[32]; jp_str(&s->doc, jp_get(&s->doc, gv, "mpcLen"), f, sizeof f); g->len = clampf(strtof(f, NULL), 0, 60);
          jp_str(&s->doc, jp_get(&s->doc, gv, "mpcFade"), f, sizeof f); g->fade = clampf(strtof(f, NULL), 0, 60); }
        jp_str(&s->doc, jp_get(&s->doc, gv, "name"), g->name, sizeof g->name);
        g->n = 0;
        const int vals = jp_get(&s->doc, gv, "values");
        for (int j = 0; j < jp_len(&s->doc, vals) && g->n < NCH; j++) {
            const int pr = jp_at(&s->doc, vals, j);
            long ch = jp_num(&s->doc, jp_at(&s->doc, pr, 0)), v = jp_num(&s->doc, jp_at(&s->doc, pr, 1));
            ch = ch < 1 ? 1 : ch > NCH ? NCH : ch; v = v < 0 ? 0 : v > 255 ? 255 : v;
            int at = g->n;
            for (int q = 0; q < g->n; q++) if (g->ch[q] == ch) at = q;
            g->ch[at] = (unsigned short)ch; g->v[at] = (unsigned char)v;
            if (at == g->n) g->n++;
        }
        got++;
    }
    snprintf(s->istat, sizeof s->istat, "Loaded %d key%s from %s / %s", got, got == 1 ? "" : "s", base_name(s->proj[s->cur_proj]), t->name);
    text_changed(s, kIStat);
    set_key(s, s->key);
}

/* Save to Drive: the looks as a thinkin project (a DMX track with dmxGroups, so thinkin on the PC opens it too) in
 * "<first USB drive>/thinkin DMX/MPC Looks NNN.thinkin"; a key on another key's look is written with that look's
 * values plus "mpcLinkedTo" (ours), Length / Fade as "mpcLen" / "mpcFade" (ours). Loaded back with Load. */
static void json_str(FILE *f, const char *t) {
    fputc('"', f);
    for (; *t; t++) { if (*t == '"' || *t == '\\') fputc('\\', f); if ((unsigned char)*t >= 32) fputc(*t, f); }
    fputc('"', f);
}
static void do_save(Plugin *s) {   /* (mu held) */
    char dir[300] = "";
    const char *env = getenv("DMX_SAVE_DIR");   /* (tests) */
    if (env) snprintf(dir, sizeof dir, "%s", env);
    else {
        DIR *d = opendir("/media");
        struct dirent *e;
        while (d && (e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            char p[300];
            snprintf(p, sizeof p, "/media/%.200s", e->d_name);
            if (access(p, W_OK) == 0) { snprintf(dir, sizeof dir, "%s", p); break; }
        }
        if (d) closedir(d);
        if (!dir[0]) { snprintf(s->istat, sizeof s->istat, "No USB drive found: plug one in to save"); text_changed(s, kIStat); return; }
    }
    char folder[340], path[400], name[64];
    snprintf(folder, sizeof folder, "%s/thinkin DMX", dir);
    mkdir(folder, 0755);
    int num = 1;
    for (; num < 1000; num++) {
        snprintf(name, sizeof name, "MPC Looks %03d", num);
        snprintf(path, sizeof path, "%s/%s.thinkin", folder, name);
        if (access(path, F_OK) != 0) break;
    }
    char tmp[420];
    snprintf(tmp, sizeof tmp, "%s.part", path);
    FILE *f = fopen(tmp, "w");
    if (!f) { snprintf(s->istat, sizeof s->istat, "Could not save to %s", dir); text_changed(s, kIStat); return; }
    fprintf(f, "{\"format\": \"thinkin-project\", \"version\": 1, \"name\": ");
    json_str(f, name);
    fprintf(f, ", \"tracks\": [{\"id\": \"mpc-dmx\", \"type\": \"dmx\", \"name\": \"MPC Looks\", \"dmxUniverse\": 1, \"dmxGroups\": [");
    int first = 1, keys = 0;
    for (int k = 0; k < NKEYS; k++) {
        const int t = resolve(s, k);
        const Look *g = &s->looks[t];
        if (t == k && !g->n && !g->name[0] && g->len <= 0 && g->fade <= 0) continue;
        fprintf(f, "%s\n  {\"note\": %d, \"name\": ", first ? "" : ",", k);
        json_str(f, g->name);
        fprintf(f, ", \"values\": [");
        for (int j = 0; j < g->n; j++) fprintf(f, "%s[%d, %d]", j ? ", " : "", g->ch[j], g->v[j]);
        fprintf(f, "]");
        if (t != k) fprintf(f, ", \"mpcLinkedTo\": %d", t);
        else fprintf(f, ", \"mpcLen\": %.3f, \"mpcFade\": %.3f", g->len, g->fade);
        fprintf(f, "}");
        first = 0; keys++;
    }
    fprintf(f, "\n]}], \"auxes\": []}\n");
    const int ok = fflush(f) == 0 && fsync(fileno(f)) == 0;
    fclose(f);
    if (!ok || rename(tmp, path) != 0) { unlink(tmp); snprintf(s->istat, sizeof s->istat, "Could not save to %s", dir); text_changed(s, kIStat); return; }
    sync();
    snprintf(s->istat, sizeof s->istat, "Saved %d key%s as %s.thinkin", keys, keys == 1 ? "" : "s", name);
    text_changed(s, kIStat);
    s->proj_at = 0;   /* (the list picks it up) */
    scan_proj(s);
    for (int i = 0; i < s->nproj; i++) if (!strcmp(s->proj[i], path)) { s->cur_proj = i; set_stepper(s, kProj, i, s->nproj); }
}

/* ---- looks from the faders (thinkin's Store Faders / Add Faders) --------------------------------------------- */
static void store_faders(Plugin *s, int add) {   /* (mu held) into the look the key plays (its Same As one, if linked) */
    Look *g = &s->looks[resolve(s, s->key)];
    if (!add) g->n = 0;
    for (int c = 0; c < NCH; c++) {
        if (s->live[c] < 0) continue;
        int at = g->n;
        for (int q = 0; q < g->n; q++) if (g->ch[q] == c + 1) at = q;
        g->ch[at] = (unsigned short)(c + 1); g->v[at] = (unsigned char)s->live[c];
        if (at == g->n) g->n++;
    }
    for (int a = 0; a < g->n; a++) for (int b = a + 1; b < g->n; b++)   /* (in channel order) */
        if (g->ch[b] < g->ch[a]) { unsigned short c = g->ch[a]; unsigned char v = g->v[a]; g->ch[a] = g->ch[b]; g->v[a] = g->v[b]; g->ch[b] = c; g->v[b] = v; }
    /* then the faders let go (they'd hold the look on over everything): the look lights only while its note plays */
    for (int c = 0; c < NCH; c++) s->live[c] = -1;
    faders_show(s);
    look_text(s);
}

/* ---- the host side ------------------------------------------------------------------------------------------- */
/* ---- the hue lane (mu held) ------------------------------------------------------------------------------------- */
static int lane_find(const Plugin *s, double b) {   /* the last point at or before b (-1: none) */
    int lo = 0, hi = s->nlane;
    while (lo < hi) { const int m = (lo + hi) / 2; if (s->lane_b[m] <= b) lo = m + 1; else hi = m; }
    return lo - 1;
}
static float lane_at(const Plugin *s, double b) {   /* the recorded hue at beat b (each point holds until the next) */
    const int k = lane_find(s, b);
    return s->lane_v[k < 0 ? 0 : k];
}
static void lane_erase(Plugin *s, double b0, double b1) {   /* the points in [b0, b1) go */
    int a = lane_find(s, b0 - 1e-9) + 1, z = a;
    while (z < s->nlane && s->lane_b[z] < b1) z++;
    if (z > a) { memmove(s->lane_b + a, s->lane_b + z, (size_t)(s->nlane - z) * sizeof(double)); memmove(s->lane_v + a, s->lane_v + z, (size_t)(s->nlane - z) * sizeof(float)); s->nlane -= z - a; }
}
static void lane_put(Plugin *s, double b, float v) {
    if (s->nlane >= LANE_MAX) return;
    const int at = lane_find(s, b) + 1;
    memmove(s->lane_b + at + 1, s->lane_b + at, (size_t)(s->nlane - at) * sizeof(double));
    memmove(s->lane_v + at + 1, s->lane_v + at, (size_t)(s->nlane - at) * sizeof(float));
    s->lane_b[at] = b; s->lane_v[at] = v; s->nlane++;
}
static void lane_run(Plugin *s, AEffect *e, int n) {   /* (audio thread) record or play the hue with the host's beats */
    const int rec = s->norm[kLaneRec] > 0.5f, play = s->norm[kLanePlay] > 0.5f;
    if (!s->master || (!rec && (!play || !s->nlane))) { s->lane_prev = -1; return; }
    const VstTimeInfo *ti = (const VstTimeInfo *)s->master(e, audioMasterGetTime, 0, kVstPpqPosValid | kVstTempoValid, NULL, 0);
    if (!ti || !(ti->flags & kVstTransportPlaying) || !(ti->flags & kVstPpqPosValid)) { s->lane_prev = -1; return; }
    const double tempo = ti->flags & kVstTempoValid && ti->tempo > 1 ? ti->tempo : 120, sr = ti->sampleRate > 1000 ? ti->sampleRate : s->fs;
    const double b0 = ti->ppqPos, b1 = b0 + n * tempo / 60.0 / sr;
    if (pthread_mutex_trylock(&s->mu)) return;   /* (busy: next block) */
    if (rec) {   /* what was there goes; the hue now is kept where it changed (or where a pass starts) */
        const float v = s->norm[kHue];
        lane_erase(s, b0, b1);
        const int k = lane_find(s, b0);
        if (s->lane_prev < 0 || k < 0 || fabsf(v - lane_at(s, b0)) > 0.002f || b0 - s->lane_b[k] > 2) lane_put(s, b0, v);
        s->lane_prev = b1;
        if (++s->lane_rep % 32 == 0) text_changed(s, kLaneInfo);
    } else {
        const float v = lane_at(s, b0);
        if (fabsf(v - s->norm[kHue]) > 1e-4f) { s->norm[kHue] = v; if (++s->lane_rep % 8 == 0) s->automate[kHue] = 1; }
    }
    pthread_mutex_unlock(&s->mu);
}

static void process(AEffect *e, float **in, float **out, int32_t n) {
    Plugin *s = (Plugin *)e->object;
    (void)in;
    if (s->master) {
        for (int i = 0; i < kNumParams; i++)
            if (s->repaint[i] == 2) {   /* (a tiny change first, so MPC repaints the text) */
                s->repaint[i] = 1;
                s->master(e, audioMasterAutomate, i, 0, NULL, s->norm[i] > 0.5f ? 0.999f : 0.001f);
            } else if (s->repaint[i] == 1 || s->automate[i]) {
                s->repaint[i] = s->automate[i] = 0;
                s->master(e, audioMasterAutomate, i, 0, NULL, s->norm[i]);
                s->update_display = 1;
            }
        if (s->update_display) { s->update_display = 0; s->master(e, audioMasterUpdateDisplay, 0, 0, NULL, 0); }
    }
    cycle_run(s->master, e, n, s->fs, option_of(s->norm[kCycle], 9), &s->cphase);
    lane_run(s, e, n);
    for (int c = 0; c < 2; c++) if (out && out[c]) memset(out[c], 0, (size_t)n * sizeof(float));   /* (no sound) */
}

static void step_list(Plugin *s, int which, int dir) {   /* (mu held) the < > arrows */
    if (which == kKey || which == kLook) set_key(s, (s->key + dir + NKEYS) % NKEYS);
    else if (which == kOct) { s->oct = (s->oct + dir + NOCT) % NOCT; piano_show(s); }
    else if (which == kLink) {   /* Off, then every key but this one */
        int t = s->link[s->key] + 1;
        do t = (t + dir + NKEYS + 1) % (NKEYS + 1); while (t - 1 == s->key);
        set_link(s, t - 1);
    }
    else if (which == kPage) { s->page = (s->page + dir + NPAGES) % NPAGES; faders_show(s); }
    else if (which == kPort) {
        scan_ports(&s->o);
        s->o.port = (s->o.port + dir + s->o.nports) % s->o.nports;
        memcpy(s->o.port_name, s->o.ports[s->o.port], 128);
        set_stepper(s, kPort, s->o.port, s->o.nports);
    } else if (which == kProj) {
        scan_proj(s);
        if (s->nproj) open_proj(s, s->cur_proj < 0 ? (dir > 0 ? 0 : s->nproj - 1) : (s->cur_proj + dir + s->nproj) % s->nproj);
    } else if (which == kTrack && s->ntrk) {
        s->cur_trk = (s->cur_trk + dir + s->ntrk) % s->ntrk;
        set_stepper(s, kTrack, s->cur_trk, s->ntrk);
        snprintf(s->istat, sizeof s->istat, "%s / %s: %d looks. Import to use them", base_name(s->proj[s->cur_proj]), s->trk[s->cur_trk].name, s->trk[s->cur_trk].nlooks);
        text_changed(s, kIStat);
    }
}
static int count_of(Plugin *s, int which) {
    return which == kKey || which == kLook ? NKEYS : which == kOct ? NOCT : which == kLink ? NKEYS + 1 : which == kPage ? NPAGES : which == kPort ? s->o.nports : which == kProj ? s->nproj : s->ntrk;
}
static int current_of(Plugin *s, int which) {
    return which == kKey || which == kLook ? s->key : which == kOct ? s->oct : which == kLink ? s->link[s->key] + 1 : which == kPage ? s->page : which == kPort ? s->o.port : which == kProj ? s->cur_proj : s->cur_trk;
}
static void setParameter(AEffect *e, int32_t i, float v) {
    Plugin *s = (Plugin *)e->object;
    if (i < 0 || i >= kNumParams || is_text(i)) return;
    v = clampf(v, 0, 1);
    pthread_mutex_lock(&s->mu);
    static const int STEPPERS[] = {kKey, kPage, kPort, kProj, kTrack, kLink, kLook, kOct};
    for (int k = 0; k < 8; k++) {
        const int st = STEPPERS[k];
        if (i == st + 1 || i == st + 2) {   /* the arrows (momentary) */
            if (v > 0.5f) step_list(s, st, i == st + 1 ? -1 : 1);
            s->norm[i] = 0;
            goto out;
        }
        if (i == st) {   /* exact: a project restoring (nothing to do: the chunk has it); a Q-Link nudge steps one */
            const int n = count_of(s, st);
            const float pos = v * (float)(n > 1 ? n - 1 : 1), cur = (float)current_of(s, st);
            if (fabsf(pos - roundf(pos)) > 0.001f && fabsf(pos - cur) < 1.5f) step_list(s, st, pos > cur ? 1 : -1);
            else s->automate[i] = 1;   /* (stays where it is) */
            goto out;
        }
    }
    if (i >= kPiano0 && i < kPiano0 + NPIANO) { piano_key(s, i - kPiano0, v > 0.5f); goto out; }
    if (i >= kFad0 && i < kFad0 + NFAD) {   /* a live fader: the bottom is "released" */
        const int step = (int)lrintf(v * 256), c = s->page * NFAD + (i - kFad0);
        s->live[c] = step <= 0 ? -1 : step - 1;
        s->norm[i] = v;
        text_changed(s, kFv0 + (i - kFad0));
        goto out;
    }
    switch (i) {
    case kStore: case kAdd: if (v > 0.5f) store_faders(s, i == kAdd); s->norm[i] = 0; break;
    case kClear:   /* a linked key: back to its own look; else its look emptied */
        if (v > 0.5f) { if (s->link[s->key] >= 0) set_link(s, -1); else { Look *g = &s->looks[s->key]; g->n = 0; g->name[0] = 0; g->len = g->fade = 0; key_controls(s); look_text(s); } }
        s->norm[i] = 0; break;
    case kHueRec: {   /* the Hue CC Knob: sets the Hue and sends CC 1 (for MPC to record) */
        const int cc = (int)lrintf(v * 127);
        s->norm[i] = (float)cc / 127.0f;
        s->norm[kHue] = s->norm[i]; s->automate[kHue] = 1;
        if (cc != s->cc_sent && mpc_p2m_send) { const unsigned char m[3] = {0xB0, 1, (unsigned char)cc}; mpc_p2m_send(m, 3); }
        s->cc_sent = cc;
        s->update_display = 1;
        break;
    }
    case kLaneClear: if (v > 0.5f) { s->nlane = 0; text_changed(s, kLaneInfo); } s->norm[i] = 0; break;
    case kLaneRec: s->norm[i] = v > 0.5f ? 1.0f : 0.0f; s->lane_prev = -1; text_changed(s, kLaneInfo); break;
    case kAddPlay: s->norm[i] = v > 0.5f ? 1.0f : 0.0f; s->update_display = 1; break;
    case kLen: s->norm[i] = v; s->looks[resolve(s, s->key)].len = len_secs(v); s->update_display = 1; break;
    case kFade: s->norm[i] = v; s->looks[resolve(s, s->key)].fade = fade_secs(v); s->update_display = 1; break;
    case kRelease: if (v > 0.5f) { for (int c = 0; c < NCH; c++) s->live[c] = -1; faders_show(s); } s->norm[i] = 0; break;
    case kImport: if (v > 0.5f) do_import(s); s->norm[i] = 0; break;
    case kSave: if (v > 0.5f) do_save(s); s->norm[i] = 0; break;
    default:
        s->norm[i] = snap(&P[i], v, s->norm[i]);
        s->update_display = 1;
    }
out:
    pthread_mutex_unlock(&s->mu);
}
static float getParameter(AEffect *e, int32_t i) { Plugin *s = (Plugin *)e->object; return i >= 0 && i < kNumParams ? s->norm[i] : 0; }

static void look_summary(const Look *g, int key, int target, char *t1, char *t2, int max) {
    char nn[48];
    note_name(key, nn, sizeof nn);
    if (target != key) { char tn[24]; note_name(target, tn, sizeof tn); size_t l = strlen(nn); snprintf(nn + l, sizeof nn - l, " = %s", tn); }
    if (!g->n) { snprintf(t1, (size_t)max, "%s: empty%s%s", nn, g->name[0] ? " - " : "", g->name); snprintf(t2, (size_t)max, "Set faders, then Store Faders"); return; }
    snprintf(t1, (size_t)max, "%s: %s%s%d channel%s", nn, g->name, g->name[0] ? " - " : "", g->n, g->n == 1 ? "" : "s");
    int n = 0;
    t2[0] = 0;
    for (int k = 0; k < g->n && n < max - 12; k++) n += snprintf(t2 + n, (size_t)(max - n), "%s%d=%d", k ? " " : "", g->ch[k], g->v[k]);
    if (n >= max - 12 && g->n > 0) snprintf(t2 + n, (size_t)(max - n), " ...");
}
static void display(Plugin *s, int i, char *t, int max) {
    pthread_mutex_lock(&s->mu);
    char a[96], b[96];
    switch (i) {
    case kStatus: snprintf(t, (size_t)max, "%s", s->status); break;
    case kKey: { char nn[24]; const Look *g = &s->looks[resolve(s, s->key)]; note_name(s->key, nn, sizeof nn); snprintf(t, (size_t)max, "%s%s%s", nn, g->name[0] ? "  " : "", g->name); break; }
    case kLook: { char nn[24]; const Look *g = &s->looks[resolve(s, s->key)]; note_name(resolve(s, s->key), nn, sizeof nn);
                  snprintf(t, (size_t)max, "%s%s%s", nn, g->name[0] ? "  " : "", g->name); break; }
    case kOct: { char a1[24], b1[24]; note_name(s->oct * 12, a1, sizeof a1); note_name(s->oct * 12 + NPIANO - 1 > 127 ? 127 : s->oct * 12 + NPIANO - 1, b1, sizeof b1);
                 snprintf(t, (size_t)max, "%s to %s", a1, b1); break; }
    case kAddPlay: snprintf(t, (size_t)max, "%s", s->norm[i] > 0.5f ? "On: play notes to add" : "Off"); break;
    case kHue: { const float h = pv(&P[kHue], s->norm[kHue]); if (h < 0.5f || h > 359.5f) snprintf(t, (size_t)max, "Off"); else snprintf(t, (size_t)max, "%.0f deg", h); break; }
    case kRecHelp: snprintf(t, (size_t)max, "RECORD HUE on, play the sequence, turn HUE. PLAY HUE plays your moves back"); break;
    case kLaneInfo:
        if (!s->nlane) snprintf(t, (size_t)max, "%s", s->norm[kLaneRec] > 0.5f ? "Recording: press Play and turn the Hue" : "No hue moves recorded");
        else snprintf(t, (size_t)max, "%sHue lane: %d points, bar %d to bar %d", s->norm[kLaneRec] > 0.5f ? "Recording. " : "", s->nlane, (int)(s->lane_b[0] / 4) + 1, (int)(s->lane_b[s->nlane - 1] / 4) + 1);
        break;
    case kHueRec: snprintf(t, (size_t)max, "%.0f deg%s", s->norm[i] * 360, mpc_p2m_send ? " (CC 1 out)" : " (no MIDI port)"); break;
    case kHueLights: snprintf(t, (size_t)max, "%d lights (ch 1-%d)", (int)pv(&P[i], s->norm[i]), (int)pv(&P[i], s->norm[i]) * (option_of(s->norm[kHueLayout], 2) ? 3 : 4)); break;
    case kPInfo: {   /* every key on the selected look */
        const int target = resolve(s, s->key);
        int n = snprintf(t, (size_t)max, "Plays this look:"), cnt = 0;
        for (int q = 0; q < NKEYS && n < max - 10; q++) if (resolve(s, q) == target) {
            char nn[24]; note_name(q, nn, sizeof nn); char *sp = strchr(nn, ' '); if (sp) *sp = 0;
            n += snprintf(t + n, (size_t)(max - n), " %s", nn); cnt++;
        }
        if (n >= max - 10) snprintf(t + max - 5, 5, " ...");
        (void)cnt; break; }
    case kLink: if (s->link[s->key] < 0) snprintf(t, (size_t)max, "Its own look"); else { char nn[24]; note_name(s->link[s->key], nn, sizeof nn); snprintf(t, (size_t)max, "Same as %s", nn); } break;
    case kLen: { const float v = len_secs(s->norm[i]); if (v <= 0) snprintf(t, (size_t)max, "Note"); else snprintf(t, (size_t)max, v < 10 ? "%.2f s" : "%.1f s", v); break; }
    case kFade: { const float v = fade_secs(s->norm[i]); if (v < 0.005f) snprintf(t, (size_t)max, "Off"); else snprintf(t, (size_t)max, "%.2f s", v); break; }
    case kInfo1: look_summary(&s->looks[resolve(s, s->key)], s->key, resolve(s, s->key), t, b, max); break;
    case kInfo2: look_summary(&s->looks[resolve(s, s->key)], s->key, resolve(s, s->key), a, t, max); break;
    case kPage: snprintf(t, (size_t)max, "Ch %d-%d", s->page * NFAD + 1, s->page * NFAD + NFAD); break;
    case kPort: snprintf(t, (size_t)max, "%s", s->o.port_name); break;
    case kSent1: snprintf(t, (size_t)max, "%s", s->sent[0]); break;
    case kSent2: snprintf(t, (size_t)max, "%s", s->sent[1]); break;
    case kProj: snprintf(t, (size_t)max, "%s", s->cur_proj >= 0 && s->cur_proj < s->nproj ? base_name(s->proj[s->cur_proj]) : "Pick a .thinkin project"); break;
    case kTrack: snprintf(t, (size_t)max, "%s", s->cur_trk >= 0 && s->cur_trk < s->ntrk ? s->trk[s->cur_trk].name : "-"); break;
    case kIStat: snprintf(t, (size_t)max, "%s", s->istat); break;
    case kLearn: snprintf(t, (size_t)max, "%s", s->norm[i] > 0.5f ? "Play a note" : "Off"); break;
    default:
        if (i >= kFad0 && i < kFad0 + NFAD) { const int v = s->live[s->page * NFAD + i - kFad0]; if (v < 0) snprintf(t, (size_t)max, "--"); else snprintf(t, (size_t)max, "%d", v); }
        else if (i >= kFc0 && i < kFc0 + NFAD) snprintf(t, (size_t)max, "%d", s->page * NFAD + i - kFc0 + 1);
        else if (i >= kFv0 && i < kFv0 + NFAD) { const int v = s->live[s->page * NFAD + i - kFv0]; if (v < 0) snprintf(t, (size_t)max, "--"); else snprintf(t, (size_t)max, "%d", v); }
        else if (i >= kPiano0 && i < kPiano0 + NPIANO) {
            const int n = s->oct * 12 + i - kPiano0;
            if (n > 127) snprintf(t, (size_t)max, " ");
            else { static const char *const N[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
                   if (piano_semi_is_black(n)) snprintf(t, (size_t)max, "%s", N[n % 12]); else snprintf(t, (size_t)max, "%s%d", N[n % 12], n / 12 - 1); }
        }
        else if (i == kLinkPrev || i == kLookPrev || i == kOctPrev) snprintf(t, (size_t)max, "<");
        else if (i == kLookNext || i == kOctNext) snprintf(t, (size_t)max, ">");
        else if (i == kLinkNext) snprintf(t, (size_t)max, ">");
        else if (i == kKeyPrev || i == kPagePrev || i == kPortPrev || i == kProjPrev || i == kTrackPrev) snprintf(t, (size_t)max, "<");
        else if (i == kKeyNext || i == kPageNext || i == kPortNext || i == kProjNext || i == kTrackNext) snprintf(t, (size_t)max, ">");
        else pdisplay(&P[i], s->norm[i], t);
    }
    pthread_mutex_unlock(&s->mu);
}

/* the chunk: "TDMX1", settings, then the looks ("g <note> <n> <ch>:<v>... |<name>") */
static char *chunk_buf;
static int get_chunk(Plugin *s, void **out) {
    pthread_mutex_lock(&s->mu);
    size_t cap = 4096 + (size_t)NKEYS * 64 + (size_t)s->nlane * 32;
    for (int k = 0; k < NKEYS; k++) cap += (size_t)s->looks[k].n * 9;
    free(chunk_buf);
    chunk_buf = malloc(cap);
    if (!chunk_buf) { pthread_mutex_unlock(&s->mu); return 0; }
    size_t n = (size_t)snprintf(chunk_buf, cap, "TDMX1\nport %s\nbox2 %d\nkey %d\npage %d\noct %d\nhue %.4f %.4f %.4f %.4f\n", s->o.port_name, option_of(s->norm[kBox], 3), s->key, s->page, s->oct,
                                s->norm[kHue], s->norm[kHueLights], s->norm[kHueLayout], s->norm[kCycle]);
    for (int k = 0; k < NKEYS; k++) {
        const Look *g = &s->looks[k];
        if (!g->n && !g->name[0] && g->len <= 0 && g->fade <= 0) continue;
        n += (size_t)snprintf(chunk_buf + n, cap - n, "g %d %d", k, g->n);
        for (int j = 0; j < g->n; j++) n += (size_t)snprintf(chunk_buf + n, cap - n, " %d:%d", g->ch[j], g->v[j]);
        char nm[48];
        snprintf(nm, sizeof nm, "%s", g->name);
        for (char *c = nm; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
        n += (size_t)snprintf(chunk_buf + n, cap - n, " L%.3f F%.3f |%s\n", g->len, g->fade, nm);
    }
    for (int k = 0; k < NKEYS; k++) if (s->link[k] >= 0) n += (size_t)snprintf(chunk_buf + n, cap - n, "l %d %d\n", k, s->link[k]);
    n += (size_t)snprintf(chunk_buf + n, cap - n, "lane %d %d\n", s->norm[kLaneRec] > 0.5f, s->norm[kLanePlay] > 0.5f);
    for (int k = 0; k < s->nlane; k++) n += (size_t)snprintf(chunk_buf + n, cap - n, "hl %.5f %.5f\n", s->lane_b[k], s->lane_v[k]);
    pthread_mutex_unlock(&s->mu);
    *out = chunk_buf;
    return (int)n;
}
static void set_chunk(Plugin *s, const char *p, int len) {
    if (!p || len < 6 || memcmp(p, "TDMX1\n", 6)) return;
    char *t = malloc((size_t)len + 1);
    if (!t) return;
    memcpy(t, p, (size_t)len); t[len] = 0;
    pthread_mutex_lock(&s->mu);
    s->nlane = 0;
    memset(s->looks, 0, sizeof s->looks);
    for (int k = 0; k < NKEYS; k++) s->link[k] = -1;
    for (char *line = strtok(t + 6, "\n"); line; line = strtok(NULL, "\n")) {
        int a, b;
        if (!strncmp(line, "port ", 5)) { snprintf(s->o.port_name, sizeof s->o.port_name, "%s", line + 5); }
        else if (sscanf(line, "box2 %d", &a) == 1 && a >= 0 && a <= 2) s->norm[kBox] = (float)a / 2;
        else if (sscanf(line, "box %d", &a) == 1) s->norm[kBox] = a ? 1.0f : 0.5f;   /* (the first version: 0 USB Pro, 1 Open DMX) */
        else if (sscanf(line, "key %d", &a) == 1 && a >= 0 && a < NKEYS) s->key = a;
        else if (sscanf(line, "page %d", &a) == 1 && a >= 0 && a < NPAGES) s->page = a;
        else if (sscanf(line, "oct %d", &a) == 1 && a >= 0 && a < NOCT) s->oct = a;
        else if (!strncmp(line, "hue ", 4)) {
            float h, l, y, c = 0;
            if (sscanf(line + 4, "%f %f %f %f", &h, &l, &y, &c) >= 3) { s->norm[kCycle] = clampf(c, 0, 1); s->automate[kCycle] = 1; s->norm[kHue] = clampf(h, 0, 1); s->norm[kHueLights] = clampf(l, 0, 1); s->norm[kHueLayout] = clampf(y, 0, 1);
                                                                   s->automate[kHue] = s->automate[kHueLights] = s->automate[kHueLayout] = 1; }
        }
        else if (sscanf(line, "lane %d %d", &a, &b) == 2) { s->norm[kLaneRec] = 0; s->norm[kLanePlay] = b ? 1.0f : 0.0f; s->automate[kLaneRec] = s->automate[kLanePlay] = 1; (void)a; }   /* (never restored recording) */
        else if (!strncmp(line, "hl ", 3)) { double hb; float hv; if (sscanf(line + 3, "%lf %f", &hb, &hv) == 2 && s->nlane < LANE_MAX && (!s->nlane || hb > s->lane_b[s->nlane - 1])) { s->lane_b[s->nlane] = hb; s->lane_v[s->nlane++] = clampf(hv, 0, 1); } }
        else if (sscanf(line, "l %d %d", &a, &b) == 2 && a >= 0 && a < NKEYS && b >= 0 && b < NKEYS && a != b) s->link[a] = b;
        else if (sscanf(line, "g %d %d", &a, &b) == 2 && a >= 0 && a < NKEYS) {
            Look *g = &s->looks[a];
            char *q = line + 2;
            strtol(q, &q, 10); strtol(q, &q, 10);
            while (g->n < NCH) {
                while (*q == ' ') q++;
                int ch, v, used = 0;
                if (sscanf(q, "%d:%d%n", &ch, &v, &used) != 2) break;
                if (ch >= 1 && ch <= NCH && v >= 0 && v <= 255) { g->ch[g->n] = (unsigned short)ch; g->v[g->n] = (unsigned char)v; g->n++; }
                q += used;
            }
            for (;;) {   /* Length / Fade (since Dec 2026) */
                while (*q == ' ') q++;
                float f; int used = 0;
                if (*q == 'L' && sscanf(q, "L%f%n", &f, &used) == 1) { g->len = f > 0 && f <= 60 ? f : 0; q += used; }
                else if (*q == 'F' && sscanf(q, "F%f%n", &f, &used) == 1) { g->fade = f > 0 && f <= 60 ? f : 0; q += used; }
                else break;
            }
            char *bar = strchr(q, '|');
            if (bar) snprintf(g->name, sizeof g->name, "%s", bar + 1);
        }
    }
    scan_ports(&s->o);
    set_stepper(s, kPort, s->o.port, s->o.nports);
    set_key(s, s->key);
    faders_show(s);
    s->automate[kBox] = 1;
    pthread_mutex_unlock(&s->mu);
    free(t);
}

static void midi(Plugin *s, const unsigned char *m) {
    const int st = m[0] & 0xf0, d1 = m[1] & 0x7f, d2 = m[2] & 0x7f;
    if (st == 0x90 && d2 > 0) {
        s->nnotes++;
        s->hitv[d1] = (float)d2 / 127.0f; s->held[d1] = (float)d2 / 127.0f;
        s->ton[d1] = now_s(); s->toff[d1] = 0; s->alive[d1] = 1; s->hit[d1] = 1;
        if (s->norm[kAddPlay] > 0.5f) {   /* Add by Playing: the note played joins the selected look */
            pthread_mutex_lock(&s->mu);
            const int target = resolve(s, s->key);
            if (d1 != target && resolve(s, d1) != target) piano_key_note(s, d1);
            pthread_mutex_unlock(&s->mu);
        } else if (s->norm[kLearn] > 0.5f) {   /* Learn Key: the note played picks the key to edit */
            pthread_mutex_lock(&s->mu);
            s->norm[kLearn] = 0; s->automate[kLearn] = 1;
            set_key(s, d1);
            pthread_mutex_unlock(&s->mu);
        }
    } else if (st == 0x80 || st == 0x90) { s->held[d1] = 0; if (s->alive[d1] && s->toff[d1] == 0) s->toff[d1] = now_s(); }
    else if (st == 0xb0 && d1 == 1) {   /* the mod wheel (CC 1) = Hue: recordable as MIDI (the Hue CC Knob follows, sends nothing) */
        s->norm[kHue] = (float)d2 / 127.0f; s->automate[kHue] = 1;
        s->norm[kHueRec] = (float)d2 / 127.0f; s->automate[kHueRec] = 1; s->cc_sent = d2;
    }   /* the mod wheel (CC 1) = Hue: recordable as MIDI */
    else if (st == 0xb0 && (d1 == 120 || d1 == 123)) for (int k = 0; k < NKEYS; k++) { s->held[k] = 0; s->alive[k] = 0; s->hit[k] = 0; }   /* all notes off */
}

static intptr_t dispatcher(AEffect *e, int32_t op, int32_t idx, intptr_t val, void *p, float opt) {
    Plugin *s = (Plugin *)e->object;
    switch (op) {
    case effOpen: return 1;
    case effClose:
        if (s->started) { s->run = 0; pthread_join(s->th, NULL); }
        jp_free(&s->doc); free(s->text);
        pthread_mutex_destroy(&s->mu);
        free(s);
        return 1;
    case effGetParamName: if (idx >= 0 && idx < kNumParams) copy_str(p, P[idx].name, 32); return 1;
    case effGetParamLabel: copy_str(p, "", 8); return 1;
    case effGetParamDisplay: if (idx >= 0 && idx < kNumParams) { char t[80] = {0}; display(s, idx, t, 73); copy_str(p, t, 73); } return 1;
    case effCanBeAutomated: return idx >= 0 && idx < kNumParams && !is_text(idx);
    case effGetPlugCategory: return 2;   /* kPlugCategSynth */
    case effGetEffectName: case effGetProductString: copy_str(p, "thinkin DMX", 32); return 1;
    case effGetVendorString: copy_str(p, VC_VENDOR, 32); return 1;
    case effGetVendorVersion: return 1000;
    case effGetVstVersion: return 2400;
    case effSetSampleRate: if (opt > 1000) s->fs = opt; return 1;
    case effSetBlockSize: return 1;
    case effMainsChanged: if (!val) for (int k = 0; k < NKEYS; k++) s->held[k] = 0; return 1;
    case effGetChunk: return p ? get_chunk(s, (void **)p) : 0;
    case effSetChunk: set_chunk(s, (const char *)p, (int)val); return 1;
    case effProcessEvents: {
        const VstEvents *ev = (const VstEvents *)p;
        for (int k = 0; ev && k < ev->numEvents; k++)
            if (ev->events[k] && ev->events[k]->type == 1) midi(s, ev->events[k]->midiData);
        return 1;
    }
    case effCanDo: return p && (!strcmp((const char *)p, "receiveVstEvents") || !strcmp((const char *)p, "receiveVstMidiEvent")) ? 1 : -1;
    default: return 0;
    }
}

/* full-page lists: Keys, Fader Pages, Ports, Projects, DMX Tracks */
static const int LIST_PARAM[] = {kKey, kPage, kPort, kProj, kTrack, kLink, kLook};
static int dmx_pick(AEffect *e, int list, int op, int i, char *out, int max) {
    Plugin *s = (Plugin *)e->object;
    const int w = LIST_PARAM[list];
    pthread_mutex_lock(&s->mu);
    if (op == PL_COUNT && w == kProj) scan_proj(s);
    if (op == PL_COUNT && w == kPort && now_s() - s->o.ports_at > 1) scan_ports(&s->o);
    int r = 0;
    if (op == PL_COUNT) r = count_of(s, w);
    else if (op == PL_CURRENT) r = current_of(s, w);
    else if (op == PL_NAME && i >= 0 && i < count_of(s, w)) {
        if (w == kKey || w == kLook) {
            char nn[24]; note_name(i, nn, sizeof nn);
            const Look *g = &s->looks[i];
            if (g->n) snprintf(out, (size_t)max, "%s  %s%s(%d)", nn, g->name, g->name[0] ? " " : "", g->n);
            else snprintf(out, (size_t)max, "%s", nn);
        } else if (w == kLink) {
            if (i == 0) snprintf(out, (size_t)max, "Its own look");
            else { char nn[24]; note_name(i - 1, nn, sizeof nn); const Look *g = &s->looks[i - 1];
                   snprintf(out, (size_t)max, "%s%s%s", nn, g->name[0] ? "  " : "", g->name); }
        } else if (w == kPage) snprintf(out, (size_t)max, "Ch %d-%d", i * NFAD + 1, i * NFAD + NFAD);
        else if (w == kPort) snprintf(out, (size_t)max, "%s%s%s", s->o.ports[i], s->o.pinfo[i][0] ? "  " : "", s->o.pinfo[i]);
        else if (w == kProj) snprintf(out, (size_t)max, "%s", base_name(s->proj[i]));
        else snprintf(out, (size_t)max, "%s (%d)", s->trk[i].name, s->trk[i].nlooks);
    } else if (op == PL_CHOOSE && i >= 0 && i < count_of(s, w)) {
        if (w == kKey || w == kLook) set_key(s, i);
        else if (w == kLink) set_link(s, i - 1);
        else if (w == kPage) { s->page = i; faders_show(s); }
        else if (w == kPort) { s->o.port = i; memcpy(s->o.port_name, s->o.ports[i], 128); set_stepper(s, kPort, i, s->o.nports); }
        else if (w == kProj) open_proj(s, i);
        else { s->cur_trk = i - 1; step_list(s, kTrack, 1); }
    }
    pthread_mutex_unlock(&s->mu);
    return r;
}
static const char *const LIST_KEYS[] = {"key", "page", "port", "proj", "track", "link", "look"};
static const char *const LIST_TITLES[] = {"Keys", "Fader Pages", "DMX Ports", "thinkin Projects", "DMX Tracks", "Same As", "Looks"};
static const PickLists LISTS = {7, LIST_KEYS, LIST_TITLES, dmx_pick, 0};

static AEffect *make(audioMasterCallback master) {
    fill_params();
    Plugin *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->master = master;
    s->fs = 44100;
    s->cc_sent = -1;
    pthread_mutex_init(&s->mu, NULL);
    for (int i = 0; i < kNumParams; i++) s->norm[i] = pn(&P[i], P[i].def);
    for (int c = 0; c < NCH; c++) s->live[c] = -1;
    for (int k = 0; k < NKEYS; k++) s->link[k] = -1;
    s->oct = 4;   /* the piano: C3 (48) to B4 */
    s->key = 60;   /* C3 */
    s->cur_proj = s->cur_trk = -1;
    snprintf(s->o.port_name, sizeof s->o.port_name, "Auto");
    snprintf(s->istat, sizeof s->istat, "Import looks from a thinkin project (.thinkin) on a drive");
    snprintf(s->status, sizeof s->status, "Starting");
    snprintf(s->sent[0], sizeof s->sent[0], "1-8:");
    snprintf(s->sent[1], sizeof s->sent[1], "9-16:");
    dmx_out_init(&s->o);
    s->norm[kKey] = (float)s->key / (NKEYS - 1);
    s->norm[kPort] = 0;
    memset((void *)s->automate, 0, sizeof s->automate);
    memset((void *)s->repaint, 0, sizeof s->repaint);
    s->run = 1;
    s->started = pthread_create(&s->th, NULL, out_thread, s) == 0;
    AEffect *e = &s->fx;
    e->magic = VST_MAGIC;
    e->dispatcher = dispatcher;
    e->process = process;
    e->processReplacing = process;
    e->setParameter = setParameter;
    e->getParameter = getParameter;
    e->numPrograms = 1;
    e->numParams = kNumParams;
    e->numInputs = 0;
    e->numOutputs = 2;
    e->flags = effFlagsCanReplacing | effFlagsProgramChunks | (1 << 8) /* effFlagsIsSynth */;
    e->object = s;
    e->uniqueID = 0x54444d58;   /* 'TDMX' */
    e->version = 1000;
    return e;
}
#ifndef DMX_PARAMS
__attribute__((visibility("default"))) AEffect *VSTPluginMain(audioMasterCallback master) { return pl_wrap(master, make, &LISTS); }
#else
int main(void) { fill_params(); write_params_json("thinkin DMX", P, kNumParams, &LISTS); return 0; }
#endif
