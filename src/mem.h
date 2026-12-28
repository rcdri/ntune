/* Memory that belongs together, and what happens when there is none left.
 *
 * Address 0 is memory on the calculator, and its exception vectors are there: whoever writes to what malloc has refused stops
 * everything. Tremor never looks, and neither does its use of libogg (one Ogg song opened while a game has taken all the memory). So a
 * call into them is made by mem_try(): without memory it ends right there, and all that they had for this file goes back. The
 * library's lists are made in the same way. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
typedef struct Mem { struct Mem *next, *prev; } Mem;            /* in front of every block, and the ring that they form */
static inline void mem_ring(Mem *ring) { ring->next = ring->prev = ring; }
void mem_drop(Mem *ring);                                       /* every block in it goes back */
static inline void mem_move(Mem *to, Mem *from)                 /* TO gets all that FROM has, and nothing else */
{
    if (from->next == from) { mem_ring(to); return; }
    *to = *from;
    to->next->prev = to->prev->next = to;
    mem_ring(from);
}
/* F(X), with the memory that it asks for in RING. LEAVE: when there is none F is left at once, all of RING goes back, and the result
 * is false. Otherwise F gets NULL and has to see to it, the result is true. */
bool mem_try(Mem *ring, bool leave, void (*f)(void *), void *x);
/* within such a call; also libogg's, Tremor's and opusfile's (vendor/ogg/include/ogg/os_types.h) */
void *mem_malloc(size_t n);
void *mem_calloc(size_t k, size_t n);
void *mem_realloc(void *p, size_t n);
char *mem_strdup(const char *s);
void mem_free(void *p);
