/* SPDX-License-Identifier: GPL-3.0-only */
/* RAGANA's update screen on the FM-1 (the mockups extra_UPDATE, extra_UPDATE_WAIT), drawn straight to the panel
 * (lcd.c) in the firmware's own type (m2k_fonts.h, the small size's glyphs at any scale), in RAGANA's colours: bone,
 * gold, dim. The app area's 143 sectors of 4 KB (0x04000..0x93000) stand as a grid of cells, dim outlines that fill
 * gold as the update loader writes them, the sector being written blinking; UPDATE over them on the left, how far in
 * gold on the right, under them the sectors written (or a word for the state). While the loader waits for an
 * installer (also after a power cut in the middle of a write) the grid gives way to UPDATE MODE, a gold arrow down
 * and WAITING FOR USB, the arrow's foot blinking.
 *
 * The app draws it while it stages the loader (platform.c, ota_show: the panel is already set up); the update
 * loader while it writes (loader.c, after its own lcd_init). It calls lcd.c and nothing else, and keeps everything in
 * RAM: in the loader the flash's XIP is off. If the panel does not answer (lcd.c counted a timeout) it draws nothing
 * more, so the update itself never waits on the screen.
 *
 *   us_begin(right)        the frame: UPDATE, the grid to come (right: the version, not shown: the mockup has none)
 *   us_wait()              waiting for an installer: UPDATE MODE, the arrow, WAITING FOR USB
 *   us_check()             an installer came: the grid back, 0 %, CHECKING (the package's head and key)
 *   us_write(n, total)     n of total sectors written (n going back: a new pass, the cells after it cleared)
 *   us_done()              written: 100 %, every cell gold, DONE
 *   us_stop(a, b, word)    it stopped: the cursor off, a box with a (gold) and b, word under the grid
 *   us_bottom(l, r)        l gold on the top right (how far), r under the grid (each only if it changed)
 *   us_box(a, b)           two lines in a box over the grid (us_unbox() takes it away)
 *   us_tick(ms)            the cursor's blink, the arrow's foot, called often
 * Between two sectors the loader redraws a cell or two and, when the number changes, the number: about a
 * millisecond, with no read outstanding. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-const-variable"
#include "m2k_fonts.h"
#pragma GCC diagnostic pop

#define US_BONE 0xEF19u                     /* RAGANA's palette in RGB565: (232,224,204) (212,167,44) (107,94,74) */
#define US_GOLD 0xD525u
#define US_DIM 0x6AE9u
#define US_BG 0x0000u
#define US_SW(c) ((uint16_t)((c) >> 8 | (c) << 8))   /* lcd_blit takes the panel's byte order, lcd_fill swaps itself */
#define US_COLS 13u
#define US_ROWS 11u
#define US_N (US_COLS * US_ROWS)             /* 143 = (0x93000 - 0x4000) / 0x1000 */
#define US_CELL 12u
#define US_PITCH 14u
#define US_X0 29u                            /* 29 .. 208 across */
#define US_Y0 42u                            /* 42 .. 193 down */
#define US_X1 (US_X0 + (US_COLS - 1u) * US_PITCH + US_CELL)
#define US_BOX_R0 4u                         /* the box covers rows 4..6 */
#define US_BOX_R1 6u
#define US_TOP_Y 4u                          /* how far: gold, 3 times, its right edge at 230 */
#define US_BOT_Y 204u                        /* under the grid: bone, twice, centred */

enum { US_IDLE, US_WAIT, US_WRITE, US_DONE };
enum { UC_TO_COME, UC_DONE, UC_CURSOR };

static struct {
    uint8_t ok, mode, boxed, blink;
    uint16_t done, lw, rw;                   /* lw, rw: the widths of the two texts as drawn */
    uint32_t t;
    char l[8], r[20];
} us;
static uint16_t us_px[15u * 21u];           /* one glyph (up to 3 times) or one cell, as the panel takes it */

static uint32_t us_glyph(uint32_t c)
{
    if (c >= 'a' && c <= 'z')
        c -= 32u;
    return c < 32u || c > 95u ? 0u : c - 32u;
}

static uint32_t us_text_w(const char *s, uint32_t z)
{
    uint32_t w = 0;
    for (; *s; s++)
        w += (F_S_W[us_glyph((uint8_t)*s)] / 2u + 1u) * z;
    return w ? w - z : 0u;
}

/* the type's native glyphs (7 rows, a byte each) drawn z times over, a glyph a transfer */
static void us_text(uint32_t x, uint32_t y, const char *s, uint32_t z, uint16_t ink)
{
    if (!us.ok)
        return;
    for (; *s; s++) {
        uint32_t g = us_glyph((uint8_t)*s), w = F_S_W[g] / 2u * z, h = 7u * z, i, j;
        const uint8_t *b = F_S_BITS + F_S_OFF[g];
        if (x + w > 240u || w * h > sizeof us_px / sizeof us_px[0])
            return;
        lcd_sync();                                       /* the last glyph may still be going out of us_px */
        for (j = 0; j < h; j++)
            for (i = 0; i < w; i++)
                us_px[j * w + i] = b[j / z] >> (7u - i / z) & 1u ? US_SW(ink) : US_BG;
        lcd_blit(x, y, w, h, us_px);
        x += w + z;
    }
}

static void us_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    if (us.ok)
        lcd_fill(x, y, w, h, c);
}

static void us_text_c(uint32_t y, const char *s, uint32_t z, uint16_t ink)
{
    us_text(120u - us_text_w(s, z) / 2u, y, s, z, ink);
}

static void us_cell(uint32_t c, uint32_t kind)
{
    uint32_t x, y, r = c / US_COLS;
    uint16_t ink = kind == UC_TO_COME ? US_SW(US_DIM) : US_SW(US_GOLD);
    if (!us.ok || c >= US_N || us.mode == US_WAIT || (us.boxed && r >= US_BOX_R0 && r <= US_BOX_R1))
        return;
    lcd_sync();
    for (y = 0; y < US_CELL; y++)
        for (x = 0; x < US_CELL; x++) {
            uint32_t edge = !x || !y || x == US_CELL - 1u || y == US_CELL - 1u;
            us_px[y * US_CELL + x] = kind == UC_DONE || edge ? ink : US_BG;
        }
    lcd_blit(US_X0 + c % US_COLS * US_PITCH, US_Y0 + r * US_PITCH, US_CELL, US_CELL, us_px);
}

static uint32_t us_kind(uint32_t c) { return c < us.done ? UC_DONE : UC_TO_COME; }

static int us_same(char *had, const char *s, uint32_t n)       /* (and keeps s, cut to n - 1) */
{
    uint32_t i;
    for (i = 0; i + 1u < n && s[i] && had[i] == s[i]; i++)
        ;
    if ((i + 1u == n || !s[i]) && !had[i])
        return 1;
    for (i = 0; i + 1u < n && s[i]; i++)
        had[i] = s[i];
    had[i] = 0;
    return 0;
}

static void us_bottom(const char *l, const char *r)
{
    if (!us_same(us.l, l ? l : "", sizeof us.l)) {
        us_rect(230u - us.lw, US_TOP_Y, us.lw, 21, US_BG);
        us.lw = (uint16_t)us_text_w(us.l, 3u);
        if (us.mode != US_WAIT)
            us_text(230u - us.lw, US_TOP_Y, us.l, 3u, US_GOLD);
    }
    if (!us_same(us.r, r ? r : "", sizeof us.r)) {
        us_rect(120u - us.rw / 2u, US_BOT_Y, us.rw + 1u, 14, US_BG);
        us.rw = (uint16_t)us_text_w(us.r, 2u);
        if (us.mode != US_WAIT)
            us_text_c(US_BOT_Y, us.r, 2u, US_BONE);
    }
}

static void us_box(const char *a, const char *b)
{
    uint32_t y0 = US_Y0 + US_BOX_R0 * US_PITCH - 1u, h = (US_BOX_R1 - US_BOX_R0) * US_PITCH + US_CELL + 2u;
    us.boxed = 1;
    us_rect(4, y0, 232, h, US_GOLD);                      /* across the panel: a line of 19 fits twice over */
    us_rect(5, y0 + 1u, 230, h - 2u, US_BG);
    us_text_c(y0 + 5u, a, 2u, US_GOLD);
    if (us_text_w(b, 2u) <= 226u)
        us_text_c(y0 + 23u, b, 2u, US_BONE);
    else
        us_text_c(y0 + 27u, b, 1u, US_BONE);
}

static void us_unbox(void)
{
    uint32_t c;
    if (!us.boxed)
        return;
    us.boxed = 0;
    us_rect(4, US_Y0 + US_BOX_R0 * US_PITCH - 1u, 232, (US_BOX_R1 - US_BOX_R0) * US_PITCH + US_CELL + 2u, US_BG);
    for (c = US_BOX_R0 * US_COLS; c < (US_BOX_R1 + 1u) * US_COLS; c++)
        us_cell(c, us_kind(c));
}

/* the grid's page: UPDATE, how far, the cells, the line under them */
static void us_frame(void)
{
    uint32_t c;
    us_rect(0, 0, 240, 240, US_BG);
    us_text(10, 9, "UPDATE", 2u, US_BONE);
    for (c = 0; c < US_N; c++)
        us_cell(c, us_kind(c));
    us.lw = (uint16_t)us_text_w(us.l, 3u);
    us_text(230u - us.lw, US_TOP_Y, us.l, 3u, US_GOLD);
    us.rw = (uint16_t)us_text_w(us.r, 2u);
    us_text_c(US_BOT_Y, us.r, 2u, US_BONE);
}

static void us_begin(const char *right)
{
    (void)right;
    us.mode = US_IDLE; us.boxed = 0; us.done = 0; us.blink = 0;
    us.lw = us.rw = 0; us.l[0] = us.r[0] = 0;
    us_frame();
}

/* waiting: the arrow's foot gold or dim (us_tick) */
static void us_foot(void)
{
    us_rect(90, 172, 61, 5, us.blink ? US_DIM : US_GOLD);
}

static void us_wait(void)
{
    uint32_t i;
    us.mode = US_WAIT; us.boxed = 0; us.blink = 0;
    us_rect(0, 0, 240, 240, US_BG);
    us_text_c(68, "UPDATE MODE", 2u, US_BONE);
    us_rect(112, 96, 18, 44, US_GOLD);                    /* the arrow: a shaft, a head narrowing to a point */
    for (i = 0; i < 26u; i++)
        us_rect(96u + i, 140u + i, 52u - 2u * i, 1, US_GOLD);
    us_foot();
    us_text_c(188, "WAITING FOR USB", 2u, US_DIM);
}

static void us_pct(uint32_t n, uint32_t total, const char *word)
{
    char t[5];
    uint32_t p = total ? n * 100u / total : 0u, k = 0;
    if (p >= 100u) t[k++] = '1';
    if (p >= 10u) t[k++] = (char)('0' + p / 10u % 10u);
    t[k++] = (char)('0' + p % 10u);
    t[k++] = '%';
    t[k] = 0;
    us_bottom(t, word);
}

static void us_leave_wait(void)
{
    if (us.mode != US_WAIT)
        return;
    us.mode = US_IDLE;
    us_frame();
}

static void us_check(void)
{
    us_leave_wait();
    us_unbox();
    us_bottom("0%", "CHECKING");
}

/* "n/total" */
static char *us_num(char *o, uint32_t v)
{
    char d[6];
    uint32_t k = 0;
    do d[k++] = (char)('0' + v % 10u); while ((v /= 10u) && k < sizeof d);
    while (k) *o++ = d[--k];
    *o = 0;
    return o;
}

static void us_write(uint32_t n, uint32_t total)
{
    uint32_t c;
    char o[16];
    if (n > US_N)
        n = US_N;
    if (us.mode != US_WRITE) {
        us_leave_wait();
        us_unbox();
        us.mode = US_WRITE;
    }
    if (n < us.done) {                                    /* a pass again: from n on, to come */
        for (c = n; c < US_N; c++)
            us_cell(c, UC_TO_COME);
        us.done = (uint16_t)n;
    }
    for (c = us.done; c < n; c++)
        us_cell(c, UC_DONE);
    us.done = (uint16_t)n;
    if (n < US_N)
        us_cell(n, UC_CURSOR);
    us.blink = 0;
    {
        char *e = us_num(o, n);
        *e++ = '/';
        us_num(e, total);
    }
    us_pct(n, total, o);
}

static void us_done(void)
{
    uint32_t c;
    us_leave_wait();
    us_unbox();
    us.mode = US_DONE;
    for (c = us.done; c < US_N; c++)
        us_cell(c, UC_DONE);
    us.done = US_N;
    us_bottom("100%", "DONE");
}

static void us_stop(const char *a, const char *b, const char *word)
{
    if (us.mode == US_WRITE && us.done < US_N)
        us_cell(us.done, UC_TO_COME);
    us_leave_wait();
    us.mode = US_IDLE;
    us_box(a, b);
    us_bottom(us.l, word);
}

static void us_tick(uint32_t ms)
{
    if (!us.ok || ms - us.t < (us.mode == US_WAIT ? 400u : 180u))
        return;
    us.t = ms;
    if (us.mode == US_WRITE && us.done < US_N) {          /* the cursor blinks where the loader writes */
        us.blink ^= 1u;
        us_cell(us.done, us.blink ? UC_TO_COME : UC_CURSOR);
    } else if (us.mode == US_WAIT) {                      /* the arrow's foot blinks */
        us.blink ^= 1u;
        us_foot();
    }
}
