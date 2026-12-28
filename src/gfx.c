#include "gfx.h"
#include <os.h>
#include <libndls.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "font_xs.inc"
#include "font_sm.inc"
#include "font_md.inc"
#include "font_lg.inc"

uint16_t *fb;
static int cx0, cy0, cx1 = SW, cy1 = SH;

/* (not from malloc: when nTune has been loaded, and is resident, everything it needs to open must be there) */
static uint16_t screen[SW * SH] __attribute__((aligned(32)));
void gfx_init(void)
{
    fb = screen;
    lcd_init(SCR_320x240_565);
}

void gfx_end(void)
{
    lcd_init(SCR_TYPE_INVALID);
}

#include "resident.h"
bool gfx_in_os;                       /* drawing over TI-OS from a resident callback */
void gfx_present(void)
{
    if (gfx_in_os) resident_present_screen(fb);
    else lcd_blit(fb, SCR_320x240_565);
}

/* Over TI-OS a picture reaches the display from the LCD's own interrupt, at the
 * start of its next frame. */
#include "hw.h"
#include "ui.h"
void gfx_flush(void)
{
    if (!gfx_in_os || hw_irqs_are_off()) return;
    uint32_t t = hw_ms();
    while (hw_ms() - t < 40) ui_pause();
}

void gfx_clip(int x, int y, int w, int h)
{
    cx0 = x < 0 ? 0 : x;
    cy0 = y < 0 ? 0 : y;
    cx1 = x + w > SW ? SW : x + w;
    cy1 = y + h > SH ? SH : y + h;
}
void gfx_noclip(void) { cx0 = cy0 = 0; cx1 = SW; cy1 = SH; }

uint16_t mix565(uint16_t a, uint16_t b, int al)
{
    if (al <= 0) return a;
    if (al >= 256) return b;
    int ra = a >> 11, ga = (a >> 5) & 63, ba = a & 31;
    int rb = b >> 11, gb = (b >> 5) & 63, bb = b & 31;
    ra += ((rb - ra) * al) >> 8;
    ga += ((gb - ga) * al) >> 8;
    ba += ((bb - ba) * al) >> 8;
    return (uint16_t)(ra << 11 | ga << 5 | ba);
}

static inline bool inclip(int x, int y) { return x >= cx0 && x < cx1 && y >= cy0 && y < cy1; }

void put_pixel_a(int x, int y, uint16_t c, int al)
{
    if (!inclip(x, y)) return;
    uint16_t *p = fb + y * SW + x;
    *p = mix565(*p, c, al);
}

void fill_rect(int x, int y, int w, int h, uint16_t c)
{
    int x1 = x + w, y1 = y + h;
    if (x < cx0) x = cx0;
    if (y < cy0) y = cy0;
    if (x1 > cx1) x1 = cx1;
    if (y1 > cy1) y1 = cy1;
    for (int j = y; j < y1; ++j) {
        uint16_t *p = fb + j * SW;
        for (int i = x; i < x1; ++i) p[i] = c;
    }
}

void blend_rect(int x, int y, int w, int h, uint16_t c, int al)
{
    int x1 = x + w, y1 = y + h;
    if (x < cx0) x = cx0;
    if (y < cy0) y = cy0;
    if (x1 > cx1) x1 = cx1;
    if (y1 > cy1) y1 = cy1;
    for (int j = y; j < y1; ++j) {
        uint16_t *p = fb + j * SW;
        for (int i = x; i < x1; ++i) p[i] = mix565(p[i], c, al);
    }
}

/* rounded rectangle with anti-aliased corners */
static void round_impl(int x, int y, int w, int h, int r, uint16_t c, int alpha)
{
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    for (int j = 0; j < h; ++j) {
        float py = (float)j + 0.5f;
        float ccy = j < r ? (float)r : (j >= h - r ? (float)(h - r) : -1);
        for (int i = 0; i < w; ++i) {
            int a = alpha;
            float ccx = i < r ? (float)r : (i >= w - r ? (float)(w - r) : -1);
            if (ccx >= 0 && ccy >= 0) {
                float dx = (float)i + 0.5f - ccx, dy = py - ccy;
                float cov = (float)r + 0.5f - sqrtf(dx * dx + dy * dy);
                if (cov <= 0) continue;
                if (cov < 1) a = (int)((float)alpha * cov);
            }
            put_pixel_a(x + i, y + j, c, a);
        }
    }
}
void fill_round(int x, int y, int w, int h, int r, uint16_t c) { round_impl(x, y, w, h, r, c, 256); }
void blend_round(int x, int y, int w, int h, int r, uint16_t c, int alpha) { round_impl(x, y, w, h, r, c, alpha); }

/* ------------------------------------------------------------- text */
static const Glyph *glyph(const Font *f, unsigned char ch)
{
    if (ch < 0x20) ch = '?';
    return &f->g[ch - 0x20];
}

int text_width(const Font *f, const char *s)
{
    int w = 0;
    for (; *s; ++s) w += glyph(f, (unsigned char)*s)->adv;
    return w;
}

static void draw_glyph(const Font *f, const Glyph *g, int x, int y, uint16_t c)
{
    const unsigned char *b = f->bits + g->off;
    int n = 0;
    for (int j = 0; j < g->h; ++j)
        for (int i = 0; i < g->w; ++i, ++n) {
            int a = (n & 1) ? b[n >> 1] & 15 : b[n >> 1] >> 4;
            if (a) put_pixel_a(x + g->x0 + i, y + g->y0 + j, c, a * 17 + (a >> 1));
        }
}

int draw_text(const Font *f, int x, int y, const char *s, uint16_t c, int maxw)
{
    int w = text_width(f, s);
    int ell = 0;
    if (maxw > 0 && w > maxw) ell = text_width(f, "...");
    int pen = x;
    for (; *s; ++s) {
        const Glyph *g = glyph(f, (unsigned char)*s);
        if (ell && pen + g->adv > x + maxw - ell) {
            for (int k = 0; k < 3; ++k) { const Glyph *d = glyph(f, '.'); draw_glyph(f, d, pen, y, c); pen += d->adv; }
            return pen - x;
        }
        draw_glyph(f, g, pen, y, c);
        pen += g->adv;
    }
    return pen - x;
}

int draw_text_right(const Font *f, int xr, int y, const char *s, uint16_t c)
{
    int w = text_width(f, s);
    draw_text(f, xr - w, y, s, c, 0);
    return w;
}

int draw_text_center(const Font *f, int xc, int y, const char *s, uint16_t c, int maxw)
{
    int w = text_width(f, s);
    if (maxw > 0 && w > maxw) w = maxw;
    return draw_text(f, xc - w / 2, y, s, c, maxw);
}

int draw_text_wrap(const Font *f, int x, int y, int w, int maxlines, int lh, const char *s, uint16_t c)
{
    int lines = 0;
    while (*s && lines < maxlines) {
        /* longest prefix that fits, breaking at a space when possible */
        int width = 0, last_space = -1, i = 0;
        for (; s[i]; ++i) {
            int a = glyph(f, (unsigned char)s[i])->adv;
            if (width + a > w) break;
            width += a;
            if (s[i] == ' ') last_space = i;
        }
        int n = i;
        if (s[i] && last_space > 0) n = last_space;
        if (lines == maxlines - 1 && s[i]) {
            draw_text(f, x, y + lines * lh, s, c, w);
            return lines + 1;
        }
        char buf[256];
        if (n > 255) n = 255;
        memcpy(buf, s, (size_t)n);
        buf[n] = 0;
        draw_text(f, x, y + lines * lh, buf, c, 0);
        ++lines;
        s += n;
        while (*s == ' ') ++s;
    }
    return lines;
}

/* ------------------------------------------------------------- shapes */
void fill_poly16(const int *xy, int n, uint16_t c)
{
    int minx = 1 << 30, miny = 1 << 30, maxx = -(1 << 30), maxy = -(1 << 30);
    long area = 0;
    for (int i = 0; i < n; ++i) {
        int x = xy[2 * i], y = xy[2 * i + 1];
        if (x < minx) minx = x;
        if (y < miny) miny = y;
        if (x > maxx) maxx = x;
        if (y > maxy) maxy = y;
        int j = (i + 1) % n;
        area += (long)xy[2 * i] * xy[2 * j + 1] - (long)xy[2 * j] * xy[2 * i + 1];
    }
    int sgn = area < 0 ? -1 : 1;
    for (int py = miny >> 4; py <= (maxy >> 4); ++py)
        for (int px = minx >> 4; px <= (maxx >> 4); ++px) {
            int in = 0;
            for (int sy = 0; sy < 4; ++sy)
                for (int sx = 0; sx < 4; ++sx) {
                    int X = px * 16 + sx * 4 + 2, Y = py * 16 + sy * 4 + 2;
                    bool ok = true;
                    for (int i = 0; i < n && ok; ++i) {
                        int j = (i + 1) % n;
                        long e = (long)(xy[2 * j] - xy[2 * i]) * (Y - xy[2 * i + 1]) -
                                 (long)(xy[2 * j + 1] - xy[2 * i + 1]) * (X - xy[2 * i]);
                        if (e * sgn < 0) ok = false;
                    }
                    in += ok;
                }
            if (in) put_pixel_a(px, py, c, in * 16);
        }
}

void fill_circle(int cx, int cy, int r, uint16_t c)
{
    for (int y = -r - 1; y <= r + 1; ++y)
        for (int x = -r - 1; x <= r + 1; ++x) {
            float d = sqrtf((float)(x * x + y * y));
            float a = (float)r + 0.5f - d;
            if (a <= 0) continue;
            put_pixel_a(cx + x, cy + y, c, a >= 1 ? 256 : (int)(a * 256));
        }
}

/* ring of radius r: `deg` degrees filled clockwise from 12 o'clock in c, the rest in track */
void ring_arc(int cx, int cy, int r, int thick, int deg, uint16_t c, uint16_t track)
{
    for (int y = -r - 1; y <= r + 1; ++y)
        for (int x = -r - 1; x <= r + 1; ++x) {
            float d = sqrtf((float)(x * x + y * y));
            float a = 1.0f - fabsf(d - ((float)r - (float)thick / 2)) + ((float)thick / 2 - 0.5f);
            if (a <= 0) continue;
            if (a > 1) a = 1;
            float ang = atan2f((float)x, (float)-y) * 57.29578f;
            if (ang < 0) ang += 360;
            put_pixel_a(cx + x, cy + y, ang <= (float)deg ? c : track, (int)(a * 256));
        }
}

/* thick anti-aliased line as a quad (coordinates in pixels, float) */
static void line_aa(float x0, float y0, float x1, float y1, float w, uint16_t c)
{
    float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
    if (len < 0.01f) return;
    float nx = -dy / len * w / 2, ny = dx / len * w / 2;
    int p[8] = {(int)((x0 + nx) * 16), (int)((y0 + ny) * 16), (int)((x1 + nx) * 16), (int)((y1 + ny) * 16),
                (int)((x1 - nx) * 16), (int)((y1 - ny) * 16), (int)((x0 - nx) * 16), (int)((y0 - ny) * 16)};
    fill_poly16(p, 4, c);
}
static void tri(float ax, float ay, float bx, float by, float cx, float cy, uint16_t c)
{
    int p[6] = {(int)(ax * 16), (int)(ay * 16), (int)(bx * 16), (int)(by * 16), (int)(cx * 16), (int)(cy * 16)};
    fill_poly16(p, 3, c);
}
static void rectf(float x, float y, float w, float h, uint16_t c)
{
    int p[8] = {(int)(x * 16), (int)(y * 16), (int)((x + w) * 16), (int)(y * 16), (int)((x + w) * 16), (int)((y + h) * 16),
                (int)(x * 16), (int)((y + h) * 16)};
    fill_poly16(p, 4, c);
}
static void ring(float cx, float cy, float r, float w, uint16_t c)
{
    int R = (int)r + 2;
    for (int y = -R; y <= R; ++y)
        for (int x = -R; x <= R; ++x) {
            float px = (float)((int)cx + x) + 0.5f - cx, py = (float)((int)cy + y) + 0.5f - cy;
            float d = sqrtf(px * px + py * py);
            float a = w / 2 + 0.5f - fabsf(d - r);
            if (a <= 0) continue;
            put_pixel_a((int)cx + x, (int)cy + y, c, a >= 1 ? 256 : (int)(a * 256));
        }
}
static void disc(float cx, float cy, float r, uint16_t c)
{
    int R = (int)r + 2;
    for (int y = -R; y <= R; ++y)
        for (int x = -R; x <= R; ++x) {
            float px = (float)((int)cx + x) + 0.5f - cx, py = (float)((int)cy + y) + 0.5f - cy;
            float a = r + 0.5f - sqrtf(px * px + py * py);
            if (a <= 0) continue;
            put_pixel_a((int)cx + x, (int)cy + y, c, a >= 1 ? 256 : (int)(a * 256));
        }
}

void draw_icon(Icon ic, int x0, int y0, int size, uint16_t c)
{
    float s = (float)size, x = (float)x0, y = (float)y0;
#define P(u) (x + (u) * s)
#define Q(v) (y + (v) * s)
    float lw = s / 11.0f;
    if (lw < 1.2f) lw = 1.2f;
    switch (ic) {
    case IC_PLAY: tri(P(.28f), Q(.18f), P(.82f), Q(.5f), P(.28f), Q(.82f), c); break;
    case IC_PAUSE: rectf(P(.24f), Q(.2f), s * .18f, s * .6f, c); rectf(P(.58f), Q(.2f), s * .18f, s * .6f, c); break;
    case IC_NEXT: tri(P(.2f), Q(.2f), P(.66f), Q(.5f), P(.2f), Q(.8f), c); rectf(P(.68f), Q(.2f), s * .12f, s * .6f, c); break;
    case IC_PREV: tri(P(.8f), Q(.2f), P(.34f), Q(.5f), P(.8f), Q(.8f), c); rectf(P(.2f), Q(.2f), s * .12f, s * .6f, c); break;
    case IC_FF: tri(P(.12f), Q(.24f), P(.5f), Q(.5f), P(.12f), Q(.76f), c); tri(P(.5f), Q(.24f), P(.88f), Q(.5f), P(.5f), Q(.76f), c); break;
    case IC_REW: tri(P(.88f), Q(.24f), P(.5f), Q(.5f), P(.88f), Q(.76f), c); tri(P(.5f), Q(.24f), P(.12f), Q(.5f), P(.5f), Q(.76f), c); break;
    case IC_SHUFFLE:
        line_aa(P(.12f), Q(.3f), P(.32f), Q(.3f), lw, c);
        line_aa(P(.32f), Q(.3f), P(.66f), Q(.7f), lw, c);
        line_aa(P(.66f), Q(.7f), P(.8f), Q(.7f), lw, c);
        line_aa(P(.12f), Q(.7f), P(.32f), Q(.7f), lw, c);
        line_aa(P(.32f), Q(.7f), P(.66f), Q(.3f), lw, c);
        line_aa(P(.66f), Q(.3f), P(.8f), Q(.3f), lw, c);
        tri(P(.78f), Q(.16f), P(.94f), Q(.3f), P(.78f), Q(.44f), c);
        tri(P(.78f), Q(.56f), P(.94f), Q(.7f), P(.78f), Q(.84f), c);
        break;
    case IC_REPEAT:
    case IC_REPEAT1:
        line_aa(P(.18f), Q(.32f), P(.74f), Q(.32f), lw, c);
        line_aa(P(.18f), Q(.32f), P(.18f), Q(.56f), lw, c);
        line_aa(P(.82f), Q(.68f), P(.26f), Q(.68f), lw, c);
        line_aa(P(.82f), Q(.68f), P(.82f), Q(.44f), lw, c);
        tri(P(.7f), Q(.18f), P(.86f), Q(.32f), P(.7f), Q(.46f), c);
        tri(P(.3f), Q(.54f), P(.14f), Q(.68f), P(.3f), Q(.82f), c);
        if (ic == IC_REPEAT1) {
            rectf(P(.47f), Q(.4f), lw, s * .22f, c);
            line_aa(P(.42f), Q(.45f), P(.49f), Q(.4f), lw * .8f, c);
        }
        break;
    case IC_VOLUME:
    case IC_SPEAKER_OFF: {
        int p[12] = {(int)(P(.12f) * 16), (int)(Q(.38f) * 16), (int)(P(.3f) * 16), (int)(Q(.38f) * 16), (int)(P(.52f) * 16),
                     (int)(Q(.18f) * 16), (int)(P(.52f) * 16), (int)(Q(.82f) * 16), (int)(P(.3f) * 16), (int)(Q(.62f) * 16),
                     (int)(P(.12f) * 16), (int)(Q(.62f) * 16)};
        fill_poly16(p, 6, c);
        if (ic == IC_VOLUME) {
            line_aa(P(.64f), Q(.36f), P(.7f), Q(.5f), lw, c);
            line_aa(P(.7f), Q(.5f), P(.64f), Q(.64f), lw, c);
            line_aa(P(.76f), Q(.24f), P(.86f), Q(.5f), lw, c);
            line_aa(P(.86f), Q(.5f), P(.76f), Q(.76f), lw, c);
        } else {
            line_aa(P(.64f), Q(.36f), P(.9f), Q(.64f), lw, c);
            line_aa(P(.9f), Q(.36f), P(.64f), Q(.64f), lw, c);
        }
        break;
    }
    case IC_NOTE:
        disc(P(.36f), Q(.72f), s * .14f, c);
        rectf(P(.44f), Q(.16f), lw, s * .58f, c);
        line_aa(P(.46f), Q(.18f), P(.72f), Q(.3f), lw * 1.4f, c);
        break;
    case IC_FOLDER:
        rectf(P(.12f), Q(.34f), s * .76f, s * .46f, c);
        rectf(P(.12f), Q(.24f), s * .3f, s * .12f, c);
        break;
    case IC_DISC:
        ring(P(.5f), Q(.5f), s * .32f, s * .2f, c);
        disc(P(.5f), Q(.5f), s * .06f, c);
        break;
    case IC_PERSON:
        disc(P(.5f), Q(.34f), s * .15f, c);
        {
            int p[8] = {(int)(P(.2f) * 16), (int)(Q(.84f) * 16), (int)(P(.3f) * 16), (int)(Q(.58f) * 16),
                        (int)(P(.7f) * 16), (int)(Q(.58f) * 16), (int)(P(.8f) * 16), (int)(Q(.84f) * 16)};
            fill_poly16(p, 4, c);
        }
        break;
    case IC_LIST:
        for (int i = 0; i < 3; ++i) {
            disc(P(.2f), Q(.28f + .22f * (float)i), s * .06f, c);
            rectf(P(.32f), Q(.25f + .22f * (float)i), s * .5f, lw, c);
        }
        break;
    case IC_GEAR:
        ring(P(.5f), Q(.5f), s * .2f, s * .14f, c);
        for (int i = 0; i < 8; ++i) {
            float a = (float)i * 0.785398f, ca = cosf(a), sa = sinf(a);
            line_aa(P(.5f) + ca * s * .24f, Q(.5f) + sa * s * .24f, P(.5f) + ca * s * .38f, Q(.5f) + sa * s * .38f, s * .14f, c);
        }
        break;
    case IC_USB:
        rectf(P(.47f), Q(.16f), lw, s * .64f, c);
        tri(P(.38f), Q(.26f), P(.5f), Q(.1f), P(.62f), Q(.26f), c);
        line_aa(P(.5f), Q(.62f), P(.28f), Q(.46f), lw, c);
        line_aa(P(.5f), Q(.54f), P(.72f), Q(.4f), lw, c);
        disc(P(.5f), Q(.82f), s * .09f, c);
        break;
    case IC_MINUS: rectf(P(.22f), Q(.46f), s * .56f, s * .1f, c); break;
    case IC_PLUS: rectf(P(.22f), Q(.46f), s * .56f, s * .1f, c); rectf(P(.45f), Q(.22f), s * .1f, s * .56f, c); break;
    case IC_SEARCH:
        ring(P(.42f), Q(.42f), s * .2f, lw, c);
        line_aa(P(.57f), Q(.57f), P(.82f), Q(.82f), lw * 1.3f, c);
        break;
    }
#undef P
#undef Q
}

/* mouse pointer, hot spot at (x, y) */
void draw_cursor(int x, int y)
{
    static const char *const shape[] = {
        "B..........", "BB.........", "BWB........", "BWWB.......", "BWWWB......", "BWWWWB.....", "BWWWWWB....",
        "BWWWWWWB...", "BWWWWWWWB..", "BWWWWWWWWB.", "BWWWWWBBBBB", "BWWBWWB....", "BWB.BWWB...", "BB..BWWB...",
        "B....BWWB..", ".....BWWB..", "......BB..."};
    for (int j = 0; j < 17; ++j)
        for (int i = 0; shape[j][i]; ++i) {
            char ch = shape[j][i];
            if (ch == 'B') put_pixel_a(x + i, y + j, 0x0000, 256);
            else if (ch == 'W') put_pixel_a(x + i, y + j, 0xFFFF, 256);
        }
}

void blit565(const uint16_t *src, int sw, int sh, int x, int y)
{
    for (int j = 0; j < sh; ++j) {
        int yy = y + j;
        if (yy < cy0 || yy >= cy1) continue;
        for (int i = 0; i < sw; ++i) {
            int xx = x + i;
            if (xx >= cx0 && xx < cx1) fb[yy * SW + xx] = src[j * sw + i];
        }
    }
}
