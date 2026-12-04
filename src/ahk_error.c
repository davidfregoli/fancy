#include "ahk_error.h"
#include <stdio.h>
#include <string.h>

/* Copies up to the end of the line, without a trailing CR, and truncates to fit. */
static void copy_line(char *out, size_t capacity, const char *from, const char *end) {
    const char *stop = memchr(from, '\n', (size_t)(end - from));
    if (!stop) stop = end;
    if (stop > from && stop[-1] == '\r') --stop;
    size_t n = (size_t)(stop - from);
    if (n >= capacity) n = capacity - 1;
    memcpy(out, from, n);
    out[n] = 0;
}

void ahk_error_describe(const char *report, size_t size, unsigned first_line, char error[ERROR_LIMIT]) {
    char text[2048], message[ERROR_LIMIT], detail[ERROR_LIMIT] = "";
    if (size >= sizeof text) size = sizeof text - 1;
    memcpy(text, report, size);
    text[size] = 0;
    const char *end = text + size, *arrow = strstr(text, ") : ==> ");
    unsigned script_line = 0;
    if (arrow) {
        const char *digits = arrow;
        while (digits > text && digits[-1] >= '0' && digits[-1] <= '9') --digits;
        if (digits < arrow && digits > text && digits[-1] == '(')
            for (const char *p = digits; p < arrow && script_line < 100000; ++p) script_line = script_line * 10 + (unsigned)(*p - '0');
    }
    if (!script_line) {
        snprintf(error, ERROR_LIMIT, "Line %u: AutoHotkey could not load the [autohotkey] block", first_line - 1);
        return;
    }
    copy_line(message, sizeof message, arrow + 8, end);
    const char *specifically = strstr(arrow, "Specifically: ");
    if (specifically) copy_line(detail, sizeof detail, specifically + 14, end);
    /* Errors in the prologue cannot come from the user's text; point at the header. */
    unsigned line = script_line > AHK_PROLOGUE_LINES ? first_line + script_line - 1 - AHK_PROLOGUE_LINES : first_line - 1;
    /* Precisions keep the longest result inside ERROR_LIMIT. */
    if (*detail) snprintf(error, ERROR_LIMIT, "Line %u: AutoHotkey: %.150s Specifically: %.60s", line, message, detail);
    else snprintf(error, ERROR_LIMIT, "Line %u: AutoHotkey: %.220s", line, message);
}
