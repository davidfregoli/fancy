#include "config.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) ++s;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    return s;
}
static int same(const char *a, const char *b) {
    while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { ++a; ++b; }
    return !*a && !*b;
}
static int name_valid(const char *s) {
    size_t n = strlen(s);
    if (!n || n >= NAME_LIMIT) return 0;
    for (size_t i = 0; i < n; ++i)
        if (!isalnum((unsigned char)s[i]) && s[i] != '_' && s[i] != '-') return 0;
    return 1;
}
static int hotkey_parse(char *s, Hotkey *out, int switch_input) {
    Hotkey h = {0};
    for (;;) {
        char *next = strchr(s, '+');
        if (next) *next++ = 0;
        s = trim(s);
        unsigned bit = same(s, "Ctrl") ? 2u : same(s, "Alt") ? 1u :
                       same(s, "Shift") ? 4u : same(s, "Win") ? 8u : 0u;
        if (bit) {
            if (h.key || (h.modifiers & bit)) return 0;
            h.modifiers |= bit;
        } else {
            if (h.key || next) return 0;
            if (same(s, "Plus")) h.key = KEY_PLUS;
            else if (same(s, "Minus")) h.key = KEY_MINUS;
            else if (strlen(s) == 1 && isalnum((unsigned char)*s)) h.key = (unsigned)toupper((unsigned char)*s);
            else if (toupper((unsigned char)*s) == 'F' && isdigit((unsigned char)s[1])) {
                char *end;
                unsigned long n = strtoul(s + 1, &end, 10);
                if (*end || n < 1 || n > 24 || n == 12) return 0; /* F12 reserved by Windows. */
                h.key = KEY_F1 + (unsigned)n - 1;
            } else return 0;
        }
        if (!next) break;
        s = next;
    }
    if (!h.key || (!h.modifiers && !(switch_input && h.key >= KEY_F1))) return 0;
    if (switch_input && (h.key == KEY_PLUS || h.key == KEY_MINUS)) return 0;
    *out = h;
    return 1;
}
static int pair_parse(char *s, unsigned value[2]) {
    for (unsigned i = 0; i < 2; ++i) {
        s = trim(s);
        if (!isdigit((unsigned char)*s)) return 0;
        char *end;
        unsigned long n = strtoul(s, &end, 10);
        if (n > 100) return 0;
        value[i] = (unsigned)n;
        s = trim(end);
        if (i == 0) { if (*s++ != ',') return 0; }
        else if (*s) return 0;
    }
    return 1;
}
static int minutes_parse(const char *s, unsigned *out) {
    if (!isdigit((unsigned char)*s)) return 0;
    char *end;
    unsigned long n = strtoul(s, &end, 10);
    if (*end || n < 1 || n > 90) return 0;
    *out = (unsigned)n;
    return 1;
}
int preset_find(const Config *c, const char *name) {
    for (unsigned i = 0; i < c->count; ++i) if (!strcmp(c->presets[i].name, name)) return (int)i;
    return -1;
}
unsigned preset_step(unsigned current, unsigned count, int direction) {
    if (!count) return 0;
    if (current >= count) current = count - 1;
    if (direction > 0 && current + 1 < count) return current + 1;
    if (direction < 0 && current) return current - 1;
    return current;
}
unsigned pwm_byte(unsigned percent) { return percent * 255u / 100u; }
int config_parse(const char *text, size_t size, Config *out, char error[ERROR_LIMIT]) {
    Config c = {0};
    char buffer[CONFIG_LIMIT + 1], initial[NAME_LIMIT] = {0};
    unsigned line_number = 0, section = 0, seen = 0, sections = 0;
    const char *why = "Invalid config";
    if (size > CONFIG_LIMIT || memchr(text, 0, size)) { snprintf(error, ERROR_LIMIT, "Config is too large or contains NUL bytes"); return 0; }
    memcpy(buffer, text, size); buffer[size] = 0;
    char *line = buffer;
    if (size >= 3 && !memcmp(line, "\xef\xbb\xbf", 3)) line += 3;
    while (line) {
        ++line_number;
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        char *comment = strpbrk(line, ";#");
        if (comment) *comment = 0;
        char *s = trim(line);
        if (!*s) { line = next; continue; }
        if (*s == '[') {
            if (!strcmp(s, "[autohotkey]")) {
                /* The rest of the file is AutoHotkey script, copied verbatim. */
                size_t offset = next ? (size_t)(next - buffer) : size, blank = offset;
                while (blank < size && isspace((unsigned char)text[blank])) ++blank;
                if (blank < size) {
                    memcpy(c.script, text + offset, size - offset);
                    c.script_size = (unsigned)(size - offset);
                }
                c.script_line = line_number + 1;
                break;
            }
            if (!strcmp(s, "[app]")) section = 1;
            else if (!strcmp(s, "[presets]")) section = 2;
            else { why = "Unknown section"; goto fail; }
            if (sections & section) { why = "Duplicate section"; goto fail; }
            sections |= section;
        } else {
            char *eq = strchr(s, '=');
            if (!eq || !section) { why = "Expected key = value inside a section"; goto fail; }
            *eq++ = 0;
            char *key = trim(s), *value = trim(eq);
            if (section == 1) {
                unsigned bit = !strcmp(key, "increase") ? 1 : !strcmp(key, "decrease") ? 2 : !strcmp(key, "initial") ? 4 :
                               !strcmp(key, "headset_sleep_minutes") ? 8 : !strcmp(key, "switch_input") ? 16 : 0;
                if (!bit || (seen & bit)) { why = "Unknown or duplicate app setting"; goto fail; }
                seen |= bit;
                if (bit == 16) {
                    if (!hotkey_parse(value, &c.switch_input, 1)) { why = "Invalid switch_input hotkey (use F3 or a modified letter, digit or function key)"; goto fail; }
                } else if (bit == 8) {
                    if (!minutes_parse(value, &c.headset_sleep_minutes)) { why = "headset_sleep_minutes must be a whole number from 1 to 90"; goto fail; }
                } else if (bit == 4) {
                    if (!name_valid(value)) { why = "Invalid initial preset name"; goto fail; }
                    strcpy(initial, value);
                } else if (!hotkey_parse(value, bit == 1 ? &c.increase : &c.decrease, 0)) {
                    why = "Invalid hotkey (use Ctrl+Alt+Plus / Minus, a letter, or F1-F24 except F12)"; goto fail;
                }
            } else {
                if (c.count == PRESET_LIMIT || !name_valid(key) || preset_find(&c, key) >= 0) { why = "Too many presets, invalid name, or duplicate preset"; goto fail; }
                Preset *p = &c.presets[c.count];
                strcpy(p->name, key);
                if (!pair_parse(value, p->percent)) { why = "Each preset needs two whole percentages from 0 to 100"; goto fail; }
                /* A step labelled increase must never lower either fan. */
                if (c.count && (p->percent[0] < c.presets[c.count - 1].percent[0] || p->percent[1] < c.presets[c.count - 1].percent[1])) {
                    why = "Presets must be ordered from lower to higher speed for both fans"; goto fail;
                }
                ++c.count;
            }
        }
        line = next;
    }
    /* headset_sleep_minutes is optional, so configs from older installs still load. */
    if ((seen & 7) != 7 || !c.count) { why = "Missing hotkeys, initial setting, or presets"; goto fail; }
    if (c.increase.key == c.decrease.key && c.increase.modifiers == c.decrease.modifiers) { why = "Increase and decrease hotkeys must differ"; goto fail; }
    if (c.switch_input.key &&
        ((c.switch_input.key == c.increase.key && c.switch_input.modifiers == c.increase.modifiers) ||
         (c.switch_input.key == c.decrease.key && c.switch_input.modifiers == c.decrease.modifiers))) {
        why = "The input switch and fan hotkeys must differ"; goto fail;
    }
    int index = preset_find(&c, initial);
    if (index < 0) { why = "Initial preset does not exist"; goto fail; }
    c.initial = (unsigned)index;
    *out = c; error[0] = 0;
    return 1;
fail:
    snprintf(error, ERROR_LIMIT, "Line %u: %s", line_number, why);
    return 0;
}
