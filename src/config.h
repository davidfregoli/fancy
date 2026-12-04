#ifndef FANCY_CONFIG_H
#define FANCY_CONFIG_H
#include <stddef.h>
#define CONFIG_LIMIT 8192
#define PRESET_LIMIT 16
#define NAME_LIMIT 48
#define ERROR_LIMIT 256
typedef struct { char name[NAME_LIMIT]; unsigned percent[2]; } Preset;
/* Modifier bits match Win32 MOD_*; key is ASCII, F1..F24, Plus or Minus. */
enum { KEY_PLUS = 0x100, KEY_MINUS, KEY_F1 = 0x110 };
typedef struct { unsigned modifiers, key; } Hotkey;
typedef struct {
    Hotkey increase, decrease, switch_input;
    Preset presets[PRESET_LIMIT];
    unsigned count, initial;
    unsigned headset_sleep_minutes; /* 1..90, or 0 when fancy.cfg does not set it. */
    /* Everything after an [autohotkey] header, which must be the last section.
     * script_size is 0 when the block is absent or blank; script_line is the
     * fancy.cfg line number of the block's first line. */
    char script[CONFIG_LIMIT + 1];
    unsigned script_size, script_line;
} Config;
int config_parse(const char *text, size_t size, Config *out, char error[ERROR_LIMIT]);
int preset_find(const Config *config, const char *name);
unsigned preset_step(unsigned current, unsigned count, int direction);
unsigned pwm_byte(unsigned percent);
#endif

