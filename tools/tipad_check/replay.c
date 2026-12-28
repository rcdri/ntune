/* replay: recorded touchpad reports through nTune's copy of TI-OS's pipeline.
 * stdin: "P phase speed synaptics" (phase: TI-OS's tick phase in us), then
 *   "R ms x y contact"                     a CapTIvate report (the driver makes the step)
 *   "Q ms x y contact rx ry moved prox"    a Synaptics report (what its driver delivers)
 *   "S ms"                                 TI-OS's pointer was read here
 * stdout, per S: "x y awake", the pointer box as TI-OS keeps it. */
#include <stdio.h>
#include "../../src/tipad.h"

int main(void)
{
    TiPad p;
    int phase, speed, syn;
    char k;
    if (scanf(" P %d %d %d", &phase, &speed, &syn) != 3) return 1;
    tipad_init(&p, 2328, 1691, speed);
    if (syn) tipad_pad(&p, true);
    p.tick_phase = phase;
    int bx = 160, by = 120;
    bool was = false;
    while (scanf(" %c", &k) == 1) {
        unsigned ms;
        int x, y, c, rx, ry, mv, pr;
        if (k == 'R') {
            if (scanf("%u %d %d %d", &ms, &x, &y, &c) != 4) return 1;
            tipad_report(&p, ms, x, y, c);
        } else if (k == 'Q') {
            if (scanf("%u %d %d %d %d %d %d %d", &ms, &x, &y, &c, &rx, &ry, &mv, &pr) != 8) return 1;
            tipad_report_raw(&p, ms, x, y, c, rx, ry, mv, pr);
        } else if (k == 'S') {
            if (scanf("%u", &ms) != 1) return 1;
            tipad_advance(&p, ms);
        } else return 1;
        int dx, dy, taps;
        tipad_take(&p, &dx, &dy, &taps);
        if (!was && (dx || dy)) {      /* TI-OS swaps its sprite at the first move: the box moves -1,-1 */
            bx -= 1;
            by -= 1;
            was = true;
        }
        bx += dx;
        by += dy;
        if (bx < 0) bx = 0;
        if (bx > 317) bx = 317;
        if (by < 1) by = 1;
        if (by > 237) by = 237;
        if (k == 'S') printf("%d %d %d\n", bx, by, (int)tipad_awake(&p));
    }
    return 0;
}
