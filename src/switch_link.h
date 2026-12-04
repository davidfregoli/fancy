#ifndef FANCY_SWITCH_LINK_H
#define FANCY_SWITCH_LINK_H
#include <windows.h>
#include <stdint.h>
#include "config.h"

enum { SWITCH_KEY = 1, SWITCH_MOVE, SWITCH_BUTTON, SWITCH_WHEEL, SWITCH_HWHEEL };
typedef struct { int32_t kind, a, b; } SwitchEvent;
typedef struct SwitchLink SwitchLink;
// directory stays valid until switch_link_free.
SwitchLink *switch_link_open(const wchar_t *directory);
int switch_link_ready(SwitchLink *link);
int switch_link_push(SwitchLink *link, SwitchEvent event);
void switch_link_cancel(SwitchLink *link);
int switch_link_done(SwitchLink *link);
void switch_link_free(SwitchLink *link, char error[ERROR_LIMIT]);
#endif
