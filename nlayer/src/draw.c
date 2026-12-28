/* nLayer. Copyright (C) 2026 rcdri. Mozilla Public License 2.0, see include/layer.h. */
#include "layer_draw.h"
#include "own.h"
#include <math.h>

#define SW LAYER_W
#define SH LAYER_H
static int cx0, cy0, cx1 = SW, cy1 = SH;

void layer_clip(int x, int y, int w, int h)
{
    cx0 = x < 0 ? 0 : x;
    cy0 = y < 0 ? 0 : y;
    cx1 = x + w > SW ? SW : x + w;
    cy1 = y + h > SH ? SH : y + h;
}
void layer_noclip(void) { cx0 = cy0 = 0; cx1 = SW; cy1 = SH; }

uint16_t layer_mix(uint16_t a, uint16_t b, int al)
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
void layer_pixel(int x, int y, uint16_t c, int al)
{
    if (x < cx0 || x >= cx1 || y < cy0 || y >= cy1) return;
    uint16_t *p = layer_target + y * SW + x;
    *p = layer_mix(*p, c, al);
}
void layer_rect(int x, int y, int w, int h, uint16_t c, int al)
{
    int x1 = x + w, y1 = y + h;
    if (x < cx0) x = cx0;
    if (y < cy0) y = cy0;
    if (x1 > cx1) x1 = cx1;
    if (y1 > cy1) y1 = cy1;
    for (; y < y1; ++y) {
        uint16_t *p = layer_target + y * SW;
        if (al >= 256) for (int i = x; i < x1; ++i) p[i] = c;
        else for (int i = x; i < x1; ++i) p[i] = layer_mix(p[i], c, al);
    }
}
void layer_round(int x, int y, int w, int h, int r, uint16_t c, int al)
{
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    layer_rect(x, y + r, w, h - 2 * r, c, al);
    layer_rect(x + r, y, w - 2 * r, r, c, al);
    layer_rect(x + r, y + h - r, w - 2 * r, r, c, al);
    for (int j = 0; j < r; ++j)
        for (int i = 0; i < r; ++i) {
            float dx = (float)(r - i) - 0.5f, dy = (float)(r - j) - 0.5f, cov = (float)r + 0.5f - sqrtf(dx * dx + dy * dy);
            if (cov <= 0) continue;
            int a = cov < 1 ? (int)((float)al * cov) : al;
            layer_pixel(x + i, y + j, c, a);
            layer_pixel(x + w - 1 - i, y + j, c, a);
            layer_pixel(x + i, y + h - 1 - j, c, a);
            layer_pixel(x + w - 1 - i, y + h - 1 - j, c, a);
        }
}

/* ------------------------------------------------------------------------------------------ text */
static uint32_t next_char(const char **s)
{
    const uint8_t *p = (const uint8_t *)*s;
    uint32_t c = *p;
    if (!c) return 0;
    ++p;
    if (c >= 0x80) {
        unsigned extra = c < 0xC2 || c > 0xF4 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
        c = extra ? c & (0x3Fu >> extra) : 0xFFFD;
        for (; extra; --extra, ++p) {
            if ((*p & 0xC0) != 0x80) { c = 0xFFFD; break; }
            c = c << 6 | (*p & 0x3F);
        }
        if (!c) c = 0xFFFD;
    }
    *s = (const char *)p;
    return c;
}
static const LayerGlyph *glyph(const LayerFont *f, uint32_t c) { return &f->g[(c < 0x20 || c > 0xFF ? '?' : c) - 0x20]; }
int layer_text_width(const LayerFont *f, const char *s)
{
    int w = 0;
    for (uint32_t c; (c = next_char(&s));) w += glyph(f, c)->adv;
    return w;
}
static int put_glyph(const LayerFont *f, const LayerGlyph *g, int x, int y, uint16_t c)
{
    const unsigned char *b = f->bits + g->off;
    int n = 0;
    for (int j = 0; j < g->h; ++j)
        for (int i = 0; i < g->w; ++i, ++n) {
            int a = n & 1 ? b[n >> 1] & 15 : b[n >> 1] >> 4;
            if (a) layer_pixel(x + g->x0 + i, y + g->y0 + j, c, a * 17 + (a >> 1));
        }
    return g->adv;
}
int layer_text(const LayerFont *f, int x, int y, const char *s, uint16_t c, int maxw)
{
    int pen = x, dots = maxw > 0 && layer_text_width(f, s) > maxw ? 3 * glyph(f, '.')->adv : 0;
    for (uint32_t ch; (ch = next_char(&s));) {
        const LayerGlyph *g = glyph(f, ch);
        if (dots && pen + g->adv > x + maxw - dots) {
            for (int k = 0; k < 3; ++k) pen += put_glyph(f, glyph(f, '.'), pen, y, c);
            break;
        }
        pen += put_glyph(f, g, pen, y, c);
    }
    return pen - x;
}

void layer_panel(int x, int y, int w, int h, int r, uint16_t c, int al, int dim)
{
    const uint16_t *from = layer_under();
    uint16_t *to = layer_canvas();
    for (int i = 0; i < SW * SH; ++i) to[i] = dim ? layer_mix(from[i], 0, dim) : from[i];
    layer_round(x, y, w, h, r, c, al);
}
