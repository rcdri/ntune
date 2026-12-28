/* oom.c FILES...: every single piece of memory that nTune asks for to read a file's tags and cover and to play it is refused once, alone
 * (mode 0), or with all that follow (mode 1), each time in a process of its own. Address 0 is memory on the calculator: writing there without
 * a look stops everything (Tremor did, until nTune 1.3.11). Nothing may crash, and what it had must go back. */
#include "tags.h"
#include "decoder.h"
#include "art.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
extern void *__real_malloc(size_t); extern void *__real_calloc(size_t, size_t); extern void *__real_realloc(void *, size_t); extern char *__real_strdup(const char *);
static long count, fail_at = -1; static int mode;
extern unsigned refusals;
static int no(void) { ++count; int r = fail_at >= 0 && (mode ? count >= fail_at : count == fail_at); refusals += r; return r; }
void *__wrap_malloc(size_t n) { return no() ? NULL : __real_malloc(n); }
void *__wrap_calloc(size_t k, size_t n) { return no() ? NULL : __real_calloc(k, n); }
void *__wrap_realloc(void *p, size_t n) { return no() ? NULL : __real_realloc(p, n); }
char *__wrap_strdup(const char *s) { return no() ? NULL : __real_strdup(s); }
static int run(const char *path)
{
    static int16_t out[2 * 2048]; long sum = 0;
    const char *ext = strrchr(path, '.');
    if (!strcmp(ext, ".jpg") || !strcmp(ext, ".png")) {
        char dir[200]; snprintf(dir, sizeof dir, "/tmp/oom%d", getpid()); char c[300]; snprintf(c, sizeof c, "mkdir -p %s && cp %s %s/cover%s", dir, path, dir, ext); system(c);
        snprintf(c, sizeof c, "%s/none.wav", dir); static uint16_t px[132 * 132]; uint32_t id; int r = art_decode(c, 132, px, &id, NULL, NULL); snprintf(c, sizeof c, "rm -r %s", dir); system(c); return r;
    }
    TagInfo t; tags_read(path, &t); size_t al = 0; uint8_t *a = art_find(path, &al); free(a);
    static uint16_t px[132 * 132]; uint32_t id; art_decode(path, 132, px, &id, NULL, NULL);
    char err[100]; Decoder *x = dec_open(path, err, sizeof err);
    if (!x) return -1;
    uint32_t dur = dec_duration_ms(x);
    for (int k = 0; k < 12; ++k) sum += dec_read(x, out, 2048);
    for (int s = 1; s < 4; ++s) { dec_seek(x, dur * s / 4); for (int k = 0; k < 8; ++k) sum += dec_read(x, out, 2048); }
    dec_seek(x, 0); for (int k = 0; k < 4; ++k) sum += dec_read(x, out, 2048);
    dec_close(x); return (int)sum;
}
int main(int c, char **v)
{
    if (c == 5 && !strcmp(v[1], "-1")) { fail_at = atol(v[2]); mode = atoi(v[3]); int r = run(v[4]); fail_at = -1; printf("run %d, %ld allocations\n", r, count); return 0; }
    int total = 0;
    for (int i = 1; i < c; ++i) {
        count = 0; int r = run(v[i]); long n = count; int bad = 0;
        for (long k = 1; k <= n; ++k) for (int m = 0; m < 2; ++m) {
            char ks[20], ms[4]; snprintf(ks, sizeof ks, "%ld", k); snprintf(ms, sizeof ms, "%d", m);
            fflush(stdout); pid_t p = fork();
            if (!p) { char o[100]; snprintf(o, sizeof o, "/tmp/oomlog.%d", getppid()); freopen(o, "w", stderr); freopen("/dev/null", "w", stdout); execl("/proc/self/exe", v[0], "-1", ks, ms, v[i], NULL); _exit(99); }
            int st; waitpid(p, &st, 0);
            if (st) {
                ++bad; char o[200]; snprintf(o, sizeof o, "grep -a -m1 'runtime error\\|ERROR: ' /tmp/oomlog.%d | cut -c1-150; grep -a -m4 '#[0-9]' /tmp/oomlog.%d | sed 's/^ *//' | cut -c1-110", getpid(), getpid());
                printf("%s allocation %ld of %ld%s: status %x\n", v[i], k, n, m ? " and all after it" : "", st); fflush(stdout); system(o);
            }
        }
        printf("%s: %ld times memory, %d bad\n", strrchr(v[i], '/') ? strrchr(v[i], '/') + 1 : v[i], n, bad); fflush(stdout); total += bad; (void)r;
    }
    return total != 0;
}
