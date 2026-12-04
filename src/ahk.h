#ifndef FANCY_AHK_H
#define FANCY_AHK_H
#include <stddef.h>
#include <wchar.h>
#include "config.h"

/* Runs the [autohotkey] block on an AutoHotkey_H thread inside Fancy. Call on the
 * tray thread. An unchanged script keeps running; an empty one stops it. If a new
 * script fails to load, the previous one is started again and 0 is returned with
 * the error. A script that loads returns 1, with its first load warning in error
 * (empty if none); the warning is returned again while that script runs. A load takes
 * milliseconds, or up to ten seconds if AutoHotkey_H gives up on it after two. */
int ahk_apply(const wchar_t *dll_path, const char *script, size_t size, unsigned first_line, char error[ERROR_LIMIT]);
/* Closes the script so its OnExit functions run, as when AutoHotkey exits. */
void ahk_stop(void);
#endif
