/* Cover art: decode JPEG/PNG with stb_image, centre-crop to a square and
 * area-average down to size x size RGB565. Covers can be thousands of pixels
 * wide; TI-OS and its programs share one heap of about 30 MB, and TI-OS does not
 * take running out of it well. JPEGs are therefore decoded at the smallest of
 * 1/1, 1/2, 1/4 and 1/8 that will do (stb_image.h, "nTune"), and a picture that
 * would still need too much is left out. */
#include "art.h"
#include "tags.h"
#include "hw.h"
#include "native.h"
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_MAX_DIMENSIONS 8192
#include "vendor/stb_image.h"

/* what stb_image takes at most, besides the file itself */
static uint64_t need_bytes(const uint8_t *d, size_t len, int w, int h, int size)
{
    uint64_t px = (uint64_t)w * (uint64_t)h;
    if (d[0] == 0x89) {
        /* PNG: the data in one piece, then unpacked, then the picture, then as RGB; never more than two at a time */
        static const uint8_t channels[7] = {1, 0, 3, 1, 2, 0, 4};
        uint64_t c = d[25] < 7 && channels[d[25]] ? channels[d[25]] : 4, raw = px * c * (d[24] == 16 ? 2 : 1) + (unsigned)h;
        uint64_t rgb = d[25] == 2 && d[24] == 8 ? 0 : px * (d[25] == 3 ? 4 : 3), top = raw + (len > raw ? len : raw);
        return (raw + rgb > top ? raw + rgb : top) + 100000;
    }
    int side = w < h ? w : h, s = 0;
    while (s < 3 && side >> (s + 1) >= size) ++s;
    /* JPEG: the planes (full size at worst), a progressive one's coefficients, the RGB picture */
    return (px >> 2 * s) * 3 + (s == 3 ? px * 3 / 32 : px * 6) + (px >> 2 * s) * 3 + 300000;
}
/* what may be used, leaving TI-OS 5 MB */
static uint64_t room_bytes(void)
{
    uint32_t free_now = native_heap_free(), keep = 5u << 20;
    if (!free_now) return 12u << 20;                        /* not known on this OS */
    return free_now > keep ? free_now - keep : 0;
}

static bool (*stop_cb)(void);
static bool stopped;
bool art_stopped(void)
{
    if (!stopped && stop_cb && stop_cb()) stopped = true;
    return stopped;
}
static int breathe(void) { hw_service(); return art_stopped(); }

static bool shrink(const uint8_t *px, int w, int h, int size, uint16_t *out)
{
    int side = w < h ? w : h, ox = (w - side) / 2, oy = (h - side) / 2;
    for (int y = 0; y < size; ++y) {
        int sy0 = oy + y * side / size, sy1 = oy + (y + 1) * side / size;
        if (sy1 <= sy0) sy1 = sy0 + 1;
        for (int x = 0; x < size; ++x) {
            int sx0 = ox + x * side / size, sx1 = ox + (x + 1) * side / size;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            /* sample at most 4x4 points of the source box (fast and smooth enough) */
            int stx = (sx1 - sx0 + 3) / 4, sty = (sy1 - sy0 + 3) / 4;
            if (!stx) stx = 1;
            if (!sty) sty = 1;
            unsigned r = 0, g = 0, b = 0, k = 0;
            for (int yy = sy0; yy < sy1; yy += sty)
                for (int xx = sx0; xx < sx1; xx += stx) {
                    const uint8_t *p = px + 3 * (yy * w + xx);
                    r += p[0]; g += p[1]; b += p[2]; ++k;
                }
            r /= k; g /= k; b /= k;
            out[y * size + x] = (uint16_t)((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3);
        }
        if ((y & 7) == 0 && breathe()) return false;
    }
    return true;
}

int art_decode(const char *track_path, int size, uint16_t *out, uint32_t *id, bool (*known)(uint32_t id, uint16_t *out), bool (*stop)(void))
{
    size_t len = 0;
    *id = 0;
    stop_cb = stop;
    stopped = false;
    uint8_t *data = breathe() ? NULL : art_find(track_path, &len);
    if (!data) return stopped ? -1 : 0;
    if (len < 32) { free(data); return 0; }
    /* the tracks of an album mostly carry the same picture each */
    uint32_t sum = 2166136261u ^ (uint32_t)len;
    for (size_t i = 0, step = len / 4096 + 1; i < len; i += step) sum = (sum ^ data[i]) * 16777619u;
    *id = sum ? sum : 1;
    if (known && known(*id, out)) { free(data); return 1; }
    int w, h, n;
    uint8_t *px = NULL;
    stbi__small_side = size;
    stbi__breathe = breathe;
    if (!breathe() && stbi_info_from_memory(data, (int)len, &w, &h, &n) && need_bytes(data, len, w, h, size) <= room_bytes())
        px = stbi_load_from_memory(data, (int)len, &w, &h, &n, 3);
    free(data);
    bool good = px && shrink(px, w, h, size, out);
    if (px) stbi_image_free(px);
    return stopped ? -1 : good;
}
