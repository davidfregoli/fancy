#ifndef FANCY_DECK_H
#define FANCY_DECK_H

int deck_start(void);
/* Safe to call at any time. Takes the zero-based active preset; count 0 means none. */
void deck_set_fan(unsigned preset, unsigned count);
void deck_devices_changed(void);
/* Blanks the strip, so a stale reading cannot pass for a live one. */
void deck_stop(void);

#endif
