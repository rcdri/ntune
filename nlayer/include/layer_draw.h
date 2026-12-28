/* nLayer: drawing on the canvas of a screen, or on a patch.
 * Copyright (C) 2026 rcdri. Mozilla Public License 2.0, see layer.h. */
#pragma once
#include "layer.h"
#ifdef __cplusplus
extern "C" {
#endif
#define LAYER_RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

typedef struct { uint32_t off; int16_t w, h, x0, y0, adv; } LayerGlyph;
typedef struct { const unsigned char *bits; const LayerGlyph *g; int height, ascent, size; } LayerFont;
extern const LayerFont layer_small, layer_medium, layer_large;     /* Inter, 11, 13 and 18 pixels, Latin-1 */

/* ALPHA: 0 (nothing) to 256 (all) */
void layer_clip(int x, int y, int w, int h);
void layer_noclip(void);
void layer_pixel(int x, int y, uint16_t c, int alpha);
void layer_rect(int x, int y, int w, int h, uint16_t c, int alpha);
void layer_round(int x, int y, int w, int h, int r, uint16_t c, int alpha);
uint16_t layer_mix(uint16_t a, uint16_t b, int alpha);
int layer_text_width(const LayerFont *f, const char *utf8);
int layer_text(const LayerFont *f, int x, int y, const char *utf8, uint16_t c, int max_width);     /* x, y: top left; max_width 0: any. Returns the width */

/* TI-OS's picture again, darker, with an empty panel on it: how a popup begins */
void layer_panel(int x, int y, int w, int h, int r, uint16_t c, int alpha, int dim);
#ifdef __cplusplus
}
#endif
