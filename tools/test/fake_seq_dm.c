/* a stand-in alsa-lib sequencer for dm_test.c: the MPC's panel (client 20), Midi Through (14), a MIDI Captain (24) */
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef struct { int client; } CI;
typedef struct { int client, port; } PI;
static const struct { int c; const char *name; unsigned cap; } CL[] = {
    {14, "Midi Through", 0x63}, {20, "MPC Live II", 0x63}, {24, "MIDI Captain STD", 0x63}};
int connects[16][2], nconnects;
static unsigned char ev[28]; static int pending;
void fake_cc(int ch, int cc, int v) { memset(ev, 0, 28); ev[0] = 10; ev[16] = (unsigned char)ch; uint32_t p = (uint32_t)cc; int32_t val = v; memcpy(ev + 20, &p, 4); memcpy(ev + 24, &val, 4); pending = 1; }
int snd_seq_open(void **s, const char *n, int a, int b) { (void)n; (void)a; (void)b; *s = (void *)1; return 0; }
int snd_seq_set_client_name(void *s, const char *n) { (void)s; (void)n; return 0; }
int snd_seq_create_simple_port(void *s, const char *n, unsigned c, unsigned t) { (void)s; (void)n; (void)c; (void)t; return 0; }
int snd_seq_client_id(void *s) { (void)s; return 130; }
int snd_seq_connect_from(void *s, int my, int c, int p) { (void)s; (void)my; if (nconnects < 16) { connects[nconnects][0] = c; connects[nconnects][1] = p; nconnects++; } return 0; }
int snd_seq_event_input(void *s, void **e) { (void)s; if (!pending) return -11; pending = 0; *e = ev; return 1; }
int snd_seq_client_info_malloc(CI **p) { *p = calloc(1, sizeof **p); return 0; }
void snd_seq_client_info_set_client(CI *i, int c) { i->client = c; }
int snd_seq_client_info_get_client(const CI *i) { return i->client; }
const char *snd_seq_client_info_get_name(CI *i) { for (unsigned k = 0; k < 3; k++) if (CL[k].c == i->client) return CL[k].name; return ""; }
int snd_seq_query_next_client(void *s, CI *i) { (void)s; for (unsigned k = 0; k < 3; k++) if (CL[k].c > i->client) { i->client = CL[k].c; return 0; } return -1; }
int snd_seq_port_info_malloc(PI **p) { *p = calloc(1, sizeof **p); return 0; }
void snd_seq_port_info_set_client(PI *i, int c) { i->client = c; }
void snd_seq_port_info_set_port(PI *i, int p) { i->port = p; }
int snd_seq_port_info_get_port(const PI *i) { return i->port; }
unsigned snd_seq_port_info_get_capability(const PI *i) { for (unsigned k = 0; k < 3; k++) if (CL[k].c == i->client) return CL[k].cap; return 0; }
int snd_seq_query_next_port(void *s, PI *i) { (void)s; if (i->port < 0) { i->port = 0; return 0; } return -1; }
