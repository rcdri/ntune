/* nLayer. Copyright (C) 2026 rcdri. Mozilla Public License 2.0, see include/layer.h. */
/* TI-OS's pointer: read, never drawn. And the hot corner. */
#include "own.h"

bool layer_pointer(int *x, int *y)
{
    uint32_t p = R32(osd->pointer + 0x180);
    if (p < 0x10000000u || p >= 0x14000000u || (p & 3u)) return false;
    int px = (int)R32(p + 12), py = (int)R32(p + 16);
    if (px < 0 || px >= LAYER_W || py < 0 || py >= LAYER_H) return false;
    if (x) *x = px;
    if (y) *y = py;
    /* awake, or only covered by TI-OS's clock */
    return R32(osd->awake) != 0 || (R32(osd->shape) == 7 && R32(osd->busy + 12) && R32(osd->busy + 8));
}

/* TI-OS takes every change of the pad's button for a finger; the pressure tells whether there is one */
bool layer_finger(void) { return R32(osd->touch + 4) != 0 && (R32(osd->touch + 0x52c) & 0xFFu) != 0; }

/* ---- the corner
 * A finger that rests is never quite still, and TI-OS's pointer answers that with a slow creep down and to the left, about 5 pixels a
 * second. So arriving means the corner itself, but a rest that has begun goes on until the pointer has clearly gone. The creep also
 * leaves the arrow a few pixels off when the finger goes; until the arrow has left the corner a new touch next to it is as good as one
 * in it. TI-OS sometimes hides its arrow for a tenth of a second: that does not end a rest, but completes none either. */
enum { TIP_X = 1, TIP_Y = 2, ENTER = 4, HOLD = 32, LEAVE = 14, BLINK = 500 };
static struct { bool off, resting, been, shown, touched; uint32_t since, seen; } c;

static bool within(int x, int y, int r)
{
    x = x > TIP_X ? x - TIP_X : 0;
    y = y > TIP_Y ? y - TIP_Y : 0;
    return x * x + y * y <= r * r;
}
bool layer_corner(unsigned dwell, int *progress)
{
    int x = LAYER_W, y = LAYER_H;
    uint32_t now = layer_ms();
    bool shown = layer_pointer(&x, &y), finger = layer_finger();
    if (progress) *progress = 0;
    if (hub->screens) {                      /* and when that has closed, only what happens from then on is new */
        c.resting = false;
        c.off = c.shown = true;
        c.touched = finger;
        return false;
    }
    if (shown) c.seen = now;
    else if (c.resting && now - c.seen <= BLINK) return false;
    bool fresh = shown && ((finger && !c.touched) || !c.shown);
    c.shown = shown;
    c.touched = finger;
    if (!shown || fresh || !within(x, y, LEAVE)) c.off = false;
    bool in = shown && !c.off && within(x, y, c.resting ? HOLD : fresh && c.been ? LEAVE : ENTER);
    if (shown && within(x, y, ENTER)) c.been = true;
    else if (!within(x, y, in ? HOLD : LEAVE)) c.been = false;
    if (!in) { c.resting = false; return false; }
    if (!c.resting) { c.since = now; c.resting = true; }
    uint32_t for_ms = now - c.since;
    if (for_ms >= dwell) {
        c.resting = false;
        c.off = true;
        return true;
    }
    if (progress && for_ms >= 250 && dwell > 250) *progress = (int)((for_ms - 250) * 255 / (dwell - 250)) + 1;
    return false;
}
