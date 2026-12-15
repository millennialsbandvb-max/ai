/* p2m.c (in mpc-buttons.so): the "Other Things MIDI" MIDI input (it was "Pitch to MIDI" while our Pitch to MIDI plugin,
 * p2m-mpc/, was in the firmware; MPC 3.11 has its own, so ours went and the input was renamed, Dec 2026). MPC passes
 * no MIDI out of plugins, so this gives MPC a MIDI device of its own (an ALSA sequencer client with one readable port,
 * created the first time MPC lists its MIDI devices, so it's there from the start) and our plugins send through
 * mpc_p2m_send, found as a weak symbol (thinkin DMX's Hue CC Knob). A track whose MIDI input is "Other Things MIDI"
 * (or All) then plays / records what they send.
 * No alsa headers here: the parts of alsa-lib are looked up at run time and the event is the sequencer's fixed
 * 28-byte layout (the kernel ABI). */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>

typedef struct _snd_seq snd_seq_t;
typedef struct {
    unsigned char type, flags, tag, queue;
    uint32_t time[2];
    unsigned char src_client, src_port, dst_client, dst_port;
    union {
        struct { unsigned char channel, note, velocity, off_velocity; uint32_t duration; } note;
        struct { unsigned char channel, unused[3]; uint32_t param; int32_t value; } ctrl;
        unsigned char raw[12];
    } data;
} SeqEvent;
_Static_assert(sizeof(SeqEvent) == 28, "snd_seq_event_t is 28 bytes");
enum { EV_NOTEON = 6, EV_NOTEOFF = 7, EV_CONTROLLER = 10, EV_PITCHBEND = 13, Q_DIRECT = 253, A_SUBSCRIBERS = 254 };

static int (*s_open)(snd_seq_t **, const char *, int, int);
static int (*s_set_name)(snd_seq_t *, const char *);
static int (*s_port)(snd_seq_t *, const char *, unsigned, unsigned);
static int (*s_out)(snd_seq_t *, SeqEvent *);
static int (*s_client_id)(snd_seq_t *);
static snd_seq_t *seq;
static int port = -1, tried;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

/* make the client and port once (MPC links alsa-lib; other programs this library is loaded into don't: nothing) */
void p2m_ensure(void) {
    if (__atomic_load_n(&tried, __ATOMIC_ACQUIRE)) return;
    pthread_mutex_lock(&mu);
    if (!tried) {
        *(void **)&s_open = dlsym(RTLD_DEFAULT, "snd_seq_open");
        *(void **)&s_set_name = dlsym(RTLD_DEFAULT, "snd_seq_set_client_name");
        *(void **)&s_port = dlsym(RTLD_DEFAULT, "snd_seq_create_simple_port");
        *(void **)&s_out = dlsym(RTLD_DEFAULT, "snd_seq_event_output_direct");
        *(void **)&s_client_id = dlsym(RTLD_DEFAULT, "snd_seq_client_id");
        if (s_open && s_set_name && s_port && s_out && s_client_id &&
            s_open(&seq, "default", 1 /* SND_SEQ_OPEN_OUTPUT */, 1 /* SND_SEQ_NONBLOCK */) >= 0) {
            s_set_name(seq, "Other Things MIDI");
            /* readable + subscribable; a generic MIDI port that looks like hardware (some hosts list only those) */
            port = s_port(seq, "Other Things MIDI", 0x01 | 0x20, (1u << 1) | (1u << 16) | (1u << 19));
        }
        __atomic_store_n(&tried, 1, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&mu);
}

/* the plugin's side: one channel message (status + 1 or 2 data bytes); 1 = sent */
__attribute__((visibility("default"))) int mpc_p2m_send(const unsigned char *m, int len) {
    p2m_ensure();
    if (port < 0 || len < 2) return 0;
    SeqEvent ev;
    memset(&ev, 0, sizeof ev);
    const int st = m[0] & 0xf0, ch = m[0] & 0x0f;
    if ((st == 0x90 || st == 0x80) && len >= 3) {
        ev.type = st == 0x90 && m[2] ? EV_NOTEON : EV_NOTEOFF;
        ev.data.note.channel = (unsigned char)ch; ev.data.note.note = m[1] & 0x7f; ev.data.note.velocity = m[2] & 0x7f;
    } else if (st == 0xe0 && len >= 3) {
        ev.type = EV_PITCHBEND;
        ev.data.ctrl.channel = (unsigned char)ch; ev.data.ctrl.value = (int32_t)(((m[2] & 0x7f) << 7) | (m[1] & 0x7f)) - 8192;
    } else if (st == 0xb0 && len >= 3) {
        ev.type = EV_CONTROLLER;
        ev.data.ctrl.channel = (unsigned char)ch; ev.data.ctrl.param = m[1] & 0x7f; ev.data.ctrl.value = m[2] & 0x7f;
    } else return 0;
    ev.queue = Q_DIRECT;
    ev.src_port = (unsigned char)port;
    ev.dst_client = A_SUBSCRIBERS; ev.dst_port = 0;
    return s_out(seq, &ev) >= 0;
}

/* where it is, for the plugin's status line: the client number, or -1 */
__attribute__((visibility("default"))) int mpc_p2m_client(void) {
    p2m_ensure();
    return port >= 0 && s_client_id ? s_client_id(seq) : -1;
}
