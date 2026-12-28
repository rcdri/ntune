#include "reopen.h"
#include "hw.h"
#include "osmap.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

/* OS 6.4.0.74, CX II-T: where TI-OS has found that a document is not one of its own, Ndless (plh_hook_44 in its
 * ploaderhook.c) has put "ldr pc, [pc, #-4]" and the address of its hook. The path, from My Documents on, is on the
 * stack. After a program has run Ndless goes back to where the function ends, with all registers as they were. */
#define HOOK_AT os_at(0x100281acu)
#define BACK_TO (HOOK_AT - 0x30u)
extern uint32_t reopen_gates[4][16];                    /* reopen_gate.S */
enum { NEXT = 13, BACK = 14 };                          /* words of a gate */

static const OwnFile *files;
static void (*opened_cb)(void), (*other_cb)(void);

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

void reopen_know(OwnFile l[OWN_FILES], const char *path)
{
    struct stat st;
    const char *n = path ? base_name(path) : "";
    if (!*n || strlen(n) >= sizeof l[0].name || stat(path, &st) || !st.st_mtime) return;
    int at = 0;
    while (at < OWN_FILES && l[at].name[0]) {
        if (l[at].size == (uint32_t)st.st_size && l[at].changed == (uint32_t)st.st_mtime && !strcasecmp(l[at].name, n)) return;
        ++at;
    }
    static int oldest;
    if (at == OWN_FILES) at = oldest++ % OWN_FILES;
    l[at].size = 0;                                     /* matches nothing meanwhile */
    strcpy(l[at].name, n);
    l[at].changed = (uint32_t)st.st_mtime;
    hw_barrier();
    l[at].size = (uint32_t)st.st_size;
}

static char last[270];                                  /* the last file that was not known to be ours */
void reopen_learn(OwnFile l[OWN_FILES])
{
    struct stat st;                                     /* (nTune's screens can also be asked for without that) */
    if (*last && l[0].size && !stat(last, &st) && (uint32_t)st.st_size == l[0].size) reopen_know(l, last);
    *last = 0;
}

static int ours(const char *half)
{
    char path[280];
    size_t n = strnlen(half, 256);
    if (!n || n == 256) return 0;
    const char *name = base_name(half);
    for (int i = 0; i < OWN_FILES; ++i) {
        if (!files[i].size || strcasecmp(name, files[i].name)) continue;
        struct stat st;
        strcpy(path, "/documents/");
        strcat(path, half + (*half == '/'));
        if (stat(path, &st)) return 0;
        /* a name can stand here more than once: a newer version was copied over the old one, or it lies in two folders */
        for (int k = i; k < OWN_FILES; ++k)
            if (files[k].size == (uint32_t)st.st_size && files[k].changed == (uint32_t)st.st_mtime && !strcasecmp(name, files[k].name)) {
                opened_cb();
                return 1;
            }
        return 0;
    }
    return 0;
}

/* From one of the gates, in TI-OS's GUI task: is it one of ours? */
__attribute__((used)) int reopen_ours(const char *half)
{
    if (ours(half)) return 1;
    snprintf(last, sizeof last, "/documents/%.250s", half + (*half == '/'));
    other_cb();
    return 0;
}

bool reopen_install(const OwnFile l[OWN_FILES], void (*opened)(void), void (*other)(void))
{
    static unsigned used;
    static const uint32_t end[4] = {0xe59d1724u, 0xe5942000u, 0xe1510002u, 0x1a000037u};      /* what follows BACK_TO */
    static const uint32_t head[5] = {0xe92d5fffu, 0xe50d0004u, 0xe24f0014u, 0xe580d000u, 0xe51d0004u};       /* Ndless's HOOK_DEFINE */
    volatile uint32_t *at = (volatile uint32_t *)HOOK_AT;
    uint32_t next = at[1];
    if (used && next == (uint32_t)(uintptr_t)reopen_gates[used - 1]) return true;
    if (used == 4) return false;
    if (at[0] != 0xe51ff004u || (next & 3u) || next < 0x10000000u || next >= 0x14000000u - 64u) return false;
    if (memcmp((const void *)BACK_TO, end, sizeof end) || memcmp((const void *)(uintptr_t)(next + 8u), head, sizeof head)) return false;
    files = l;
    opened_cb = opened;
    other_cb = other;
    uint32_t *gate = reopen_gates[used++];
    gate[NEXT] = next;
    gate[BACK] = BACK_TO;
    hw_sync_code(gate, 64);
    at[1] = (uint32_t)(uintptr_t)gate;
    hw_sync_code((const void *)HOOK_AT, 8);
    return true;
}
