#include "osmap.h"

/* OS 6.4.0.74: CX II-T, CX II. Found on a CX II by its machine code (the report of a small program), and in order. */
static const struct { uint32_t t, cx2; } map[] = {
    {0x10008f54u, 0x10008f54u}, {0x1000983cu, 0x1000983cu}, {0x1000e7c4u, 0x1000e7c4u}, {0x1001ce48u, 0x1001ce48u}, {0x1001d5c4u, 0x1001d5c4u},
    {0x1001dd8cu, 0x1001dd8cu}, {0x1001e000u, 0x1001e000u}, {0x1001e0d0u, 0x1001e0d0u}, {0x1001e380u, 0x1001e380u}, {0x1001e9bcu, 0x1001e9bcu},
    {0x1001ea10u, 0x1001ea10u}, {0x1001ea40u, 0x1001ea40u}, {0x1001eaa0u, 0x1001eaa0u}, {0x10020134u, 0x10020134u}, {0x1002021cu, 0x1002021cu},
    {0x100202d0u, 0x100202d0u}, {0x1002035cu, 0x1002035cu}, {0x100281acu, 0x100280ccu}, {0x10101e30u, 0x10101bdcu}, {0x10101e78u, 0x10101c24u},
    {0x10102168u, 0x10101f14u}, {0x10102188u, 0x10101f34u}, {0x10102ef4u, 0x10102ca0u}, {0x10102f34u, 0x10102ce0u}, {0x10102f3cu, 0x10102ce8u},
    {0x10102f5cu, 0x10102d08u}, {0x10103004u, 0x10102db0u}, {0x10103008u, 0x10102db4u}, {0x10105100u, 0x10104eacu}, {0x10105120u, 0x10104eccu},
    {0x1010513cu, 0x10104ee8u}, {0x101052a8u, 0x10105054u}, {0x1010531cu, 0x101050c8u}, {0x10105808u, 0x101055b4u}, {0x101058a4u, 0x10105650u},
    {0x10105930u, 0x101056dcu}, {0x10105970u, 0x1010571cu}, {0x10105974u, 0x10105720u}, {0x10105994u, 0x10105740u}, {0x103a5e50u, 0x103a5710u},
    {0x103a7c70u, 0x103a7530u}, {0x103ce078u, 0x103cd938u}, {0x1042086cu, 0x1042012cu}, {0x104208c0u, 0x10420180u}, {0x10429278u, 0x10428b38u},
    {0x104299acu, 0x1042926cu}, {0x1042a0b0u, 0x10429970u}, {0x10a045d4u, 0x109a6170u}, {0x10c4e2e8u, 0x10bef4a0u}, {0x10c4e4c0u, 0x10bef678u},
    {0x10c53d84u, 0x10bf4f3cu}, {0x11305010u, 0x112a61c8u}, {0x113260e8u, 0x112c72a0u}, {0x113c3868u, 0x11364868u}, {0x113c4a70u, 0x11365a70u},
    {0x113c4a90u, 0x11365a90u}, {0x113ea3acu, 0x1138b3acu}, {0x113ec568u, 0x1138d568u}, {0x113ec890u, 0x1138d890u}, {0x113ec8dcu, 0x1138d8dcu},
    {0x1140a698u, 0x113ab698u}, {0x11439cb0u, 0x113daca8u}, {0x1144dcb8u, 0x113eecb0u}, {0x1144deacu, 0x113eeea4u}, {0x1148823cu, 0x11429234u},
    {0x11488ab8u, 0x11429ab0u}, {0x1148d1fcu, 0x1142e1f4u},
};
enum { N = sizeof map / sizeof *map };

static bool cx2(void) { return *(const volatile uint32_t *)0x10000020u == 0x10429ec0u; }       /* what Ndless knows this build by */

uint32_t os_at(uint32_t t)
{
    if (!cx2()) return t;
    int lo = 0, hi = N - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (map[m].t == t) return map[m].cx2;
        if (map[m].t < t) lo = m + 1;
        else hi = m - 1;
    }
    return 0;
}

bool os_same(uint32_t t, const uint32_t *words, unsigned n)
{
    const volatile uint32_t *at = (const volatile uint32_t *)(uintptr_t)os_at(t);
    if (!at) return false;
    for (unsigned i = 0; i < n; ++i) {
        uint32_t w = words[i], here = at[i];
        if (here == w) continue;
        if (!cx2()) return false;
        bool branch = (w & 0x0e000000u) == 0x0a000000u && (w >> 24) == (here >> 24);
        if (!branch && (!os_at(w) || here != os_at(w))) return false;
    }
    return true;
}
