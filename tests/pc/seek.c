/* seek.c ROUNDS FILES...: seeks all over the files. What comes after a seek must be exactly what is there when the file is
 * played from the start (WAV, FLAC), and finding it must not read half the file: the calculator reads 5 MB a second. */
#include "decoder.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned long reads, bytes, jumps;
size_t __real_fread(void *b, size_t o, size_t n, FILE *f);
size_t __wrap_fread(void *b, size_t o, size_t n, FILE *f) { size_t r = __real_fread(b, o, n, f); ++reads; bytes += r * o; return r; }
int __real_fseek(FILE *f, long o, int w);
int __wrap_fseek(FILE *f, long o, int w) { ++jumps; return __real_fseek(f, o, w); }
int main(int c, char **v)
{
    int bad = 0;
    for (int i = 2; i < c; ++i) {
        char err[100];
        Decoder *d = dec_open(v[i], err, sizeof err);
        if (!d) { printf("%s: %s\n", v[i], err); return 1; }
        size_t n = 0, cap = 0, r; int16_t *all = NULL;
        do { if (n + 4096 > cap) all = realloc(all, (cap = cap * 2 + 65536) * 4); n += r = dec_read(d, all + 2 * n, 4096); } while (r);
        uint32_t dur = dec_duration_ms(d), rate = dec_rate(d), wrong = 0; unsigned long most = 0, sum = 0, mostj = 0, mostr = 0, sumj = 0;
        bool exact = dec_format(d) == FMT_FLAC || dec_format(d) == FMT_WAV;
        static int16_t out[2 * 3000];
        srand(1);
        int rounds = atoi(v[1]);
        for (int k = 0; k < rounds; ++k) {
            uint32_t ms = k < 8 ? (uint32_t[]){dur / 2, dur / 2 - 10, dur / 2 + 10, dur - 1, dur - 100, 1, dur - 3000, 0}[k] : (uint32_t)(((uint64_t)rand() << 15 ^ (uint64_t)rand()) % dur);
            if (k > 20 && k % 3 == 0) ms = dec_pos_ms(d) + (rand() % 400) - 200;            /* also near by, both ways */
            if (ms >= dur) ms = dur - 1;
            size_t at = (size_t)((uint64_t)ms * rate / 1000);
            reads = bytes = jumps = 0;
            if (!dec_seek(d, ms)) { printf("  %u ms: failed\n", ms); ++wrong; continue; }
            r = dec_read(d, out, 1);
            if (bytes > most) most = bytes;
            if (jumps > mostj) mostj = jumps;
            if (reads > mostr) mostr = reads;
            sum += bytes; sumj += jumps;
            r += dec_read(d, out + 2 * r, 1 + (unsigned)rand() % 2999);
            if (exact && (at + r > n || memcmp(out, all + 2 * at, r * 4))) { if (wrong++ < 3) printf("  %u ms (sample %zu, %zu read): wrong\n", ms, at, r); }
        }
        const char *name = strrchr(v[i], '/');
        bool slow = most > 300000 + 2 * (unsigned long)dec_bitrate_kbps(d) * 125;       /* two seconds of it */
        printf("  %-22s %4u s: %d seeks, %u wrong; read %lu KB each, %lu at most (%lu pieces); %.1f jumps each, %lu at most%s\n", name ? name + 1 : v[i], dur / 1000, rounds, wrong, sum / rounds / 1024, most / 1024, mostr, (double)sumj / rounds, mostj, slow ? ": TOO MUCH" : "");
        bad |= wrong || slow;
        free(all); dec_close(d);
    }
    return bad;
}
