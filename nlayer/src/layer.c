/* nLayer. Copyright (C) 2026 rcdri. Mozilla Public License 2.0, see include/layer.h. */
/* The program's side of the hub: becoming resident, being called, going again. */
#include "own.h"
#include <libndls.h>
#include <stdio.h>
#include <string.h>
#include <syscall-list.h>

Hub *hub;
HubApp own;
void _exit(int) __attribute__((noreturn));
static const LayerApp *app;
static volatile bool quitting, running;

/* ------------------------------------------------------------------------------------------ time */
uint32_t layer_ms(void) { return os ? (uint32_t)((uint64_t)R32(osd->ticks) * osd->tick_num / osd->tick_den) : 0; }
void layer_sleep(unsigned ms)
{
    unsigned t = (unsigned)(((uint64_t)ms * osd->tick_den + osd->tick_num / 2) / osd->tick_num);
    os->rest(t ? t : 1);
}

/* ------------------------------------------------------------------------- calls into the GUI task */
#define NCALLS 16u
static struct { void (*fn)(void *); void *arg; } calls[NCALLS];
static volatile unsigned call_in, call_out;

/* An event that says nothing. Not when TI-OS's queue is nearly full: who sends into a full one waits, and the GUI task would wait for
 * itself. Then there is an event coming anyway. One at a time: what they are for stays noted until it is done. */
void own_wake(void)
{
    if (R32(osd->queue + 0x28) < 100u * 7u) return;
    struct s_ns_event e;
    memset(&e, 0, sizeof e);
    e.key = HUB_WAKE;
    os->send_event(&e);
}

void layer_wake(void) { if (running && !layer_waiting(NULL)) own_wake(); }

bool layer_call(void (*fn)(void *), void *arg)
{
    if (!running) return false;
    uint32_t was = layer_lock();
    bool room = call_in - call_out < NCALLS;
    if (room) {
        calls[call_in % NCALLS].fn = fn;
        calls[call_in % NCALLS].arg = arg;
        ++call_in;
    }
    layer_unlock(was);
    if (room) own_wake();
    return room;
}
static void run_calls(void)
{
    for (unsigned n = call_in - call_out; n && !hub->screens; --n) {        /* those that one of them makes come the next time */
        void (*fn)(void *) = calls[call_out % NCALLS].fn;
        void *arg = calls[call_out % NCALLS].arg;
        ++call_out;
        fn(arg);
    }
}
bool own_awake_needed(void) { return (call_in != call_out || quitting) && !hub->screens; }

/* --------------------------------------------------------------------------------------- hotkeys */
static struct { uint16_t key, with; void (*fn)(void); } hot[8];
static unsigned nhot;
bool layer_hotkey(unsigned key, unsigned with, void (*fn)(void))
{
    if (nhot == sizeof hot / sizeof *hot) return false;
    hot[nhot].key = (uint16_t)key;
    hot[nhot].with = (uint16_t)with;
    hot[nhot++].fn = fn;
    return true;
}
static bool hotkey(struct s_ns_event *e)
{
    unsigned type = e->type & 0xFFu, with = (e->modifiers & 3u ? LAYER_SHIFT : 0u) | (e->modifiers & 4u ? LAYER_CTRL : 0u);
    if (type != 8 && type != 0x10) return false;
    for (unsigned i = 0; i < nhot; ++i) {
        if (hot[i].key != (e->key & 0xFFFFu)) continue;
        /* let go: that belongs to the press, whatever has become of Ctrl meanwhile */
        static uint8_t held;
        if (type == 0x10) {
            if (!(held & 1u << i)) continue;
            held &= (uint8_t)~(1u << i);
            return true;
        }
        if (hot[i].with != with) continue;
        held |= (uint8_t)(1u << i);
        e->type = 0;
        hot[i].fn();
        return true;
    }
    return false;
}

/* ---------------------------------------------------------------------------------------- events */
static bool inside;                          /* a function of the program's is running that reads events itself: a dialog of Ndless's, say */
static bool leave_now(HubApp *a);
static void nested(void)
{
    static bool there;
    if (there || !app->nested) return;
    there = true;
    app->nested();
    there = false;
}
static void on_event(HubApp *a, struct s_ns_event *e)
{
    if (!running) return;
    ask_event(e);
    if (layer_is_open()) { screen_event(e); return; }
    patches_event(e);
    if (inside) { nested(); return; }
    inside = true;
    if (quitting && !hub->screens) leave_now(a);
    else if (hub->screens) {                 /* another program's: what the user does is meant for that one */
        unsigned type = e->type & 0xFFu;
        if (type == 0x20 && app->event && app->event(e)) e->type = 0;
        nested();
    } else {
        run_calls();
        if (hotkey(e) || patches_input(e) || ((e->type & 0xFFu) && app->event && app->event(e))) e->type = 0;
    }
    inside = false;
}

/* like the user: by its file, or else its first hotkey */
static void on_show(HubApp *a) { (void)a; void (*fn)(void) = app->open ? app->open : nhot ? hot[0].fn : NULL; if (fn) layer_call((void (*)(void *))(void *)fn, NULL); }
static void on_opened(HubApp *a) { (void)a; if (app->open) layer_call((void (*)(void *))(void *)app->open, NULL); }

/* -------------------------------------------------------------------------------- the program's task */
static void tick_loop(void *arg)
{
    (void)arg;
    while (!quitting) {
        if (app->tick) app->tick();
        if (own_awake_needed()) layer_wake();    /* the last one may have been lost: another framework's program had the event task */
        for (unsigned left = app->tick_ms ? app->tick_ms : 100; left && !quitting;) {       /* a long pause must not hold up the end */
            unsigned most = patches_keep() ? 10 : 200, step = left < most ? left : most;
            layer_sleep(step);
            left -= step;
        }
    }
}
static bool task_start(void)
{
    unsigned stack = app->stack ? app->stack : 8192, gui = ((const uint8_t *)hub->gui)[26];
    unsigned priority = app->background ? gui + 1 : gui - 1;
    HubWorker *w;
    for (w = hub->workers; w; w = w->next)
        if (!w->owner && w->stack_size >= stack && w->priority == priority) break;
    bool made = !w;
    if (made) {
        w = os->malloc(sizeof *w + stack + 8);
        if (!w) return false;
        memset(w, 0, sizeof *w);
        w->hub = hub;
        w->stack_size = stack;
        w->priority = priority;
    }
    w->owner = &own;
    w->arg = NULL;
    os_barrier();
    w->run = tick_loop;
    if (!made) return true;
    if (os->create_task(w->tcb, "nLayer", hub->worker, 0, w, w + 1, stack, priority, 0, 10, 12)) { os->free(w); return false; }
    w->next = hub->workers;
    hub->workers = w;
    return true;
}

/* ----------------------------------------------------------------------------------------- the end */
void layer_quit(void)
{
    if (app->stays) return;
    quitting = true;
    if (running) own_wake();
}
bool layer_quitting(void) { return quitting; }

extern uint32_t __bss_start[];
static bool leave_now(HubApp *a)
{
    if (app->stays || hub->screens || a->gone) return false;
    quitting = true;
    /* the task first: nothing it uses may go under its feet. This is TI-OS's own task, so it waits a second once, for a tick that is nearly
     * done; after that every event only looks (there is one each second at least) and TI-OS can be used meanwhile */
    static bool waited;
    for (uint32_t t0 = layer_ms();;) {
        HubWorker *w = hub->workers;
        while (w && w->owner != a) w = w->next;
        if (!w) break;
        if (waited || layer_ms() - t0 >= 1000) { waited = true; return false; }
        layer_sleep(10);
    }
    if (hub->over && (uintptr_t)hub->over - (uintptr_t)&_start < (uintptr_t)__bss_start - (uintptr_t)&_start) hub->over = NULL;
    patches_drop();
    if (app->stop) app->stop();
    running = false;
    os_barrier();
    a->gone = 1;
    return true;
}

/* ------------------------------------------------------------------------------------- the beginning */
static Hub *hub_find(void)
{
    uint32_t site = osd->event_site;
    if (R32(site) != 0xe51ff004u) return NULL;                                  /* ldr pc, [pc, #-4] */
    uint32_t gate = R32(site + 4), begin = gate - (uint32_t)((uintptr_t)layer_hub_gate - (uintptr_t)layer_hub_begin);
    if (begin < 0x11000000u || begin >= 0x14000000u || (gate & 3u)) return NULL;
    Hub *h = (Hub *)(uintptr_t)R32(begin);
    return (uintptr_t)h >= 0x11000000u && (uintptr_t)h < 0x14000000u && !((uintptr_t)h & 3u) && h->magic == HUB_MAGIC ? h : NULL;
}
static Hub *hub_make(void)
{
    uint32_t site = osd->event_site;
    if (R32(site) != osd->event_was[0] || R32(site + 4) != osd->event_was[1]) return NULL;
    size_t code = (uintptr_t)layer_hub_end - (uintptr_t)layer_hub_begin, head = (sizeof(Hub) + 31) & ~31u;
    uint8_t *block = os->malloc(head + code + 32);
    if (!block) return NULL;
    Hub *h = (Hub *)(((uintptr_t)block + 31) & ~(uintptr_t)31);
    uint32_t *to = (uint32_t *)((uintptr_t)h + head);
    memset(h, 0, head);
    memcpy(to, layer_hub_begin, code);
#define THERE(f) ((void *)((uintptr_t)to + ((uintptr_t)(f) - (uintptr_t)layer_hub_begin)))
    to[0] = (uint32_t)(uintptr_t)h;
    to[1] = site + 8;
    to[2] = osd->event_skip;
    h->magic = HUB_MAGIC;
    h->version = HUB_VERSION;
    h->gui = os->current_task();
    h->current_task = os->current_task;
    h->free = os->free;
    h->rest = os->rest;
    h->sweep = THERE(layer_hub_sweep);
    h->worker = THERE(layer_hub_task);
    os_sync_code(h, head + code);
    uint32_t was = layer_lock();
    R32(site) = 0xe51ff004u;
    R32(site + 4) = (uint32_t)(uintptr_t)THERE(layer_hub_gate);
    os_sync_code((const void *)(uintptr_t)site, 8);
    layer_unlock(was);
    return h;
}

static void say(const char *what)
{
    char text[256];
    /* no box while Ndless starts the programs of its startup folder: TI-OS's events would run inside its installer */
    if (nl_isstartup()) return;
    snprintf(text, sizeof text, what, app->name);
    show_msgbox(app->name, text);
}

/* The program as it was loaded, the same wherever that is. What could be an address does not count: only some of it is one (0x13a00001 is an
 * instruction), and which depends on where the program lies. */
static uint32_t sum_up(void)
{
    uint32_t sum = 2166136261u;
    for (const uint32_t *p = (const uint32_t *)(uintptr_t)&_start; p < __bss_start; ++p) {
        uint32_t w = *p;
        bool address = (w >= 0x11000000u && w < 0x14000000u) || w >> 20 == 0x180u;     /* the second: a stack of Ndless's, noted by the start-up code */
        sum = (sum ^ (address ? 0 : w)) * 16777619u;
    }
    return sum;
}

int layer_main(const LayerApp *a)
{
    own.sum = sum_up();
    app = a;
    if (!os_find()) { say("%s does not know this version of TI-OS."); return 1; }
    hub = hub_find();
    if (!hub) hub = hub_make();
    if (!hub) { say("%s cannot start: another program has changed TI-OS in the same place, or there is no memory left."); return 1; }
    if (hub->version != HUB_VERSION) { say("%s was made with another version of nLayer than a program that is already running. Restart the calculator first."); return 1; }

    /* free() wants the address that malloc() gave: that is as far into the heap's block as for any other
     * (any large one: small ones have a pool of their own) */
    uintptr_t from, to;
    void *probe = os->malloc(20000);
    size_t inside_block = probe && os_heap_block((uintptr_t)probe, &from, &to) ? (uintptr_t)probe - from : 0;
    if (probe) os->free(probe);
    own.block = NULL;
    if (inside_block && os_heap_block((uintptr_t)&own, &from, &to)) own.block = (void *)(from + inside_block);
    own.id = app->id;
    own.version = app->version ? app->version : "";
    own.event = on_event;
    own.opened = on_opened;
    own.leave = leave_now;
    own.show = on_show;
    own.name = app->name;

    for (HubApp *o = hub->first; o; o = o->next) {
        if (o->gone || o->id != own.id) continue;
        if (o->sum == own.sum && !strcmp(o->version, own.version)) {
            if (!nl_isstartup()) o->opened(o);
            return 0;
        }
        if (app->stays) { say("Another version of %s is running already. Restart the calculator, then open this one again."); return 1; }
        if (!o->leave(o)) { say("%s: the old version is still busy. Close its screen, or try again in a moment."); return 1; }
        break;                                                      /* the hub frees it, now or after the next event */
    }
    hub->sweep(hub);

    running = true;
    direct_start();
    if (app->start) app->start();
    uint32_t was = layer_lock();
    own.next = hub->first;
    os_barrier();
    hub->first = &own;
    layer_unlock(was);
    if (!task_start() && app->tick) {
        quitting = true;
        own_wake();
        say("%s: there is no memory for its task.");
    }
    if (!nl_isstartup()) on_opened(&own);
    nl_set_resident();
    __asm__ volatile("swi %0" :: "i"(e_nl_no_scr_redraw) : "r0", "r1", "r2", "r3", "r12", "lr", "memory", "cc");    /* TI-OS's picture is as it was */
    _exit(0);       /* not exit(): the C library is still needed */
}
