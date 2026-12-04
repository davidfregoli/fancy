#include <string.h>
#include "deck_strip.h"

enum { SLOTS = 4, SLOT_WIDTH = STRIP_WIDTH / SLOTS, SEGMENT_WIDTH = SLOT_WIDTH / (STRIP_SAMPLES - 1),
       BORDER_WIDTH = 2, FAN_STEPS = 5, FAN_STEP_PERCENT = 100 / FAN_STEPS,
       HEADER_SIZE = 8, CHUNK_SIZE = STRIP_REPORT_SIZE - HEADER_SIZE,
       OUTPUT_REPORT = 2, FULL_STRIP_IMAGE = 11 };
typedef struct { unsigned char b, g, r; } Color;
static const Color fan_colors[FAN_STEPS + 1] = {
    {0, 0, 0},      /* no active preset */
    {255, 107, 30}, /* blue */
    {94, 197, 34},  /* green */
    {0, 138, 255},  /* orange */
    {10, 214, 255}, /* yellow */
    {48, 48, 255}   /* red */
};
static const Color dark_purple = {168, 23, 94}, light_purple = {255, 160, 201}, light_blue = {255, 203, 124};
static const Color white = {255, 255, 255};

unsigned strip_fan_step(unsigned preset, unsigned count) {
    if (preset >= count) return 0;
    return ((preset + 1) * FAN_STEPS + count - 1) / count;
}

void strip_history_add(StripHistory *history, const StripLevels *latest) {
    memmove(history->samples, history->samples + 1, sizeof history->samples - sizeof *history->samples);
    history->samples[STRIP_SAMPLES - 1] = *latest;
}

/* A line joins neighbouring samples and the area beneath it is filled. Step runs
 * from 1 to SEGMENT_WIDTH, so a segment's last column shows the newer sample exactly. */
static void fill_column(unsigned char *bgr, unsigned x, unsigned older, unsigned newer, unsigned step, Color color) {
    unsigned percent = (older * (SEGMENT_WIDTH - step) + newer * step) / SEGMENT_WIDTH;
    for (unsigned row = STRIP_HEIGHT - percent * STRIP_HEIGHT / 100; row < STRIP_HEIGHT; ++row)
        memcpy(bgr + row * STRIP_STRIDE + x * sizeof color, &color, sizeof color);
}

/* Every slot starts with a border's width, kept dark in the first slot so all four
 * charts match. A border this wide at an even x also fills exactly one column of
 * the JPEG's half-resolution colour, which limits tinting from its neighbours. */
void strip_render(const StripHistory *history, unsigned char *bgr) {
    memset(bgr, 0, STRIP_PIXEL_BYTES);
    for (unsigned slot = 1; slot < SLOTS; ++slot)
        for (unsigned i = 0; i < BORDER_WIDTH; ++i) fill_column(bgr, slot * SLOT_WIDTH + i, 100, 100, 1, white);
    for (unsigned x = BORDER_WIDTH; x < SLOT_WIDTH; ++x) {
        const StripLevels *older = &history->samples[x / SEGMENT_WIDTH], *newer = older + 1;
        unsigned step = x % SEGMENT_WIDTH + 1;
        /* A change of preset slopes in the colour of the taller one. */
        unsigned taller = older->fan > newer->fan ? older->fan : newer->fan;
        fill_column(bgr, x, older->fan * FAN_STEP_PERCENT, newer->fan * FAN_STEP_PERCENT, step, fan_colors[taller]);
        fill_column(bgr, x + SLOT_WIDTH, older->gpu, newer->gpu, step, dark_purple);
        fill_column(bgr, x + 2 * SLOT_WIDTH, older->vram, newer->vram, step, light_purple);
        fill_column(bgr, x + 3 * SLOT_WIDTH, older->ram, newer->ram, step, light_blue);
    }
}

size_t strip_report(const unsigned char *jpeg, size_t size, unsigned index, unsigned char report[STRIP_REPORT_SIZE]) {
    size_t offset = (size_t)index * CHUNK_SIZE;
    if (offset >= size) return 0;
    size_t chunk = size - offset < CHUNK_SIZE ? size - offset : CHUNK_SIZE;
    memset(report, 0, STRIP_REPORT_SIZE);
    report[0] = OUTPUT_REPORT;
    report[1] = FULL_STRIP_IMAGE;
    report[3] = offset + chunk == size;
    report[4] = (unsigned char)chunk;
    report[5] = (unsigned char)(chunk >> 8);
    report[6] = (unsigned char)index;
    report[7] = (unsigned char)(index >> 8);
    memcpy(report + HEADER_SIZE, jpeg + offset, chunk);
    return chunk;
}
