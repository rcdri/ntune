/* nLayer. Copyright (C) 2026 rcdri. Mozilla Public License 2.0, see include/layer.h. */
#include "tios.h"
#include "layer.h"
#include <string.h>

const OsCalls *os;
const OsData *osd;

/* ---- 6.4.0.74, CX II-T */
static const OsCalls calls_640_t = {
    .malloc = (void *)0x10420840, .free = (void *)0x10a0a1d0, .realloc = (void *)0x104208c4,
    .fopen = (void *)0x10423cdc, .fread = (void *)0x10423e80, .fwrite = (void *)0x10424314, .fclose = (void *)0x1042375c,
    .fseek = (void *)0x10424074, .ftell = (void *)0x104241d4, .remove = (void *)0x104246d0, .rename = (void *)0x1049392c,
    .stat = (void *)0x10493d10, .mkdir = (void *)0x104921b8, .rmdir = (void *)0x10493b78,
    .opendir = (void *)0x10492674, .readdir = (void *)0x1049380c, .closedir = (void *)0x1049154c,
    .current_task = (void *)0x10429278, .create_task = (void *)0x1042a0b0, .rest = (void *)0x104299ac,
    .get_event = (void *)0x102ffea8, .send_event = (void *)0x1042c96c, .refresh = (void *)0x10006db8, .hide_pointer = (void *)0x103ce078,
    .ask = (void *)0x10040eac, .home = (void *)0x10336548, .browse = (void *)0x1033729c, .first = (void *)0x1049603c, .done = (void *)0x10495f70};
static const OsData data_640_t = {
    .event_site = 0x102ffed4, .event_was = {0xe1a05000, 0xe1a00004}, .event_skip = 0x102ffee0,
    .display = 0x113c1b48, .queue = 0x1140a818, .ticks = 0x1147c234, .tick_num = 2625, .tick_den = 256, .heap = 0x113260e8,
    .pointer = 0x113c3868, .awake = 0x1140a698, .shape = 0x1148d1fc, .busy = 0x113c4a90, .touch = 0x1144dcb8, .shown = 0x11488ab8,
    .gui = 0x113c66cc};
/* How these functions begin, to know the build by, and the places that name the data. get_event's beginning is not among them: other
 * frameworks (nKits') change that one, and nLayer lives beside them. */
static const uint32_t marks_640_t[][3] = {
    {0x10420840, 0xe92d4030, 0xe2505000}, {0x10a0a1d0, 0xeae47967, 0xe92d4010}, {0x104208c4, 0xe92d41f0, 0xe2715001},
    {0x10423cdc, 0xe92d40f0, 0xe1a07000}, {0x10423e80, 0xe92d45f8, 0xe2534000}, {0x10424314, 0xe92d47f0, 0xe2534000},
    {0x1042375c, 0xe92d4038, 0xe1a04000}, {0x10424074, 0xe92d40f8, 0xe2504000}, {0x104241d4, 0xe92d4038, 0xe2504000},
    {0x104246d0, 0xe92d4030, 0xe24ddf41}, {0x1049392c, 0xe92d41f0, 0xe24ddf82}, {0x10493d10, 0xe92d4070, 0xe24ddd09},
    {0x104921b8, 0xe92d4070, 0xe24ddc01}, {0x10493b78, 0xe92d4030, 0xe24ddf41}, {0x10492674, 0xe92d41f0, 0xe24ddc01},
    {0x1049380c, 0xe92d4038, 0xe1a04000}, {0x1049154c, 0xe92d4038, 0xe1a04000}, {0x10429278, 0xe59f3028, 0xe5930000},
    {0x1042a0b0, 0xe92d4ff0, 0xe24dd00c}, {0x104299ac, 0xe92d4010, 0xe24dd008}, {0x1042c96c, 0xe92d4070, 0xe59f4058},
    {0x10006db8, 0xe3a03103, 0xe5932018}, {0x102ffecc, 0xe3a00001, 0xeb0400be}, {0x102ffedc, 0xebfffd4b, 0xebf480d1},
    {0x1042c750, 0x1140a818, 0xe92d40f0}, {0x104208c0, 0x113260e8, 0xe92d41f0}, {0x1000e7c8, 0xe5930180, 0xe12fff1e},
    {0x1002035c, 0x113c4a90, 0x1148d1fc}, {0x103ce078, 0xe92d4010, 0xe59f4044}, {0x1001d5c4, 0x1144dcb8, 0},
    {0x10336548, 0xe92d4070, 0xebfff992}, {0x1049603c, 0xe92d40f8, 0xe1a04000}, {0x10495f70, 0xe92d4010, 0xe1a04000}, {0x103378cc, 0x113c66cc, 0}};

/* ---- 6.4.0.74, CX II (from a report of tools/probe) */
static const OsCalls calls_640 = {
    .malloc = (void *)0x10420100, .free = (void *)0x109abd6c, .realloc = (void *)0x10420184,
    .fopen = (void *)0x1042359c, .fread = (void *)0x10423740, .fwrite = (void *)0x10423bd4, .fclose = (void *)0x1042301c,
    .fseek = (void *)0x10423934, .ftell = (void *)0x10423a94, .remove = (void *)0x10423f90, .rename = (void *)0x104931ec,
    .stat = (void *)0x104935d0, .mkdir = (void *)0x10491a78, .rmdir = (void *)0x10493438,
    .opendir = (void *)0x10491f34, .readdir = (void *)0x104930cc, .closedir = (void *)0x10490e0c,
    .current_task = (void *)0x10428b38, .create_task = (void *)0x10429970, .rest = (void *)0x1042926c,
    .get_event = (void *)0x102ff938, .send_event = (void *)0x1042c22c, .refresh = (void *)0x10006db8, .hide_pointer = (void *)0x103cd938,
    .ask = (void *)0x10040d90, .home = (void *)0x10335e08, .browse = (void *)0x10336b5c, .first = (void *)0x104958fc, .done = (void *)0x10495830};
static const OsData data_640 = {
    .event_site = 0x102ff964, .event_was = {0xe1a05000, 0xe1a00004}, .event_skip = 0x102ff970,
    .display = 0x11362b48, .queue = 0x113ab818, .ticks = 0x1141d22c, .tick_num = 2625, .tick_den = 256, .heap = 0x112c72a0,
    .pointer = 0x11364868, .awake = 0x113ab698, .shape = 0x1142e1f4, .busy = 0x11365a90, .touch = 0x113eecb0, .shown = 0x11429ab0,
    .gui = 0x113676cc};
static const uint32_t marks_640[][3] = {
    {0x10420100, 0xe92d4030, 0xe2505000}, {0x109abd6c, 0xeae5f0b2, 0xe92d4010}, {0x10420184, 0xe92d41f0, 0xe2715001},
    {0x1042359c, 0xe92d40f0, 0xe1a07000}, {0x10423740, 0xe92d45f8, 0xe2534000}, {0x10423bd4, 0xe92d47f0, 0xe2534000},
    {0x1042301c, 0xe92d4038, 0xe1a04000}, {0x10423934, 0xe92d40f8, 0xe2504000}, {0x10423a94, 0xe92d4038, 0xe2504000},
    {0x10423f90, 0xe92d4030, 0xe24ddf41}, {0x104931ec, 0xe92d41f0, 0xe24ddf82}, {0x104935d0, 0xe92d4070, 0xe24ddd09},
    {0x10491a78, 0xe92d4070, 0xe24ddc01}, {0x10493438, 0xe92d4030, 0xe24ddf41}, {0x10491f34, 0xe92d41f0, 0xe24ddc01},
    {0x104930cc, 0xe92d4038, 0xe1a04000}, {0x10490e0c, 0xe92d4038, 0xe1a04000}, {0x10428b38, 0xe59f3028, 0xe5930000},
    {0x10429970, 0xe92d4ff0, 0xe24dd00c}, {0x1042926c, 0xe92d4010, 0xe24dd008}, {0x1042c22c, 0xe92d4070, 0xe59f4058},
    {0x10006db8, 0xe3a03103, 0xe5932018}, {0x102ff95c, 0xe3a00001, 0xeb04004a}, {0x102ff96c, 0xebfffd4b, 0xebf4822d},
    {0x1000e7c8, 0xe5930180, 0xe12fff1e}, {0x10020134, 0xe92d41f0, 0xe59f50dc}, {0x103cd938, 0xe92d4010, 0xe59f4044},
    {0x1001ce48, 0xe5d4152d, 0xe5942004}, {0x1042b684, 0xe51f0038, 0xe5900000}, {0x1001e000, 0xe59f0020, 0xe92d4010}};

/* ---- 6.4.0.74, CX II CAS. Never seen by nLayer: the functions are where Ndless knows them to be, or as far behind those as on the other two, and what
 * the data is called is read from the same places in the code as there. If one instruction is not as expected nothing is touched. */
static const OsCalls calls_640_cas = {
    .malloc = (void *)0x10421120, .free = (void *)0x10a139cc, .realloc = (void *)0x104211a4,
    .fopen = (void *)0x104245bc, .fread = (void *)0x10424760, .fwrite = (void *)0x10424bf4, .fclose = (void *)0x1042403c,
    .fseek = (void *)0x10424954, .ftell = (void *)0x10424ab4, .remove = (void *)0x10424fb0, .rename = (void *)0x1049420c,
    .stat = (void *)0x104945f0, .mkdir = (void *)0x10492a98, .rmdir = (void *)0x10494458,
    .opendir = (void *)0x10492f54, .readdir = (void *)0x104940ec, .closedir = (void *)0x10491e2c,
    .current_task = (void *)0x10429b58, .create_task = (void *)0x1042a990, .rest = (void *)0x1042a28c,
    .get_event = (void *)0x10300708, .send_event = (void *)0x1042d24c, .refresh = (void *)0x10006db8, .hide_pointer = (void *)0x103ce958,
    .ask = (void *)0x10040ea0, .home = (void *)0x10336e28, .browse = (void *)0x10337b7c, .first = (void *)0x1049691c, .done = (void *)0x10496850};
static OsData data_640_cas = {
    .event_site = 0x10300734, .event_was = {0xe1a05000, 0xe1a00004}, .event_skip = 0x10300740, .tick_num = 2625, .tick_den = 256};
static const uint32_t marks_640_cas[][3] = {
    {0x10000020, 0x1042aee0, 0}, {0x10421120, 0xe92d4030, 0xe2505000}, {0x10a139d0, 0xe92d4010, 0}, {0x104211a4, 0xe92d41f0, 0xe2715001},
    {0x104245bc, 0xe92d40f0, 0xe1a07000}, {0x10424760, 0xe92d45f8, 0xe2534000}, {0x10424bf4, 0xe92d47f0, 0xe2534000},
    {0x1042403c, 0xe92d4038, 0xe1a04000}, {0x10424954, 0xe92d40f8, 0xe2504000}, {0x10424ab4, 0xe92d4038, 0xe2504000},
    {0x10424fb0, 0xe92d4030, 0xe24ddf41}, {0x1049420c, 0xe92d41f0, 0xe24ddf82}, {0x104945f0, 0xe92d4070, 0xe24ddd09},
    {0x10492a98, 0xe92d4070, 0xe24ddc01}, {0x10494458, 0xe92d4030, 0xe24ddf41}, {0x10492f54, 0xe92d41f0, 0xe24ddc01},
    {0x104940ec, 0xe92d4038, 0xe1a04000}, {0x10491e2c, 0xe92d4038, 0xe1a04000}, {0x10429b58, 0xe59f3028, 0xe5930000},
    {0x1042a990, 0xe92d4ff0, 0xe24dd00c}, {0x1042a28c, 0xe92d4010, 0xe24dd008}, {0x1042d24c, 0xe92d4070, 0xe59f4058},
    {0x10006db8, 0xe3a03103, 0xe5932018}, {0x10300728, 0xe1a01004, 0xe3a00001}, {0x10300744, 0xe3550001, 0x0a000008},
    {0x103ce958, 0xe92d4010, 0xe59f4044}, {0x103ce960, 0xe59f3044, 0xe594001c}, {0x10336e28, 0xe92d4070, 0}, {0x10337b7c, 0xe92d41f0, 0xe59f4610},
    {0x1049691c, 0xe92d40f8, 0xe1a04000}, {0x10496850, 0xe92d4010, 0xe1a04000}, {0x1042d02c, 0x5441534b, 0}, {0x1000e7c4, 0xe59f3004, 0xe5930180},
    {0x10020350, 0xe5963000, 0xe5952000}, {0x1001d5c8, 0x900e0000, 0}, {0x10006c94, 0xe59f406c, 0xe1a0c000}, {0x1042c6a4, 0xe51f0038, 0xe5900000},
    {0x1001e000, 0xe59f0020, 0xe92d4010}, {0x10040ea0, 0xe52de004, 0xe24dd024}};
#define SANE(p) ((p) >= 0x11000000u && (p) < 0x14000000u && !((p) & 3u))
static bool read_names(void)
{
    static const struct { uint32_t at, more; size_t to; } from[] = {
        {0x10006d08, 4, offsetof(OsData, display)}, {0x1042d030, 0, offsetof(OsData, queue)}, {0x1042c674, 0, offsetof(OsData, ticks)},
        {0x104211a0, 0, offsetof(OsData, heap)}, {0x1000e7d0, 0, offsetof(OsData, pointer)}, {0x1001e028, 0, offsetof(OsData, awake)},
        {0x10020360, 0, offsetof(OsData, shape)}, {0x1002035c, 0, offsetof(OsData, busy)}, {0x1001d5c4, 0, offsetof(OsData, touch)},
        {0x103ce9ac, 0, offsetof(OsData, shown)}, {0x103381ac, 0, offsetof(OsData, gui)}};
    for (unsigned i = 0; i < sizeof from / sizeof *from; ++i) {
        uint32_t v = R32(from[i].at);
        if (!SANE(v)) return false;
        *(uint32_t *)((uintptr_t)&data_640_cas + from[i].to) = v + from[i].more;
    }
    return true;
}

static const struct { const OsCalls *calls; const OsData *data; const uint32_t (*marks)[3]; unsigned n; } builds[] = {
    {&calls_640_t, &data_640_t, marks_640_t, sizeof marks_640_t / sizeof *marks_640_t},
    {&calls_640, &data_640, marks_640, sizeof marks_640 / sizeof *marks_640},
    {&calls_640_cas, &data_640_cas, marks_640_cas, sizeof marks_640_cas / sizeof *marks_640_cas}};

bool os_find(void)
{
    for (unsigned b = 0; b < sizeof builds / sizeof *builds && !os; ++b) {
        unsigned i = 0;
        for (; i < builds[b].n; ++i) {
            const uint32_t *m = builds[b].marks[i];
            if (R32(m[0]) != m[1] || (m[2] && R32(m[0] + 4) != m[2])) break;
        }
        if (i < builds[b].n || (builds[b].data == &data_640_cas && !read_names())) continue;
        osd = builds[b].data;
        os = builds[b].calls;
    }
    return os != NULL;
}
bool layer_supported(void) { return os_find(); }

/* ---- the processor */
uint32_t layer_lock(void)
{
    uint32_t c;
    __asm__ volatile("mrs %0, cpsr" : "=r"(c));
    __asm__ volatile("msr cpsr_c, %0" ::"r"(c | 0xC0u) : "memory", "cc");
    return c;
}
void layer_unlock(uint32_t was) { __asm__ volatile("msr cpsr_c, %0" ::"r"(was) : "memory", "cc"); }

#define LINES(p, n, a) for (uintptr_t a = (uintptr_t)(p) & ~(uintptr_t)31, end_ = (uintptr_t)(p) + (n); a < end_; a += 32)
void os_flush(const void *p, size_t n)
{
    LINES(p, n, a) __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" ::"r"(a) : "memory");
    os_barrier();
}
void os_sync_code(const void *p, size_t n)
{
    LINES(p, n, a) __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" ::"r"(a) : "memory");
    os_barrier();
    LINES(p, n, a) __asm__ volatile("mcr p15, 0, %0, c7, c5, 1" ::"r"(a) : "memory");
}

/* ---- what TI-OS shows. The view changes before the first pixel of the new picture is there */
int os_view(void)
{
    uint32_t state = R32(osd->gui), shown = SANE(state) ? R32(state + 0x6e4) : 0;
    int view = SANE(shown) ? *(volatile const uint8_t *)(uintptr_t)(shown + 0x1c) : -1;
    return view <= 4 ? view : -1;
}
unsigned os_menus(void) { uint32_t n = R32(osd->gui + 4); return n < 100 ? n : 0; }

/* ---- the heap: a ring of blocks in the order of their addresses, each beginning with the next one's address */
bool os_heap_block(uintptr_t at, uintptr_t *from, uintptr_t *to)
{
    uint32_t pool = R32(osd->heap);
    if (!SANE(pool) || R32(pool + 20) != 0x44594e41u) return false;     /* "DYNA" */
    bool found = false;
    uint32_t was = layer_lock(), first = R32(pool + 52), b = first;
    for (unsigned n = 0; n < 20000 && SANE(b) && !found; ++n) {
        uint32_t next = R32(b);
        if (b <= at && at < next) { *from = b; *to = next; found = true; }
        if (next == first) break;
        b = next;
    }
    layer_unlock(was);
    return found;
}
