#ifndef FANCY_USAGE_H
#define FANCY_USAGE_H

/* GPU and VRAM need counters that may be unavailable; they then read 0.
 * GPU load is a rate over the time since the previous sample, so leave a full
 * update interval between usage_open and the first usage_read. */
void usage_open(void);
void usage_read(unsigned *gpu, unsigned *vram, unsigned *ram);
void usage_close(void);
#endif
