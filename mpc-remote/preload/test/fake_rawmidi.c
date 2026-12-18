#include <string.h>
#include <sys/types.h>
static const unsigned char *next; static long nlen;
void fake_feed(const unsigned char *b, long n) { next = b; nlen = n; }
ssize_t snd_rawmidi_read(void *h, void *buf, size_t size) { (void)h; memcpy(buf, next, (size_t)nlen); (void)size; return nlen; }
