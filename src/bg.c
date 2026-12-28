/* nTune beside TI-OS, as a program of nLayer's:
 *  - nTune's own task (ostask.c) decodes, feeds the USB queue and watches the hot corner;
 *  - nLayer's task for it draws the 1 px progress line and the corner's ring over whatever TI-OS shows;
 *  - TI-OS's GUI task opens nTune's screens and the transport panel. */
#include <os.h>
#include <libndls.h>
#include "bg.h"
#include "layer.h"
#include "player.h"
#include "ui.h"
#include "hw.h"
#include "osmap.h"
#include "ostask.h"
#include "reopen.h"
#include "usb_audio.h"
#include <stdint.h>
#include <string.h>

static volatile bool ready;             /* the library and the player are set up */
static volatile bool open_ui;
static OwnFile files[OWN_FILES];        /* where this build lies on the calculator, as far as it is known */
bool g_os_live;

static volatile bool called;
static void in_gui(void *);
void bg_wake(void)
{
    if (!called && layer_call(in_gui, NULL)) called = true;
    else layer_wake();
}

static void tick(void)
{
    if (!ready) return;
    player_tick();
    if (!ostask_available() || ui_corner_overdue()) ui_corner_watch();
    ui_paint_overlay();
    if (open_ui || player_wants_events() || ui_corner_pending()) bg_wake();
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
    reopen_install(files, bg_open_ui, player_make_way);
}

static bool again;
static bool serve(void)                 /* true: nTune had the screen */
{
    if (back_at && (int32_t)(hw_ms() - back_at) >= 0) {
        back_at = 0;
        again = open_ui = true;
    }
    bool ours = false;
    if (open_ui && !ui_dark()) {
        open_ui = false;
        open_screens(again);
        again = false;
        ours = true;
    } else ours = ui_os_pointer_poll();
    player_service();
    return ours;
}

static void in_gui(void *unused)
{
    called = false;
    go_in_front();
    if (ui_active || !ready) return;
    if (woken()) {                      /* TI-OS has its turn first, then nTune's screens come */
        again = open_ui = true;
        bg_wake();
        return;
    }
    serve();
}

static bool event(struct s_ns_event *e)
{
    go_in_front();
    if (ui_active || !ready) return false;
    ui_os_standby(e);
    if (woken()) {
        again = open_ui = true;
        bg_wake();
        return false;
    }
    unsigned type = e->type & 0xFFu;
    if (type == 2) ui_corner_press((int)e->cursor_x, (int)e->cursor_y);
    if (ui_for_link(e)) {               /* the same: a computer waits for TI-OS's answer */
        if (back_at) back_at = (hw_ms() + 3000) | 1u;
        bg_wake();
        return false;
    }
    if (back_at && (type == 2 || type == 8)) back_at = 0;         /* the user is at something else now */
    if (layer_taken()) return false;    /* another program's screen: later, then */
    /* a key or a press that came along with it is from before: not for the app now */
    return serve() && (type == 1 || type == 2 || type == 4 || type == 8 || type == 0x10);
}

/* ---- keep TI-OS from switching the charger on while we power the port ----
 * OS 6.4.0.74 (CX II-T) charge monitor (device/power/src/charge_mon.c) has
 * three pin setters; "Charge USB" mode turns all three on. With our own 5 V
 * on the port the OS takes that for a cable, enables the charger, the port
 * goes over-current and the host session dies (seen in the USB log). The
 * setters are replaced by the functions below, which do the same thing but
 * hold the pins in the "no cable" state while a session is guarded. */
#define OS_GPIO_SET os_at(0x10008f54u)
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
    bool known = OS_SAME(0x10008f54u, gpio_set_head);
    for (int s = 0; s < 3; ++s) known = known && OS_SAME(site[s].at, site[s].w);
    if (!known) { g_charger_guard = "different OS build"; return; }
    for (int s = 0; s < 3; ++s) {
        volatile uint32_t *p = (volatile uint32_t *)os_at(site[s].at);
        p[0] = 0xe51ff004u;                     /* ldr pc, [pc, #-4] */
        p[1] = (uint32_t)(uintptr_t)site[s].fn;
        hw_sync_code((const void *)p, 8);
    }
    g_charger_guard = "installed";
}

/* From nTune's own task, every 10 ms */
static void watch(void)
{
    ui_corner_watch();
    /* TI-OS throws calls away when it goes to sleep */
    if (open_ui && !ui_active && !ui_dark()) bg_wake();
}

static const char *own_path;
static void (*set_up)(void);
static void start(void)
{
    g_os_live = true;
    charger_guard_install();
    player_set_idle_hook(watch);
    player_start_task();
    go_in_front();
    reopen_know(files, own_path);
    set_up();
    ready = true;
}

/* The user has opened ntune.tns, for the first time or again. Then it has been loaded: a copy that is not known yet */
static void opened(void)
{
    reopen_learn(files);
    bg_open_ui();
}

int bg_main(const char *file, void (*fn)(void))
{
    static const LayerApp app = {.id = LAYER_ID('n', 'T', 'u', 'n'), .name = "nTune", .version = NTUNE_VERSION, .start = start, .open = opened, .event = event,
                                 .tick = tick, .stays = true};
    own_path = file;
    set_up = fn;
    return layer_main(&app);
}

void bg_open_ui(void)
{
    open_ui = true;
    bg_wake();
}
