#include "trace.h"
#include "hw.h"
#include "osptr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------- finger, pointer, corner */
typedef struct { uint32_t ms, reports; uint16_t x, y, px; uint8_t py, flags; } Entry;
#define N 4096u
static Entry ring[N];
static volatile uint32_t count;
static uint32_t last_look;

void trace_step(uint32_t now, bool known, int px, int py, unsigned flags)
{
    Entry e = {now, 0, 0, 0, known ? (uint16_t)px : 0xFFFFu, known ? (uint8_t)py : 0xFFu, 0};
    bool touch = false, press = false;
    if (!osptr_pad(&e.x, &e.y, &touch, &press, &e.reports)) e.x = e.y = 0xFFFF;
    flags |= (touch ? TR_TOUCH : 0u) | (press ? TR_PRESS : 0u);
    if (last_look && now - last_look > 25) flags |= TR_LATE;
    last_look = now;
    e.flags = (uint8_t)flags;
    const Entry *p = &ring[(count - 1) & (N - 1)];
    if (count && p->x == e.x && p->y == e.y && p->px == e.px && p->py == e.py && !((p->flags ^ e.flags) & ~TR_LATE & 0xFFu) &&
        !(e.flags & TR_LATE)) return;
    ring[count & (N - 1)] = e;
    ++count;
}

static char *put(char *p, uint32_t v)
{
    char d[10];
    int n = 0;
    do d[n++] = (char)('0' + v % 10); while (v /= 10);
    while (n) *p++ = d[--n];
    return p;
}
size_t trace_text(char *b, size_t room)
{
    char *p = b;
    uint32_t end = count, i = end > N - 16 ? end - (N - 16) : 0, last = 0, seen = 0;      /* the oldest may be overwritten right now */
    for (bool first = true; i != end && (size_t)(p - b) + 40 < room; ++i, first = false) {
        Entry e = ring[i & (N - 1)];
        p = put(p, first ? 0 : e.ms - last); *p++ = ' ';
        p = put(p, first ? 0 : e.reports - seen); *p++ = ' ';
        p = put(p, e.x); *p++ = ' ';
        p = put(p, e.y); *p++ = ' ';
        p = put(p, e.px); *p++ = ' ';
        p = put(p, e.py); *p++ = ' ';
        p = put(p, e.flags); *p++ = '\n';
        last = e.ms;
        seen = e.reports;
    }
    *p = 0;
    return (size_t)(p - b);
}

/* ------------------------------------------------------------- how fast it is */
#define BLOCK 262144u
__attribute__((noinline)) static void m_clock(uint32_t *b) { (void)b;        /* 4000 x (250 adds, subs, bne) */
    __asm__ volatile("mov r0, #4000\n1:\n\t.rept 250\n\tadd r1, r1, #1\n\t.endr\n\tsubs r0, r0, #1\n\tbne 1b" ::: "r0", "r1", "cc"); }
__attribute__((noinline)) static void m_jump(uint32_t *b) { (void)b;         /* 262144 x (subs, bne) */
    __asm__ volatile("mov r0, #262144\n1:\tsubs r0, r0, #1\n\tbne 1b" ::: "r0", "cc"); }
__attribute__((noinline)) static void m_line(uint32_t *b) {                  /* one word of each cache line */
    uint32_t n = BLOCK / 32;
    __asm__ volatile("1:\tldr r2, [%0], #32\n\tsubs %1, %1, #1\n\tbne 1b" : "+r"(b), "+r"(n) :: "r2", "cc", "memory"); }
__attribute__((noinline)) static void m_read(uint32_t *b) {                  /* eight words at a time */
    uint32_t n = BLOCK / 32;
    __asm__ volatile("1:\tldmia %0!, {r2-r8, r12}\n\tsubs %1, %1, #1\n\tbne 1b" : "+r"(b), "+r"(n) :: "r2", "r3", "r4", "r5", "r6", "r7", "r8", "r12", "cc", "memory"); }
__attribute__((noinline)) static void m_write(uint32_t *b) {
    uint32_t n = BLOCK / 32;
    __asm__ volatile("1:\tstmia %0!, {r2-r8, r12}\n\tsubs %1, %1, #1\n\tbne 1b" : "+r"(b), "+r"(n) :: "r2", "r3", "r4", "r5", "r6", "r7", "r8", "r12", "cc", "memory"); }
__attribute__((noinline)) static void m_words(uint32_t *b) {                 /* single words, not in the cache */
    uint32_t n = BLOCK / 16;
    __asm__ volatile("1:\tstr r2, [%0], #16\n\tsubs %1, %1, #1\n\tbne 1b" : "+r"(b), "+r"(n) :: "r2", "cc", "memory"); }
__attribute__((noinline)) static void m_change(uint32_t *b) {                /* read and write back */
    uint32_t n = BLOCK / 32;
    __asm__ volatile("1:\tldr r2, [%0]\n\tstr r2, [%0], #32\n\tsubs %1, %1, #1\n\tbne 1b" : "+r"(b), "+r"(n) :: "r2", "cc", "memory"); }
static void m_io(uint32_t *b) { (void)b; for (int i = 0; i < 2000; ++i) (void)R32(0xC0000C00u); }        /* the LCD controller */
static void m_timer(uint32_t *b) { (void)b; for (int i = 0; i < 2000; ++i) (void)R32(0x900D0004u); }
static void m_sram(uint32_t *b) { (void)b; for (int i = 0; i < 4000; ++i) (void)*(const volatile uint32_t *)(0xA4000000u + 4u * (i & 1023)); }

static uint32_t shortest(void (*f)(uint32_t *), uint32_t *b)        /* of eight times, in 1/32768 s */
{
    uint32_t best = ~0u;
    for (int i = 0; i < 8; ++i) {
        uint32_t c = hw_crit_enter(), t = hw_ticks(), s;            /* a few ms: TI-OS's tick comes every 10 */
        while ((s = hw_ticks()) == t) {}
        f(b);
        t = hw_ticks() - s;
        hw_crit_exit(c);
        if (t < best) best = t;
    }
    return best;
}

size_t measure_text(char *b, size_t room, const char *path)
{
    static const struct { const char *name; void (*f)(uint32_t *); } T[] = {
        {"clock", m_clock}, {"jump", m_jump}, {"line", m_line}, {"read", m_read}, {"write", m_write}, {"words", m_words},
        {"change", m_change}, {"io", m_io}, {"timer", m_timer}, {"sram", m_sram}};
    size_t n = (size_t)snprintf(b, room, "MEASURED us:");
    uint8_t *m = malloc(BLOCK + 32);
    if (m) {
        uint32_t *a = (uint32_t *)(((uintptr_t)m + 31) & ~(uintptr_t)31);
        memset(a, 0, BLOCK);
        for (unsigned i = 0; i < sizeof T / sizeof *T; ++i)
            n += (size_t)snprintf(b + n, room - n, " %s=%lu", T[i].name, (unsigned long)(shortest(T[i].f, a) * 15625u / 512u));
        FILE *f = path ? fopen(path, "rb") : NULL;
        if (f) {
            setvbuf(f, NULL, _IONBF, 0);
            fseek(f, 0, SEEK_END);
            long size = ftell(f);
            for (int i = 0; i < 3 && size > 65536; ++i) {
                uint32_t t = hw_ticks();
                fseek(f, (size - 65536) / 3 * i, SEEK_SET);
                size_t got = fread(a, 1, 65536, f);
                t = hw_ticks() - t;
                n += (size_t)snprintf(b + n, room - n, " file%d=%lu", i, got == 65536 ? (unsigned long)(t * 15625u / 512u) : 0ul);
            }
            fclose(f);
        }
        free(m);
    }
    n += (size_t)snprintf(b + n, room - n, "\nCLOCKS: %08lx\n", (unsigned long)R32(0x90140030u));
    return n;
}
