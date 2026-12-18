/* extmidi.c: the panel ring (MPC Looper follows MPC buttons) and the plugins ring stay apart.
 *   gcc -shared -fPIC -o libfake.so fake_rawmidi.c && gcc -o t panel_test.c ../extmidi.c -L. -lfake -ldl -Wl,-rpath,$PWD && ./t */
#include <stdio.h>
#include <sys/types.h>
typedef struct _snd_rawmidi snd_rawmidi_t;
void fake_feed(const unsigned char *b, long n);
ssize_t snd_rawmidi_read(snd_rawmidi_t *h, void *buf, size_t size);
void extmidi_panel(snd_rawmidi_t *in);
int mpc_panel_midi_read(unsigned *pos, unsigned char msg[3]);
int mpc_ext_midi_read(unsigned *pos, unsigned char msg[3]);
int main(void) {
    unsigned pp = 0xffffffffu, ep = 0xffffffffu; unsigned char m[3], buf[64]; int fails = 0, n;
    mpc_panel_midi_read(&pp, m); mpc_ext_midi_read(&ep, m);
    snd_rawmidi_t *panel = (snd_rawmidi_t *)0x1000, *usb = (snd_rawmidi_t *)0x2000;
    extmidi_panel(panel);
    /* panel: note on, running-status release, pad pressure (dropped), a CC */
    static const unsigned char pb[] = {0x90, 0x49, 0x7f, 0x49, 0x00, 0xa0, 0x24, 0x40, 0xb0, 0x51, 0x7f};
    fake_feed(pb, sizeof pb); snd_rawmidi_read(panel, buf, sizeof buf);
    static const unsigned char want[3][3] = {{0x90, 0x49, 0x7f}, {0x90, 0x49, 0x00}, {0xb0, 0x51, 0x7f}};
    for (n = 0; mpc_panel_midi_read(&pp, m); n++) if (n > 2 || m[0] != want[n][0] || m[1] != want[n][1] || m[2] != want[n][2]) fails++;
    if (n != 3) fails++;
    printf("panel ring: %d messages (want 3)\n", n);
    if (mpc_ext_midi_read(&ep, m)) { fails++; printf("panel leaked into the plugins' ring\n"); }
    /* a USB controller: its CC goes to the plugins' ring, not the panel's */
    static const unsigned char ub[] = {0xc4, 0x05, 0xb4, 0x6a, 0x7f};   /* a Program Change (not copied: MPC's own), a CC */
    fake_feed(ub, sizeof ub); snd_rawmidi_read(usb, buf, sizeof buf);
    if (!mpc_ext_midi_read(&ep, m) || m[0] != 0xb4 || m[1] != 0x6a) { fails++; printf("controller CC missing\n"); }
    if (mpc_panel_midi_read(&pp, m)) { fails++; printf("controller leaked into the panel ring\n"); }
    printf("%s\n", fails ? "FAILED" : "PASSED"); return fails != 0;
}
