#include "decoder.h"
#include "hw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "mad/config.h"
#include "mad/fixed.h"
#include "mad/bit.h"
#include "mad/timer.h"
#include "mad/stream.h"
#include "mad/frame.h"
#include "mad/synth.h"

#include "vendor/opusfile/opusfile.h"
#include "vendor/tremor/ivorbisfile.h"

#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#define DR_FLAC_NO_SIMD
#define DR_FLAC_NO_WCHAR
#define DR_FLAC_NO_CRC
#include "vendor/dr_flac.h"

#define INBUF 32768

/* File access: the OS's native calls through the resident layer when it is
 * installed (they keep working after main() returns and from OS callbacks),
 * newlib stdio otherwise. */
#include "resident.h"
#include "native.h"
#include "mem.h"
#include <fcntl.h>
#include <sys/stat.h>
/* TI-OS's storage serves one at a time, and looks for the place for a tenth of a second whenever somebody else has read elsewhere
 * meanwhile; while TI-OS opens an app or goes through its folders that is every time. The reading itself is fast (8 MB/s). So a turn has
 * to bring in much: little after a jump (it may be one of many), then twice as much each time, and all at once if it took long. */
#define AHEAD (128u << 10)
#define AHEAD_FIRST 8192u
typedef struct {
    int fd;
    FILE *fp;
    long pos, size, base;               /* base: what begins the file is skipped, see xf_skip */
    long os_at;                         /* where TI-OS is in the file, base included */
    uint8_t *buf;                       /* the file from AT on, HAVE bytes of it */
    long at;
    unsigned have, room, next;          /* next: how much to read when the reading goes on where the buffer ends */
} XF;
static void xf_close(XF *x)
{
    if (!x) return;
    if (x->fp) fclose(x->fp);
    if (x->fd >= 0) resident_close(x->fd);
    free(x->buf);
    free(x);
}
static XF *xf_open(const char *path)
{
    XF *x = calloc(1, sizeof *x);
    if (!x) return NULL;
    x->fd = -1;
    struct stat st;
    if (stat(path, &st)) { free(x); return NULL; }
    x->size = (long)st.st_size;
    if (resident_ready()) x->fd = resident_open(path, O_RDONLY, 0);
    else x->fp = fopen(path, "rb");
    /* alone, with TI-OS stopped, nothing else runs while a file is read */
    unsigned refused = native_refusals();
    for (x->room = x->fp ? 32768 : AHEAD; x->room >= AHEAD_FIRST && !(x->buf = malloc(x->room)); x->room /= 2) {}
    if (x->buf) native_forgive(refused);
    if ((x->fd < 0 && !x->fp) || !x->buf) { xf_close(x); return NULL; }
    return x;
}
/* N more bytes of the file at the end of the buffer */
static void xf_get(XF *x, unsigned n)
{
    long from = x->base + x->at + (long)x->have, left = x->size - x->at - (long)x->have;
    uint32_t t0 = hw_us();
    n -= (unsigned)(from + (long)n) & 4095u;                    /* the next one begins with a page of the storage */
    if ((long)n > left) n = left > 0 ? (unsigned)left : 0;
    if (x->os_at != from) {
        if (x->fp ? fseek(x->fp, from, SEEK_SET) != 0 : resident_seek(x->fd, (int)from, SEEK_SET) < 0) return;
        x->os_at = from;
    }
    for (unsigned end = x->have + n; x->have < end;) {
        int r = x->fp ? (int)fread(x->buf + x->have, 1, end - x->have, x->fp) : resident_read(x->fd, x->buf + x->have, end - x->have);
        if (r <= 0) break;
        x->have += (unsigned)r;
        x->os_at += r;
    }
    if (hw_us() - t0 > 30000) x->next = x->room;
}
/* POS is not in the buffer: read on from there */
static bool xf_fill(XF *x)
{
    bool on = x->have && x->pos == x->at + (long)x->have;
    unsigned n = on ? x->next : AHEAD_FIRST;
    x->next = 2 * n < x->room ? 2 * n : x->room;
    x->at = x->pos;
    x->have = 0;
    xf_get(x, n);
    return x->have > 0;
}
/* Playing begins at POS, and little of it is decoded yet: fill the buffer now that the storage is at that place anyway (15 ms then),
 * unless it holds ENOUGH bytes. The next look at the storage may take a third of a second, if the cover has been read meanwhile. */
static void xf_ahead(XF *x, unsigned enough)
{
    unsigned left = x->pos >= x->at && x->pos < x->at + (long)x->have ? (unsigned)(x->at + (long)x->have - x->pos) : 0;
    if (left >= enough || left + 8192 >= x->room) return;
    memmove(x->buf, x->buf + (x->pos - x->at) * (left > 0), left);
    x->at = x->pos;
    x->have = left;
    xf_get(x, x->room - left);
    x->next = x->room;
}
static size_t xf_read(void *buf, size_t one, size_t n, XF *x)
{
    size_t want = one * n, got = 0;
    if (x->pos >= x->size) return 0;
    if ((long)want > x->size - x->pos) want = (size_t)(x->size - x->pos);
    while (got < want) {
        if ((x->pos < x->at || x->pos >= x->at + (long)x->have) && !xf_fill(x)) break;
        size_t k = (size_t)(x->at + (long)x->have - x->pos);
        if (k > want - got) k = want - got;
        memcpy((char *)buf + got, x->buf + (x->pos - x->at), k);
        got += k;
        x->pos += (long)k;
    }
    return one ? got / one : 0;
}
static int xf_seek(XF *x, long off, int whence)
{
    long p = whence == SEEK_SET ? off : whence == SEEK_CUR ? x->pos + off : x->size + off;
    x->pos = p < 0 ? 0 : p > x->size ? x->size : p;
    return 0;
}
/* from now on the file begins N bytes later */
static void xf_skip(XF *x, long n)
{
    if (n > x->size) n = x->size;
    x->base += n;
    x->size -= n;
    x->at = x->pos = 0;
    x->have = 0;
}
static long xf_tell(XF *x) { return x->pos; }
#define fread(b, o, n, f) xf_read(b, o, n, f)
#define fseek(f, o, w) xf_seek(f, o, w)
#define ftell(f) xf_tell(f)

struct Decoder {
    AudioFormat fmt;
    XF *f;
    uint32_t rate;
    unsigned ch, bits, kbps;
    uint64_t total;          /* total output samples (per channel), 0 if unknown */
    uint64_t pos;            /* output samples delivered */
    int16_t pcm[2 * 4608];
    unsigned pcm_pos, pcm_n;
    bool eof;
    /* mp3 */
    struct mad_stream ms;
    struct mad_frame mf;
    struct mad_synth sy;
    uint8_t *in;
    bool guard_added;
    long data_start, data_end, first_frame, audio_start;
    uint8_t toc[100];
    bool has_toc;
    uint32_t xing_bytes;
    unsigned skip;           /* samples still to drop (encoder delay) */
    /* flac */
    drflac *fl;
    /* ogg */
    Mem mem;                 /* what the libraries have for this file */
    OggOpusFile *of;
    OggVorbis_File vf;
    bool vf_open;
    /* wav */
    long wav_data, wav_len, wav_read;
    unsigned wav_tag, wav_bps, wav_block;
};

static bool ends_with(const char *s, const char *suf)
{
    size_t n = strlen(s), m = strlen(suf);
    if (n < m) return false;
    for (size_t i = 0; i < m; ++i)
        if (tolower((unsigned char)s[n - m + i]) != suf[i]) return false;
    return true;
}

AudioFormat audio_format_of(const char *path)
{
    char tmp[16];
    size_t n = strlen(path);
    const char *p = path;
    if (ends_with(path, ".tns")) {
        size_t k = n - 4;
        if (k > 8) { memcpy(tmp, path + k - 8, 8); tmp[8] = 0; p = tmp; }
        else { memcpy(tmp, path, k); tmp[k] = 0; p = tmp; }
    }
    if (ends_with(p, ".mp3")) return FMT_MP3;
    if (ends_with(p, ".flac") || ends_with(p, ".fla")) return FMT_FLAC;
    if (ends_with(p, ".wav") || ends_with(p, ".wave")) return FMT_WAV;
    if (ends_with(p, ".ogg") || ends_with(p, ".oga") || ends_with(p, ".ogx") || ends_with(p, ".opus")) return FMT_OGG;
    return FMT_UNKNOWN;
}

static inline int16_t to_s16(mad_fixed_t value)
{
    if (value >= MAD_F_ONE) return 32767;
    if (value < -MAD_F_ONE) return -32768;
    int r = (value + (1 << (MAD_F_FRACBITS - 16))) >> (MAD_F_FRACBITS - 15);
    return r > 32767 ? 32767 : (int16_t)r;
}

/* ================================================================ MP3 */
static const unsigned mp3_rates[3][3] = {{44100, 48000, 32000}, {22050, 24000, 16000}, {11025, 12000, 8000}};
static const unsigned mp3_kbps[2][15] = {
    {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
    {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160}};

typedef struct { unsigned ver, rate, kbps, ch, spf, len; } Mp3Hdr;   /* ver 0 = MPEG1, 1 = MPEG2, 2 = MPEG2.5 */

static bool mp3_header(const uint8_t *h, Mp3Hdr *o)
{
    if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0) return false;
    unsigned v = (h[1] >> 3) & 3, layer = (h[1] >> 1) & 3, bi = h[2] >> 4, ri = (h[2] >> 2) & 3, pad = (h[2] >> 1) & 1;
    if (v == 1 || layer != 1 || bi == 0 || bi == 15 || ri == 3) return false;   /* layer III only */
    o->ver = v == 3 ? 0 : v == 2 ? 1 : 2;
    o->rate = mp3_rates[o->ver][ri];
    o->kbps = mp3_kbps[o->ver ? 1 : 0][bi];
    o->ch = ((h[3] >> 6) == 3) ? 1 : 2;
    o->spf = o->ver ? 576 : 1152;
    o->len = (o->ver ? 72000u : 144000u) * o->kbps / o->rate + pad;
    return true;
}

/* Find the first frame (confirmed by the following one), parse Xing/Info/VBRI
 * and the LAME gapless fields. */
static void mp3_probe(Decoder *d)
{
    uint8_t *buf = d->in;
    fseek(d->f, d->data_start, SEEK_SET);
    size_t n = fread(buf, 1, 8192, d->f);       /* usually enough; read more only if needed */
    Mp3Hdr h, h2;
    size_t i;
    for (i = 0;; ++i) {
        if (i + 4 + 1500 >= n && n == 8192) n += fread(buf + n, 1, INBUF - 8192, d->f);
        if (i + 4 >= n) return;
        if (!mp3_header(buf + i, &h)) continue;
        if (i + h.len + 4 < n && !mp3_header(buf + i + h.len, &h2)) continue;
        break;
    }
    d->first_frame = d->audio_start = d->data_start + (long)i;
    d->rate = h.rate;
    d->ch = h.ch;
    d->kbps = h.kbps;
    long stream = d->data_end - d->first_frame;
    const uint8_t *f = buf + i;
    unsigned side = h.ver == 0 ? (h.ch == 2 ? 32 : 17) : (h.ch == 2 ? 17 : 9);
    const uint8_t *x = f + 4 + side;
    if (i + 4 + side + 120 + 36 < n && (!memcmp(x, "Xing", 4) || !memcmp(x, "Info", 4))) {
        uint32_t flags = (uint32_t)x[4] << 24 | x[5] << 16 | x[6] << 8 | x[7];
        const uint8_t *p = x + 8;
        uint32_t frames = 0;
        if (flags & 1) { frames = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; p += 4; }
        if (flags & 2) { d->xing_bytes = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; p += 4; }
        if (flags & 4) { memcpy(d->toc, p, 100); d->has_toc = true; p += 100; }
        d->audio_start = d->first_frame + h.len;       /* the Xing/Info frame itself carries no audio */
        if (frames) {
            uint64_t total = (uint64_t)frames * h.spf;
            unsigned delay = 0, padding = 0;
            const uint8_t *lame = x + 120;
            if ((flags & 7) == 7 && isalpha(lame[0]) && isalpha(lame[1]) && isalpha(lame[2]) && isalpha(lame[3])) {
                delay = (unsigned)lame[0x15] << 4 | lame[0x16] >> 4;
                padding = (unsigned)(lame[0x16] & 15) << 8 | lame[0x17];
                if (delay > 3000 || padding > 3000) delay = padding = 0;
            }
            /* the Xing frame itself is silent and not counted; libmad adds 529 samples of decoder delay */
            unsigned trim_start = delay ? delay + 529 : 0;
            if (total > delay + padding) total -= delay + padding;
            d->skip = trim_start;
            d->total = total;
            if (d->xing_bytes) stream = d->xing_bytes;
            d->kbps = (unsigned)((uint64_t)stream * 8 * h.rate / ((uint64_t)frames * h.spf) / 1000);
        }
    } else if (i + 4 + 32 + 26 < n && !memcmp(f + 36, "VBRI", 4)) {
        const uint8_t *v = f + 36;
        uint32_t bytes = (uint32_t)v[10] << 24 | v[11] << 16 | v[12] << 8 | v[13];
        uint32_t frames = (uint32_t)v[14] << 24 | v[15] << 16 | v[16] << 8 | v[17];
        d->audio_start = d->first_frame + h.len;
        if (frames) {
            d->total = (uint64_t)frames * h.spf;
            d->kbps = (unsigned)((uint64_t)bytes * 8 * h.rate / d->total / 1000);
            d->xing_bytes = bytes;
        }
    }
    if (!d->total && h.kbps) d->total = (uint64_t)stream * 8 * h.rate / (h.kbps * 1000u);
}

static long id3v2_size(XF *f, long at)
{
    uint8_t h[10];
    fseek(f, at, SEEK_SET);
    if (fread(h, 1, 10, f) != 10 || memcmp(h, "ID3", 3)) return 0;
    long s = 10 + ((long)(h[6] & 127) << 21 | (long)(h[7] & 127) << 14 | (long)(h[8] & 127) << 7 | (h[9] & 127));
    if (h[5] & 0x10) s += 10;
    return s;
}

static bool mp3_fill_input(Decoder *d)
{
    size_t keep = 0;
    if (d->ms.next_frame) {
        keep = (size_t)(d->ms.bufend - d->ms.next_frame);
        memmove(d->in, d->ms.next_frame, keep);
    }
    if (d->guard_added) return false;
    long here = ftell(d->f);
    size_t want = INBUF - keep;
    if (here + (long)want > d->data_end) want = d->data_end > here ? (size_t)(d->data_end - here) : 0;
    size_t got = want ? fread(d->in + keep, 1, want, d->f) : 0;
    if (got == 0) {
        memset(d->in + keep, 0, MAD_BUFFER_GUARD);
        got = MAD_BUFFER_GUARD;
        d->guard_added = true;
    }
    mad_stream_buffer(&d->ms, d->in, keep + got);
    d->ms.error = MAD_ERROR_NONE;
    return true;
}

static bool mp3_decode_frame(Decoder *d)
{
    for (unsigned tries = 0; tries < 2000; ++tries) {
        hw_service();
        if (!d->ms.buffer || d->ms.error == MAD_ERROR_BUFLEN) {
            if (!mp3_fill_input(d)) return false;
        }
        if (mad_frame_decode(&d->mf, &d->ms)) {
            if (d->ms.error == MAD_ERROR_BUFLEN) continue;
            if (MAD_RECOVERABLE(d->ms.error)) continue;
            return false;
        }
        mad_synth_frame(&d->sy, &d->mf);
        unsigned n = d->sy.pcm.length, ch = d->sy.pcm.channels;
        if (n > 4608 / 2) n = 4608 / 2;
        const mad_fixed_t *l = d->sy.pcm.samples[0], *r = d->sy.pcm.samples[ch > 1 ? 1 : 0];
        for (unsigned i = 0; i < n; ++i) {
            d->pcm[2 * i] = to_s16(l[i]);
            d->pcm[2 * i + 1] = to_s16(r[i]);
        }
        d->pcm_pos = 0;
        d->pcm_n = n;
        if (d->skip) {
            unsigned s = d->skip < n ? d->skip : n;
            d->pcm_pos = s;
            d->skip -= s;
        }
        if (d->sy.pcm.samplerate) d->rate = d->sy.pcm.samplerate;
        if (d->pcm_pos < d->pcm_n) return true;
    }
    return false;
}

static void mp3_reset(Decoder *d)
{
    mad_synth_finish(&d->sy);
    mad_frame_finish(&d->mf);
    mad_stream_finish(&d->ms);
    mad_stream_init(&d->ms);
    mad_frame_init(&d->mf);
    mad_synth_init(&d->sy);
    d->guard_added = false;
    d->pcm_pos = d->pcm_n = 0;
}

static bool mp3_open(Decoder *d)
{
    d->in = malloc(INBUF + MAD_BUFFER_GUARD);
    if (!d->in) return false;
    fseek(d->f, 0, SEEK_END);
    d->data_end = ftell(d->f);
    if (d->data_end > 128) {
        uint8_t t[3];
        fseek(d->f, d->data_end - 128, SEEK_SET);
        if (fread(t, 1, 3, d->f) == 3 && !memcmp(t, "TAG", 3)) d->data_end -= 128;
    }
    d->data_start = id3v2_size(d->f, 0);
    long extra;
    while ((extra = id3v2_size(d->f, d->data_start)) > 0) d->data_start += extra;  /* stacked tags */
    mp3_probe(d);
    if (!d->rate) return false;
    d->bits = 16;
    mad_stream_init(&d->ms);
    mad_frame_init(&d->mf);
    mad_synth_init(&d->sy);
    fseek(d->f, d->audio_start, SEEK_SET);
    return true;
}

static bool mp3_seek(Decoder *d, uint64_t target)
{
    long stream = d->xing_bytes ? (long)d->xing_bytes : d->data_end - d->first_frame;
    long off;
    if (d->total && d->has_toc) {
        uint64_t per = target * 100000u / d->total;           /* 0.001 % units */
        unsigned i = (unsigned)(per / 1000);
        if (i > 99) i = 99;
        unsigned a = d->toc[i], b = i < 99 ? d->toc[i + 1] : 256;
        uint64_t frac = per - (uint64_t)i * 1000;
        uint64_t q = (uint64_t)a * 1000 + (uint64_t)(b - a) * frac;     /* /256000 */
        off = (long)(q * (uint64_t)stream / 256000u);
    } else if (d->total) {
        off = (long)((uint64_t)stream * target / d->total);
    } else return false;
    if (off < 0) off = 0;
    if (off > stream) off = stream;
    fseek(d->f, d->first_frame + off, SEEK_SET);
    mp3_reset(d);
    d->skip = 0;
    d->pos = target;
    return true;
}

/* ================================================================ FLAC */
static size_t fl_read(void *u, void *out, size_t n) { hw_service(); return fread(out, 1, n, (XF *)u); }
static drflac_bool32 fl_seek(void *u, int off, drflac_seek_origin o)
{
    return fseek((XF *)u, off, o == DRFLAC_SEEK_SET ? SEEK_SET : o == DRFLAC_SEEK_CUR ? SEEK_CUR : SEEK_END) == 0;
}
static drflac_bool32 fl_tell(void *u, drflac_int64 *c) { *c = ftell((XF *)u); return DRFLAC_TRUE; }

/* Seeking. dr_flac finds a position by reading every frame from the start of the file, or from
 * the seek table's point before it, which is up to 10 s of music: that can take TI-OS seconds.
 * (Its quicker search needs the checksums that DR_FLAC_NO_CRC leaves out.) But every frame's
 * header says which sample it begins with, and has a checksum of its own: look for headers
 * around the place where the position should be, and let dr_flac read on from the right one. */
#define FL_HEAD 16              /* the longest header */

/* A frame header of this stream at p? Then its first sample and how many the frame has. */
static bool fl_header(const drflac *fl, const uint8_t *p, uint64_t *first, unsigned *count)
{
    static const uint8_t depth[8] = {0, 8, 12, 0, 16, 20, 24, 32};
    if (p[0] != 0xff || (p[1] & 0xfe) != 0xf8 || (p[3] & 1)) return false;
    unsigned size = p[2] >> 4, rate = p[2] & 15, ch = p[3] >> 4, bits = p[3] >> 1 & 7, at = 5, more = 0;
    if (!size || rate == 15 || ch > 10 || bits == 3 || (ch < 8 ? ch + 1 : 2) != fl->channels) return false;
    if (bits && depth[bits] != fl->bitsPerSample) return false;
    while (more < 8 && (p[4] & 0x80u >> more)) ++more;       /* a number coded like a UTF-8 character */
    if (more == 1 || more > 7) return false;
    uint64_t v = p[4] & (0xffu >> (more + 1));
    for (unsigned k = 1; k < more; ++k, ++at) {
        if ((p[at] & 0xc0) != 0x80) return false;
        v = v << 6 | (p[at] & 0x3f);
    }
    if (size == 6) *count = p[at++] + 1u;
    else if (size == 7) { *count = (p[at] << 8 | p[at + 1]) + 1u; at += 2; }
    else *count = size == 1 ? 192 : size < 6 ? 576u << (size - 2) : 256u << (size - 8);
    at += rate == 12 ? 1 : rate > 12 ? 2 : 0;
    uint8_t crc = 0;
    for (unsigned k = 0; k < at; ++k) {
        crc ^= p[k];
        for (int b = 0; b < 8; ++b) crc = (uint8_t)(crc & 0x80 ? crc << 1 ^ 7 : crc << 1);
    }
    *first = p[1] & 1 ? v : v * fl->maxBlockSizeInPCMFrames;
    return crc == p[at] && *count <= fl->maxBlockSizeInPCMFrames;
}

/* The first frame that begins at or after AT and before HI. It counts only if the next one
 * goes on where it ends: music can look like a header by chance. */
static bool fl_next(Decoder *d, long at, long hi, long *pos, uint64_t *first)
{
    uint8_t *b = (uint8_t *)d->pcm;                         /* free while seeking */
    const unsigned room = sizeof d->pcm;
    unsigned n = 0, count = 0;
    long base = at;                                         /* where b[0] is in the file */
    bool have = false;
    if (fseek(d->f, at, SEEK_SET)) return false;
    for (long end = at + (1 << 19); base < end;) {
        hw_service();
        size_t got = fread(b + n, 1, n + 4096 <= room ? 4096 : room - n, d->f);
        n += (unsigned)got;
        unsigned k = 0;
        for (; k + FL_HEAD < n; ++k) {
            if (b[k] != 0xff) continue;
            uint64_t s;
            unsigned c;
            if (!fl_header(d->fl, b + k, &s, &c)) continue;
            if (have && s == *first + count) return true;
            if (base + (long)k >= hi) return false;
            have = true;
            *pos = base + (long)k;
            *first = s;
            count = c;
        }
        if (!got) return false;
        memmove(b, b + k, n - k);
        base += (long)k;
        n -= k;
    }
    return false;
}

static bool fl_find(Decoder *d, uint64_t target, drflac_seekpoint *sp)
{
    const drflac *fl = d->fl;
    const uint64_t block = fl->maxBlockSizeInPCMFrames;
    long lo = (long)fl->firstFLACFramePosInBytes, hi = d->f->size, was = ftell(d->f);
    uint64_t lo_s = 0, hi_s = fl->totalPCMFrameCount;
    if (!lo || !block || !hi_s || target >= hi_s) return false;
    /* until dr_flac has only two or three frames, or a few KB (silence), to read */
    for (int tries = 0; tries < 20 && target - lo_s > 2 * block && hi - lo > 16384; ++tries) {
        long at = (hi - lo) / 2;
        if (tries < 6 || (tries & 1)) {                     /* where it should be, less a frame and a half */
            uint64_t want = target - lo_s - block * 3 / 2;
            at = (long)((uint64_t)(hi - lo) * want / (hi_s - lo_s));
        }
        at += lo + 1;
        long pos;
        uint64_t s;
        if (at >= hi || !fl_next(d, at, hi, &pos, &s) || s <= lo_s || s >= hi_s) hi = at < hi ? at : hi - 1;
        else if (s > target) { hi = at; hi_s = s; }
        else { lo = pos; lo_s = s; }
    }
    fseek(d->f, was, SEEK_SET);                             /* dr_flac may go on from there */
    if (!lo_s && hi - lo > 16384) return false;             /* nothing found: a strange file */
    sp->firstPCMFrame = lo_s;
    sp->flacFrameOffset = (drflac_uint64)lo - fl->firstFLACFramePosInBytes;
    sp->pcmFrameCount = (drflac_uint16)block;
    return true;
}

static bool flac_seek(Decoder *d, uint64_t target)
{
    drflac *fl = d->fl;
    drflac_seekpoint sp, *table = fl->pSeekpoints;
    drflac_uint32 points = fl->seekpointCount;
    bool near = target >= fl->currentPCMFrame && target - fl->currentPCMFrame < 4u * fl->maxBlockSizeInPCMFrames;
    if (!near && fl_find(d, target, &sp)) { fl->pSeekpoints = &sp; fl->seekpointCount = 1; }
    bool ok = drflac_seek_to_pcm_frame(fl, target);
    fl->pSeekpoints = table;
    fl->seekpointCount = points;
    return ok;
}

static bool flac_open(Decoder *d)
{
    /* an ID3 tag in front (some taggers write one): dr_flac would look for the rest of the header inside it */
    for (long n; (n = id3v2_size(d->f, 0)) > 0;) xf_skip(d->f, n);
    fseek(d->f, 0, SEEK_SET);
    d->fl = drflac_open(fl_read, fl_seek, fl_tell, d->f, NULL);
    if (!d->fl) return false;
    d->rate = d->fl->sampleRate;
    d->ch = d->fl->channels;
    d->bits = d->fl->bitsPerSample;
    d->total = d->fl->totalPCMFrameCount;
    long here = ftell(d->f);
    fseek(d->f, 0, SEEK_END);
    long size = ftell(d->f);
    fseek(d->f, here, SEEK_SET);
    if (d->total && d->rate) d->kbps = (unsigned)((uint64_t)size * 8 * d->rate / d->total / 1000);
    return d->rate >= 8000;
}

/* ================================================================ DOWNMIX */
/* Stereo downmix for 3-8 channel audio, so surround files keep their centre (vocals) and
   rear channels. Q14 gains per input channel in Vorbis/Opus order (FL C FR ...), from
   opusfile's OP_STEREO_DOWNMIX_Q14 (BSD) so every format sounds the same. */
static const int16_t DMX[6][8][2] = {
    {{9598, 0}, {6786, 6786}, {0, 9598}},
    {{6924, 0}, {0, 6924}, {5996, 3464}, {3464, 5996}},
    {{10666, 0}, {7537, 7537}, {0, 10666}, {9234, 5331}, {5331, 9234}},
    {{8668, 0}, {6129, 6129}, {0, 8668}, {7507, 4335}, {4335, 7507}, {6129, 6129}},
    {{7459, 0}, {5275, 5275}, {0, 7459}, {6460, 3731}, {3731, 6460}, {4568, 4568}, {5275, 5275}},
    {{6368, 0}, {4502, 4502}, {0, 6368}, {5515, 3183}, {3183, 5515}, {5515, 3183}, {3183, 5515}, {4502, 4502}},
};
/* FLAC and WAV store FL FR C LFE ...: where each of their channels sits in the Vorbis order */
static const uint8_t WAVE_ORDER[6][8] = {
    {0, 2, 1}, {0, 1, 2, 3}, {0, 2, 1, 3, 4}, {0, 2, 1, 5, 3, 4}, {0, 2, 1, 6, 5, 3, 4}, {0, 2, 1, 7, 5, 6, 3, 4},
};

static void downmix(int16_t *dst, const int16_t *src, unsigned frames, unsigned ch, bool wave_order)
{
    const int16_t(*m)[2] = DMX[ch - 3];
    const uint8_t *ord = WAVE_ORDER[ch - 3];
    for (unsigned i = 0; i < frames; ++i, src += ch) {
        int32_t l = 8192, r = 8192;
        for (unsigned c = 0; c < ch; ++c) {
            const int16_t *g = m[wave_order ? ord[c] : c];
            l += src[c] * g[0];
            r += src[c] * g[1];
        }
        l >>= 14;
        r >>= 14;
        dst[2 * i] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
        dst[2 * i + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
    }
}

static bool flac_refill(Decoder *d)
{
    unsigned want = 4608 / 2;
    if (d->ch <= 2) {
        drflac_uint64 got = drflac_read_pcm_frames_s16(d->fl, want, d->pcm);
        if (!got) return false;
        if (d->ch == 1)
            for (int i = (int)got - 1; i >= 0; --i) d->pcm[2 * i] = d->pcm[2 * i + 1] = d->pcm[i];
        d->pcm_n = (unsigned)got;
    } else {
        static int16_t multi[8 * 512];
        unsigned chunk = 512 > want ? want : 512;
        drflac_uint64 got = drflac_read_pcm_frames_s16(d->fl, chunk, multi);
        if (!got) return false;
        downmix(d->pcm, multi, (unsigned)got, d->ch, true);
        d->pcm_n = (unsigned)got;
    }
    d->pcm_pos = 0;
    return true;
}

/* ================================================================ OGG */
/* Which codec is in this Ogg file? The first packet starts the first page. */
static AudioFormat ogg_codec(XF *f)
{
    uint8_t h[27 + 255 + 16];
    xf_seek(f, 0, SEEK_SET);
    size_t n = xf_read(h, 1, sizeof h, f);
    xf_seek(f, 0, SEEK_SET);
    if (n < 28 || memcmp(h, "OggS", 4)) return FMT_UNKNOWN;
    size_t at = 27 + h[26];
    if (at + 8 > n) return FMT_UNKNOWN;
    if (!memcmp(h + at, "OpusHead", 8)) return FMT_OPUS;
    if (!memcmp(h + at, "\x01vorbis", 7)) return FMT_VORBIS;
    return FMT_UNKNOWN;
}

static int of_cb_read(void *s, unsigned char *p, int n) { hw_service(); return (int)xf_read(p, 1, (size_t)n, (XF *)s); }
static int of_cb_seek(void *s, opus_int64 off, int whence) { return xf_seek((XF *)s, (long)off, whence); }
static opus_int64 of_cb_tell(void *s) { return xf_tell((XF *)s); }

/* A call into opusfile, which sees to it itself when it gets no memory, or into Tremor, which does not: see mem.h */
typedef struct { Decoder *d; void *out; int room; ogg_int64_t to; long got; } OggCall;
static void of_open(void *x)
{
    static const OpusFileCallbacks cb = {of_cb_read, of_cb_seek, of_cb_tell, NULL};
    Decoder *d = ((OggCall *)x)->d;
    int err = 0;
    d->of = op_open_callbacks(d->f, &cb, NULL, 0, &err);
}
static void of_read(void *x) { OggCall *c = x; c->got = op_read_stereo(c->d->of, c->out, c->room); }
static void of_seek(void *x) { OggCall *c = x; c->got = op_pcm_seek(c->d->of, c->to); }
static long opus_call(void (*f)(void *), OggCall *c) { c->got = -1; return mem_try(&c->d->mem, false, f, c) ? c->got : -1; }

static bool opus_open(Decoder *d)
{
    OggCall c = {.d = d};
    opus_call(of_open, &c);
    if (!d->of) return false;
    d->rate = 48000;                     /* Opus always decodes at 48 kHz */
    d->ch = (unsigned)op_channel_count(d->of, -1);
    ogg_int64_t total = op_pcm_total(d->of, -1);
    d->total = total > 0 ? (uint64_t)total : 0;
    opus_int32 br = op_bitrate(d->of, -1);
    d->kbps = br > 0 ? (unsigned)((br + 500) / 1000) : 0;
    d->bits = 16;
    return true;
}

static bool opus_refill(Decoder *d)
{
    for (int tries = 0; tries < 8; ++tries) {
        OggCall c = {.d = d, .out = d->pcm, .room = (int)(sizeof d->pcm / sizeof d->pcm[0])};
        int n = (int)opus_call(of_read, &c);
        if (n > 0) { d->pcm_pos = 0; d->pcm_n = (unsigned)n; return true; }
        if (n == 0) return false;        /* end */
        if (n != OP_HOLE) return false;  /* OP_HOLE: a gap in the data, keep going */
    }
    return false;
}

static size_t ov_cb_read(void *p, size_t one, size_t n, void *s) { hw_service(); return xf_read(p, one, n, (XF *)s); }
static int ov_cb_seek(void *s, ogg_int64_t off, int whence) { return xf_seek((XF *)s, (long)off, whence); }
static int ov_cb_close(void *s) { (void)s; return 0; }
static long ov_cb_tell(void *s) { return xf_tell((XF *)s); }

static void vb_open(void *x)
{
    OggCall *c = x;
    ov_callbacks cb = {ov_cb_read, ov_cb_seek, ov_cb_close, ov_cb_tell};
    c->got = ov_open_callbacks(c->d->f, &c->d->vf, NULL, 0, cb);
}
static void vb_read(void *x) { OggCall *c = x; int bs = 0; c->got = ov_read(&c->d->vf, c->out, c->room, &bs); }
static void vb_seek(void *x) { OggCall *c = x; c->got = ov_pcm_seek(&c->d->vf, c->to); }
static long vorbis_call(void (*f)(void *), OggCall *c)
{
    if (mem_try(&c->d->mem, true, f, c)) return c->got;
    c->d->vf_open = false;               /* there is nothing left of it */
    return OV_EFAULT;
}

static bool vorbis_open(Decoder *d)
{
    OggCall c = {.d = d};
    if (vorbis_call(vb_open, &c) < 0) return false;
    d->vf_open = true;
    vorbis_info *vi = ov_info(&d->vf, -1);
    if (!vi || vi->rate < 8000 || vi->channels < 1 || vi->channels > 8) return false;
    d->rate = (uint32_t)vi->rate;
    d->ch = (unsigned)vi->channels;
    ogg_int64_t total = ov_pcm_total(&d->vf, -1);
    d->total = total > 0 ? (uint64_t)total : 0;
    long br = ov_bitrate(&d->vf, -1);
    d->kbps = br > 0 ? (unsigned)((br + 500) / 1000) : 0;
    d->bits = 16;
    return true;
}

static bool vorbis_refill(Decoder *d)
{
    static int16_t multi[8 * 1024];
    for (int tries = 0; tries < 8 && d->vf_open; ++tries) {
        unsigned ch = d->ch ? d->ch : 1;
        if (ch > 8) ch = 8;
        OggCall call = {.d = d, .out = multi, .room = (int)(ch * 1024 * 2)};
        long got = vorbis_call(vb_read, &call);
        if (got == 0) return false;
        if (got < 0) { if (got == OV_HOLE) continue; return false; }
        vorbis_info *vi = ov_info(&d->vf, -1);
        unsigned c = vi && vi->channels > 0 && vi->channels <= 8 ? (unsigned)vi->channels : ch;
        unsigned frames = (unsigned)got / (2 * c);
        if (c >= 3) downmix(d->pcm, multi, frames, c, false);
        else
            for (unsigned i = 0; i < frames; ++i) {
                d->pcm[2 * i] = multi[i * c];
                d->pcm[2 * i + 1] = multi[i * c + c - 1];
            }
        d->pcm_pos = 0;
        d->pcm_n = frames;
        if (frames) return true;
    }
    return false;
}

/* ================================================================ WAV */
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static bool wav_open(Decoder *d)
{
    uint8_t h[12];
    if (fread(h, 1, 12, d->f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return false;
    bool fmt = false;
    for (;;) {
        uint8_t c[8];
        if (fread(c, 1, 8, d->f) != 8) return false;
        uint32_t len = rd32(c + 4);
        if (!memcmp(c, "fmt ", 4)) {
            uint8_t b[40];
            unsigned n = len < 40 ? len : 40;
            if (fread(b, 1, n, d->f) != n) return false;
            d->wav_tag = b[0] | b[1] << 8;
            d->ch = b[2] | b[3] << 8;
            d->rate = rd32(b + 4);
            d->wav_block = b[12] | b[13] << 8;
            d->wav_bps = b[14] | b[15] << 8;
            if (d->wav_tag == 0xFFFE && n >= 26) d->wav_tag = b[24] | b[25] << 8;
            fseek(d->f, (long)(len - n + (len & 1)), SEEK_CUR);
            fmt = true;
        } else if (!memcmp(c, "data", 4)) {
            if (!fmt) return false;
            d->wav_data = ftell(d->f);
            d->wav_len = (long)len;
            break;
        } else {
            fseek(d->f, (long)(len + (len & 1)), SEEK_CUR);
        }
    }
    if (!d->ch || d->ch > 8 || !d->wav_block || d->rate < 8000 || d->rate > 384000) return false;
    if (!((d->wav_tag == 1 && (d->wav_bps == 8 || d->wav_bps == 16 || d->wav_bps == 24 || d->wav_bps == 32)) ||
          (d->wav_tag == 3 && d->wav_bps == 32)))
        return false;
    if (d->wav_block < d->wav_bps / 8 * d->ch) return false;
    fseek(d->f, 0, SEEK_END);
    long end = ftell(d->f);
    if (d->wav_data + d->wav_len > end || d->wav_len == 0 || d->wav_len == (long)0xFFFFFFFF) d->wav_len = end - d->wav_data;
    d->total = d->wav_len > 0 ? (uint64_t)d->wav_len / d->wav_block : 0;
    if (!d->total) return false;
    d->bits = d->wav_bps;
    d->kbps = d->rate * d->wav_block * 8 / 1000;
    fseek(d->f, d->wav_data, SEEK_SET);
    return true;
}

static int wav_sample(const uint8_t *p, unsigned bps, unsigned tag)
{
    switch (bps) {
    case 8: return ((int)p[0] - 128) << 8;
    case 16: return (int16_t)(p[0] | p[1] << 8);
    case 24: return (int16_t)(p[1] | p[2] << 8);
    default:
        if (tag == 3) {
            union { uint32_t u; float f; } v = {rd32(p)};
            float x = v.f * 32767.0f;
            return x > 32767 ? 32767 : x < -32768 ? -32768 : (int)x;
        }
        return (int16_t)(p[2] | p[3] << 8);
    }
}

static bool wav_refill(Decoder *d)
{
    static uint8_t raw[16384];
    long left = d->wav_len - d->wav_read;
    unsigned frames = sizeof raw / d->wav_block;
    if (frames > 2304) frames = 2304;
    if ((long)frames * d->wav_block > left) frames = (unsigned)(left / d->wav_block);
    if (!frames) return false;
    size_t got = fread(raw, 1, frames * d->wav_block, d->f);
    frames = (unsigned)(got / d->wav_block);
    if (!frames) return false;
    d->wav_read += (long)frames * d->wav_block;
    unsigned bytes = d->wav_bps / 8;
    for (unsigned i = 0; i < frames; ++i) {
        const uint8_t *p = raw + i * d->wav_block;
        if (d->ch >= 3) {
            int16_t s[8];
            for (unsigned c = 0; c < d->ch; ++c) s[c] = (int16_t)wav_sample(p + c * bytes, d->wav_bps, d->wav_tag);
            downmix(d->pcm + 2 * i, s, 1, d->ch, true);
            continue;
        }
        int l = wav_sample(p, d->wav_bps, d->wav_tag);
        int r = d->ch > 1 ? wav_sample(p + bytes, d->wav_bps, d->wav_tag) : l;
        d->pcm[2 * i] = (int16_t)l;
        d->pcm[2 * i + 1] = (int16_t)r;
    }
    d->pcm_pos = 0;
    d->pcm_n = frames;
    return true;
}

/* ================================================================ API */
Decoder *dec_open(const char *path, char *err, unsigned errlen)
{
    AudioFormat fmt = audio_format_of(path);
    if (fmt == FMT_UNKNOWN) { snprintf(err, errlen, "Unsupported file type"); return NULL; }
    Decoder *d = calloc(1, sizeof *d);
    unsigned refused = native_refusals();
    if (!d) { snprintf(err, errlen, DEC_NO_MEMORY); return NULL; }
    mem_ring(&d->mem);
    d->fmt = fmt;
    d->f = xf_open(path);
    if (!d->f) { snprintf(err, errlen, native_starved(refused) ? DEC_NO_MEMORY : "Cannot open the file"); free(d); return NULL; }
    if (fmt == FMT_OGG) {
        d->fmt = fmt = ogg_codec(d->f);
        if (fmt == FMT_UNKNOWN) { snprintf(err, errlen, "Not an Ogg Vorbis or Opus file"); dec_close(d); return NULL; }
    }
    bool ok = fmt == FMT_MP3 ? mp3_open(d) : fmt == FMT_FLAC ? flac_open(d) : fmt == FMT_WAV ? wav_open(d)
            : fmt == FMT_OPUS ? opus_open(d) : vorbis_open(d);
    if (!ok) {
        snprintf(err, errlen, native_starved(refused) ? DEC_NO_MEMORY : fmt == FMT_MP3 ? "Not a valid MP3 file" : fmt == FMT_FLAC ? "Cannot decode this FLAC file"
                              : fmt == FMT_WAV ? "Unsupported WAV format" : fmt == FMT_OPUS ? "Cannot decode this Opus file"
                                                                                           : "Cannot decode this Vorbis file");
        dec_close(d);
        return NULL;
    }
    return d;
}

void dec_close(Decoder *d)
{
    if (!d) return;
    if (d->fmt == FMT_MP3 && d->in) {
        mad_synth_finish(&d->sy);
        mad_frame_finish(&d->mf);
        mad_stream_finish(&d->ms);
    }
    if (d->fl) drflac_close(d->fl);
    if (d->of) op_free(d->of);
    if (d->vf_open) ov_clear(&d->vf);
    mem_drop(&d->mem);
    xf_close(d->f);
    free(d->in);
    free(d);
}

static bool refill(Decoder *d)
{
    if (d->eof) return false;
    bool ok = d->fmt == FMT_MP3 ? mp3_decode_frame(d) : d->fmt == FMT_FLAC ? flac_refill(d) : d->fmt == FMT_WAV ? wav_refill(d)
            : d->fmt == FMT_OPUS ? opus_refill(d) : vorbis_refill(d);
    if (!ok) d->eof = true;
    return ok;
}

unsigned dec_read(Decoder *d, int16_t *lr, unsigned frames)
{
    unsigned done = 0;
    while (done < frames) {
        if (d->fmt == FMT_MP3 && d->total && d->skip == 0 && d->pos >= d->total) break;   /* gapless end trim */
        if (d->pcm_pos >= d->pcm_n && !refill(d)) break;
        unsigned n = d->pcm_n - d->pcm_pos;
        if (n > frames - done) n = frames - done;
        if (d->fmt == FMT_MP3 && d->total && d->pos + n > d->total) n = (unsigned)(d->total - d->pos);
        if (!n) break;
        memcpy(lr + 2 * done, d->pcm + 2 * d->pcm_pos, n * 4);
        d->pcm_pos += n;
        d->pos += n;
        done += n;
    }
    return done;
}

bool dec_seek(Decoder *d, uint32_t ms)
{
    uint64_t target = (uint64_t)ms * d->rate / 1000;
    if (d->total && target >= d->total) target = d->total ? d->total - 1 : 0;
    d->eof = false;
    d->pcm_pos = d->pcm_n = 0;
    if (d->fmt == FMT_MP3) return mp3_seek(d, target);
    if (d->fmt == FMT_FLAC) {
        if (!flac_seek(d, target)) return false;
        d->pos = target;
        return true;
    }
    if (d->fmt == FMT_OPUS) {
        OggCall c = {.d = d, .to = (ogg_int64_t)target};
        if (opus_call(of_seek, &c)) return false;
        d->pos = target;
        return true;
    }
    if (d->fmt == FMT_VORBIS) {
        OggCall c = {.d = d, .to = (ogg_int64_t)target};
        if (!d->vf_open || vorbis_call(vb_seek, &c)) return false;
        d->pos = target;
        return true;
    }
    d->wav_read = (long)(target * d->wav_block);
    fseek(d->f, d->wav_data + d->wav_read, SEEK_SET);
    d->pos = target;
    return true;
}

void dec_ahead(Decoder *d) { xf_ahead(d->f, d->kbps ? d->kbps * 150u : AHEAD); }      /* 1.2 s of music */
uint32_t dec_rate(const Decoder *d) { return d->rate; }
uint32_t dec_duration_ms(const Decoder *d) { return d->rate ? (uint32_t)(d->total * 1000 / d->rate) : 0; }
uint32_t dec_pos_ms(const Decoder *d) { return d->rate ? (uint32_t)(d->pos * 1000 / d->rate) : 0; }
AudioFormat dec_format(const Decoder *d) { return d->fmt; }
unsigned dec_bitrate_kbps(const Decoder *d) { return d->kbps; }
unsigned dec_bits(const Decoder *d) { return d->bits; }
unsigned dec_channels(const Decoder *d) { return d->ch; }
