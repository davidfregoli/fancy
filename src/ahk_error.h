#ifndef FANCY_AHK_ERROR_H
#define FANCY_AHK_ERROR_H
#include <stddef.h>
#include "config.h"

/* Wrapped around the [autohotkey] block so nothing opens a dialog while it loads.
 * Load errors are found while lines are read, so #ErrorStdOut must come first.
 * Warnings are found after the whole script is read, so the closing #Warn
 * overrides any #Warn in the script. Fancy reads both streams. */
#define AHK_PROLOGUE "#ErrorStdOut UTF-8-RAW\n"
#define AHK_PROLOGUE_LINES 1u
#define AHK_EPILOGUE "\n#Warn All, StdOut\n"

/* Turns AutoHotkey's report, "<file> (<line>) : ==> <message>" with an optional
 * "Specifically: <text>" line, into a fancy.cfg error or warning. first_line is
 * the fancy.cfg line number of the block's first line. */
void ahk_error_describe(const char *report, size_t size, unsigned first_line, char error[ERROR_LIMIT]);
#endif
