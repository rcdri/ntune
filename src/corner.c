#include "corner.h"

static bool within(int x, int y, int r)
{
    x = x > CORNER_X ? x - CORNER_X : 0;
    y = y > CORNER_Y ? y - CORNER_Y : 0;
    return x * x + y * y <= r * r;
}

bool corner_step(Corner *c, uint32_t now, bool shown, bool touched, int x, int y, uint32_t dwell)
{
    if (shown) c->seen = now;
    else if (c->resting && now - c->seen <= CORNER_BLINK) return false;
    /* a new try: a finger comes down, or TI-OS shows its pointer again */
    bool fresh = shown && ((touched && !c->touched) || !c->shown);
    c->shown = shown;
    c->touched = touched;
    if (!shown || fresh || !within(x, y, CORNER_LEAVE)) c->off = false;
    bool in = shown && !c->off && within(x, y, c->resting ? CORNER_HOLD : fresh && c->been ? CORNER_LEAVE : CORNER_ENTER);
    if (shown && within(x, y, CORNER_ENTER)) c->been = true;
    else if (!within(x, y, in ? CORNER_HOLD : CORNER_LEAVE)) c->been = false;
    if (!in) {
        c->resting = false;
        return false;
    }
    if (!c->resting) {
        c->since = now;
        c->resting = true;
        ++c->rests;
    }
    if (now - c->since < dwell) return false;
    c->resting = false;
    c->off = true;
    ++c->opens;
    return true;
}

bool corner_lapsed(Corner *c, bool shown, int x, int y)
{
    if (!shown || within(x, y, CORNER_GONE)) return false;
    c->been = false;
    --c->opens;
    return true;
}

void corner_press(Corner *c, int x, int y)
{
    if (!within(x, y, CORNER_BUSY)) c->resting = c->been = false;     /* it must come back to the corner itself */
}

void corner_block(Corner *c, bool finger)
{
    c->resting = false;
    c->off = c->shown = true;               /* only what happens from now on is new */
    c->touched = finger;
}

int corner_progress(const Corner *c, uint32_t now, uint32_t dwell)
{
    if (!c->resting || dwell <= 250) return 0;
    uint32_t e = now - c->since;
    if (e < 250) return 0;
    return e >= dwell ? 256 : (int)((e - 250) * 255 / (dwell - 250)) + 1;
}
