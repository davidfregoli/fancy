#ifndef FANCY_HS80_H
#define FANCY_HS80_H

int hs80_start(void);
/* Safe to call at any time; 0 leaves the headset's own timer unchanged. */
void hs80_set_sleep_minutes(unsigned minutes);
void hs80_devices_changed(void);
/* Call on the tray thread. A short wheel click then sends Ctrl+` instead of
 * play/pause; the setting survives stop and start. */
void hs80_set_tap_shortcut(int enabled);
void hs80_stop(void);

#endif
