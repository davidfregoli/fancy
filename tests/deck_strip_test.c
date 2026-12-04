#include "deck_strip.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { BLACK = 0, WHITE = 0xFFFFFF, BLUE = 0x1E6BFF, GREEN = 0x22C55E, ORANGE = 0xFF8A00, YELLOW = 0xFFD60A,
       RED = 0xFF3030, DARK_PURPLE = 0x5E17A8, LIGHT_PURPLE = 0xC9A0FF, LIGHT_BLUE = 0x7CCBFF };
static unsigned char bgr[STRIP_PIXEL_BYTES], jpeg[2033], report[STRIP_REPORT_SIZE];

/* The column is filled in color from the bottom edge up to exactly height rows. */
static void assert_column(unsigned x, unsigned height, unsigned color) {
    for (unsigned y = 0; y < STRIP_HEIGHT; ++y) {
        const unsigned char *p = bgr + y * STRIP_STRIDE + x * 3;
        unsigned rgb = (unsigned)p[2] << 16 | (unsigned)p[1] << 8 | p[0];
        assert(rgb == (y >= STRIP_HEIGHT - height ? color : BLACK));
    }
}
/* All four charts are the same 198 columns, right after their slot's first two. */
static void assert_slot(unsigned slot, unsigned height, unsigned color) {
    for (unsigned x = 2; x < 200; ++x) assert_column(slot * 200 + x, height, color);
}
/* Every frame has white borders between the charts, and none outside them. */
static void render(const StripHistory *history) {
    memset(bgr, 0xaa, sizeof bgr); /* Rendering must replace the whole previous frame. */
    strip_render(history, bgr);
    for (unsigned i = 0; i < 2; ++i) {
        assert_column(i, 0, BLACK);
        for (unsigned slot = 1; slot < 4; ++slot) assert_column(slot * 200 + i, 100, WHITE);
    }
}
/* Every sample holds the same levels, so each slot is a flat area. */
static void render_flat(unsigned fan, unsigned gpu, unsigned vram, unsigned ram) {
    StripHistory history;
    for (unsigned i = 0; i < STRIP_SAMPLES; ++i) history.samples[i] = (StripLevels){fan, gpu, vram, ram};
    render(&history);
}

static void test_fan_step(void) {
    for (unsigned preset = 0; preset < 5; ++preset) assert(strip_fan_step(preset, 5) == preset + 1);
    assert(strip_fan_step(0, 0) == 0 && strip_fan_step(5, 5) == 0);
    assert(strip_fan_step(0, 1) == 5);
    assert(strip_fan_step(0, 3) == 2 && strip_fan_step(1, 3) == 4 && strip_fan_step(2, 3) == 5);
    assert(strip_fan_step(0, 16) == 1 && strip_fan_step(15, 16) == 5);
}

static void test_history(void) {
    StripHistory history = {0};
    for (unsigned i = 1; i <= STRIP_SAMPLES + 2; ++i) {
        StripLevels latest = {0, i, 0, 0};
        strip_history_add(&history, &latest);
    }
    /* The two oldest samples have dropped off; order is oldest first. */
    assert(history.samples[0].gpu == 3);
    assert(history.samples[STRIP_SAMPLES - 1].gpu == STRIP_SAMPLES + 2);
}

static void test_flat_areas(void) {
    StripHistory empty = {0};
    render(&empty);
    for (unsigned slot = 0; slot < 4; ++slot) assert_slot(slot, 0, BLACK);

    /* Each slot keeps its own level and colour, right up to the slot boundary. */
    render_flat(3, 37, 1, 99);
    assert_slot(0, 60, ORANGE);
    assert_slot(1, 37, DARK_PURPLE);
    assert_slot(2, 1, LIGHT_PURPLE);
    assert_slot(3, 99, LIGHT_BLUE);

    /* Five presets climb in 20% increments, in the agreed colours. */
    const unsigned colors[] = {BLUE, GREEN, ORANGE, YELLOW, RED};
    for (unsigned step = 1; step <= 5; ++step) {
        render_flat(step, 100, 100, 100);
        assert_slot(0, step * 20, colors[step - 1]);
    }
    render_flat(0, 0, 0, 0);
    assert_slot(0, 0, BLACK);
}

static void test_lines_between_samples(void) {
    StripHistory history = {0};
    StripLevels low = {1, 0, 100, 40}, high = {5, 100, 0, 40};
    strip_history_add(&history, &low);
    strip_history_add(&history, &high);
    render(&history);
    /* The newest sample lands exactly on each slot's right edge, joined by a straight line. */
    for (unsigned i = 0; i < 5; ++i) {
        assert_column(195 + i, 20 + (i + 1) * 16, RED);
        assert_column(395 + i, (i + 1) * 20, DARK_PURPLE);
        assert_column(595 + i, 100 - (i + 1) * 20, LIGHT_PURPLE);
        assert_column(795 + i, 40, LIGHT_BLUE);
    }
    /* The segment before rises from the empty start to the older sample. */
    assert_column(194, 20, BLUE);
    assert_column(394, 0, BLACK);
    assert_column(594, 100, LIGHT_PURPLE);
    assert_column(794, 40, LIGHT_BLUE);

    /* Stepping down slopes in the taller preset's colour, then settles on the lower one. */
    strip_history_add(&history, &low);
    render(&history);
    assert_column(195, 100 - 16, RED);
    assert_column(199, 20, RED);
    strip_history_add(&history, &low);
    render(&history);
    assert_column(199, 20, BLUE);
}

/* Older samples scroll left by one segment for each new sample. */
static void test_scrolling(void) {
    StripHistory history = {0};
    StripLevels spike = {0, 80, 0, 0}, idle = {0};
    strip_history_add(&history, &spike);
    render(&history);
    assert_column(399, 80, DARK_PURPLE);
    strip_history_add(&history, &idle);
    render(&history);
    assert_column(399, 0, BLACK);
    assert_column(394, 80, DARK_PURPLE);
}

static void test_reports(void) {
    for (size_t i = 0; i < sizeof jpeg; ++i) jpeg[i] = (unsigned char)(i * 31 + 1);
    const size_t sizes[] = {1, 1016, 1017, 2032, 2033};
    for (size_t s = 0; s < sizeof sizes / sizeof *sizes; ++s) {
        size_t size = sizes[s], total = 0;
        unsigned index = 0;
        for (size_t carried; (carried = strip_report(jpeg, size, index, report)); ++index) {
            assert(report[0] == 2 && report[1] == 11 && report[2] == 0);
            assert((size_t)(report[4] | report[5] << 8) == carried);
            assert((unsigned)(report[6] | report[7] << 8) == index);
            assert(report[3] == (total + carried == size));
            assert(!memcmp(report + 8, jpeg + total, carried));
            for (size_t i = 8 + carried; i < sizeof report; ++i) assert(report[i] == 0);
            total += carried;
        }
        assert(total == size && index == (size + 1015) / 1016);
    }
}

int main(void) {
    test_fan_step();
    test_history();
    test_flat_areas();
    test_lines_between_samples();
    test_scrolling();
    test_reports();
    puts("Area charts, colors, fan steps and report framing passed.");
    return 0;
}
