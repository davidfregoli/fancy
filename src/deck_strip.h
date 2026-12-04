#ifndef FANCY_DECK_STRIP_H
#define FANCY_DECK_STRIP_H
#include <stddef.h>

/* The Stream Deck+ touch strip: what to draw and how to frame it for USB. */
enum {
    STRIP_WIDTH = 800,
    STRIP_HEIGHT = 100,
    STRIP_STRIDE = STRIP_WIDTH * 3,
    STRIP_PIXEL_BYTES = STRIP_STRIDE * STRIP_HEIGHT,
    STRIP_SAMPLES = 41,
    STRIP_REPORT_SIZE = 1024
};
/* fan is the active preset's step, 1..5, or 0 for none; the others are whole percentages, 0..100. */
typedef struct { unsigned fan, gpu, vram, ram; } StripLevels;
/* Oldest first. */
typedef struct { StripLevels samples[STRIP_SAMPLES]; } StripHistory;

/* Step for a zero-based preset. Five presets use 1..5. Count 0 gives 0. */
unsigned strip_fan_step(unsigned preset, unsigned count);
void strip_history_add(StripHistory *history, const StripLevels *latest);
/* Draws a top-down 24-bit BGR frame of STRIP_PIXEL_BYTES. */
void strip_render(const StripHistory *history, unsigned char *bgr);
/* Fills one output report and returns the image bytes it carries, 0 past the end. */
size_t strip_report(const unsigned char *jpeg, size_t size, unsigned index, unsigned char report[STRIP_REPORT_SIZE]);
#endif
