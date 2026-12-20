/* dmx_out.h: the DMX box, shared by our DMX plugins (thinkin DMX, Light Show). Our own code.
 *   - the serial side: an Enttec DMX USB Pro (label 6 packets, as thinkin) or an Open DMX cable (250 kbaud, break),
 *     Auto asks the box (label 3); ports found in /dev (FTDI first, never ttyACM for Auto), their USB names from sysfs;
 *   - a log on the first writable drive;
 *   - the bus: every DMX plugin instance (any of ours, in MPC's one process) writes its own 512 channels into a slot of
 *     a shared file (/dev/shm/other-things-dmx; DMX_SHM for tests); the one holding the lock (<file>.lock) opens the
 *     box and sends the slots merged, highest takes precedence; when it goes, the next one takes over.
 * Include after vocal_core.h; define nothing first. The plugin calls, from its output thread (about 40 Hz):
 *   dmx_want (its mutex held: the port it wants, the ports text), then dmx_io (no mutex: publish, own, send). */
#ifndef DMX_OUT_H
#define DMX_OUT_H
#include <dirent.h>
#include <limits.h>
#include <stdarg.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <termios.h>
#include "../../tools/drive_ok.h"   /* (logs / saves: not the MIDI Captain's CIRCUITPY drive) */
#include <time.h>
#include <unistd.h>

#define NCH 512
#define MAXPORTS 16
#define BUS_SLOTS 32

static const char *const BOXES[] = {"Auto", "USB Pro", "Open DMX"};   /* (Auto: asks the box; a USB Pro answers) */
static const char *const KINDS[] = {"USB Pro", "Open DMX"};

typedef struct {
    volatile uint32_t magic;
    volatile uint32_t show_seq;          /* Light Show's "same show everywhere": the last show picked */
    volatile int32_t show;
    volatile uint32_t pad;
    struct { volatile uint32_t id; volatile uint32_t pad; volatile double beat; unsigned char v[NCH]; } slot[BUS_SLOTS];
} DmxBus;
#define BUS_MAGIC 0x444d5831u   /* 'DMX1' */

typedef struct {
    /* ports (the plugin's mutex) */
    char port_name[128];          /* the chosen one (saved), "Auto" or "Off" */
    char ports[MAXPORTS][128];    /* [0] Auto, [1] Off, then the found ones */
    char pinfo[MAXPORTS][64];     /* the USB device's maker / product (sysfs), "" if none */
    int pftdi[MAXPORTS];          /* 1: an FTDI chip (vendor 0403: every Enttec) */
    int nports, port;
    double ports_at;
    char logpath[300];
    /* the output thread's own */
    int fd, box_open, kind, lockfd, owner;
    char open_name[128], seen[600], logged[200];
    double retry, lock_at;
    /* the bus */
    DmxBus *bus;
    int slot;
    uint32_t id;
} DmxOut;

static double dmx_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9; }

/* ---- serial: an Enttec DMX USB Pro (as thinkin), or an Open DMX cable ---------------------------------------- */
struct termios2_ { tcflag_t c_iflag, c_oflag, c_cflag, c_lflag; cc_t c_line; cc_t c_cc[19]; speed_t c_ispeed, c_ospeed; };
#define TCGETS2_ _IOR('T', 0x2A, struct termios2_)
#define TCSETS2_ _IOW('T', 0x2B, struct termios2_)
static char serial_note[200];
static volatile int break_note = -1;   /* the first frame's break: 1 the driver's, 0 the slow-byte fallback (2: logged) */
static int serial_open(const char *path, int box) {
    serial_note[0] = 0;
    const int f = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (f < 0) return -1;
    fcntl(f, F_SETFL, 0);   /* blocking writes from here on */
    { struct stat st; if (fstat(f, &st) == 0 && S_ISREG(st.st_mode)) fcntl(f, F_SETFL, O_APPEND); }   /* (tests: a file for the box) */
    struct termios tio;
    int r_set = -1, r_get2 = -1, r_set2 = -1, r_rts = -1;
    unsigned speed = 0;
    if (tcgetattr(f, &tio) == 0) {
        cfmakeraw(&tio);
        cfsetospeed(&tio, B57600); cfsetispeed(&tio, B57600);
        if (box == 1) tio.c_cflag |= CSTOPB;   /* Open DMX: 8N2 */
        tio.c_cflag |= CLOCAL | CREAD;
        tio.c_cflag &= ~(tcflag_t)CRTSCTS;   /* no flow control */
        tio.c_iflag &= ~(tcflag_t)(IXON | IXOFF | IXANY);
        tio.c_cc[VMIN] = 0; tio.c_cc[VTIME] = 0;
        r_set = tcsetattr(f, TCSANOW, &tio);
        if (box == 1) {   /* 250 kbaud (not a standard rate: termios2 BOTHER) */
            struct termios2_ t2;
            if ((r_get2 = ioctl(f, TCGETS2_, &t2)) == 0) {
                t2.c_cflag &= ~0010017u; t2.c_cflag |= 0010000u;   /* ~CBAUD, BOTHER */
                t2.c_ispeed = t2.c_ospeed = 250000;
                r_set2 = ioctl(f, TCSETS2_, &t2);
                if (ioctl(f, TCGETS2_, &t2) == 0) speed = t2.c_ospeed;
            }
            /* Enttec's own Open DMX code (FTD2XX) clears RTS after opening; Linux raises RTS and DTR on open */
            int m = TIOCM_RTS;
            r_rts = ioctl(f, TIOCMBIC, &m);
        }
    }
    int lines = 0;
    ioctl(f, TIOCMGET, &lines);
    snprintf(serial_note, sizeof serial_note, "termios %d, termios2 get %d set %d, speed now %u, clear RTS %d, lines RTS %d DTR %d",
             r_set, r_get2, r_set2, speed, r_rts, !!(lines & TIOCM_RTS), !!(lines & TIOCM_DTR));
    return f;
}
static int write_all(int f, const unsigned char *p, size_t n) {
    while (n > 0) {
        const ssize_t w = write(f, p, n);
        if (w <= 0) { if (w < 0 && errno == EINTR) continue; return 0; }
        p += w; n -= (size_t)w;
    }
    return 1;
}
/* thinkin's enttecPacket: 0x7E, label 6, length (513) lo/hi, start code 0, the 512 channels, 0xE7 */
static size_t enttec_packet(const unsigned char *f, unsigned char *p) {
    const int len = NCH + 1;
    p[0] = 0x7E; p[1] = 6; p[2] = (unsigned char)(len & 0xff); p[3] = (unsigned char)(len >> 8); p[4] = 0;
    memcpy(p + 5, f, NCH);
    p[5 + NCH] = 0xE7;
    return NCH + 6;
}
static int send_frame(int f, int box, const unsigned char *frame) {   /* box: 0 USB Pro, 1 Open DMX */
    unsigned char pk[NCH + 8];
    if (box == 0) return write_all(f, pk, enttec_packet(frame, pk));
    /* Open DMX: break (>= 88 us), mark after break, start code + 512 channels */
    const int rb = ioctl(f, TIOCSBRK, 0);
    if (rb == 0) { usleep(120); ioctl(f, TIOCCBRK, 0); usleep(16); }
    else {   /* no break from the driver: a 0 byte at 57600 is low for 156 us (a break), its stop bit the mark */
        struct termios2_ t2;
        if (ioctl(f, TCGETS2_, &t2) == 0) {
            t2.c_ispeed = t2.c_ospeed = 57600; ioctl(f, TCSETS2_, &t2);
            const unsigned char z = 0; write_all(f, &z, 1); tcdrain(f);
            t2.c_ispeed = t2.c_ospeed = 250000; ioctl(f, TCSETS2_, &t2);
        }
    }
    if (break_note == -1) break_note = rb == 0 ? 1 : 0;
    pk[0] = 0;
    memcpy(pk + 1, frame, NCH);
    const int ok = write_all(f, pk, NCH + 1);
    tcdrain(f);
    return ok;
}
/* Auto: a DMX USB Pro answers "Get Widget Parameters" (label 3); an Open DMX cable (a bare FTDI chip) can't */
static int ask_pro(int f) {
    static const unsigned char q[] = {0x7E, 3, 2, 0, 0, 0, 0xE7};
    tcflush(f, TCIFLUSH);
    if (!write_all(f, q, sizeof q)) return 0;
    unsigned char r[64];
    int got = 0;
    for (int k = 0; k < 30 && got < 4; k++) {   /* up to ~300 ms */
        const ssize_t n = read(f, r + got, sizeof r - (size_t)got);
        if (n > 0) got += (int)n; else usleep(10000);
    }
    for (int k = 0; k + 1 < got; k++) if (r[k] == 0x7E && r[k + 1] == 3) return 1;
    return 0;
}
static void read_line(const char *path, char *out, int max) {
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (!fgets(out, max, f)) out[0] = 0;
    fclose(f);
    out[strcspn(out, "\r\n")] = 0;
}
/* the USB device behind /dev/<tty>: its vendor id and product name, from sysfs */
static int usb_info(const char *tty, char *info, int max) {
    char p[300], real[PATH_MAX], v[16] = "", m[64] = "", pr[64] = "";
    info[0] = 0;
    const char *sys = getenv("DMX_SYSFS");
    snprintf(p, sizeof p, "%s/class/tty/%s/device", sys ? sys : "/sys", tty);
    if (!realpath(p, real)) return 0;
    for (int up = 0; up < 5; up++) {
        char q[PATH_MAX + 20];
        snprintf(q, sizeof q, "%s/idVendor", real);
        read_line(q, v, sizeof v);
        if (v[0]) {
            snprintf(q, sizeof q, "%s/manufacturer", real); read_line(q, m, sizeof m);
            snprintf(q, sizeof q, "%s/product", real); read_line(q, pr, sizeof pr);
            break;
        }
        char *sl = strrchr(real, '/');
        if (!sl || sl == real) break;
        *sl = 0;
    }
    snprintf(info, (size_t)max, "%s%s%s", m, m[0] && pr[0] ? " " : "", pr[0] || m[0] ? pr : v);
    return !strcasecmp(v, "0403");
}
static void dmx_log(DmxOut *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void dmx_log(DmxOut *o, const char *fmt, ...) {   /* a log on a drive, for us to read back (capped) */
    if (!o->logpath[0]) return;
    struct stat st;
    if (stat(o->logpath, &st) == 0 && st.st_size > 200000) return;
    FILE *f = fopen(o->logpath, "a");
    if (!f) return;
    time_t now = time(NULL);
    char ts[32];
    strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", localtime(&now));
    fprintf(f, "%s  ", ts);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}
static void find_log(DmxOut *o) {   /* the first drive we can write to (DMX_LOG: a folder, for tests) */
    const char *dir = getenv("DMX_LOG");
    if (dir) { snprintf(o->logpath, sizeof o->logpath, "%s/thinkin-dmx-log.txt", dir); return; }
    DIR *d = opendir("/media");
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[300];
        snprintf(p, sizeof p, "/media/%.200s", e->d_name);
        if (drive_ok(p)) { snprintf(o->logpath, sizeof o->logpath, "%s/thinkin-dmx-log.txt", p); break; }
    }
    closedir(d);
    if (!o->logpath[0] && access("/sdcard", W_OK) == 0) snprintf(o->logpath, sizeof o->logpath, "/sdcard/thinkin-dmx-log.txt");
}
static int port_rank(const DmxOut *o, int i) {   /* FTDI first (an Enttec), then other USB serial, ACM last */
    return (o->pftdi[i] ? 0 : 2) + (strstr(o->ports[i], "ttyACM") ? 1 : 0);
}
static void scan_ports(DmxOut *o) {   /* (the plugin's mutex held) */
    int n = 2;
    o->pinfo[0][0] = o->pinfo[1][0] = 0; o->pftdi[0] = o->pftdi[1] = 0;
    snprintf(o->ports[0], 128, "Auto"); snprintf(o->ports[1], 128, "Off");
    const char *dev = getenv("DMX_DEV");   /* (tests: a folder standing in for /dev) */
    if (!dev) dev = "/dev";
    DIR *d = opendir(dev);
    if (d) {
        struct dirent *e;
        char found[MAXPORTS][128]; int nf = 0;
        while ((e = readdir(d)) && nf < MAXPORTS - 3)
            if (!strncmp(e->d_name, "ttyUSB", 6) || !strncmp(e->d_name, "ttyACM", 6)) snprintf(found[nf++], 128, "%.100s/%.26s", dev, e->d_name);
        closedir(d);
        for (int a = 0; a < nf; a++) for (int b = a + 1; b < nf; b++) if (strcmp(found[b], found[a]) < 0) { char t[128]; memcpy(t, found[a], 128); memcpy(found[a], found[b], 128); memcpy(found[b], t, 128); }
        for (int a = 0; a < nf; a++) { memcpy(o->ports[n], found[a], 128); o->pftdi[n] = usb_info(strrchr(found[a], '/') + 1, o->pinfo[n], 64); n++; }
        for (int a = 2; a < n; a++) for (int b = a + 1; b < n; b++)   /* (FTDI ones first) */
            if (port_rank(o, b) < port_rank(o, a)) {
                char t[128], ti[64]; int tf = o->pftdi[a];
                memcpy(t, o->ports[a], 128); memcpy(ti, o->pinfo[a], 64);
                memcpy(o->ports[a], o->ports[b], 128); memcpy(o->pinfo[a], o->pinfo[b], 64); o->pftdi[a] = o->pftdi[b];
                memcpy(o->ports[b], t, 128); memcpy(o->pinfo[b], ti, 64); o->pftdi[b] = tf;
            }
    }
    const char *extra = getenv("DMX_PORT");   /* (tests: a file stands in for the box) */
    if (extra && *extra && n < MAXPORTS) { snprintf(o->ports[n], 128, "%s", extra); o->pinfo[n][0] = 0; o->pftdi[n] = 0; n++; }
    o->nports = n;
    o->port = 0;
    for (int i = 0; i < n; i++) if (!strcmp(o->ports[i], o->port_name)) o->port = i;
    if (o->port == 0 && strcmp(o->port_name, "Auto")) {   /* the saved one isn't there now: keep its name */
        if (n < MAXPORTS) { memcpy(o->ports[n], o->port_name, 128); snprintf(o->pinfo[n], 64, "not plugged in"); o->pftdi[n] = 0; o->port = n; o->nports = ++n; }
    }
    o->ports_at = dmx_now();
}

/* ---- the bus ------------------------------------------------------------------------------------------------- */
static const char *bus_path(char *buf, int max, const char *ext) {
    const char *env = getenv("DMX_SHM");
    if (env) snprintf(buf, (size_t)max, "%s%s", env, ext);
    else if (access("/dev/shm", W_OK) == 0) snprintf(buf, (size_t)max, "/dev/shm/other-things-dmx%s", ext);
    else snprintf(buf, (size_t)max, "/tmp/other-things-dmx%s", ext);
    return buf;
}
static void bus_attach(DmxOut *o) {
    static volatile uint32_t next_id = 0;
    char p[320];
    o->slot = -1; o->lockfd = -1; o->fd = -1;
    o->id = ((uint32_t)getpid() << 8) ^ (__sync_add_and_fetch(&next_id, 1) & 0xff) ^ ((uint32_t)(dmx_now() * 1000) << 20);
    if (!o->id) o->id = 1;
    const int f = open(bus_path(p, sizeof p, ""), O_RDWR | O_CREAT, 0666);
    if (f < 0) return;
    if (ftruncate(f, (off_t)sizeof(DmxBus)) == 0) {
        void *m = mmap(NULL, sizeof(DmxBus), PROT_READ | PROT_WRITE, MAP_SHARED, f, 0);
        if (m != MAP_FAILED) o->bus = (DmxBus *)m;
    }
    close(f);
    if (!o->bus) return;
    if (o->bus->magic != BUS_MAGIC) o->bus->magic = BUS_MAGIC;
    const double t = dmx_now();
    for (int k = 0; k < BUS_SLOTS && o->slot < 0; k++) {   /* a free slot, or one whose owner went quiet */
        const uint32_t was = o->bus->slot[k].id;
        if ((was == 0 || t - o->bus->slot[k].beat > 5 || t < o->bus->slot[k].beat - 1) && __sync_bool_compare_and_swap(&o->bus->slot[k].id, was, o->id)) {
            memset(o->bus->slot[k].v, 0, NCH);
            o->bus->slot[k].beat = t;
            o->slot = k;
        }
    }
}
static void bus_detach(DmxOut *o) {
    if (o->fd >= 0) { close(o->fd); o->fd = -1; }
    if (o->lockfd >= 0) { close(o->lockfd); o->lockfd = -1; }   /* (the lock goes: the next plugin takes the box) */
    if (o->bus) {
        if (o->slot >= 0) { memset(o->bus->slot[o->slot].v, 0, NCH); __sync_bool_compare_and_swap(&o->bus->slot[o->slot].id, o->id, 0); }
        munmap((void *)o->bus, sizeof(DmxBus));
        o->bus = NULL;
    }
}
static void dmx_out_init(DmxOut *o) {   /* (port_name set first) */
    o->fd = -1; o->lockfd = -1; o->box_open = -1;
    find_log(o);
    scan_ports(o);
    bus_attach(o);
}
/* (mutex held) the port this plugin wants now ("" none) and the found ports as text */
static void dmx_want(DmxOut *o, char *want, char *ports, int pmax) {
    want[0] = 0;
    if (dmx_now() - o->ports_at > 2) scan_ports(o);
    /* Auto: the first FTDI port (every Enttec is FTDI), else a ttyUSB one; never an ACM one (the MPC's own
     * devices may be ACM) */
    if (!strcmp(o->port_name, "Auto")) { for (int i = 2; i < o->nports && !want[0]; i++) if (port_rank(o, i) <= 2) memcpy(want, o->ports[i], 128); }
    else if (strcmp(o->port_name, "Off")) snprintf(want, 128, "%s", o->port_name);
    ports[0] = 0;
    for (int i = 2, n = 0; i < o->nports; i++)
        n += snprintf(ports + n, (size_t)(pmax - n), "%s%s [%s]", n ? ", " : "", o->ports[i], o->pinfo[i][0] ? o->pinfo[i] : "?");
}
/* (no mutex) publish this plugin's layer; the box's owner sends every plugin's layers merged (into sent; else sent =
 * the layer); st: the status line. who: the plugin's name for the log. */
static void dmx_io(DmxOut *o, const char *who, const char *want, int box, const char *ports, const unsigned char *layer,
                   unsigned char *sent, char *st, int stmax, unsigned nnotes, unsigned *notes_logged) {
    const double t = dmx_now();
    if (o->bus && o->slot >= 0) {
        if (o->bus->slot[o->slot].id != o->id) {   /* (taken from us after a long stall: find another) */
            o->slot = -1;
            for (int k = 0; k < BUS_SLOTS && o->slot < 0; k++) {
                const uint32_t was = o->bus->slot[k].id;
                if ((was == 0 || t - o->bus->slot[k].beat > 5) && __sync_bool_compare_and_swap(&o->bus->slot[k].id, was, o->id)) o->slot = k;
            }
        }
        if (o->slot >= 0) { memcpy(o->bus->slot[o->slot].v, layer, NCH); __sync_synchronize(); o->bus->slot[o->slot].beat = t; }
    }
    memcpy(sent, layer, NCH);
    if (strcmp(ports, o->seen)) { snprintf(o->seen, sizeof o->seen, "%s", ports); dmx_log(o, "%s: serial ports: %s", who, ports[0] ? ports : "none"); }
    /* the box: whoever holds the lock (a plugin with its port Off never takes it) */
    if (!want[0] && o->lockfd >= 0) { if (o->fd >= 0) { close(o->fd); o->fd = -1; } close(o->lockfd); o->lockfd = -1; o->owner = 0; }
    if (want[0] && o->lockfd < 0 && t - o->lock_at > 1) {
        o->lock_at = t;
        char p[320];
        const int lf = open(bus_path(p, sizeof p, ".lock"), O_RDWR | O_CREAT, 0666);
        if (lf >= 0 && flock(lf, LOCK_EX | LOCK_NB) == 0) { o->lockfd = lf; o->owner = 1; o->retry = 0; dmx_log(o, "%s: has the DMX box", who); }
        else if (lf >= 0) close(lf);
        if (!o->bus) { o->owner = 1; }   /* (no bus: alone) */
    }
    if (want[0] && !o->owner) {
        snprintf(st, (size_t)stmax, "Sharing the box: another DMX plugin sends (this one's lights go with it)");
        return;
    }
    if (o->bus && o->owner) {   /* everyone's layers, highest takes precedence */
        for (int k = 0; k < BUS_SLOTS; k++) {
            if (!o->bus->slot[k].id || k == o->slot || t - o->bus->slot[k].beat > 1) continue;
            const unsigned char *v = o->bus->slot[k].v;
            for (int c = 0; c < NCH; c++) if (v[c] > sent[c]) sent[c] = v[c];
        }
    }
    st[0] = 0;
    if (o->fd >= 0 && (strcmp(want, o->open_name) || box != o->box_open)) { close(o->fd); o->fd = -1; o->retry = 0; }
    if (o->fd < 0 && want[0] && t - o->retry > 2) {   /* (plugged back in: picked up again) */
        o->retry = t;
        o->fd = serial_open(want, 0);
        if (o->fd < 0) dmx_log(o, "open %s failed: %s", want, strerror(errno));
        else {
            memcpy(o->open_name, want, 128); o->box_open = box;
            o->kind = box == 2 ? 1 : 0;
            if (box == 0) { o->kind = ask_pro(o->fd) || ask_pro(o->fd) ? 0 : 1; dmx_log(o, "%s: %s", want, o->kind ? "no answer to the USB Pro question: Open DMX" : "a DMX USB Pro answered"); }
            if (o->kind == 1) { close(o->fd); o->fd = serial_open(want, 1); if (o->fd < 0) dmx_log(o, "reopen %s for Open DMX failed: %s", want, strerror(errno)); }
            if (o->fd >= 0) dmx_log(o, "%s: sending to %s as %s (%s)", who, want, KINDS[o->kind], serial_note);
        }
    }
    if (o->fd >= 0 && !send_frame(o->fd, o->kind, sent)) { dmx_log(o, "write to %s failed: %s", o->open_name, strerror(errno)); close(o->fd); o->fd = -1; o->retry = t; snprintf(st, (size_t)stmax, "%s stopped answering (unplugged?). Trying again...", o->open_name); }
    else if (o->fd >= 0) snprintf(st, (size_t)stmax, "Sending to %s (%s)", o->open_name, KINDS[o->kind]);
    else if (!strcmp(o->port_name, "Off")) snprintf(st, (size_t)stmax, "Output off");
    else if (!want[0]) snprintf(st, (size_t)stmax, "No Enttec found. Ports: %.150s", ports[0] ? ports : "none");
    else snprintf(st, (size_t)stmax, "Could not open %s", want);
    if (break_note == 0 || break_note == 1) { dmx_log(o, "DMX break: %s", break_note ? "the driver's (TIOCSBRK ok)" : "TIOCSBRK failed, slow-byte break"); break_note = 2; }
    if (strcmp(st, o->logged) || nnotes / 50 != *notes_logged / 50) {
        snprintf(o->logged, sizeof o->logged, "%s", st);
        *notes_logged = nnotes;
        dmx_log(o, "%s: %s; notes received %u; out 1-8: %d %d %d %d %d %d %d %d", who, st, nnotes, sent[0], sent[1], sent[2], sent[3], sent[4], sent[5], sent[6], sent[7]);
    }
}

/* ---- Hue Cycle (both plugins): the colours turn round the wheel by themselves, one turn per so many bars, locked to
 * the sequence's beat while it plays (free at its tempo when stopped) ---------------------------------------------- */
typedef struct { double samplePos, sampleRate, nanoSeconds, ppqPos, tempo, barStartPos, cycleStartPos, cycleEndPos;
                 int32_t timeSigNumerator, timeSigDenominator, smpteOffset, smpteFrameRate, samplesToNextClock, flags; } VstTimeInfo;
enum { audioMasterGetTime = 7, kVstTransportPlaying = 1 << 1, kVstPpqPosValid = 1 << 9, kVstTempoValid = 1 << 10 };
static const char *const CYCLES[] = {"Off", "1/4 Bar", "1/2 Bar", "1 Bar", "2 Bars", "4 Bars", "8 Bars", "16 Bars", "32 Bars"};
static const float CYCLE_BARS[] = {0, 0.25f, 0.5f, 1, 2, 4, 8, 16, 32};
static void cycle_run(audioMasterCallback m, AEffect *e, int n, float fs, int opt, volatile float *phase) {
    if (opt <= 0 || opt > 8) { *phase = 0; return; }
    const VstTimeInfo *ti = m ? (const VstTimeInfo *)m(e, audioMasterGetTime, 0, kVstPpqPosValid | kVstTempoValid, NULL, 0) : NULL;
    const double beats = CYCLE_BARS[opt] * 4;
    if (ti && (ti->flags & kVstTransportPlaying) && (ti->flags & kVstPpqPosValid)) {
        double p = fmod(ti->ppqPos / beats, 1.0);
        if (p < 0) p += 1;
        *phase = (float)p;
        return;
    }
    const double tempo = ti && (ti->flags & kVstTempoValid) && ti->tempo > 1 ? ti->tempo : 120;
    const double p = *phase + n * tempo / 60.0 / (fs > 1000 ? fs : 44100) / beats;
    *phase = (float)(p - floor(p));
}
#endif
