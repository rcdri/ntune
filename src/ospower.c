/* TI-OS has two kinds of standby (OS 6.4.0.74, power_sm.c). With something that
 * powers the calculator plugged in, the display goes off and everything else
 * runs on. Without, the processor stops too, and before that TI-OS switches the
 * USB controller off: the end of the music, and the earphones' 5 V would stay on
 * all night. TI-OS does not know about nTune's session (usb_audio.c), so this
 * tells it what a charger would: its power provider "Charger" on, and the event
 * that goes with it (0x10105930 does the same two things when its charger logic
 * says so); and the opposite when the port is given back (0x10105970). */
#include "ospower.h"
#include "hw.h"
#include "osmap.h"
#include <stdint.h>
#include <string.h>

#define SET_PROVIDER os_at(0x101052a8u)        /* (provider, on) */
#define SM_EVENT     os_at(0x10a045d4u)        /* (state machine, event, 0, 0): into the power task's queue */
#define POWER_SM     os_at(0x11305010u)
#define PROVIDERS    os_at(0x113ec8dcu)        /* one word each */
#define CHARGER      2
#define EV_ATTACHED  17u
#define EV_REMOVED   14u

static bool holding;

static bool exact(void)
{
    static int ok = -1;
    if (ok < 0) {
        static const struct { uint32_t at, w[5]; } sig[] = {
            {0x101052a8u, {0xe92d4070u, 0xe59f5064u, 0xe1a0c001u, 0xe3510000u, 0xe59f105cu}},
            {0x10a045d4u, {0xe92d4070u, 0xe2505000u, 0xe1a04002u, 0xe24dd020u, 0xe1a06001u}},
            {0x101058a4u, {0xe59f00e8u, 0xe3a01011u, 0xe1a03002u, 0xe8bd4010u, 0xea23fb46u}},
            {0x10105808u, {0xe59f0184u, 0xe3a0100eu, 0xe1a03002u, 0xe8bd4010u, 0xea23fb6du}},
            {0x10105930u, {0xe3a00002u, 0xe3a01001u, 0xeaffffa0u, 0xe3a00003u, 0xe3a01001u}},
        };
        ok = R32(os_at(0x1010531cu)) == os_at(0x113ec890u) && R32(os_at(0x10105994u)) == POWER_SM && R32(os_at(0x10105970u)) == 0xe3a00002u &&
             R32(os_at(0x10105974u)) == 0xeaffffd9u;
        for (unsigned i = 0; i < sizeof sig / sizeof *sig; ++i) ok = ok && OS_SAME(sig[i].at, sig[i].w);
    }
    return ok;
}

static void provider(bool on)
{
    ((void (*)(unsigned, unsigned))SET_PROVIDER)(CHARGER, on);
    ((int (*)(uint32_t, unsigned, unsigned, unsigned))SM_EVENT)(POWER_SM, on ? EV_ATTACHED : EV_REMOVED, 0, 0);
}

void ospower_hold(bool on)
{
    if (on == holding || !exact()) return;
    if (on && R32(PROVIDERS + 4u * CHARGER)) return;       /* a real one: it will say itself when it goes */
    holding = on;
    provider(on);
}

const char *ospower_state(void) { return !exact() ? "not known here" : holding ? "display only" : "TI-OS's own"; }

/* An empty battery (power_stats.c, 0x10102ef4): TI-OS looks at the voltage once a second, and when it has been
 * below 3.4 V for a minute the calculator goes off for good ("ship mode"), whatever is said to power it. The
 * processor just stops then, and the 5 V for the earphones would go on draining what is left. This is the
 * number of those seconds so far; TI-OS sets it back to 0 when the voltage is better. */
#define LOW_SECONDS os_at(0x113ec568u)
bool ospower_empty(void)
{
    static int ok = -1;
    if (ok < 0) {
        static const uint32_t head[6] = {0xe92d4010u, 0xe59f4104u, 0xe59f3104u, 0xe5942010u, 0xe24dd008u, 0xe1520003u};
        ok = OS_SAME(0x10102ef4u, head) && R32(os_at(0x10103004u)) == LOW_SECONDS && R32(os_at(0x10103008u)) == 3399u &&
             R32(os_at(0x10102f34u)) == 0xe5942000u && R32(os_at(0x10102f3cu)) == 0xe5840000u && R32(os_at(0x10102f5cu)) == 0xe353003bu;
    }
    return ok && R32(LOW_SECONDS) >= 35u && R32(LOW_SECONDS) < 3600u;
}

/* The standby timer (power_apd.c): its length in 1/100 s is at 0x113ea3ac, and
 * 0x10102168 is what runs when it is up: a notification to the power task.
 * TI-OS stops this timer while its GUI task is at work, and that is what it sees
 * while nTune's screens are up. */
#define APD_LENGTH os_at(0x113ea3acu)
#define APD_EXPIRE os_at(0x10102168u)
static bool apd_exact(void)
{
    static int ok = -1;
    if (ok < 0) {
        static const uint32_t start[5] = {0xe92d4010u, 0xe59f403cu, 0xe5943000u, 0xe3530000u, 0x08bd8010u};
        static const uint32_t expire[8] = {0xe92d4010u, 0xe3a00000u, 0xeb00004cu, 0xe59f000cu,
                                           0xe3a01000u, 0xe1a02001u, 0xe8bd4010u, 0xeaffe5e7u};
        ok = OS_SAME(0x10101e30u, start) && R32(os_at(0x10101e78u)) == APD_LENGTH &&
             OS_SAME(0x10102168u, expire) && R32(os_at(0x10102188u)) == 0x00110016u;
    }
    return ok;
}
uint32_t ospower_standby_ms(void)
{
    uint32_t n = apd_exact() ? R32(APD_LENGTH) : 0;
    return n >= 1000u && n <= 1000000u ? n * 10u : 0;          /* 10 s to 2.8 h, else it is not what it should be */
}
void ospower_standby(void) { if (apd_exact()) ((void (*)(void))APD_EXPIRE)(); }
