#include "osptr.h"
#include "hw.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LCD 0xC0000000u
#define CRSR_RAM  (LCD + 0x800u)
#define CRSR_CTRL (LCD + 0xC00u)
#define CRSR_CFG  (LCD + 0xC04u)
#define CRSR_XY   (LCD + 0xC10u)
#define CRSR_CLIP (LCD + 0xC14u)

/* Orientation of the cursor's coordinate system relative to the screen. The
 * older CX II panel swaps the axes and flips Y (as documented in Firebird);
 * the portrait panel of newer units swaps them without a flip. Rather than
 * trust either, find the orientation in which TI-OS's sprite is an arrow
 * pointing up and to the left, as it must look on screen. */
typedef struct { bool swap, fx, fy; } Orient;
static const Orient candidates[8] = {
    {true, false, true}, {true, false, false}, {true, true, false}, {true, true, true},
    {false, false, false}, {false, false, true}, {false, true, false}, {false, true, true}};

static uint8_t spr[64 * 64 / 4];
static uint32_t spr_sum = 1;
static int orient = -1;             /* index into candidates, -1 = unknown */
static bool os_touch_exact(void);
static int tip_r, tip_c;            /* tip pixel in sprite coordinates */

static int sprite_size(void) { return 32 << (R32(CRSR_CFG) & 1u); }

static int px(int cs, int r, int c)
{
    int i = r * cs + c;
    return (spr[i >> 2] >> ((3 - (i & 3)) * 2)) & 3;
}

static void to_local(const Orient *o, int cs, int r, int c, int *u, int *v)
{
    int a = o->swap ? r : c, b = o->swap ? c : r;
    *u = o->fx ? cs - 1 - a : a;
    *v = o->fy ? cs - 1 - b : b;
}

/* Does the sprite, seen through orientation o, look like an up-left arrow? */
static bool arrow_like(const Orient *o, int cs, int *tr, int *tc)
{
    int minu = cs, minv = cs, maxu = -1, maxv = -1;
    for (int r = 0; r < cs; ++r)
        for (int c = 0; c < cs; ++c) {
            if (px(cs, r, c) == 2) continue;
            int u, v;
            to_local(o, cs, r, c, &u, &v);
            if (u < minu) minu = u;
            if (v < minv) minv = v;
            if (u > maxu) maxu = u;
            if (v > maxv) maxv = v;
        }
    if (maxu < 0) return false;
    int w = maxu - minu + 1, h = maxv - minv + 1;
    if (w < 5 || h < 7 || w > cs || h > cs) return false;
    int best = 1 << 30, bu = 0, bv = 0, br = 0, bc = 0;
    int left = 0, top = 0, top_right = 0;
    for (int r = 0; r < cs; ++r)
        for (int c = 0; c < cs; ++c) {
            if (px(cs, r, c) == 2) continue;
            int u, v;
            to_local(o, cs, r, c, &u, &v);
            int d = (u - minu) + (v - minv);
            if (d < best || (d == best && v < bv)) { best = d; bu = u; bv = v; br = r; bc = c; }
            if (u == minu && v < minv + h * 2 / 3) ++left;
            if (v == minv) ++top;
            if (u > minu + w / 2 && v < minv + h / 4) ++top_right;
        }
    if (bu - minu > 1 || bv - minv > 1) return false;     /* the tip is the top-left corner */
    if (left * 5 < h * 2) return false;                    /* a long straight left edge */
    if (top > 3) return false;                             /* a narrow top */
    if (top_right) return false;                           /* nothing up and to the right */
    *tr = br;
    *tc = bc;
    return true;
}

static void calibrate(void)
{
    int cs = sprite_size();
    uint32_t sum = 2166136261u;
    for (int i = 0; i < cs * cs / 16; ++i) {
        uint32_t w = R32(CRSR_RAM + 4u * (unsigned)i);
        memcpy(spr + 4 * i, &w, 4);
        sum = (sum ^ w) * 16777619u;
    }
    sum ^= (uint32_t)cs;
    if (sum == spr_sum) return;
    spr_sum = sum;
    for (int k = 0; k < 8; ++k) {
        int r, c;
        if (arrow_like(&candidates[k], cs, &r, &c)) {
            orient = k;
            tip_r = r;
            tip_c = c;
            return;
        }
    }
    /* another sprite (busy, hand...): keep the last orientation, tip unknown */
    if (orient >= 0) tip_r = tip_c = -1;
}

static bool visible(void) { return (R32(CRSR_CTRL) & 1u) != 0; }

/* OS 6.4.0.74 places its pointer with a single routine (0x1000983c, the only
 * code that writes the cursor position): for the pointer at logical (x, y),
 * the top-left of its 32x32 box, it writes XY = x << 16 | (208 - y) and CLIP = 0,
 * or, once y > 208, XY = x << 16 and CLIP = y - 208. With that routine in place
 * the position is read back exactly, whatever sprite TI-OS is showing (arrow,
 * hand, text bar), instead of being inferred from the sprite's shape. */
#define OS_CURSOR_SET 0x1000983cu
static int exact = -1;
static bool os_exact(void)
{
    if (exact < 0) {
        static const uint32_t head[8] = {0xe92d0070u, 0xe26240d0u, 0xe1a03804u, 0xe1a03823u,
                                         0xe1b04803u, 0xe1c010b0u, 0xe1c020b2u, 0x4a000011u};
        exact = !memcmp((const void *)OS_CURSOR_SET, head, sizeof head);
    }
    return exact;
}

const char *osptr_mode(void)
{
    if (os_exact()) return "TI-OS 6.4 pointer, exact";
    calibrate();
    return orient >= 0 ? "TI-OS pointer, from its sprite" : "no TI-OS pointer found";
}

/* from the LCD controller: the box it shows, or false while it shows none */
static bool lcd_pos(int *x, int *y)
{
    if (!visible()) return false;
    if (os_exact()) {
        uint32_t xy = R32(CRSR_XY), clip = R32(CRSR_CLIP);
        int ox = (int)((xy >> 16) & 0x3FFu), cx = (int)(clip & 0x3Fu);
        int oy = cx ? 208 + cx : 208 - (int)(xy & 0x3FFu);
        if (ox >= 512) ox -= 1024;                  /* a box pushed past the left edge */
        *x = ox < 0 ? 0 : ox > 319 ? 319 : ox;
        *y = oy < 0 ? 0 : oy > 239 ? 239 : oy;
        return true;
    }
    calibrate();
    if (orient < 0) return false;
    const Orient *o = &candidates[orient];
    int r = tip_r, c = tip_c;
    if (r < 0) r = c = 0;                       /* unknown sprite: use its origin */
    uint32_t xy = R32(CRSR_XY), clip = R32(CRSR_CLIP);
    int pxl = (int)(xy & 0xFFFu) + c - (int)(clip & 0x3Fu);
    int pyl = (int)((xy >> 16) & 0xFFFu) + r - (int)((clip >> 8) & 0x3Fu);
    int sx, sy;
    if (o->swap) {
        sx = o->fx ? 319 - pyl : pyl;
        sy = o->fy ? 239 - pxl : pxl;
    } else {
        sx = o->fx ? 319 - pxl : pxl;
        sy = o->fy ? 239 - pyl : pyl;
    }
    if (sx < -8 || sx > 327 || sy < -8 || sy > 247) return false;
    *x = sx < 0 ? 0 : sx > 319 ? 319 : sx;
    *y = sy < 0 ? 0 : sy > 239 ? 239 : sy;
    return true;
}

/* TI-OS's pointer position as its touch task keeps it, the arrow's tip, shown
 * or not (the cursor's box can be put elsewhere by other code, e.g. a dialog
 * centring it). OS 6.4.0.74: the mouse event at *(0x113c3868 + 0x180), x at
 * +12 and y at +16, where the movement handler (0x1001dd8c) stores them. */
static bool os_tip(int *x, int *y)
{
    static int ok = -1;
    if (ok < 0) {
        static const uint32_t get[4] = {0xe59f3004u, 0xe5930180u, 0xe12fff1eu, 0x113c3868u};
        static const uint32_t store[4] = {0xe59d3018u, 0xe5843010u, 0xe59d101cu, 0xe584100cu};
        ok = os_touch_exact() && !memcmp((const void *)0x1000e7c4u, get, sizeof get) &&
             !memcmp((const void *)0x1001dd8cu, store, sizeof store);
    }
    if (!ok) return false;
    uint32_t ev = R32(0x113c3868u + 0x180u);
    if (ev < 0x10000000u || ev >= 0x14000000u || (ev & 3u)) return false;
    int px = (int)R32(ev + 12u), py = (int)R32(ev + 16u);
    if (px < 0 || px > 319 || py < 0 || py > 239) return false;
    *x = px;
    *y = py;
    return true;
}

/* Move TI-OS's pointer by (dx, dy) pixels the way its touchpad driver does:
 * one movement message into its touch queue (OS 6.4.0.74's SendMouse posts
 * 0x0C000000 | dx & 0x1FFF | (dy & 0x1FFF) << 13 to TOUCH_Q 0x1144deac with
 * NU_Send_To_Queue 0x103a5e50; both checked). TI-OS's touch task then moves,
 * clamps and shows its pointer as for a finger. Only while TI-OS runs. */
bool osptr_move_by(int dx, int dy)
{
    static int ok = -1;
    if (ok < 0) {
        static const uint32_t site[6] = {0xe28d102cu, 0xe3a02001u, 0xe3a03000u, 0xe59f029cu, 0xeb0e1f5au, 0xeafffff7u};
        static const uint32_t send[8] = {0xe92d41f0u, 0xe24dd030u, 0xe1a06003u, 0xe1a04000u,
                                         0xe1a05001u, 0xe1a07002u, 0xeb021600u, 0xe59f042cu};
        ok = os_touch_exact() && !memcmp((const void *)0x1001e0d0u, site, sizeof site) &&
             R32(0x1001e380u) == 0x1144deacu && !memcmp((const void *)0x103a5e50u, send, sizeof send);
    }
    if (!ok || (!dx && !dy)) return false;
    if (dx < -1000) dx = -1000;
    if (dx > 1000) dx = 1000;
    if (dy < -1000) dy = -1000;
    if (dy > 1000) dy = 1000;
    uint32_t msg = 0x0C000000u | ((uint32_t)dx & 0x1FFFu) | (((uint32_t)dy & 0x1FFFu) << 13);
    return ((int (*)(void *, void *, unsigned, unsigned))0x103a5e50u)((void *)0x1144deacu, &msg, 1, 0) == 0;
}

void osptr_describe(char *buf, unsigned len)
{
    static const char *const names[8] = {"swap,flip-y", "swap", "swap,flip-x", "swap,flip-xy",
                                         "plain", "flip-y", "flip-x", "flip-xy"};
    int x = -1, y = -1;
    bool ok = lcd_pos(&x, &y);
    calibrate();
    snprintf(buf, len, "pointer: %s, ctrl=%lx cfg=%lx xy=%08lx clip=%lx orientation=%s tip=(%d,%d) screen=%s(%d,%d)",
             os_exact() ? "exact" : "sprite", (unsigned long)R32(CRSR_CTRL), (unsigned long)R32(CRSR_CFG),
             (unsigned long)R32(CRSR_XY), (unsigned long)R32(CRSR_CLIP), orient >= 0 ? names[orient] : "unknown",
             tip_r, tip_c, ok ? "" : "n/a ", x, y);
}

/* TI-OS's own touchpad settings (Settings > Handheld Setup). OS 6.4.0.74 keeps
 * them in the touch parameter table at 0x113c4a70, which the parameter reader
 * 0x1001e9bc indexes: entry 0 is Pointer Speed (0 Slow, 2 Normal, 4 Fast),
 * bit 0 of entry 4 is "Enable tapping to click". Read only where that reader
 * and its table pointer are byte-for-byte the ones checked. */
#define OS_TOUCH_PARAMS 0x113c4a70u
static int touch_exact = -1;
static bool os_touch_exact(void)
{
    if (touch_exact < 0) {
        static const uint32_t rd[4] = {0xe350000cu, 0x979ff100u, 0xea00000fu, 0x1001ea10u};
        static const uint32_t p0[3] = {0xe59f3088u, 0xe1d300b0u, 0xe12fff1eu};
        static const uint32_t p4[3] = {0xe59f3058u, 0xe1d300b8u, 0xe12fff1eu};
        touch_exact = !memcmp((const void *)0x1001e9bcu, rd, sizeof rd) && !memcmp((const void *)0x1001ea10u, p0, sizeof p0) &&
                      !memcmp((const void *)0x1001ea40u, p4, sizeof p4) && R32(0x1001eaa0u) == OS_TOUCH_PARAMS;
    }
    return touch_exact > 0;
}

int osptr_speed_setting(void)
{
    if (!os_touch_exact()) return -1;
    unsigned v = *(volatile uint16_t *)OS_TOUCH_PARAMS;
    return v <= 4 ? (int)v : -1;
}

int osptr_tap_setting(void)
{
    if (!os_touch_exact()) return -1;
    return *(volatile uint16_t *)(OS_TOUCH_PARAMS + 8) & 1;
}

/* Which touchpad TI-OS drives. CX IIs before HW rev AK have a Synaptics pad,
 * later ones a CapTIvate pad; OS 6.4.0.74 picks the driver from the hardware
 * flags at boot, and the driver hands TI-OS its pointer speed tables, whose
 * address it keeps at 0x11439cb0: 0x10c4e2e8 (CapTIvate) or 0x10c4e4c0
 * (Synaptics). Trusted only where the table there holds those exact values. */
#define OS_PAD_TABLES 0x11439cb0u
int osptr_pad_type(void)
{
    if (!os_touch_exact()) return -1;
    static const int32_t cap[16] = {5, 60, 30, 14, 4, 1, 50, 40, 20, 10, 5, 40, 40, 40, 40, 40};
    static const int32_t syn[16] = {5, 11, 9, 7, 4, 1, 140, 110, 150, 110, 90, 50, 50, 100, 100, 100};
    uint32_t t = R32(OS_PAD_TABLES);
    if (t == 0x10c4e2e8u && !memcmp((const void *)t, cap, sizeof cap)) return 0;
    if (t == 0x10c4e4c0u && !memcmp((const void *)t, syn, sizeof syn)) return 1;
    return -1;
}

/* TI-OS shows its pointer only while it is "awake" (0x1140a698): a deliberate
 * stroke wakes it, typing or some seconds without a touch put it to sleep. The
 * cursor's own on/off bit is no use for this: TI-OS switches it off and on
 * again around every step. Checked: the code that puts it to sleep (0x1001e000,
 * the expiry of its "TOUCH_R" timer).
 * When a program has not asked for an event for a second, TI-OS's clock stands in
 * for the pointer, which counts as asleep then, too. What it was before is in the
 * record at 0x113c4a90: +12 the clock is up, +8 the pointer was awake (written at
 * 0x100202d0, checked). It is still there, and comes back when the program does.
 * 1, 0, or -1 on another OS. */
static int awake(void)
{
    static int ok = -1;
    if (ok < 0) {
        static const uint32_t expiry[11] = {0xe59f0020u, 0xe92d4010u, 0xe5903000u, 0xe3530000u, 0x08bd8010u, 0xebffbd86u,
                                            0xe3500000u, 0x08bd8010u, 0xe8bd4010u, 0xea0fa410u, 0x1140a698u};
        static const uint32_t clock[9] = {0xe59f0090u, 0xe5842008u, 0xe5803004u, 0xeb000533u, 0xe3a01001u, 0xe3a02000u,
                                          0xe584100cu, 0xe5852000u, 0xe5840000u};
        static const uint32_t data[3] = {0x113c4a90u, 0x1148d1fcu, 0x1140a698u};
        ok = os_touch_exact() && !memcmp((const void *)0x1001e000u, expiry, sizeof expiry) &&
             !memcmp((const void *)0x100202d0u, clock, sizeof clock) && !memcmp((const void *)0x1002035cu, data, sizeof data);
    }
    if (!ok) return -1;
    return R32(0x1140a698u) != 0 || (R32(0x1148d1fcu) == 7u && R32(0x113c4a90u + 12u) && R32(0x113c4a90u + 8u));
}

/* Is a finger on the pad: TI-OS's touch state (0x1144dcb8) + 4, set from every
 * report by its touch interrupt (0x1001ce48, checked). -1 on another OS.
 * TI-OS takes every change of the pad's button for a finger (0x1001c728), also a
 * release that comes together with the lift, or after it: its state then says "a
 * finger" until the next one has come and gone. But the pressure in the report, at
 * +0x52c, is 0 then, and never under a finger (0x100028fc, 0x100035a4). */
static unsigned ghosts;
unsigned osptr_ghosts(void) { return ghosts; }
int osptr_touching(void)
{
    static bool ghost;
    static int ok = -1;
    if (ok < 0) {
        static const uint32_t set[8] = {0xe5d4152du, 0xe5942004u, 0xe251e000u, 0x13a0e001u,
                                        0xe5842008u, 0xe584e004u, 0xe5940008u, 0xe59f3758u};
        ok = os_touch_exact() && !memcmp((const void *)0x1001ce48u, set, sizeof set) && R32(0x1001d5c4u) == 0x1144dcb8u;
    }
    if (!ok) return -1;
    bool finger = R32(0x1144dcb8u + 4u) != 0, there = (R32(0x1144dcb8u + 0x52cu) & 0xFFu) != 0;
    if (finger && !there && !ghost) ++ghosts;
    ghost = finger && !there;
    return finger && there;
}
/* the same state keeps the report itself: x and y at +0x528, a finger at +0x52d, the click at +0x534; and
 * counts them at +0x110 */
bool osptr_pad(uint16_t *x, uint16_t *y, bool *touch, bool *press, uint32_t *reports)
{
    int on = osptr_touching();
    if (on < 0) return false;
    uint32_t xy = R32(0x1144dcb8u + 0x528u);
    *x = (uint16_t)xy;
    *y = (uint16_t)(xy >> 16);
    *touch = on;
    *press = on && R32(0x1144dcb8u + 0x534u) != 0;
    *reports = R32(0x1144dcb8u + 0x110u);
    return true;
}

/* The pointer, for everything nTune does with it: where its tip is and whether
 * it shows. From TI-OS's own memory where that is known, else from the LCD
 * controller. False: it cannot be read, or it is hidden and nobody knows where
 * it is. */
bool osptr_now(int *x, int *y, bool *shown)
{
    int a = awake();
    if (a >= 0 && os_tip(x, y)) { *shown = a; return true; }
    *shown = lcd_pos(x, y);
    if (*shown && os_exact()) {               /* the arrow's tip is one pixel into its box */
        if (*x < 319) ++*x;
        if (*y < 239) ++*y;
    }
    return *shown;
}

/* TI-OS's arrow, for nTune's own screens: when nTune comes up TI-OS's cursor
 * may still hold its clock or hand. The sprite is 32x32, two bits a pixel (0
 * black, 1 white, 2 clear), turned like the screen: row = x, column = 31 - y. */
static const char *const arrow_shape[16] = {
    ".o", "o#o", "o##o", "o###o", "o####o", "o#####o", "o######o", "o#######o", "o########o", "o#####ooo", "o##o###o",
    "o#oo###o", ".o..o###o", "....o###o", ".....o##o", "......oo"};
static uint32_t arrow[64], before[64];
static bool arrow_up;

static uint32_t sprite_at(void) { return CRSR_RAM + ((R32(CRSR_CTRL) >> 4 & 3u) << 8); }
static bool sprite_is_ours(uint32_t at)
{
    for (int i = 0; i < 64; ++i) if (R32(at + 4u * (unsigned)i) != arrow[i]) return false;
    return true;
}
/* the cursor off while its picture changes, as TI-OS does it; nothing else runs meanwhile */
static void sprite_load(uint32_t at, const uint32_t *w)
{
    uint32_t c = R32(CRSR_CTRL);
    R32(CRSR_CTRL) = c & ~1u;
    for (int i = 0; i < 64; ++i) R32(at + 4u * (unsigned)i) = w[i];
    R32(CRSR_CTRL) = c;
}

void osptr_arrow(bool on)
{
    if (!os_exact() || (R32(CRSR_CFG) & 1u)) return;
    if (!arrow[0]) {
        uint8_t *b = (uint8_t *)arrow;
        memset(b, 0xAA, sizeof arrow);
        for (int v = 0; v < 16; ++v)
            for (int u = 0; arrow_shape[v][u]; ++u) {
                if (arrow_shape[v][u] == '.') continue;
                int i = u * 32 + 31 - v, sh = (3 - (i & 3)) * 2;
                b[i >> 2] = (uint8_t)((b[i >> 2] & ~(3 << sh)) | (arrow_shape[v][u] == 'o' ? 1 << sh : 0));
            }
    }
    uint32_t c = hw_crit_enter(), at = sprite_at();
    bool ours = sprite_is_ours(at);
    if (on && !ours) {                              /* also when TI-OS changed it while nTune was up */
        for (int i = 0; i < 64; ++i) before[i] = R32(at + 4u * (unsigned)i);
        sprite_load(at, arrow);
        arrow_up = true;
    } else if (!on && arrow_up) {
        if (ours) sprite_load(at, before);
        arrow_up = false;
    }
    hw_crit_exit(c);
}

/* While TI-OS is busy its clock takes the pointer's place, and when it is done
 * the arrow stays on the screen even if the pointer was asleep: it looks usable
 * but a press of the pad is not a click there. Not on nTune's screens: hide it
 * through TI-OS's own HideCursor (0x103ce078, checked), which counts reasons to
 * show it in the halfword at 0x11488ab8 (-1: hidden). From the GUI task. */
void osptr_settle(void)
{
    static int ok = -1;
    if (ok < 0) {
        static const uint32_t hide[22] = {0xe92d4010u, 0xe59f4044u, 0xe59f3044u, 0xe594001cu, 0xe1d0cab0u, 0xe24c1001u,
                                          0xe1c01ab0u, 0xe1d320b0u, 0xe242c001u, 0xe1a0080cu, 0xe1a02820u, 0xe1a01802u,
                                          0xe3710801u, 0xe1c320b0u, 0x0a000002u, 0xe594001cu, 0xe8bd4010u, 0xeafffe7cu,
                                          0xebf0ed2au, 0xeafffffau, 0x1148823cu, 0x11488ab8u};
        ok = awake() >= 0 && !memcmp((const void *)0x103ce078u, hide, sizeof hide);
    }
    if (!ok || awake() || R32(0x1148d1fcu) == 7u) return;               /* shown, or the clock itself */
    int n = *(volatile const int16_t *)0x11488ab8u;
    for (; n >= 0 && n < 8; --n) ((void (*)(void))0x103ce078u)();
}

/* After every event TI-OS gives the program one second. Then its clock takes the
 * pointer's place, and the next event it reads brings the arrow back and has the
 * window underneath refresh itself: the file browser reads its folders again,
 * which keeps the storage busy, and paints over nTune's screen. nTune can need
 * longer (a big cover, looking for new songs). So end that second at once, as
 * TI-OS does when it reads the next event: 0x10020134, checked. GUI task only. */
void osptr_not_busy(void)
{
    static int ok = -1;
    if (ok < 0) {
        static const uint32_t end[16] = {0xe92d41f0u, 0xe59f50dcu, 0xe24dd008u, 0xe5950004u, 0xe3500000u, 0x0a000004u,
                                          0xeb0003b3u, 0xe5950004u, 0xeb00045eu, 0xe3a03000u, 0xe5853004u, 0xe59f00b8u,
                                          0xe5906000u, 0xe3560007u, 0x0a000010u, 0xe595c00cu};
        static const uint32_t data[4] = {0x113c4a90u, 0x1148d1fcu, 0x1140a698u, 0x10c53d84u};
        ok = awake() >= 0 && !memcmp((const void *)0x10020134u, end, sizeof end) &&
             !memcmp((const void *)0x1002021cu, data, sizeof data);
    }
    if (ok) ((void (*)(void))0x10020134u)();
}
