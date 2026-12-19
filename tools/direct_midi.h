/* direct_midi.h: Control Changes from the user's MIDI controllers, read by the plugin itself (Dec 2026).
 * Our plugins used to get controller CCs only through the firmware's add-on (mpc-buttons.so, mpc_ext_midi_read), which
 * MPC 3.11 on the user's MPC never loaded, so footswitches reached MPC (its MIDI Monitor showed them) but not us.
 * Here the plugin opens its own ALSA sequencer client inside MPC's process (alsa-lib is already loaded there: every
 * function is looked up with dlsym, nothing to link), with one input port nobody else can subscribe to, and connects
 * every controller's readable port to it (MPC keeps receiving them as before: a sequencer port can feed many). A
 * thread reads them into a ring; dm_read() takes them like mpc_ext_midi_read. Ports of the MPC itself, Midi Through,
 * the system and ours are left out; a controller plugged in later is found within 2 s.
 * One client per plugin library (all instances of it share the ring; each keeps its own read position).
 * Tests: DM_OFF=1 stops it (the tests stand in for the add-on instead). */
#ifndef DIRECT_MIDI_H
#define DIRECT_MIDI_H
#include <ctype.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DM_RING 256
static unsigned char dm_ring[DM_RING][3];
static unsigned dm_head;
static int dm_state;   /* 0 not started, 1 running, -1 no ALSA here */
static pthread_mutex_t dm_mu = PTHREAD_MUTEX_INITIALIZER;

typedef struct _snd_seq dm_seq_t;
static int (*dm_open)(dm_seq_t **, const char *, int, int);
static int (*dm_set_name)(dm_seq_t *, const char *);
static int (*dm_port)(dm_seq_t *, const char *, unsigned, unsigned);
static int (*dm_connect_from)(dm_seq_t *, int, int, int);
static int (*dm_input)(dm_seq_t *, void **);
static int (*dm_client_id)(dm_seq_t *);
static int (*dm_ci_malloc)(void **);
static void (*dm_ci_set_client)(void *, int);
static int (*dm_ci_get_client)(const void *);
static const char *(*dm_ci_get_name)(void *);
static int (*dm_next_client)(dm_seq_t *, void *);
static int (*dm_pi_malloc)(void **);
static void (*dm_pi_set_client)(void *, int);
static void (*dm_pi_set_port)(void *, int);
static int (*dm_pi_get_port)(const void *);
static unsigned (*dm_pi_get_cap)(const void *);
static int (*dm_next_port)(dm_seq_t *, void *);

static int dm_skip_name(const char *name) {   /* the MPC itself and other things that aren't controllers */
    if (!name) return 1;
    char low[96];
    size_t i = 0;
    for (; name[i] && i < sizeof low - 1; i++) low[i] = (char)tolower((unsigned char)name[i]);
    low[i] = 0;
    static const char *const skip[] = {"mpc", "akai", "midi through", "system", "other things", "pipewire", "jack", NULL};
    for (int k = 0; skip[k]; k++) if (strstr(low, skip[k])) return 1;
    return 0;
}

static void dm_put(unsigned char st, unsigned char d1, unsigned char d2) {
    const unsigned at = __atomic_load_n(&dm_head, __ATOMIC_ACQUIRE);
    dm_ring[at % DM_RING][0] = st; dm_ring[at % DM_RING][1] = d1; dm_ring[at % DM_RING][2] = d2;
    __atomic_store_n(&dm_head, at + 1, __ATOMIC_RELEASE);
}

static void *dm_thread(void *arg) {
    dm_seq_t *seq = (dm_seq_t *)arg;
    const int me = dm_client_id(seq);
    int port = dm_port(seq, "Other Things In", 0x02 | 0x80 /* WRITE, NO_EXPORT */, (1u << 1) | (1u << 20));
    if (port < 0) return NULL;
    unsigned char linked[256] = {0};
    void *ci = NULL, *pi = NULL;
    if (dm_ci_malloc(&ci) < 0 || dm_pi_malloc(&pi) < 0) return NULL;
    for (unsigned tick = 0;; tick++) {
        if (tick % 1000 == 0) {   /* every ~2 s: connect controllers that appeared */
            unsigned char seen[256] = {0};
            dm_ci_set_client(ci, -1);
            while (dm_next_client(seq, ci) >= 0) {
                const int c = dm_ci_get_client(ci);
                if (c <= 0 || c > 255 || c == me || dm_skip_name(dm_ci_get_name(ci))) continue;
                dm_pi_set_client(pi, c);
                dm_pi_set_port(pi, -1);
                while (dm_next_port(seq, pi) >= 0) {
                    const unsigned cap = dm_pi_get_cap(pi);
                    if ((cap & 0x01) && (cap & 0x20) && !(cap & 0x80)) {   /* READ + SUBS_READ, exported */
                        seen[c] = 1;
                        if (!(linked[c] & 1)) dm_connect_from(seq, port, c, dm_pi_get_port(pi));
                    }
                }
                if (seen[c]) linked[c] = 1;
            }
            for (int c = 0; c < 256; c++) if (!seen[c]) linked[c] = 0;
        }
        void *ev = NULL;
        while (dm_input(seq, &ev) >= 0 && ev) {
            const unsigned char *e = (const unsigned char *)ev;
            if (e[0] == 10) {   /* SND_SEQ_EVENT_CONTROLLER: channel at 16, param at 20, value at 24 */
                uint32_t param;
                int32_t value;
                memcpy(&param, e + 20, 4);
                memcpy(&value, e + 24, 4);
                dm_put((unsigned char)(0xb0 | (e[16] & 15)), (unsigned char)(param & 127), (unsigned char)(value & 127));
            }
            ev = NULL;
        }
        usleep(2000);
    }
    return NULL;
}

/* The thread runs this library's code for good, so the library must never be unloaded: JUCE dlcloses a plugin's
 * file when its last instance goes (MPC's plugin scan at startup, a project closing, a plugin removed), and the thread
 * then jumped into freed memory: MPC crashed at startup and at random (fw311r, Dec 2026). Reopening ourselves with
 * RTLD_NODELETE keeps the file mapped until MPC exits. */
#ifdef _GNU_SOURCE
static int dm_where(const void *a, const char **path) { Dl_info i; if (!dladdr(a, &i)) return 0; *path = i.dli_fname; return 1; }
#else
typedef struct { const char *dli_fname; void *dli_fbase; const char *dli_sname; void *dli_saddr; } dm_dl_info;
extern int dladdr(const void *, dm_dl_info *);
static int dm_where(const void *a, const char **path) { dm_dl_info i; if (!dladdr(a, &i)) return 0; *path = i.dli_fname; return 1; }
#endif
static int dm_pin(void) {
    const char *path = NULL;
    if (!dm_where((const void *)&dm_ring, &path) || !path || !*path) return 0;
    if (!strstr(path, ".so")) return 1;   /* built into a program (tests): never unloaded */
    return dlopen(path, RTLD_NOW | RTLD_NOLOAD | 0x01000 /* RTLD_NODELETE */) != NULL;
}

#define DM_SYM(v, n) (*(void **)&(v) = dlsym(RTLD_DEFAULT, n))
static void dm_start(void) {
    if (__atomic_load_n(&dm_state, __ATOMIC_ACQUIRE)) return;
    pthread_mutex_lock(&dm_mu);
    if (!dm_state) {
        int ok = 0;
        const char *off = getenv("DM_OFF");
        if (!(off && *off == '1')) {
            DM_SYM(dm_open, "snd_seq_open"); DM_SYM(dm_set_name, "snd_seq_set_client_name");
            DM_SYM(dm_port, "snd_seq_create_simple_port"); DM_SYM(dm_connect_from, "snd_seq_connect_from");
            DM_SYM(dm_input, "snd_seq_event_input"); DM_SYM(dm_client_id, "snd_seq_client_id");
            DM_SYM(dm_ci_malloc, "snd_seq_client_info_malloc"); DM_SYM(dm_ci_set_client, "snd_seq_client_info_set_client");
            DM_SYM(dm_ci_get_client, "snd_seq_client_info_get_client"); DM_SYM(dm_ci_get_name, "snd_seq_client_info_get_name");
            DM_SYM(dm_next_client, "snd_seq_query_next_client"); DM_SYM(dm_pi_malloc, "snd_seq_port_info_malloc");
            DM_SYM(dm_pi_set_client, "snd_seq_port_info_set_client"); DM_SYM(dm_pi_set_port, "snd_seq_port_info_set_port");
            DM_SYM(dm_pi_get_port, "snd_seq_port_info_get_port"); DM_SYM(dm_pi_get_cap, "snd_seq_port_info_get_capability");
            DM_SYM(dm_next_port, "snd_seq_query_next_port");
            dm_seq_t *seq = NULL;
            if (dm_open && dm_set_name && dm_port && dm_connect_from && dm_input && dm_client_id && dm_ci_malloc &&
                dm_ci_set_client && dm_ci_get_client && dm_ci_get_name && dm_next_client && dm_pi_malloc &&
                dm_pi_set_client && dm_pi_set_port && dm_pi_get_port && dm_pi_get_cap && dm_next_port &&
                dm_pin() && dm_open(&seq, "default", 3 /* DUPLEX */, 1 /* NONBLOCK */) >= 0) {
                dm_set_name(seq, "Other Things In");
                pthread_t t;
                if (pthread_create(&t, NULL, dm_thread, seq) == 0) { pthread_detach(t); ok = 1; }
            }
        }
        __atomic_store_n(&dm_state, ok ? 1 : -1, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&dm_mu);
}

/* like mpc_ext_midi_read: *pos = 0xffffffff first (from now on); 1 = a CC in msg */
static int dm_read(unsigned *pos, unsigned char msg[3]) {
    dm_start();
    const unsigned h = __atomic_load_n(&dm_head, __ATOMIC_ACQUIRE);
    if (*pos == 0xffffffffu) { *pos = h; return 0; }
    if (*pos == h) return 0;
    if (h - *pos > DM_RING) *pos = h - DM_RING;
    memcpy(msg, dm_ring[*pos % DM_RING], 3);
    (*pos)++;
    return 1;
}
#endif
