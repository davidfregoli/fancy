#include "config.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *base = "[app]\nincrease=Ctrl+Alt+Plus\ndecrease=Ctrl+Alt+Minus\ninitial=40_70\n[presets]\n40_70=40,70\n60_80=60,80\n100=100,100\n";
static void reject(const char *text) {
    Config c, old;
    char error[ERROR_LIMIT];
    memset(&c, 0x5a, sizeof c); old = c;
    assert(!config_parse(text, strlen(text), &c, error));
    assert(error[0]);
    assert(!memcmp(&c, &old, sizeof c)); /* Invalid reloads must be atomic. */
}
int main(void) {
    Config c; char error[ERROR_LIMIT], text[CONFIG_LIMIT + 32];
    assert(config_parse(base, strlen(base), &c, error));
    assert(c.count == 3 && c.initial == 0);
    assert(c.increase.key == KEY_PLUS && c.increase.modifiers == 3);
    assert(c.decrease.key == KEY_MINUS && c.decrease.modifiers == 3);
    assert(c.presets[1].percent[0] == 60 && c.presets[1].percent[1] == 80);
    assert(preset_step(0, 3, -1) == 0 && preset_step(2, 3, 1) == 2);
    assert(preset_step(0, 3, 1) == 1 && preset_step(2, 3, -1) == 1);
    assert(pwm_byte(40) == 102 && pwm_byte(70) == 178 && pwm_byte(100) == 255);
    snprintf(text, sizeof text, "\xef\xbb\xbf; comment\r\n%s", base);
    assert(config_parse(text, strlen(text), &c, error));
    const char *bad[] = {"", "[app]\nwrong=1", "[app]\nincrease=Ctrl+Alt+F12", "[app]\nincrease=Ctrl++Plus",
        "[app]\nincrease=Ctrl+Ctrl+Plus", "[app]\nincrease=Plus", "[app]\ninitial=bad name"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) reject(bad[i]);
    const char *tails[] = {"other=101,100", "other=-1,100", "other=100,70", "other=nan,100", "other=100,100junk", "other=100,", "other=100,100,100", "100=100,100", "[presets]"};
    for (size_t i = 0; i < sizeof tails / sizeof *tails; ++i) { snprintf(text, sizeof text, "%s%s\n", base, tails[i]); reject(text); }
    strcpy(text, base); *strstr(text, "initial=40_70") = '#'; reject(text);
    memset(text, 'x', CONFIG_LIMIT + 1); text[CONFIG_LIMIT + 1] = 0; reject(text);
    assert(!config_parse("a\0b", 3, &c, error));
    assert(config_parse(base, strlen(base), &c, error) && c.headset_sleep_minutes == 0);
    const struct { const char *value; unsigned minutes; } minutes[] = {{"1", 1}, {"90", 90}, {"60 ; one hour", 60}};
    for (size_t i = 0; i < sizeof minutes / sizeof *minutes; ++i) {
        snprintf(text, sizeof text, "[app]\nheadset_sleep_minutes = %s\n%s", minutes[i].value, base + 6);
        assert(config_parse(text, strlen(text), &c, error) && c.headset_sleep_minutes == minutes[i].minutes);
    }
    const char *bad_minutes[] = {"", "0", "91", "120", "-1", "+5", "60.5", "1e1", "60min", "sixty", "0x10", "6 0", "4294967356", "99999999999999999999"};
    for (size_t i = 0; i < sizeof bad_minutes / sizeof *bad_minutes; ++i) {
        snprintf(text, sizeof text, "[app]\nheadset_sleep_minutes = %s\n%s", bad_minutes[i], base + 6);
        reject(text);
    }
    snprintf(text, sizeof text, "[app]\nheadset_sleep_minutes=60\nheadset_sleep_minutes=60\n%s", base + 6); reject(text);

    assert(!c.switch_input.key);
    snprintf(text, sizeof text, "[app]\nswitch_input = F3\n%s", base + 6);
    assert(config_parse(text, strlen(text), &c, error));
    assert(c.switch_input.key == KEY_F1 + 2 && c.switch_input.modifiers == 0);
    snprintf(text, sizeof text, "[app]\nswitch_input=Ctrl+Shift+S\n%s", base + 6);
    assert(config_parse(text, strlen(text), &c, error) && c.switch_input.key == 'S' && c.switch_input.modifiers == 6);
    const char *bad_switch[] = {"F12", "A", "Ctrl+Alt+Plus", "F3\nswitch_input=F4"};
    for (unsigned i = 0; i < sizeof bad_switch / sizeof *bad_switch; ++i) {
        snprintf(text, sizeof text, "[app]\nswitch_input=%s\n%s", bad_switch[i], base + 6); reject(text);
    }
    snprintf(text, sizeof text, "[app]\nswitch_input=Ctrl+F3\nincrease=Ctrl+F3\n%s", strstr(base, "decrease=")); reject(text);

    /* [autohotkey] ends the INI part; the rest is passed on verbatim, # and ; included. */
    assert(config_parse(base, strlen(base), &c, error) && c.script_size == 0 && c.script_line == 0);
    const char *script = "$F1::Send \"#^{Left}\" ; desktop\r\n[app]\nx := false\n";
    snprintf(text, sizeof text, "%s[autohotkey] ; remaps\n%s", base, script);
    assert(config_parse(text, strlen(text), &c, error));
    assert(c.script_size == strlen(script) && !strcmp(c.script, script) && c.script_line == 10);
    assert(c.count == 3 && c.increase.key == KEY_PLUS);
    snprintf(text, sizeof text, "\xef\xbb\xbf%s[autohotkey]\r\n#c::\n", base);
    assert(config_parse(text, strlen(text), &c, error) && !strcmp(c.script, "#c::\n") && c.script_line == 10);
    const char *blank[] = {"[autohotkey]", "[autohotkey]\n", "[autohotkey]\n \r\n\t\n"};
    for (size_t i = 0; i < sizeof blank / sizeof *blank; ++i) {
        snprintf(text, sizeof text, "%s%s", base, blank[i]);
        assert(config_parse(text, strlen(text), &c, error) && c.script_size == 0 && !c.script[0]);
    }
    /* Anything after the header is script, so a misplaced header loses the presets. */
    snprintf(text, sizeof text, "[autohotkey]\n%s", base); reject(text);
    strcpy(text, base); strcat(text, "[AutoHotkey]\n"); reject(text);
    memset(text, ' ', CONFIG_LIMIT); memcpy(text, base, strlen(base)); memcpy(text + strlen(base), "[autohotkey]\nF1::F2", 19);
    text[CONFIG_LIMIT] = 0;
    assert(config_parse(text, CONFIG_LIMIT, &c, error) && c.script_size == CONFIG_LIMIT - strlen(base) - 13);
    puts("Config validation, atomic rejection, preset stepping and PWM conversion passed.");
    return 0;
}
