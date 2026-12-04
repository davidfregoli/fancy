#ifndef FANCY_DECK_JPEG_H
#define FANCY_DECK_JPEG_H
#include <windows.h>

/* The strip accepts only JPEG. Call all three on one thread, which owns the COM apartment. */
BOOL deck_jpeg_open(void);
/* Returns the encoded size, or 0 if encoding failed or did not fit in capacity. */
DWORD deck_jpeg_encode(BYTE *bgr, BYTE *out, DWORD capacity);
void deck_jpeg_close(void);
#endif
