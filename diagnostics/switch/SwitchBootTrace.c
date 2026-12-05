/* Boot progress after arm_vm_init on the real-device framebuffer trace (SwitchBootMark.h). Debug kernels only, and only
 * once switch_diag_vm_done attached the mapped framebuffer in a trace build: until then every call returns at once.
 * Row y 320 holds one 16x16 cell per point at x 16 + 40 * point, under the early stages' row at y 280.
 */
#include <stdint.h>
#include "SwitchBootMark.h"
#include "SwitchDiag.h"
#include "SwitchDiagDisplay.h"
#include "SwitchDiagHud.h"

#if DEVELOPMENT || DEBUG
#define LABEL_Y 300u
#define CELL_Y  320u
#define MARK_Y  344u
#define STEP_Y  368u
#define LINE_CHARACTERS 100u

static const char *const point_text[SWITCH_BOOT_POINT_COUNT] = {
#define SWITCH_BOOT_POINT_TEXT(name, text) text,
    SWITCH_BOOT_POINTS(SWITCH_BOOT_POINT_TEXT)
#undef SWITCH_BOOT_POINT_TEXT
};

static volatile uint32_t *pixels;
static uint32_t reached, failed, steps, last_point;
static char last_note[LINE_CHARACTERS + 1];
static unsigned drawing;

static void draw_cell(unsigned point)
{
    const unsigned left = 16 + 40 * point;
    const int done = ((reached | failed) >> point) & 1;
    const uint32_t fill = (failed >> point) & 1 ? SWITCH_RED : SWITCH_GREEN;
    for (unsigned dx = 0; dx < 16; ++dx) {
        for (unsigned dy = 0; dy < 16; ++dy) {
            const int edge = dx == 0 || dy == 0 || dx == 15 || dy == 15;
            switch_diag_pixel(pixels, left + dx, CELL_Y + dy, done ? fill : edge ? SWITCH_WHITE : SWITCH_BACKGROUND);
        }
    }
}

static void draw_line(unsigned y, const char *prefix, const char *body, uint32_t colour)
{
    char text[LINE_CHARACTERS + 1];
    unsigned n = 0;
    for (; prefix[n] && n < LINE_CHARACTERS; ++n)
        text[n] = prefix[n];
    for (unsigned i = 0; body[i] && n < LINE_CHARACTERS; ++i)
        text[n++] = body[i];
    text[n] = 0;
    for (unsigned row = y; row < y + 20; ++row) {
        for (unsigned x = 16; x < 1264; ++x)
            switch_diag_pixel(pixels, x, row, SWITCH_BACKGROUND);
    }
    (void)switch_diag_text(pixels, 16, y, 704, text, LINE_CHARACTERS + 1, colour);
}

static void draw_steps(void)
{
    char counter[11] = "00000000: ";
    for (unsigned i = 0; i < 8; ++i)
        counter[i] = "0123456789ABCDEF"[(steps >> (28 - 4 * i)) & 15];
    draw_line(STEP_Y, counter, last_note, SWITCH_WHITE);
}

static void redraw_all(void)
{
    for (unsigned point = 0; point < SWITCH_BOOT_POINT_COUNT; ++point)
        draw_cell(point);
    const int bad = (failed >> last_point) & 1;
    draw_line(MARK_Y, bad ? "FAILED: " : "REACHED: ", point_text[last_point], bad ? SWITCH_RED : SWITCH_GREEN);
    draw_steps();
}

/* Redraws everything each time, so a console that painted over part of the screen cannot leave a stale cell. Called from
 * arm_init onward, before the cpu's interrupt-mask accounting is in use: it masks IRQ and FIQ itself. The framebuffer is
 * mapped uncached; a call that arrives while another is drawing only records its bit (the next mark draws it). */
static void draw(void (*body)(void))
{
    if (!pixels || switch_diag_record.panicked)
        return;
    uint64_t daif;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3" : "=r"(daif)::"memory");
    if (!__atomic_exchange_n(&drawing, 1u, __ATOMIC_ACQUIRE)) {
        body();
        __asm__ volatile("dsb sy" ::: "memory");
        __atomic_store_n(&drawing, 0u, __ATOMIC_RELEASE);
    }
    __asm__ volatile("msr daif, %0" ::"r"(daif) : "memory");
}

static void draw_label(void)
{
    draw_line(LABEL_Y, "POST VM MARKS: GREEN REACHED / RED FAILED / OUTLINE NOT YET", "", SWITCH_WHITE);
}

static void mark(enum switch_boot_point point, int bad)
{
    if ((unsigned)point >= SWITCH_BOOT_POINT_COUNT)
        return;
    __atomic_or_fetch(bad ? &failed : &reached, UINT32_C(1) << point, __ATOMIC_RELAXED);
    __atomic_store_n(&last_point, (uint32_t)point, __ATOMIC_RELAXED);
    draw(redraw_all);
}

void switch_boot_trace_attach(volatile uint32_t *framebuffer)
{
    pixels = framebuffer;
    draw(draw_label);
    mark(SWITCH_BOOT_VM_DONE, 0);
}

void switch_boot_mark(enum switch_boot_point point)
{
    mark(point, 0);
}

void switch_boot_fail(enum switch_boot_point point)
{
    mark(point, 1);
}

void switch_boot_note(const char *text)
{
    if (!pixels)
        return;
    unsigned n = 0;
    for (; text[n] && n < LINE_CHARACTERS - 10; ++n)
        last_note[n] = text[n];
    last_note[n] = 0;
    __atomic_add_fetch(&steps, 1u, __ATOMIC_RELAXED);
    draw(draw_steps);
}
#endif
