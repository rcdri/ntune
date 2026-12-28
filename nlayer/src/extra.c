/* nLayer. Copyright (C) 2026 rcdri. Mozilla Public License 2.0, see include/layer.h. */
/* Things of TI-OS's that programs in the background need now and then. */
#include "own.h"
#include <string.h>

#define CODE(p) ((p) >= 0x10000000u && (p) < 0x11000000u && !((p) & 3u))
#define DATA(p) ((p) >= 0x11000000u && (p) < 0x14000000u && !((p) & 3u))
static uint32_t branch_to(uint32_t at)                      /* of the "bl" or "b" there, or 0 */
{
    uint32_t w = CODE(at) ? R32(at) : 0, to = at + 8 + (uint32_t)((int32_t)(w << 8) >> 6);
    return (w >> 24 | 1u) == 0xEBu && CODE(to) ? to : 0;
}

unsigned layer_waiting(unsigned *room)
{
    uint32_t size = os ? R32(osd->queue + 0x1c) : 0, left = os ? R32(osd->queue + 0x28) : 0;
    if (room) *room = left / 7u;
    return size > left ? (size - left) / 7u : 0;
}

unsigned layer_heap(unsigned *refused)
{
    if (refused) *refused = direct_refused;
    uint32_t pool = os_find() ? R32(osd->heap) : 0;
    return DATA(pool) && R32(pool + 20) == 0x44594e41u ? R32(pool + 44) | 1u : 0;           /* "DYNA" */
}

/* TI-OS begins its timer for the standby anew when it goes on after a while of work. The function for that is called at the same place in all known
 * builds. GUI task. */
void layer_keep_awake(void)
{
    static void (*begin)(void);
    static bool looked;
    static uint32_t last;
    if (!looked) {
        looked = true;
        uint32_t f = os ? branch_to(0x10020328) : 0;
        if (f && R32(f) == 0xe92d4010u && R32(f + 4) == 0xe59f403cu && R32(f + 8) == 0xe5943000u && R32(f + 12) == 0xe3530000u) begin = (void (*)(void))(uintptr_t)f;
    }
    if (!begin || layer_ms() - last < 1000) return;
    last = layer_ms();
    begin();
}

void layer_refresh_browser(void)
{
    if (!os || os_view() != 4) return;
    os->home();
    os->browse(0x1B5A);
}

/* ---- the box. Ndless's show_msgbox_2b would do, but not from everywhere: here TI-OS's function is called itself, so another system call may be under
 * way. It tells Esc and the second button apart no more than TI-OS does: the last key does. */
static volatile bool asking;
static unsigned last_key;
void ask_event(const struct s_ns_event *e) { if (asking && (e->type & 0xFFu) == 8) last_key = e->key & 0xFFFFu; }
static const uint16_t *wide(uint16_t *to, unsigned room, const char *s)
{
    unsigned n = 0;
    for (const uint8_t *p = (const uint8_t *)s; *p && n + 1 < room;) {
        unsigned c = *p++;
        for (int more = c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0, first = 1; more; --more, first = 0) c = (first ? c & (more == 2 ? 0x0Fu : 0x1Fu) : c) << 6 | ((*p & 0xC0u) == 0x80u ? *p++ & 0x3Fu : 0);
        to[n++] = (uint16_t)c;
    }
    to[n] = 0;
    return to;
}
int layer_ask(const char *title, const char *text, const char *first, const char *second)
{
    static uint16_t t[40], m[800], a[32], b[32];
    static const char *kind[] = {"DLG", NULL};
    if (!os || asking || os->current_task() != hub->gui) return 0;
    last_key = 0;
    asking = true;
    int r = os->ask(0, wide(t, 40, title), wide(m, 800, text), wide(a, 32, first), 1, wide(b, 32, second), 2, kind);
    asking = false;
    return last_key == LAYER_KEY_ESC ? 0 : r;
}

/* ---- the storage. Nucleus's file system driver has a function for its size; a search in My Documents leads to the driver. One task at a time: a
 * lock, which NU_Get_First takes and gives back in the function that it calls first. */
typedef int (*Space)(uint16_t disk, uint8_t *sectors, uint16_t *bytes, uint32_t *free, uint32_t *all);
bool layer_storage(uint64_t *total, uint64_t *available)
{
    static Space space;
    static int (*take)(unsigned), (*give)(unsigned);
    static uint16_t disk;
    static bool looked, known;
    if (!looked) {
        looked = true;
        if (!os_find()) return false;
        DSTAT d;
        memset(&d, 0, sizeof d);
        uint32_t check = branch_to((uint32_t)(uintptr_t)os->first + 12);
        if (!check || R32(check + 4) != 0xe3a00006u || R32(check + 76) != 0xe3a00006u) return false;
        uint32_t t = branch_to(check + 8), g = branch_to(check + 80);
        if (!t || !g || os->first(&d, "A:\\documents\\*")) return false;
        uint32_t mount = (uint32_t)(uintptr_t)d.unknown6;
        os->done(&d);
        if (!DATA(mount)) return false;
        uint32_t driver = R32(mount + 4), f = DATA(driver) ? R32(driver + 20 + 23 * 4) : 0;
        if (!CODE(f) || R32(f) != 0xe92d4800u) return false;
        disk = (uint16_t)(R32(mount + 20) >> 16);
        take = (int (*)(unsigned))(uintptr_t)t;
        give = (int (*)(unsigned))(uintptr_t)g;
        space = (Space)(uintptr_t)f;
        known = true;
    }
    if (!known) return false;
    uint8_t sectors = 0;
    uint16_t bytes = 0;
    uint32_t left = 0, all = 0;
    if (take(6)) return false;
    int r = space(disk, &sectors, &bytes, &left, &all);
    give(6);
    if (r || !sectors || bytes < 512 || bytes > 8192 || !all || left > all) return false;
    *total = (uint64_t)all * sectors * bytes;
    *available = (uint64_t)left * sectors * bytes;
    return true;
}
