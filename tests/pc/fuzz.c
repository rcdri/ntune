/* fuzz.c SEEDFILES...: damaged copies of real files through everything nTune does with a file it finds */
#include "tags.h"
#include "decoder.h"
#include "art.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static uint32_t rs = 1;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static long left;                      /* a cover is given up after so many questions; -1: never */
static bool stop(void) { return left >= 0 && left-- == 0; }
static const uint8_t odd[] = {0, 1, 0x7f, 0x80, 0xff, 0xfe, 0x20, 0x40};
int main(int c, char **v)
{
    long rounds = atol(v[1]); rs = (uint32_t)atol(v[2]) * 2654435761u + 1; const char *dir = v[3];
    int nf = c - 4; uint8_t **d = malloc(sizeof *d * nf); size_t *n = malloc(sizeof *n * nf);
    for (int i = 0; i < nf; ++i) {
        FILE *f = fopen(v[4 + i], "rb"); fseek(f, 0, SEEK_END); n[i] = (size_t)ftell(f); rewind(f);
        d[i] = malloc(n[i]); fread(d[i], 1, n[i], f); fclose(f);
    }
    long opened = 0, art = 0;
    for (long r = 0; r < rounds; ++r) {
        int i = (int)(rnd() % nf); size_t m = n[i]; uint8_t *b = malloc(m + 64); memcpy(b, d[i], m);
        const char *ext = strrchr(v[4 + i], '.'); char path[200], st[250];
        /* damage: cut short, zeros at the end (a copy in progress), bytes changed near the start or anywhere, a piece moved */
        int kinds = 1 + rnd() % 3;
        while (kinds--) switch (rnd() % 7) {
        case 0: m = rnd() % (m + 1); break;
        case 1: { size_t k = rnd() % (m + 1); memset(b + k, 0, m - k); break; }
        case 2: case 3: for (int k = 1 + rnd() % 12; k-- && m;) b[rnd() % (m < 4096 ? m : 4096)] = rnd() % 3 ? (uint8_t)rnd() : odd[rnd() % 8]; break;
        case 4: for (int k = 1 + rnd() % 60; k-- && m;) b[rnd() % m] = (uint8_t)rnd(); break;
        case 5: if (m > 16) { size_t a = rnd() % (m - 8), l = 4; uint32_t x = rnd() % 4 ? rnd() : rnd() % 2 ? 0xffffffffu : 0x7fffffffu; memcpy(b + a % 2048 % (m - 8), &x, l); } break;
        case 6: if (m > 64) { size_t l = rnd() % (m / 4) + 1, a = rnd() % (m - l), t = rnd() % (m - l); memmove(b + t, b + a, l); } break;
        }
        snprintf(path, sizeof path, "%s/f%s", dir, ext);
        FILE *f = fopen(path, "wb"); fwrite(b, 1, m, f); fclose(f); free(b);
        snprintf(st, sizeof st, "%s/last%s", dir, ext); unlink(st); link(path, st);
        if (!strcmp(ext, ".jpg") || !strcmp(ext, ".png")) {
            char cov[200]; snprintf(cov, sizeof cov, "%s/a/cover%s", dir, ext); rename(path, cov);
            char o1[200]; snprintf(o1, sizeof o1, "%s/a/cover%s", dir, !strcmp(ext, ".jpg") ? ".png" : ".jpg"); unlink(o1);
            snprintf(path, sizeof path, "%s/a/none.wav", dir);
            static uint16_t px[132 * 132]; uint32_t id; left = rnd() % 2 ? -1 : (long)(rnd() % 400);
            art += art_decode(path, 132, px, &id, NULL, stop) == 1;
            continue;
        }
        TagInfo t; tags_read(path, &t);
        size_t al = 0; uint8_t *a = art_find(path, &al); free(a);
        char err[100]; Decoder *x = dec_open(path, err, sizeof err); static int16_t out[2 * 2048];
        if (x) {
            ++opened;
            uint32_t dur = dec_duration_ms(x);
            for (int s = 0; s < 4; ++s) {
                for (int k = 0; k < 12 && dec_read(x, out, 1 + rnd() % 2048); ++k) {}
                dec_seek(x, s == 0 ? 0 : dur ? rnd() % (dur + 2000) : rnd() % 100000); dec_pos_ms(x);
            }
            for (int k = 0; k < 6 && dec_read(x, out, 2048); ++k) {}
            dec_close(x);
        }
        unlink(path);
    }
    for (int i = 0; i < nf; ++i) free(d[i]);
    free(d); free(n);
    printf("%ld rounds, %ld files still opened, %ld covers decoded\n", rounds, opened, art);
}
