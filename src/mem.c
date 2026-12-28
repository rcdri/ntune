#include "mem.h"
#include "hw.h"
#include <setjmp.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { Mem *ring; bool leave; jmp_buf out; } Try;
#define TRIES 6
static Try *volatile tries[TRIES];

/* Two tasks can be in here, TI-OS's and nTune's own, and one try within another: the library reads a song's tags. Each Try lies on the
 * stack of the function that makes it, so the one that counts is the nearest above this frame. */
static inline __attribute__((always_inline)) Try *mine(void)
{
    uintptr_t here = (uintptr_t)__builtin_frame_address(0);
    Try *t = NULL;
    for (int i = 0; i < TRIES; ++i) {
        Try *a = tries[i];
        if ((uintptr_t)a > here && (!t || a < t)) t = a;
    }
    return t;
}

static void *refused(void)
{
    Try *t = mine();
    if (t && t->leave) longjmp(t->out, 1);
    return NULL;
}

#define MOST 0x04000000u                        /* more than the calculator has */
void *mem_malloc(size_t n)
{
    Mem *m = n < MOST ? malloc(sizeof *m + n) : NULL;
    if (!m) return refused();
    Try *t = mine();
    mem_ring(m);
    if (t) {
        m->next = t->ring;
        m->prev = t->ring->prev;
        m->prev->next = t->ring->prev = m;
    }
    return m + 1;
}
void *mem_calloc(size_t k, size_t n)
{
    uint64_t t = (uint64_t)k * n;
    void *p = mem_malloc(t < MOST ? (size_t)t : MOST);
    return p ? memset(p, 0, (size_t)t) : NULL;
}
void *mem_realloc(void *p, size_t n)
{
    if (!p) return mem_malloc(n);
    Mem *was = (Mem *)p - 1;
    bool alone = was->next == was;
    Mem *m = n < MOST ? realloc(was, sizeof *m + n) : NULL;
    if (!m) return refused();
    if (alone) mem_ring(m);
    else m->next->prev = m->prev->next = m;
    return m + 1;
}
char *mem_strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = mem_malloc(n);
    return p ? memcpy(p, s, n) : NULL;
}
void mem_free(void *p)
{
    if (!p) return;
    Mem *m = (Mem *)p - 1;
    m->next->prev = m->prev;
    m->prev->next = m->next;
    free(m);
}
void mem_drop(Mem *ring)
{
    while (ring->next != ring) mem_free(ring->next + 1);
}

bool mem_try(Mem *ring, bool leave, void (*f)(void *), void *x)
{
    Try t;
    t.ring = ring;
    t.leave = leave;
    volatile int at = 0;
    uint32_t c = hw_crit_enter();
    while (at < TRIES && tries[at]) ++at;
    if (at < TRIES) tries[at] = &t;
    hw_crit_exit(c);
    if (at == TRIES) return false;
    volatile bool ok = true;
    if (setjmp(t.out)) {
        mem_drop(ring);
        ok = false;
    } else f(x);
    tries[at] = NULL;
    return ok;
}
_Static_assert(sizeof(Mem) % 8 == 0, "the blocks stay aligned");
