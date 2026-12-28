#pragma once
#include <stdint.h>
#include <stdbool.h>

#define SW 320
#define SH 240
#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

typedef struct { uint32_t off; int16_t w, h, x0, y0, adv; } Glyph;
typedef struct { const unsigned char *bits; const Glyph *g; int height, ascent, size; } Font;
extern const Font font_xs, font_sm, font_md, font_lg;

extern uint16_t *fb;

void gfx_init(void);
void gfx_end(void);
void gfx_present(void);
void gfx_flush(void);              /* wait until the last gfx_present is on the display */
extern bool gfx_in_os;

void gfx_clip(int x, int y, int w, int h);
void gfx_noclip(void);
void fill_rect(int x, int y, int w, int h, uint16_t c);
void blend_rect(int x, int y, int w, int h, uint16_t c, int alpha /*0..256*/);
void fill_round(int x, int y, int w, int h, int r, uint16_t c);
void blend_round(int x, int y, int w, int h, int r, uint16_t c, int alpha);
void put_pixel_a(int x, int y, uint16_t c, int alpha);
uint16_t mix565(uint16_t a, uint16_t b, int alpha);

int text_width(const Font *f, const char *s);
/* Draws at (x, y) = top-left of the line box; clips to maxw with "..." (0 = no limit). Returns width. */
int draw_text(const Font *f, int x, int y, const char *s, uint16_t c, int maxw);
int draw_text_right(const Font *f, int xr, int y, const char *s, uint16_t c);
int draw_text_center(const Font *f, int xc, int y, const char *s, uint16_t c, int maxw);
/* word-wrapped text; returns lines used */
int draw_text_wrap(const Font *f, int x, int y, int w, int maxlines, int lh, const char *s, uint16_t c);

/* anti-aliased convex polygon, coordinates in 1/16 pixel */
void fill_poly16(const int *xy, int n, uint16_t c);
void fill_circle(int cx, int cy, int r, uint16_t c);
void ring_arc(int cx, int cy, int r, int thick, int deg, uint16_t c, uint16_t track);

typedef enum {
    IC_PLAY, IC_PAUSE, IC_NEXT, IC_PREV, IC_FF, IC_REW, IC_SHUFFLE, IC_REPEAT, IC_REPEAT1,
    IC_VOLUME, IC_NOTE, IC_FOLDER, IC_DISC, IC_PERSON, IC_LIST, IC_GEAR, IC_SPEAKER_OFF, IC_USB, IC_MINUS, IC_PLUS, IC_SEARCH
} Icon;
/* draws an icon centred in a size x size box at (x, y) */
void draw_icon(Icon i, int x, int y, int size, uint16_t c);
void draw_cursor(int x, int y);
void blit565(const uint16_t *src, int sw, int sh, int x, int y);
