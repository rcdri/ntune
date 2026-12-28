/* nTune as an Ndless resident (hook framework from nKits/nDrive, GPL v3):
 *  - nTune's own task decodes, feeds the USB queue and watches the hot corner;
 *  - the OS display timer (~10 Hz) draws the 1 px progress line and the corner's
 *    ring over whatever TI-OS shows;
 *  - the OS event thread opens nTune's screens and the transport panel. */
#include <os.h>
#include <libndls.h>
#include "bg.h"
#include "resident.h"
#include "native.h"
#include "player.h"
#include "ui.h"
#include "hw.h"
#include "ostask.h"
#include "reopen.h"
#include "build_id.h"
#include "usb_audio.h"
#include <stdint.h>
#include <string.h>

#define NTUNE_ID 0x6e54756eu      /* "nTun" */
#define NDRIVE_ID 0x4e445256u     /* "NDRV" */

typedef struct {
    uint32_t magic;
    volatile bool ready;            /* the library and the player are set up */
    volatile bool open_ui;
    OwnFile file[OWN_FILES];        /* where this build lies on the calculator, as far as it is known */
} Shared;
static Shared shared;
bool g_os_live;

static bool tick(void *st)
{
    Shared *s = st;
    if (!s->ready) return false;
    player_tick();
    if (!ostask_available() || ui_corner_overdue()) ui_corner_watch();
    if (!ui_active) ui_paint_overlay(resident_framebuffer());
    return s->open_ui || player_wants_events() || ui_corner_pending();
}

/* nTune's screens closed for TI-OS's standby: back up when it wakes. */
static enum { NOT_ASLEEP, GOING, ASLEEP } nap;
static uint32_t nap_since;
static unsigned naps_before;
static bool woken(void)
{
    bool asleep = ui_os_asleep();
    if (nap == GOING && ui_os_naps() != naps_before) nap = ASLEEP;
    else if (nap == GOING && hw_ms() - nap_since > 5000) nap = NOT_ASLEEP;      /* it did not go */
    if (nap != ASLEEP || asleep || ui_dark()) return false;
    nap = NOT_ASLEEP;
    return true;
}

/* They have closed because a computer wants files by TI's own link: back up when it has asked for none for a while. */
static uint32_t back_at;

static void open_screens(bool again)
{
    nap = NOT_ASLEEP;
    back_at = 0;
    bool standby = ui_run_over_os(again);
    if (ui_made_way()) back_at = (hw_ms() + 3000) | 1u;
    if (!standby) return;
    nap = ui_os_asleep() ? ASLEEP : GOING;
    nap_since = hw_ms();
    naps_before = ui_os_naps();
}

/* In front of Ndless's hook for documents. When Ndless starts nTune from its startup folder that hook is not there yet: it
 * comes after the last of those programs, and sometimes a second time (Ndless r2023's installer does not note that it has run). */
static void go_in_front(void)
{
    static uint32_t next;
    if ((int32_t)(hw_ms() - next) < 0) return;
    next = hw_ms() + 500;
    reopen_install(shared.file, bg_open_ui, player_make_way);
}

static void event(void *st, struct s_ns_event *e)
{
    static bool again;
    Shared *s = st;
    static int nd;
    if (!nd && (nd = resident_hand_over(NDRIVE_ID)) > 0) ua_note("nDrive came after nTune: it reads TI-OS's events from now on");
    go_in_front();
    if (ui_active || !s->ready) return;
    ui_os_standby(e);
    if (woken()) {                      /* TI-OS has its turn with this one, then nTune's screens come */
        again = s->open_ui = true;
        resident_wake();
        return;
    }
    if ((e->type & 0xFFu) == 2) ui_corner_press((int)e->cursor_x, (int)e->cursor_y);
    if (ui_for_link(e)) {               /* the same: a computer waits for TI-OS's answer */
        if (back_at) back_at = (hw_ms() + 3000) | 1u;
        resident_wake();
        return;
    }
    if (back_at && ((e->type & 0xFFu) == 2 || (e->type & 0xFFu) == 8)) back_at = 0;         /* the user is at something else now */
    if (back_at && (int32_t)(hw_ms() - back_at) >= 0) {
        back_at = 0;
        again = s->open_ui = true;
    }
    bool ours = false;
    if (s->open_ui && !ui_dark()) {
        s->open_ui = false;
        open_screens(again);
        again = false;
        ours = true;
    } else ours = ui_os_pointer_poll();
    player_service();
    /* a key or a press that came along with it is from before: not for the app now */
    unsigned type = e->type & 0xFFu;
    if (ours && (type == 1 || type == 2 || type == 4 || type == 8 || type == 0x10)) e->type = 0;
}

/* ---- keep TI-OS from switching the charger on while we power the port ----
 * OS 6.4.0.74 (CX II-T) charge monitor (device/power/src/charge_mon.c) has
 * three pin setters; "Charge USB" mode turns all three on. With our own 5 V
 * on the port the OS takes that for a cable, enables the charger, the port
 * goes over-current and the host session dies (seen in the USB log). The
 * setters are replaced by the functions below, which do the same thing but
 * hold the pins in the "no cable" state while a session is guarded. */
#define OS_GPIO_SET 0x10008f54u
static int os_gpio_set(int pin, int value) { return ((int (*)(int, int))OS_GPIO_SET)(pin, value); }
static int force_off(int x)
{
    if (x && ua_guard_active()) { ua_guard_blocked(); return 0; }
    return x;
}
static int chg_pin17(int x) { x = force_off(x); return os_gpio_set(17, x ? 0 : 1); }
static int chg_pin16(int x) { x = force_off(x); return os_gpio_set(16, x ? 1 : 0); }
static int chg_pin4(int x) { x = force_off(x); return os_gpio_set(4, x ? 0 : 1); }

const char *g_charger_guard = "not installed";

static void charger_guard_install(void)
{
    static const struct { uint32_t at, w[4]; int (*fn)(int); } site[3] = {
        {0x10105100u, {0xe3500000u, 0x1a000002u, 0xe3a00011u, 0xe3a01001u}, chg_pin17},
        {0x10105120u, {0xe2501000u, 0x1a000001u, 0xe3a00010u, 0xeafc0f88u}, chg_pin16},
        {0x1010513cu, {0xe3500000u, 0x1a000002u, 0xe3a00004u, 0xe3a01001u}, chg_pin4},
    };
    static const uint32_t gpio_set_head[4] = {0xe92d4030u, 0xe24dd02cu, 0xe1a04001u, 0xe1a05000u};
    /* only on the exact OS build this was read from */
    for (int i = 0; i < 4; ++i)
        if (((const volatile uint32_t *)OS_GPIO_SET)[i] != gpio_set_head[i]) { g_charger_guard = "different OS build"; return; }
    for (int s = 0; s < 3; ++s)
        for (int i = 0; i < 4; ++i)
            if (((const volatile uint32_t *)site[s].at)[i] != site[s].w[i]) { g_charger_guard = "different OS build"; return; }
    for (int s = 0; s < 3; ++s) {
        volatile uint32_t *p = (volatile uint32_t *)site[s].at;
        p[0] = 0xe51ff004u;                     /* ldr pc, [pc, #-4] */
        p[1] = (uint32_t)(uintptr_t)site[s].fn;
        hw_sync_code((const void *)p, 8);
    }
    g_charger_guard = "installed";
}

static Shared *resident_copy;             /* this copy's, or the one already resident */

/* From nTune's own task, every 10 ms */
static void watch(void)
{
    ui_corner_watch();
    /* One call for its screens is not enough either (see there): TI-OS may just be in the hook, and it throws calls away when it goes to sleep. */
    if (resident_copy->open_ui && !ui_active && !ui_dark()) resident_wake();
}

BgStart bg_start(const char **error)
{
    bool fresh = false;
    shared.magic = NTUNE_ID;
    resident_copy = resident_install(NTUNE_ID, NTUNE_BUILD_ID, &shared, sizeof shared, tick, event, &fresh, error);
    if (!resident_copy) return *error && strstr(*error, "update this program") ? BG_OLD_BUILD : BG_UNAVAILABLE;
    if (!fresh) return BG_ALREADY_RUNNING;
    g_os_live = true;
    native_start();
    charger_guard_install();
    player_set_idle_hook(watch);
    player_start_task();
    go_in_front();
    return BG_INSTALLED;
}

void bg_ready(void) { shared.ready = true; }
void bg_this_file(const char *path) { if (resident_copy) reopen_know(resident_copy->file, path); }

void bg_open_ui(void)
{
    if (!resident_copy) return;
    resident_copy->open_ui = true;
    resident_wake();
}
