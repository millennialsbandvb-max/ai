/* direct_midi.h: connects only the MIDI Captain (not the MPC's panel or Midi Through) and reads its CCs.
 *   gcc -shared -fPIC -o libfakeseqdm.so fake_seq_dm.c && gcc -o dmt dm_test.c -L. -lfakeseqdm -ldl -lpthread \
 *     -Wl,-rpath,$PWD && ./dmt */
#include <stdio.h>
#include "../direct_midi.h"
extern int connects[16][2], nconnects;
void fake_cc(int ch, int cc, int v);
int main(void) {
    int fails = 0;
    unsigned pos = 0xffffffffu;
    unsigned char m[3];
    dm_read(&pos, m);
    usleep(100000);
    printf("connected: %d", nconnects);
    for (int i = 0; i < nconnects; i++) printf(" [%d:%d]", connects[i][0], connects[i][1]);
    printf("\n");
    if (nconnects != 1 || connects[0][0] != 24) fails++;
    fake_cc(0, 107, 127);
    usleep(50000);
    if (!dm_read(&pos, m) || m[0] != 0xb0 || m[1] != 107 || m[2] != 127) { fails++; printf("CC not read\n"); }
    else printf("read: %02x %d %d\n", m[0], m[1], m[2]);
    if (dm_read(&pos, m)) fails++;
    printf("%s\n", fails ? "FAILED" : "PASSED");
    return fails != 0;
}
