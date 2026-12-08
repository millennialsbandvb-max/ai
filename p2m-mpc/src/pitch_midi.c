/* Pitch to MIDI: an insert effect that turns the track's audio (one note at a time: a voice, a bass, a guitar line)
 * into MIDI notes for the rest of MPC. The audio passes through (or is muted); the notes go out of the MIDI input
 * "Pitch to MIDI" that our MPC add-on makes (mpc-remote/preload/p2m.c, found here as the weak symbol mpc_p2m_send):
 * set a MIDI track's input to it to play or record them.
 * The tracker is Enz0 X's (enzo-mpc/src/enzo.c: YIN at half rate on the newest 256 samples, a reading every ~2.7 ms,
 * the first dip under 0.15; onsets from a fast vs a slow envelope; a new pick's note once two readings agree, jumps
 * without a pick after 2 / 4 / 6 agreeing readings, the octave / 12th below ignored while the note is there).
 * Notes: on when a pick's note is known (velocity from how hard it was played, or fixed), off when the playing stops or
 * the next pick comes, a new note on a slide or hammer-on; optional pitch bend follows bends and vibrato.
 * Safety as every plugin here: input cleaned, output capped (it only passes audio through). Our own code. */
#include "vocal_core.h"

static const char *const VELS[] = {"Dynamic", "Fixed"};
static const char *const BENDS[] = {"Off", "2 st", "12 st"};
static const char *const AUDIO[] = {"Thru", "Mute"};
enum { kStatus, kNote, kSens, kTranspose, kLow, kHigh, kChannel, kVelMode, kVel, kBend, kAudio, kPanic, kNumParams };
static const ParamDef P[kNumParams] = {
    [kStatus] = PRESET("status", "Status"), [kNote] = PRESET("note", "Note"),
    [kSens] = LIN("sens", "Sensitivity", -70, -20, -48, "dB"),
    [kTranspose] = INTP("transpose", "Transpose", -24, 24, 0, "st"),
    [kLow] = INTP("low", "Lowest Note", 0, 127, 28, ""), [kHigh] = INTP("high", "Highest Note", 0, 127, 96, ""),
    [kChannel] = INTP("channel", "MIDI Channel", 1, 16, 1, ""),
    [kVelMode] = OPT("vel_mode", "Velocity", VELS, 0), [kVel] = INTP("vel", "Fixed Velocity", 1, 127, 100, ""),
    [kBend] = OPT("bend", "Pitch Bend", BENDS, 0), [kAudio] = OPT("audio", "Audio", AUDIO, 0),
    [kPanic] = BUTTON("panic", "All Notes Off"),
};

/* the MPC add-on (mpc-buttons.so): absent, notes go nowhere and the status says so */
extern int mpc_p2m_send(const unsigned char *m, int len) __attribute__((weak, visibility("default")));
extern int mpc_p2m_client(void) __attribute__((weak, visibility("default")));

/* ---- Enz0 X's fast tracker (enzo-mpc/src/enzo.c) ---------------------------------------------------------------- */
#define FT_N 2048
#define FT_W 256
#define FT_TMAX 700   /* (down to ~35 Hz at 24 kHz: a 5-string bass's low B is 31 Hz, E1 41 Hz; Enz0 X stops at 60) */
typedef struct { float buf[FT_N], d[FT_TMAX + 10]; int w, cnt, half, tmax; float acc, hz, conf; OnePole a1, a2; int fresh; } FastTrack;
static void ft_push(FastTrack *t, float x, float fs) {
    const float c = lp_coef(1400, fs);
    const float y = lp(&t->a2, lp(&t->a1, x, c), c);
    t->acc += y;
    if (++t->half < 2) return;
    t->buf[t->w] = t->acc * 0.5f;
    t->w = (t->w + 1) & (FT_N - 1);
    t->acc = 0; t->half = 0;
    if (++t->cnt < 64) return;
    t->cnt = 0;
    const float fsd = fs * 0.5f;
    const int tmin = (int)(fsd / 1400), tmax = (int)(fsd / 35) < FT_TMAX ? (int)(fsd / 35) : FT_TMAX;
    float x0[FT_W + FT_TMAX + 10];
    float *d = t->d;
    t->tmax = tmax;
    for (int i = 0; i <= tmax; i++) d[i] = 1;
    for (int i = 0; i < FT_W + tmax + 1; i++) x0[i] = t->buf[(t->w - (FT_W + tmax + 1) + i) & (FT_N - 1)];
    const float *cur = x0 + tmax + 1;
    float energy = 0;
    for (int i = 0; i < FT_W; i++) energy += cur[i] * cur[i];
    t->fresh = 1;
    if (energy < 1e-6f) { t->conf = 0; return; }
    float run = 0;
    d[0] = 1;
    int best = -1, gmin = -1;
    for (int tau = 1; tau <= tmax; tau++) {
        float sum = 0;
        for (int i = 0; i < FT_W; i++) { const float e = cur[i] - cur[i - tau]; sum += e * e; }
        run += sum;
        d[tau] = sum * (float)tau / (run + 1e-12f);
        if (tau > tmin + 1) {
            if (gmin < 0 || d[tau - 1] < d[gmin]) gmin = tau - 1;
            if (best < 0 && d[tau - 1] < 0.15f && d[tau - 1] <= d[tau] && d[tau - 1] <= d[tau - 2]) best = tau - 1;
        }
    }
    if (best < 0) best = gmin;
    if (best < 2 || best >= tmax || d[best] > 0.45f) { t->conf = 0; return; }
    const float a = d[best - 1], b = d[best], c2 = d[best + 1], den = a - 2 * b + c2;
    const float tau = (float)best + (fabsf(den) > 1e-9f ? 0.5f * (a - c2) / den : 0);
    t->hz = fsd / tau;
    t->conf = 1 - b;
}
static float ft_has(const FastTrack *t, float hz, float fs) {
    const float tau = fs * 0.5f / hz;
    const int lo = (int)(tau * 0.97f), hi = (int)(tau * 1.03f) + 1;
    float m = 1;
    for (int i = lo < 1 ? 1 : lo; i <= hi && i < t->tmax; i++) if (t->d[i] < m) m = t->d[i];
    return m;
}
static float midi_of_hz(float hz) { return 69 + 12 * log2f(hz / 440); }

typedef struct {
    AEffect fx;
    audioMasterCallback master;
    float norm[kNumParams];
    float fs;
    volatile int update_display;
    volatile unsigned char automate[kNumParams], repaint[kNumParams];
    FastTrack trk;
    OnePole dcl;
    float env, env_fast, env_slow, peak, cand, tracked, since_onset;
    int cand_n, note_ok, guard;
    int on, on_ch, bend_sent;     /* the note sounding (-1: none), its channel, the last bend sent */
    volatile int panic;
    unsigned sent;                /* notes sent (the status) */
    char shown[2][80];
} Plugin;
static float val(const Plugin *s, int i) { return pv(&P[i], s->norm[i]); }
static void note_name(int n, char *t, int max) {
    static const char *const N[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    n &= 127;
    snprintf(t, (size_t)max, "%s%d", N[n % 12], n / 12 - 2);   /* (MPC: middle C, 60, is C3) */
}
static void send3(Plugin *s, unsigned char a, unsigned char b, unsigned char c) {
    const unsigned char m[3] = {a, b, c};
    if (mpc_p2m_send) mpc_p2m_send(m, 3);
    (void)s;
}
static void note_off(Plugin *s) {
    if (s->on < 0) return;
    send3(s, (unsigned char)(0x80 | s->on_ch), (unsigned char)s->on, 0);
    s->on = -1;
}
static void send_bend(Plugin *s, int v) {   /* v: -8192..8191 */
    v = v < -8192 ? -8192 : v > 8191 ? 8191 : v;
    if (v == s->bend_sent || (v && abs(v - s->bend_sent) < 24)) return;   /* (about 1/170 of the range: less traffic) */
    s->bend_sent = v;
    const int u = v + 8192;
    send3(s, (unsigned char)(0xe0 | s->on_ch), (unsigned char)(u & 0x7f), (unsigned char)(u >> 7));
}
static void note_on(Plugin *s, float tracked) {
    const int raw = (int)lrintf(tracked), n = raw + (int)val(s, kTranspose);
    if (raw < (int)val(s, kLow) || raw > (int)val(s, kHigh) || n < 0 || n > 127) { note_off(s); return; }
    if (n == s->on) return;
    note_off(s);
    s->on_ch = (int)val(s, kChannel) - 1;
    int vel = (int)val(s, kVel);
    if ((int)val(s, kVelMode) == 0) {   /* how hard: the pick's peak, -48 .. -6 dBFS -> 1 .. 127 */
        const float d = 20 * log10f(s->peak + 1e-9f);
        vel = (int)lrintf(1 + 126 * clampf((d + 48) / 42, 0, 1));
    }
    if ((int)val(s, kBend)) { s->bend_sent = 99999; send_bend(s, 0); }
    send3(s, (unsigned char)(0x90 | s->on_ch), (unsigned char)n, (unsigned char)vel);
    s->on = n;
    s->sent++;
    s->repaint[kStatus] = 2;
}

static void process(AEffect *e, float **in, float **out, int32_t n) {
    VC_FLUSH_DENORMALS_BEGIN;
    Plugin *s = (Plugin *)e->object;
    if (s->master) {
        for (int i = 0; i < kNumParams; i++)
            if (s->repaint[i] == 2) { s->repaint[i] = 1; s->master(e, audioMasterAutomate, i, 0, NULL, 0.001f); }
            else if (s->repaint[i] == 1 || s->automate[i]) {
                s->repaint[i] = s->automate[i] = 0;
                s->master(e, audioMasterAutomate, i, 0, NULL, s->norm[i]);
                s->update_display = 1;
            }
        if (s->update_display) { s->update_display = 0; s->master(e, audioMasterUpdateDisplay, 0, 0, NULL, 0); }
    }
    const float fs = s->fs;
    const float thr = db(val(s, kSens));
    const int mute = (int)val(s, kAudio) == 1, bend = (int)val(s, kBend);
    const float brange = bend == 2 ? 12.0f : 2.0f;
    if (s->panic) {
        s->panic = 0;
        note_off(s);
        for (int ch = 0; ch < 16; ch++) send3(s, (unsigned char)(0xb0 | ch), 123, 0);
    }
    const float *il = in && in[0] ? in[0] : NULL, *ir = in && in[1] ? in[1] : il;
    for (int k = 0; k < n; k++) {
        float a = il ? il[k] : 0, b = ir ? ir[k] : a;
        if (!finite_bits(a) || a > 8 || a < -8) a = 0;
        if (!finite_bits(b) || b > 8 || b < -8) b = 0;
        out[0][k] = mute ? 0 : clampf(a, -4, 4);
        out[1][k] = mute ? 0 : clampf(b, -4, 4);
        const float x = hp(&s->dcl, 0.5f * (a + b), lp_coef(30, fs));
        const float lvl = fabsf(x);
        s->env += (lvl > s->env ? 0.01f : 0.0005f) * (lvl - s->env);
        s->env_fast += (lvl > s->env_fast ? 0.05f : 0.002f) * (lvl - s->env_fast);
        s->env_slow += 0.0002f * (s->env_fast - s->env_slow);
        const int gate = s->env > thr;
        const int onset = gate && s->env_fast > s->env_slow * 2 + 0.002f && !s->guard;
        if (onset) {   /* a new pick: the old note ends, the new one once it's known */
            s->note_ok = 0; s->cand_n = 0; s->since_onset = 0; s->peak = 0;
            note_off(s);
        }
        if (lvl > s->peak) s->peak = lvl;
        s->since_onset += 1;
        ft_push(&s->trk, x, fs);
        if (s->trk.fresh) {
            s->trk.fresh = 0;
            if (gate && s->trk.conf > 0.82f) {
                const float r = midi_of_hz(s->trk.hz);
                if (!s->note_ok) {
                    if (s->since_onset < 0.003f * fs) {}
                    else if (s->cand_n && fabsf(r - s->cand) < 0.5f) { s->tracked = r; s->note_ok = 1; s->cand_n = 0; note_on(s, r); }
                    else { s->cand = r; s->cand_n = 1; }
                }
                else if (fabsf(r - s->tracked) < 0.8f) {   /* bends, vibrato, slides: a new note once it's moved far enough */
                    s->tracked = r; s->cand_n = 0;
                    const float off = fabsf(r + val(s, kTranspose) - (float)s->on);
                    if (s->on >= 0 && off > (bend ? brange - 0.5f : 0.6f)) note_on(s, r);
                }
                else if (ft_has(&s->trk, 440 * powf(2, (s->tracked - 69) / 12), fs) < 0.2f) s->cand_n = 0;
                else if ((fabsf(s->tracked - r - 12) < 0.6f || fabsf(s->tracked - r - 19) < 0.6f || fabsf(s->tracked - r - 24) < 0.6f) &&
                         ft_has(&s->trk, 440 * powf(2, (s->tracked - 69) / 12), fs) < 0.45f) s->cand_n = 0;
                else {   /* a slide or hammer-on: a new note without a pick */
                    if (s->cand_n && fabsf(r - s->cand) < 0.5f) s->cand_n++; else { s->cand = r; s->cand_n = 1; }
                    const float j = fabsf(r - s->tracked);
                    const int need = fabsf(j - 12) < 0.6f || fabsf(j - 24) < 0.6f ? 6 : j > 7 ? 4 : 2;
                    if (s->cand_n >= need) {
                        s->tracked = r; s->cand_n = 0;
                        if (!bend || fabsf(r + val(s, kTranspose) - (float)s->on) > brange - 0.5f || s->on < 0) note_on(s, r);
                    }
                }
                if (bend && s->on >= 0) send_bend(s, (int)lrintf((s->tracked + val(s, kTranspose) - (float)s->on) / brange * 8192));
            }
            if (!gate) { s->note_ok = 0; s->cand_n = 0; note_off(s); s->peak = 0; }
        }
        if (s->env_fast < s->env_slow * 1.3f) s->guard = 0;
        if (onset) s->guard = 1;
    }
    /* the readouts, when they change */
    char t[80];
    if (s->on >= 0) { char nn[12]; note_name(s->on, nn, sizeof nn); snprintf(t, sizeof t, "%s", nn); } else snprintf(t, sizeof t, "-");
    if (strcmp(t, s->shown[0])) { snprintf(s->shown[0], sizeof s->shown[0], "%s", t); s->repaint[kNote] = 2; }
    VC_FLUSH_DENORMALS_END;
}

static void status_text(const Plugin *s, char *t, int max) {
    const int c = mpc_p2m_client ? mpc_p2m_client() : -1;
    if (!mpc_p2m_send || c < 0) snprintf(t, (size_t)max, "No MIDI out: the MPC add-on isn't running");
    else snprintf(t, (size_t)max, "Out: MIDI input \"Pitch to MIDI\", ch %d (%u notes)", (int)val(s, kChannel), s->sent);
}
static void setParameter(AEffect *e, int32_t i, float v) {
    Plugin *s = (Plugin *)e->object;
    if (i < 0 || i >= kNumParams || i == kStatus || i == kNote) return;
    v = clampf(v, 0, 1);
    if (i == kPanic) { if (v > 0.5f) s->panic = 1; s->norm[i] = 0; return; }
    s->norm[i] = snap(&P[i], v, s->norm[i]);
    s->update_display = 1;
}
static float getParameter(AEffect *e, int32_t i) { Plugin *s = (Plugin *)e->object; return i >= 0 && i < kNumParams ? s->norm[i] : 0; }
static void display(const Plugin *s, int i, char *t) {
    if (i == kStatus) { status_text(s, t, 72); return; }
    if (i == kNote) { snprintf(t, 72, "%s", s->shown[0][0] ? s->shown[0] : "-"); return; }
    if (i == kLow || i == kHigh) { note_name((int)val(s, i), t, 24); return; }
    if (i == kPanic) { snprintf(t, 24, "Panic"); return; }
    pdisplay(&P[i], s->norm[i], t);
}

static intptr_t dispatcher(AEffect *e, int32_t op, int32_t idx, intptr_t v, void *p, float opt) {
    Plugin *s = (Plugin *)e->object;
    switch (op) {
    case effOpen: return 1;
    case effClose: note_off(s); free(s); return 1;
    case effGetParamName: if (idx >= 0 && idx < kNumParams) copy_str(p, P[idx].name, 32); return 1;
    case effGetParamLabel: copy_str(p, "", 8); return 1;
    case effGetParamDisplay: if (idx >= 0 && idx < kNumParams) { char t[80] = {0}; display(s, idx, t); copy_str(p, t, 73); } return 1;
    case effCanBeAutomated: return idx >= 0 && idx < kNumParams && idx != kStatus && idx != kNote;
    case effGetPlugCategory: return kPlugCategEffect;
    case effGetEffectName: case effGetProductString: copy_str(p, "Pitch to MIDI", 32); return 1;
    case effGetVendorString: copy_str(p, VC_VENDOR, 32); return 1;
    case effGetVendorVersion: return 1000;
    case effGetVstVersion: return 2400;
    case effSetSampleRate: if (opt > 1000) { s->fs = opt; memset(&s->trk, 0, sizeof s->trk); } return 1;
    case effSetBlockSize: return 1;
    case effMainsChanged: if (!v) note_off(s); return 1;
    case effCanDo: return p && (!strcmp((const char *)p, "sendVstEvents") || !strcmp((const char *)p, "sendVstMidiEvent")) ? 1 : -1;
    default: return 0;
    }
}

static AEffect *make(audioMasterCallback master) {
    Plugin *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->master = master;
    s->fs = 44100;
    s->on = -1;
    for (int i = 0; i < kNumParams; i++) s->norm[i] = pn(&P[i], P[i].def);
    AEffect *e = &s->fx;
    e->magic = VST_MAGIC;
    e->dispatcher = dispatcher;
    e->process = process;
    e->processReplacing = process;
    e->setParameter = setParameter;
    e->getParameter = getParameter;
    e->numPrograms = 1;
    e->numParams = kNumParams;
    e->numInputs = e->numOutputs = 2;
    e->flags = effFlagsCanReplacing;
    e->object = s;
    e->uniqueID = 0x50324d49;   /* 'P2MI' */
    e->version = 1000;
    return e;
}
#ifndef VC_PARAMS
__attribute__((visibility("default"))) AEffect *VSTPluginMain(audioMasterCallback master) { return make(master); }
#else
int main(void) { write_params_json("Pitch to MIDI", P, kNumParams, NULL); return 0; }
#endif
