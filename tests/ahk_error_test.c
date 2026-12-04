#include "ahk_error.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *describe(const char *report, unsigned first_line) {
    static char error[ERROR_LIMIT];
    memset(error, 0x5a, sizeof error);
    ahk_error_describe(report, strlen(report), first_line, error);
    assert(memchr(error, 0, sizeof error));
    return error;
}

int main(void) {
    /* The block starts on fancy.cfg line 20; script line 2 is its first line after the prologue. */
    assert(!strcmp(describe("*THREAD1?0000000000000000#0.AHK (2) : ==> Missing \"}\"\n", 20),
                   "Line 20: AutoHotkey: Missing \"}\""));
    assert(!strcmp(describe("*THREAD1?00000001#5.AHK (7) : ==> This line does not contain a recognized action.\r\n"
                            "     Specifically: Sned \"x\"\r\n", 20),
                   "Line 25: AutoHotkey: This line does not contain a recognized action. Specifically: Sned \"x\""));
    /* Parentheses in the message must not confuse the line number. */
    assert(!strcmp(describe("Fancy (12) : ==> Call to nonexistent function (Foo).\n", 3),
                   "Line 13: AutoHotkey: Call to nonexistent function (Foo)."));
    /* An error on the prologue line, or no readable report, points at the header. */
    assert(!strcmp(describe("x (1) : ==> Bad\n", 10), "Line 9: AutoHotkey: Bad"));
    assert(!strcmp(describe("", 10), "Line 9: AutoHotkey could not load the [autohotkey] block"));
    assert(!strcmp(describe("garbage) : ==> no number\n", 10), "Line 9: AutoHotkey could not load the [autohotkey] block"));
    assert(!strcmp(describe("x () : ==> empty\n", 10), "Line 9: AutoHotkey could not load the [autohotkey] block"));
    /* Long messages are truncated, never overrun. */
    char report[3000] = "x (5) : ==> ";
    memset(report + strlen(report), 'm', 2500);
    const char *cut = describe(report, 1);
    assert(!strncmp(cut, "Line 4: AutoHotkey: mmm", 23) && strlen(cut) == 20 + 220);
    puts("AutoHotkey error reports map to fancy.cfg lines.");
    return 0;
}
