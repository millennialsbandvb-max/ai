/* drive_ok.h: is /media/<x> a drive to write our files on (logs, saves)? Writable, and not a microcontroller's
 * CircuitPython drive: the user's MIDI Captain shows up as a USB drive (CIRCUITPY) when plugged into the MPC, and the
 * looper's transport log landed on it (Dec 2026). Writing there wears its small flash and makes CircuitPython restart
 * the controller's program (auto-reload on a file change). */
#ifndef DRIVE_OK_H
#define DRIVE_OK_H
#include <stdio.h>
#include <string.h>
#include <unistd.h>
static int drive_ok(const char *path) {
    if (access(path, W_OK)) return 0;
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (strstr(base, "CIRCUITPY")) return 0;
    char p[512];
    static const char *const marks[] = {"boot_out.txt", "code.py", "main.py", "code.txt", NULL};
    for (int i = 0; marks[i]; i++) {
        snprintf(p, sizeof p, "%s/%s", path, marks[i]);
        if (access(p, F_OK) == 0) return 0;
    }
    return 1;
}
#endif
