/* The hot corner's rule (src/corner.c), on a PC:
 *   gcc -Wall -fsanitize=address,undefined -o corner_unit tests/pc/corner_unit.c src/corner.c && ./corner_unit */
#include "../../src/corner.h"
#include <stdio.h>
#include <stdlib.h>
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
#define DWELL 2000

/* a pointer that is fed to the rule every 10 ms */
typedef struct { Corner c; uint32_t t; bool shown, touched; int x, y; } Sim;
/* leave it like that for ms; the time after which the panel opened, or 0 */
static uint32_t run(Sim *s, uint32_t ms)
{
    for (uint32_t t0 = s->t; s->t - t0 < ms;) {
        s->t += 10;
        if (corner_step(&s->c, s->t, s->shown, s->touched, s->x, s->y, DWELL)) return s->t - t0;
    }
    return 0;
}
static uint32_t at(Sim *s, int x, int y, uint32_t ms) { s->x = x; s->y = y; return run(s, ms); }
static Sim start(uint32_t t) { Sim s = {.t = t, .shown = true, .touched = true, .x = 160, .y = 120}; run(&s, 50); return s; }
static void lift(Sim *s) { s->touched = false; run(s, 60); }
static void hide(Sim *s) { s->touched = s->shown = false; run(s, 100); }

int main(void)
{
    static const uint32_t starts[] = {1000, 0xFFFFFC00u};          /* also across the clock's end */
    for (int k = 0; k < 2; ++k) {
        uint32_t t0 = starts[k];
        Sim s;
        /* opens once per rest, on time */
        s = start(t0); uint32_t o = at(&s, 1, 2, 5000); CHECK(o >= DWELL && o <= DWELL + 20); CHECK(!run(&s, 20000)); CHECK(s.c.opens == 1);
        /* 4 px around the furthest point the arrow reaches, not more */
        s = start(t0); CHECK(at(&s, 5, 2, 5000)); s = start(t0); CHECK(at(&s, 1, 6, 5000));
        s = start(t0); CHECK(!at(&s, 6, 2, 5000)); s = start(t0); CHECK(!at(&s, 1, 7, 5000)); s = start(t0); CHECK(!at(&s, 5, 3, 5000));
        /* the creep of a resting finger, 5 px a second */
        s = start(t0); o = 0; int y = 2; for (uint32_t e = 0; !o && e < 5000; e += 200) { uint32_t r = at(&s, 1, y++, 200); if (r) o = e + r; } CHECK(o && o <= DWELL + 20);
        /* the finger may go: the arrow stays */
        s = start(t0); at(&s, 1, 2, 300); s.touched = false; CHECK(at(&s, 2, 7, 2000));
        /* leaving starts it over */
        s = start(t0); CHECK(!at(&s, 1, 2, 1500)); CHECK(!at(&s, 40, 2, 100)); CHECK(!at(&s, 1, 2, 1900)); CHECK(run(&s, 200));
        /* opened: again only after leaving it by 14 px... */
        s = start(t0); CHECK(at(&s, 1, 2, 3000)); CHECK(!at(&s, 10, 2, 100)); CHECK(!at(&s, 1, 2, 5000)); at(&s, 16, 2, 50); CHECK(at(&s, 1, 2, 3000));
        /* ...or after TI-OS hid it... */
        s = start(t0); CHECK(at(&s, 1, 2, 3000)); hide(&s); CHECK(!run(&s, 5000)); s.shown = s.touched = true; CHECK(run(&s, 2100));
        /* ...or with a new touch, for the apps in which it never hides */
        s = start(t0); CHECK(at(&s, 1, 2, 3000)); CHECK(!run(&s, 5000)); lift(&s); CHECK(!run(&s, 10000)); s.touched = true; CHECK(run(&s, 2100));
        /* crept aside, then hidden or let go: the next stroke starts from there */
        s = start(t0); CHECK(at(&s, 1, 2, 3000)); at(&s, 1, 11, 100); hide(&s); s.shown = s.touched = true; CHECK(run(&s, 2100));
        s = start(t0); CHECK(at(&s, 1, 2, 3000)); at(&s, 1, 11, 100); lift(&s); s.touched = true; CHECK(run(&s, 2100));
        /* but not where it has only been parked next to the corner: TI-OS has an arrow for the pages there */
        s = start(t0); CHECK(!at(&s, 6, 12, 5000)); hide(&s); s.shown = s.touched = true; CHECK(!run(&s, 5000)); lift(&s); s.touched = true; CHECK(!run(&s, 5000));
        s = start(t0); CHECK(at(&s, 1, 2, 3000)); at(&s, 60, 60, 100); CHECK(!at(&s, 6, 12, 5000)); hide(&s); s.shown = s.touched = true; CHECK(!run(&s, 5000));
        /* a press on something next to the corner is no rest in it */
        s = start(t0); at(&s, 1, 2, 500); at(&s, 11, 9, 50); corner_press(&s.c, 11, 9); CHECK(!run(&s, 5000)); lift(&s); s.touched = true; CHECK(!run(&s, 5000));
        /* a press in the corner itself changes nothing */
        s = start(t0); at(&s, 1, 2, 500); corner_press(&s.c, 2, 5); CHECK(at(&s, 2, 5, 1600));
        /* closed with a finger still resting there: that is not a new try, and neither is a pointer that was hidden before */
        s = start(t0); hide(&s); corner_block(&s.c, true); s.shown = s.touched = true; CHECK(!at(&s, 1, 2, 10000)); lift(&s); s.touched = true; CHECK(run(&s, 2100));
        /* but one that came down while it was closing is */
        s = start(t0); CHECK(at(&s, 1, 2, 3000)); lift(&s); s.touched = true; corner_block(&s.c, false); CHECK(run(&s, 2100));
        /* gone for a moment after TI-OS's clock: the time goes on, but nothing opens before the arrow is back */
        s = start(t0); CHECK(!at(&s, 1, 2, 1200)); s.shown = false; CHECK(!run(&s, 300)); s.shown = true; CHECK(!run(&s, 400)); CHECK(run(&s, 200));
        s = start(t0); CHECK(!at(&s, 1, 2, 1700)); s.shown = false; CHECK(!run(&s, 450)); s.shown = true; CHECK(run(&s, 20)); CHECK(s.c.rests == 1);
        /* gone for longer, because somebody types: that was it */
        s = start(t0); CHECK(!at(&s, 1, 2, 1900)); s.shown = false; CHECK(!run(&s, 700)); s.shown = true; CHECK(!run(&s, 1900)); CHECK(run(&s, 200)); CHECK(s.c.rests == 2);
        /* TI-OS cannot open the panel yet: it still has to come, also after creeping or lifting, unless the arrow has left */
        s = start(t0); CHECK(at(&s, 1, 2, 3000)); CHECK(s.c.opens == 1); CHECK(!corner_lapsed(&s.c, true, 1, 2)); CHECK(!corner_lapsed(&s.c, true, 0, 50));
        CHECK(!corner_lapsed(&s.c, false, 200, 100)); CHECK(s.c.opens == 1); CHECK(corner_lapsed(&s.c, true, 70, 2)); CHECK(s.c.opens == 0); CHECK(!at(&s, 70, 2, 3000)); CHECK(at(&s, 1, 2, 3000)); CHECK(s.c.opens == 1);
        /* hidden: nowhere */
        s = start(t0); hide(&s); CHECK(!at(&s, 1, 2, 9000));
        /* the ring grows steadily, and not at once */
        s = start(t0); at(&s, 1, 2, 200); CHECK(corner_progress(&s.c, s.t, DWELL) == 0); int last = 0;
        while (s.c.resting) { int p = corner_progress(&s.c, s.t, DWELL); CHECK(p >= last && p <= 256); last = p; run(&s, 10); } CHECK(last > 250);
    }
    /* random walks: never before the dwell, never without having been in the corner itself */
    srand(1);
    for (int k = 0; k < 30000; ++k) {
        Sim s = start((uint32_t)rand());
        s.x = rand() % 60; s.y = rand() % 60;
        uint32_t near_since = 0, seen = s.t; bool near = false, been = false;
        for (int i = 0; i < 1500; ++i) {
            s.t += 10;
            s.x += rand() % 5 - 2; s.y += rand() % 5 - 2; if (s.x < 0) s.x = 0; if (s.y < 0) s.y = 0;
            if (rand() % 300 == 0) s.shown = !s.shown;
            if (rand() % 100 == 0) s.touched = !s.touched;
            int ex = s.x > 1 ? s.x - 1 : 0, ey = s.y > 2 ? s.y - 2 : 0, d2 = ex * ex + ey * ey;
            if (s.shown) seen = s.t;
            if (s.t - seen > 500 || (s.shown && d2 > 32 * 32)) { near = false; if (d2 > 32 * 32) been = false; }
            else { if (d2 <= 16) been = true; if (!near) { near = true; near_since = s.t; } }
            if (corner_step(&s.c, s.t, s.shown, s.touched, s.x, s.y, 700) && (!been || !near || s.t - near_since < 700)) { CHECK(!"opened without a reason"); return 1; }
        }
    }
    puts(fails ? "corner: FAILED" : "corner: all checks passed");
    return fails != 0;
}
