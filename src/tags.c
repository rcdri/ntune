#include "tags.h"
#include "art.h"
#include "decoder.h"
#include "hw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <unistd.h>

/* A lot at once, past newlib's buffer: that would fetch it in pieces of 1 KB, each of them a
 * read of TI-OS's own. For a cover (stop) in portions, between which it can be given up. */
static bool read_big(uint8_t *b, size_t n, FILE *f, bool stop)
{
    if (n < 4096) return fread(b, 1, n, f) == n;
    int fd = fileno(f);
    long at = ftell(f), was = lseek(fd, 0, SEEK_CUR);
    if (at < 0 || was < 0 || lseek(fd, at, SEEK_SET) != at) return false;
    size_t got = 0;
    while (got < n && !(stop && art_stopped())) {
        int r = read(fd, b + got, n - got < 65536 ? n - got : 65536);
        if (r <= 0) break;
        got += (size_t)r;
        hw_service();
    }
    lseek(fd, was, SEEK_SET);               /* where newlib thinks it is */
    return got == n && !fseek(f, at + (long)n, SEEK_SET);
}

/* ------------------------------------------------------------- text */
static const char fold_hi[64] = {
    'a', 'a', 'a', 'a', 'a', 'a', 'a', 'c', 'e', 'e', 'e', 'e', 'i', 'i', 'i', 'i',   /* C0 */
    'd', 'n', 'o', 'o', 'o', 'o', 'o', 'x', 'o', 'u', 'u', 'u', 'u', 'y', 't', 's',   /* D0 */
    'a', 'a', 'a', 'a', 'a', 'a', 'a', 'c', 'e', 'e', 'e', 'e', 'i', 'i', 'i', 'i',   /* E0 */
    'd', 'n', 'o', 'o', 'o', 'o', 'o', '/', 'o', 'u', 'u', 'u', 'u', 'y', 't', 'y'};  /* F0 */

char fold_char(unsigned char c)
{
    if (c >= 'A' && c <= 'Z') return (char)(c + 32);
    if (c >= 0xC0) return fold_hi[c - 0xC0];
    return (char)c;
}

bool text_contains_folded(const char *hay, const char *needle)
{
    if (!*needle) return true;
    for (const char *h = hay; *h; ++h) {
        const char *a = h, *b = needle;
        while (*a && *b && fold_char((unsigned char)*a) == *b) { ++a; ++b; }
        if (!*b) return true;
    }
    return false;
}

int text_cmp_folded(const char *a, const char *b)
{
    for (;; ++a, ++b) {
        int x = (unsigned char)fold_char((unsigned char)*a), y = (unsigned char)fold_char((unsigned char)*b);
        if (x != y || !x) return x - y;
    }
}

/* what gets lost in a text: 初音ミク and 東方幻想 are both "????" on the screen, but not the same artist */
static uint32_t lost;
static TagInfo *reading;
static void text_done(const char *dst)
{
    if (!reading) return;
    if (dst == reading->artist) reading->odd_artist = lost;
    else if (dst == reading->album) reading->odd_album = lost;
    else if (dst == reading->albumartist) reading->odd_albumartist = lost;
}
static void put_cp(char *dst, size_t cap, size_t *k, uint32_t cp)
{
    if (cp < 0x20) return;
    if (cp == 0x2018 || cp == 0x2019) cp = '\'';
    else if (cp == 0x201C || cp == 0x201D) cp = '"';
    else if (cp == 0x2013 || cp == 0x2014) cp = '-';
    else if (cp == 0x2026) {
        for (int i = 0; i < 3; ++i) put_cp(dst, cap, k, '.');
        return;
    } else if (cp >= 0xFF01 && cp <= 0xFF5E) cp -= 0xFEE0;        /* full-width ASCII */
    else if (cp == 0x3000) cp = ' ';
    if (cp > 0xFF || (cp >= 0x7F && cp < 0xA0)) {
        lost = (lost ^ cp) * 16777619u + 1;     /* also of what there is no room for */
        cp = '?';
    }
    if (*k + 1 >= cap) return;
    dst[(*k)++] = (char)cp;
}

void utf8_to_latin1(char *dst, size_t cap, const uint8_t *s, size_t n)
{
    size_t k = 0;
    lost = 0;
    for (size_t i = 0; i < n && s[i];) {
        uint32_t c = s[i];
        unsigned extra = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
        if (c >= 0x80 && c < 0xC0) { ++i; continue; }
        if (extra) c &= extra == 1 ? 0x1F : extra == 2 ? 0x0F : 0x07;
        ++i;
        for (unsigned j = 0; j < extra && i < n; ++j, ++i) c = (c << 6) | (s[i] & 0x3F);
        put_cp(dst, cap, &k, c);
    }
    while (k && dst[k - 1] == ' ') --k;
    dst[k] = 0;
    text_done(dst);
}

static void utf16_to_latin1(char *dst, size_t cap, const uint8_t *s, size_t n, bool be)
{
    size_t k = 0;
    lost = 0;
    for (size_t i = 0; i + 1 < n; i += 2) {
        uint32_t c = be ? (uint32_t)(s[i] << 8 | s[i + 1]) : (uint32_t)(s[i] | s[i + 1] << 8);
        if (!c) break;
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < n) { i += 2; uint32_t l = be ? (uint32_t)(s[i] << 8 | s[i + 1]) : (uint32_t)(s[i] | s[i + 1] << 8); c = 0x10000u + ((c & 0x3FF) << 10) + (l & 0x3FF); }
        put_cp(dst, cap, &k, c);
    }
    while (k && dst[k - 1] == ' ') --k;
    dst[k] = 0;
    text_done(dst);
}

static void latin1_copy(char *dst, size_t cap, const uint8_t *s, size_t n)
{
    size_t k = 0;
    for (size_t i = 0; i < n && s[i]; ++i) put_cp(dst, cap, &k, s[i]);
    while (k && dst[k - 1] == ' ') --k;
    dst[k] = 0;
}

/* ID3 text: encoding byte + payload */
static void id3_text(char *dst, size_t cap, const uint8_t *p, size_t n)
{
    if (!n) { dst[0] = 0; return; }
    unsigned enc = p[0];
    ++p; --n;
    if (enc == 0) latin1_copy(dst, cap, p, n);
    else if (enc == 3) utf8_to_latin1(dst, cap, p, n);
    else if (enc == 1 && n >= 2) {
        bool be = p[0] == 0xFE && p[1] == 0xFF;
        bool bom = be || (p[0] == 0xFF && p[1] == 0xFE);
        utf16_to_latin1(dst, cap, p + (bom ? 2 : 0), n - (bom ? 2 : 0), be);
    } else if (enc == 2) utf16_to_latin1(dst, cap, p, n, true);
    else dst[0] = 0;
}

/* ------------------------------------------------------------- ID3v2 */
typedef bool (*Id3Frame)(void *ctx, const char *id, FILE *f, uint32_t size);

static uint32_t syncsafe(const uint8_t *b) { return (uint32_t)(b[0] & 127) << 21 | (b[1] & 127) << 14 | (b[2] & 127) << 7 | (b[3] & 127); }

/* Walks every frame of every ID3v2 tag at the start of the file. The callback
 * is positioned at the frame payload; it may read up to `size` bytes. */
static void id3_walk(FILE *f, Id3Frame cb, void *ctx)
{
    long at = 0;
    for (int tags = 0; tags < 3; ++tags) {
        uint8_t h[10];
        fseek(f, at, SEEK_SET);
        if (fread(h, 1, 10, f) != 10 || memcmp(h, "ID3", 3)) return;
        unsigned ver = h[3];
        long end = at + 10 + (long)syncsafe(h + 6);
        long p = at + 10;
        if ((h[5] & 0x40) && ver >= 3) {          /* extended header */
            uint8_t e[4];
            if (fread(e, 1, 4, f) != 4) return;
            p += ver == 4 ? (long)syncsafe(e) : 4 + (long)((uint32_t)e[0] << 24 | e[1] << 16 | e[2] << 8 | e[3]);
        }
        while (p + (ver == 2 ? 6 : 10) <= end) {
            hw_service();
            uint8_t fh[10];
            fseek(f, p, SEEK_SET);
            char id[5] = {0};
            uint32_t size;
            unsigned hl = ver == 2 ? 6 : 10;
            if (fread(fh, 1, hl, f) != hl || !fh[0]) break;
            if (ver == 2) {
                memcpy(id, fh, 3);
                size = (uint32_t)fh[3] << 16 | fh[4] << 8 | fh[5];
            } else {
                memcpy(id, fh, 4);
                size = ver == 4 ? syncsafe(fh + 4) : (uint32_t)fh[4] << 24 | fh[5] << 16 | fh[6] << 8 | fh[7];
                if (ver == 4 && (fh[9] & 0x01)) {       /* data length indicator */
                    uint8_t dl[4];
                    if (fread(dl, 1, 4, f) != 4) break;
                    p += 4;
                    size -= 4;
                }
            }
            if (!isalnum((unsigned char)id[0]) || size > (uint32_t)(end - p)) break;
            if (!cb(ctx, id, f, size)) return;
            p += hl + size;
        }
        at = end + ((h[5] & 0x10) ? 10 : 0);
    }
}

static bool tag_frame(void *ctx, const char *id, FILE *f, uint32_t size)
{
    TagInfo *t = ctx;
    char *dst = NULL;
    size_t cap = 0;
    bool num = false;
    uint16_t *nv = NULL;
    if (!strcmp(id, "TIT2") || !strcmp(id, "TT2")) { dst = t->title; cap = sizeof t->title; }
    else if (!strcmp(id, "TPE1") || !strcmp(id, "TP1")) { dst = t->artist; cap = sizeof t->artist; }
    else if (!strcmp(id, "TALB") || !strcmp(id, "TAL")) { dst = t->album; cap = sizeof t->album; }
    else if (!strcmp(id, "TPE2") || !strcmp(id, "TP2")) { dst = t->albumartist; cap = sizeof t->albumartist; }
    else if (!strcmp(id, "TRCK") || !strcmp(id, "TRK")) { num = true; nv = &t->track; }
    else if (!strcmp(id, "TPOS") || !strcmp(id, "TPA")) { num = true; nv = &t->disc; }
    else if (!strcmp(id, "TYER") || !strcmp(id, "TDRC") || !strcmp(id, "TYE")) { num = true; nv = &t->year; }
    if ((!dst && !num) || size > 2048) return true;
    uint8_t buf[2048];
    if (fread(buf, 1, size, f) != size) return false;
    char tmp[96];
    if (num) { dst = tmp; cap = sizeof tmp; }
    id3_text(dst, cap, buf, size);
    if (num) *nv = (uint16_t)atoi(tmp);
    return true;
}

static void id3v1(FILE *f, TagInfo *t)
{
    uint8_t b[128];
    if (fseek(f, -128, SEEK_END) || fread(b, 1, 128, f) != 128 || memcmp(b, "TAG", 3)) return;
    if (!t->title[0]) latin1_copy(t->title, sizeof t->title, b + 3, 30);
    if (!t->artist[0]) latin1_copy(t->artist, sizeof t->artist, b + 33, 30);
    if (!t->album[0]) latin1_copy(t->album, sizeof t->album, b + 63, 30);
    if (!t->year) { char y[5] = {0}; memcpy(y, b + 93, 4); t->year = (uint16_t)atoi(y); }
    if (!t->track && b[125] == 0 && b[126]) t->track = b[126];
}

/* ------------------------------------------------------------- FLAC */
static void vorbis_comment(TagInfo *t, const uint8_t *b, uint32_t n)
{
    if (n < 8) return;
    uint32_t vl = b[0] | b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
    uint32_t p = 4 + vl;
    if (p + 4 > n) return;
    uint32_t count = b[p] | b[p + 1] << 8 | (uint32_t)b[p + 2] << 16 | (uint32_t)b[p + 3] << 24;
    p += 4;
    for (uint32_t i = 0; i < count && p + 4 <= n; ++i) {
        uint32_t l = b[p] | b[p + 1] << 8 | (uint32_t)b[p + 2] << 16 | (uint32_t)b[p + 3] << 24;
        p += 4;
        if (l > n - p) break;
        const char *s = (const char *)b + p;
        const char *eq = memchr(s, '=', l);
        if (eq) {
            size_t kl = (size_t)(eq - s);
            const uint8_t *v = (const uint8_t *)eq + 1;
            size_t vn = l - kl - 1;
            char key[24] = {0};
            for (size_t j = 0; j < kl && j < 23; ++j) key[j] = (char)toupper((unsigned char)s[j]);
            char num[16];
            if (!strcmp(key, "TITLE") && !t->title[0]) utf8_to_latin1(t->title, sizeof t->title, v, vn);
            else if (!strcmp(key, "ARTIST") && !t->artist[0]) utf8_to_latin1(t->artist, sizeof t->artist, v, vn);
            else if (!strcmp(key, "ALBUM") && !t->album[0]) utf8_to_latin1(t->album, sizeof t->album, v, vn);
            else if ((!strcmp(key, "ALBUMARTIST") || !strcmp(key, "ALBUM ARTIST")) && !t->albumartist[0])
                utf8_to_latin1(t->albumartist, sizeof t->albumartist, v, vn);
            else if (!strcmp(key, "TRACKNUMBER")) { utf8_to_latin1(num, sizeof num, v, vn); t->track = (uint16_t)atoi(num); }
            else if (!strcmp(key, "DISCNUMBER")) { utf8_to_latin1(num, sizeof num, v, vn); t->disc = (uint16_t)atoi(num); }
            else if (!strcmp(key, "DATE") && !t->year) { utf8_to_latin1(num, sizeof num, v, vn); t->year = (uint16_t)atoi(num); }
        }
        p += l;
    }
}

/* Calls cb for every metadata block; the file is positioned at the payload. */
typedef bool (*FlacBlock)(void *ctx, unsigned type, FILE *f, uint32_t len);
static void flac_walk(FILE *f, FlacBlock cb, void *ctx)
{
    uint8_t h[4];
    fseek(f, 0, SEEK_SET);
    if (fread(h, 1, 4, f) != 4) return;
    long p = 4;
    if (!memcmp(h, "ID3", 3)) {          /* rare: ID3 in front of fLaC */
        uint8_t b[10];
        fseek(f, 0, SEEK_SET);
        if (fread(b, 1, 10, f) != 10) return;
        p = 10 + (long)syncsafe(b + 6);
        fseek(f, p, SEEK_SET);
        if (fread(h, 1, 4, f) != 4) return;
        p += 4;
    }
    if (memcmp(h, "fLaC", 4)) return;
    for (int i = 0; i < 64; ++i) {
        uint8_t b[4];
        fseek(f, p, SEEK_SET);
        if (fread(b, 1, 4, f) != 4) return;
        uint32_t len = (uint32_t)b[1] << 16 | b[2] << 8 | b[3];
        if (!cb(ctx, b[0] & 127, f, len)) return;
        p += 4 + (long)len;
        if (b[0] & 128) return;
    }
}

static bool flac_tag_block(void *ctx, unsigned type, FILE *f, uint32_t len)
{
    if (type != 4 || len > 65536) return true;
    uint8_t *b = malloc(len);
    if (!b) return false;
    if (fread(b, 1, len, f) == len) vorbis_comment(ctx, b, len);
    free(b);
    return false;
}

/* ------------------------------------------------------------- Ogg */
/* The comment header (second packet of the first logical stream), at most
 * `max` bytes of it. Covers live inside it, so it can be large. */
static uint8_t *ogg_comment_packet(FILE *f, size_t max, size_t *len, bool stop)
{
    uint32_t serial = 0;
    bool have_serial = false;
    int pkt = 0;
    uint8_t *buf = NULL;
    size_t n = 0, cap = 0;
    long pos = 0;
    for (int pages = 0; pages < 4096; ++pages) {
        uint8_t h[27], seg[255];
        if (fseek(f, pos, SEEK_SET) || fread(h, 1, 27, f) != 27 || memcmp(h, "OggS", 4)) break;
        unsigned ns = h[26];
        if (fread(seg, 1, ns, f) != ns) break;
        uint32_t s = h[14] | h[15] << 8 | (uint32_t)h[16] << 16 | (uint32_t)h[17] << 24;
        size_t body = 0;
        for (unsigned i = 0; i < ns; ++i) body += seg[i];
        long at = pos + 27 + (long)ns;
        pos = at + (long)body;
        if (!have_serial) { serial = s; have_serial = true; }
        if (s != serial) continue;
        hw_service();
        /* the second packet's pieces in this page: they follow each other */
        size_t off = 0, from = 0, run = 0;
        bool done = false;
        for (unsigned i = 0; i < ns && !done; ++i) {
            if (pkt == 1) { if (!run) from = off; run += seg[i]; }
            off += seg[i];
            if (seg[i] < 255) { if (pkt == 1) done = true; else ++pkt; }
        }
        if (run && n < max) {
            size_t take = run < max - n ? run : max - n;
            if (n + take > cap) {
                size_t nc = cap ? cap * 2 : 65536;
                while (nc < n + take) nc *= 2;
                if (nc > max) nc = max;
                uint8_t *nb = realloc(buf, nc);
                if (!nb) { free(buf); return NULL; }
                buf = nb;
                cap = nc;
            }
            if (fseek(f, at + (long)from, SEEK_SET) || !read_big(buf + n, take, f, stop)) { free(buf); return NULL; }
            n += take;
        }
        if (done) { *len = n; return buf; }
    }
    free(buf);
    return NULL;
}

/* skip the "OpusTags" / "\x03vorbis" magic: what follows is a Vorbis comment block */
static const uint8_t *ogg_comment_block(const uint8_t *p, size_t n, uint32_t *bn)
{
    if (n > 8 && !memcmp(p, "OpusTags", 8)) { *bn = (uint32_t)(n - 8); return p + 8; }
    if (n > 7 && !memcmp(p, "\x03vorbis", 7)) { *bn = (uint32_t)(n - 7); return p + 7; }
    return NULL;
}

static void ogg_tags(FILE *f, TagInfo *t)
{
    size_t n = 0;
    uint8_t *p = ogg_comment_packet(f, 8u << 20, &n, false);
    if (!p) return;
    uint32_t bn;
    const uint8_t *b = ogg_comment_block(p, n, &bn);
    if (b) vorbis_comment(t, b, bn);
    free(p);
}

/* ------------------------------------------------------------- WAV */
static void wav_info(FILE *f, TagInfo *t)
{
    uint8_t h[12];
    fseek(f, 0, SEEK_SET);
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4)) return;
    for (int i = 0; i < 32; ++i) {
        uint8_t c[8];
        if (fread(c, 1, 8, f) != 8) return;
        uint32_t len = c[4] | c[5] << 8 | (uint32_t)c[6] << 16 | (uint32_t)c[7] << 24;
        if (!memcmp(c, "LIST", 4) && len < 8192) {
            uint8_t b[8192];
            if (fread(b, 1, len, f) != len) return;
            if (memcmp(b, "INFO", 4)) continue;
            for (uint32_t p = 4; p + 8 <= len;) {
                uint32_t l = b[p + 4] | b[p + 5] << 8 | (uint32_t)b[p + 6] << 16 | (uint32_t)b[p + 7] << 24;
                if (l > len - p - 8) break;
                const uint8_t *v = b + p + 8;
                if (!memcmp(b + p, "INAM", 4)) utf8_to_latin1(t->title, sizeof t->title, v, l);
                else if (!memcmp(b + p, "IART", 4)) utf8_to_latin1(t->artist, sizeof t->artist, v, l);
                else if (!memcmp(b + p, "IPRD", 4)) utf8_to_latin1(t->album, sizeof t->album, v, l);
                else if (!memcmp(b + p, "ITRK", 4) || !memcmp(b + p, "IPRT", 4)) {
                    char n[12]; utf8_to_latin1(n, sizeof n, v, l); t->track = (uint16_t)atoi(n);
                }
                p += 8 + l + (l & 1);
            }
            return;
        }
        if (!memcmp(c, "data", 4)) return;
        fseek(f, (long)(len + (len & 1)), SEEK_CUR);
    }
}

/* ------------------------------------------------------------- API */
static void title_from_path(const char *path, char *dst, size_t cap)
{
    const char *s = strrchr(path, '/');
    s = s ? s + 1 : path;
    char tmp[160];
    snprintf(tmp, sizeof tmp, "%s", s);
    size_t n = strlen(tmp);
    if (n > 4 && !strcasecmp(tmp + n - 4, ".tns")) tmp[n -= 4] = 0;
    char *dot = strrchr(tmp, '.');
    if (dot) *dot = 0;
    for (char *p = tmp; *p; ++p) if (*p == '_') *p = ' ';
    /* file names are normally UTF-8 */
    utf8_to_latin1(dst, cap, (const uint8_t *)tmp, strlen(tmp));
}

bool tags_read(const char *path, TagInfo *t)
{
    memset(t, 0, sizeof *t);
    reading = t;
    AudioFormat fmt = audio_format_of(path);
    FILE *f = fopen(path, "rb");
    if (!f) { reading = NULL; return false; }
    if (fmt == FMT_MP3) {
        id3_walk(f, tag_frame, t);
        id3v1(f, t);
    } else if (fmt == FMT_FLAC) flac_walk(f, flac_tag_block, t);
    else if (fmt == FMT_WAV) wav_info(f, t);
    else if (fmt == FMT_OGG) ogg_tags(f, t);
    fclose(f);
    reading = NULL;
    char err[8];
    Decoder *d = dec_open(path, err, sizeof err);
    if (!d) return false;
    t->dur_ms = dec_duration_ms(d);
    dec_close(d);
    if (!t->title[0]) title_from_path(path, t->title, sizeof t->title);
    if (t->disc == 0) t->disc = 1;
    return true;
}

/* ------------------------------------------------------------- art */
typedef struct { uint8_t *data; size_t len; int type; } ArtPick;
#define ART_MAX (6u << 20)

static bool art_read(uint8_t *b, size_t n, FILE *f) { return read_big(b, n, f, true); }

static bool art_frame(void *ctx, const char *id, FILE *f, uint32_t size)
{
    ArtPick *a = ctx;
    bool v22 = !strcmp(id, "PIC");
    if ((strcmp(id, "APIC") && !v22) || size < 16 || size > ART_MAX) return true;
    if (a->data && a->type == 3) return false;
    uint8_t *b = malloc(size);
    if (!b) return false;
    if (!art_read(b, size, f)) { free(b); return false; }
    unsigned enc = b[0];
    size_t p = 1;
    if (v22) p += 3;
    else { while (p < size && b[p]) ++p; ++p; }               /* mime */
    int type = p < size ? b[p] : 0;
    ++p;
    if (enc == 1 || enc == 2) { while (p + 1 < size && (b[p] || b[p + 1])) p += 2; p += 2; }
    else { while (p < size && b[p]) ++p; ++p; }
    if (p >= size) { free(b); return true; }
    if (!a->data || type == 3) {
        free(a->data);
        a->len = size - p;
        a->data = malloc(a->len);
        if (a->data) memcpy(a->data, b + p, a->len);
        a->type = type;
    }
    free(b);
    return true;
}

static bool flac_art_block(void *ctx, unsigned type, FILE *f, uint32_t len)
{
    ArtPick *a = ctx;
    if (type != 6 || len < 32 || len > ART_MAX) return true;
    uint8_t h[8];
    if (fread(h, 1, 8, f) != 8) return false;
    int ptype = (int)((uint32_t)h[0] << 24 | h[1] << 16 | h[2] << 8 | h[3]);
    uint32_t ml = (uint32_t)h[4] << 24 | h[5] << 16 | h[6] << 8 | h[7];
    if (ml > len) return true;
    fseek(f, (long)ml, SEEK_CUR);
    if (fread(h, 1, 4, f) != 4) return false;
    uint32_t dl = (uint32_t)h[0] << 24 | h[1] << 16 | h[2] << 8 | h[3];
    if (dl > len) return true;
    fseek(f, (long)dl + 16, SEEK_CUR);
    if (fread(h, 1, 4, f) != 4) return false;
    uint32_t n = (uint32_t)h[0] << 24 | h[1] << 16 | h[2] << 8 | h[3];
    if (n > len || (a->data && a->type == 3)) return true;
    free(a->data);
    a->data = malloc(n);
    if (a->data && !art_read(a->data, n, f)) { free(a->data); a->data = NULL; return false; }
    a->len = n;
    a->type = ptype;
    return true;
}

static int b64v(uint8_t c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

/* decode base64 in place; returns the decoded length */
static size_t b64_decode(uint8_t *s, size_t n)
{
    size_t o = 0;
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = 0; i < n; ++i) {
        int v = b64v(s[i]);
        if (v < 0) continue;
        acc = acc << 6 | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            s[o++] = (uint8_t)(acc >> bits);
        }
    }
    return o;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* Covers in Ogg files: METADATA_BLOCK_PICTURE (base64 FLAC picture block) or the old COVERART (base64 image). */
static void ogg_art(FILE *f, ArtPick *a)
{
    size_t n = 0;
    uint8_t *p = ogg_comment_packet(f, 16u << 20, &n, true);
    if (!p) return;
    uint32_t bn;
    const uint8_t *b = ogg_comment_block(p, n, &bn);
    if (b && bn >= 8) {
        uint32_t vl = b[0] | b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
        uint32_t q = 4 + vl;
        uint32_t count = q + 4 <= bn ? (b[q] | b[q + 1] << 8 | (uint32_t)b[q + 2] << 16 | (uint32_t)b[q + 3] << 24) : 0;
        q += 4;
        for (uint32_t i = 0; i < count && q + 4 <= bn; ++i) {
            uint32_t l = b[q] | b[q + 1] << 8 | (uint32_t)b[q + 2] << 16 | (uint32_t)b[q + 3] << 24;
            q += 4;
            if (l > bn - q) break;
            uint8_t *v = (uint8_t *)b + q;
            bool mbp = l > 23 && !strncasecmp((const char *)v, "METADATA_BLOCK_PICTURE=", 23);
            bool old = l > 9 && !strncasecmp((const char *)v, "COVERART=", 9);
            if (mbp || old) {
                size_t klen = mbp ? 23 : 9;
                size_t dl = b64_decode(v + klen, l - klen);
                const uint8_t *img = v + klen;
                size_t il = dl;
                int type = 0;
                if (mbp) {
                    const uint8_t *e = v + klen;
                    if (dl < 32) { q += l; continue; }
                    type = (int)be32(e);
                    uint32_t ml = be32(e + 4);
                    if (8 + (size_t)ml + 4 > dl) { q += l; continue; }
                    uint32_t dsl = be32(e + 8 + ml);
                    size_t at = 8 + (size_t)ml + 4 + dsl + 16;
                    if (at + 4 > dl) { q += l; continue; }
                    il = be32(e + at);
                    img = e + at + 4;
                    if (at + 4 + il > dl) { q += l; continue; }
                } else type = 3;
                if (!a->data || (type == 3 && a->type != 3)) {
                    free(a->data);
                    a->data = malloc(il);
                    if (a->data) { memcpy(a->data, img, il); a->len = il; a->type = type; }
                }
            }
            q += l;
        }
    }
    free(p);
}

uint8_t *art_find(const char *path, size_t *len)
{
    ArtPick a = {0};
    AudioFormat fmt = audio_format_of(path);
    FILE *f = fopen(path, "rb");
    if (f) {
        if (fmt == FMT_MP3) id3_walk(f, art_frame, &a);
        else if (fmt == FMT_FLAC) flac_walk(f, flac_art_block, &a);
        else if (fmt == FMT_OGG) ogg_art(f, &a);
        fclose(f);
    }
    if (a.data) { *len = a.len; return a.data; }
    /* cover.jpg / folder.jpg / front.png ... (optionally .tns) next to the file */
    char dir[256];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (!slash) return NULL;
    *slash = 0;
    DIR *d = opendir(dir);
    if (!d) return NULL;
    static const char *const names[] = {"cover", "folder", "front", "album", "albumart", "albumartsmall"};
    char best[160] = "";
    int best_rank = 99;
    struct dirent *e;
    while ((e = readdir(d))) {
        char low[160];
        size_t n = strlen(e->d_name);
        if (n >= sizeof low) continue;
        for (size_t i = 0; i <= n; ++i) low[i] = (char)tolower((unsigned char)e->d_name[i]);
        if (n > 4 && !strcmp(low + n - 4, ".tns")) low[n -= 4] = 0;
        char *dot = strrchr(low, '.');
        if (!dot || (strcmp(dot, ".jpg") && strcmp(dot, ".jpeg") && strcmp(dot, ".png"))) continue;
        *dot = 0;
        int rank = 50;
        for (int i = 0; i < 6; ++i) if (!strcmp(low, names[i])) rank = i;
        if (rank < best_rank) { best_rank = rank; snprintf(best, sizeof best, "%s", e->d_name); }
    }
    closedir(d);
    if (!best[0]) return NULL;
    char full[420];
    snprintf(full, sizeof full, "%s/%s", dir, best);
    f = fopen(full, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = (n > 0 && (unsigned long)n < ART_MAX) ? malloc((size_t)n) : NULL;
    if (b && !art_read(b, (size_t)n, f)) { free(b); b = NULL; }
    fclose(f);
    if (b) *len = (size_t)n;
    return b;
}
