/* A plugin using direct_midi.h is loaded, reads (starting the thread), is closed like JUCE does when MPC deletes a
 * track; the program carries on while the thread keeps running. Before RTLD_NODELETE this crashed (fw311r).
 *   gcc -shared -fPIC -o libfakeseqdm.so fake_seq_dm.c
 *   gcc -shared -fPIC -o dmplug.so dm_unload_test.c -DPLUG -ldl -lpthread
 *   gcc -o dmu dm_unload_test.c -L. -lfakeseqdm -ldl -lpthread -Wl,-rpath,$PWD && ./dmu ./dmplug.so */
#ifdef PLUG
#include "../direct_midi.h"
int plug_read(void) { unsigned pos = 0xffffffffu; unsigned char m[3]; return dm_read(&pos, m) + (dm_state == 1 ? 10 : 0); }
#else
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
void fake_cc(int ch, int cc, int v);
int main(int argc, char **argv) {
    for (int round = 0; round < 3; round++) {
        void *h = dlopen(argc > 1 ? argv[1] : "./dmplug.so", RTLD_NOW);
        if (!h) { printf("FAIL dlopen %s\n", dlerror()); return 1; }
        int (*rd)(void) = (int (*)(void))dlsym(h, "plug_read");
        int r = rd();
        if (round == 0 && r != 10) { printf("FAIL thread not started (%d)\n", r); return 1; }
        dlclose(h);   /* MPC deleting the track */
        for (int i = 0; i < 10; i++) { fake_cc(0, 107, 127); usleep(300000); }   /* the thread rescans + reads */
    }
    printf("PASS: plugin closed 3 times, thread kept running\n");
    return 0;
}
#endif
