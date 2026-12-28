#include "ui.h"
#include "gfx.h"
#include "player.h"
#include "library.h"
#include "tags.h"
#include "art.h"
#include "usb_audio.h"
#include "hw.h"
#include "osptr.h"
#include "ospower.h"
#include "ownptr.h"
#include "corner.h"
#include "trace.h"
#include "native.h"
#include "ostask.h"
#include "resident.h"
#include <os.h>
#include <libndls.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NTUNE_VERSION "1.3.11"
#include "build_id.h"

UiConfig ucfg = {0, true, 2000, 0};

/* ------------------------------------------------------------- palette */
typedef struct {
    const char *name;
    uint16_t bg, panel, panel2, sel, txt, txt2, txt3, track, border, hi, lo, line_track, on_acc;
    bool blocky;
    uint16_t accents[6];
    const char *accent_names[6];
} Theme;
static const Theme themes[] = {
    /* "Tide": see DESIGN.md */
    {"Tide", RGB(6, 13, 26), RGB(15, 33, 59), RGB(23, 50, 87), RGB(30, 74, 130), RGB(226, 238, 251), RGB(143, 176, 214),
     RGB(86, 118, 158), RGB(26, 44, 71), RGB(44, 84, 135), RGB(44, 84, 135), RGB(4, 9, 18), RGB(26, 44, 71), RGB(6, 13, 26), true,
     {RGB(71, 163, 255), RGB(134, 216, 255), RGB(76, 114, 255), RGB(44, 199, 184), RGB(255, 181, 71), RGB(255, 122, 107)},
     {"Sky", "Ice", "Cobalt", "Teal", "Signal", "Coral"}},
    {"Midnight", RGB(11, 12, 15), RGB(22, 24, 30), RGB(30, 33, 41), RGB(31, 34, 43), RGB(236, 236, 238), RGB(150, 156, 168),
     RGB(88, 94, 106), RGB(40, 43, 50), RGB(36, 39, 47), RGB(36, 39, 47), RGB(36, 39, 47), RGB(26, 28, 33), RGB(15, 15, 18), false,
     {RGB(255, 90, 54), RGB(255, 176, 32), RGB(139, 216, 74), RGB(54, 201, 224), RGB(157, 123, 255), RGB(255, 95, 162)},
     {"Vermilion", "Amber", "Lime", "Cyan", "Violet", "Pink"}},
};
#define NTHEMES 2
#define TH (&themes[ucfg.theme % NTHEMES])
#define C_BG     (TH->bg)
#define C_PANEL  (TH->panel)
#define C_PANEL2 (TH->panel2)
#define C_SEL    (TH->sel)
#define C_TXT    (TH->txt)
#define C_TXT2   (TH->txt2)
#define C_TXT3   (TH->txt3)
#define C_TRACK  (TH->track)
#define C_BORDER (TH->border)
#define NACCENT 6
#define C_ACC (TH->accents[ucfg.accent % NACCENT])
#define BLOCKY (TH->blocky)
#define RND(r) (BLOCKY ? 0 : (r))

/* a framed block: 1 px light edge top/left, dark edge bottom/right (Tide) */
static void tile(int x, int y, int w, int h, uint16_t c)
{
    fill_rect(x, y, w, h, c);
    if (!BLOCKY) return;
    fill_rect(x, y, w, 1, TH->hi);
    fill_rect(x, y, 1, h, TH->hi);
    fill_rect(x, y + h - 1, w, 1, TH->lo);
    fill_rect(x + w - 1, y, 1, h, TH->lo);
}
static void raised(int x, int y, int w, int h, uint16_t c)
{
    fill_rect(x, y, w, h, c);
    fill_rect(x, y, w, 1, mix565(c, 0xFFFF, 70));
    fill_rect(x, y, 1, h, mix565(c, 0xFFFF, 70));
    fill_rect(x, y + h - 1, w, 1, TH->lo);
    fill_rect(x + w - 1, y, 1, h, TH->lo);
}
/* small uppercase caption strip at the top of a tile */
static void strip(int x, int y, int w, const char *label)
{
    fill_rect(x + 1, y + 1, w - 2, 12, C_PANEL2);
    draw_text(&font_xs, x + 5, y + 2, label, C_TXT2, w - 10);
}

#define CONTENT_Y 24
#define FOOTER_Y 218

/* ------------------------------------------------------------- input */
enum { K_UP, K_DOWN, K_LEFT, K_RIGHT, K_ENTER, K_RET, K_ESC, K_TAB, K_MENU, K_DEL, K_PLUS, K_MINUS, K_2, K_4, K_5, K_6,
       K_7, K_8, K_9, K_CLICK, K_HOME, K_SPACE, K_DOC, K_SHIFT, K_QUES, K_LETTER, NKEYS = K_LETTER + 26 };
static t_key keymap[NKEYS];
static bool kdown[NKEYS], kprev[NKEYS];
static uint32_t kt_down[NKEYS], kt_fire[NKEYS];
static uint32_t now;

static bool pressed(int k) { return kdown[k] && !kprev[k]; }
/* pressed, or held long enough to auto-repeat */
static bool fired(int k)
{
    if (!kdown[k]) return false;
    if (!kprev[k]) { kt_down[k] = kt_fire[k] = now; return true; }
    uint32_t held = now - kt_down[k], rate = held > 1500 ? 35 : 70;
    if (held > 320 && now - kt_fire[k] >= rate) { kt_fire[k] = now; return true; }
    return false;
}

static bool panel_open(void);

/* pointer
 *
 * nTune, once resident, only ever runs over a live TI-OS and has no pointer of
 * its own: the one on every screen is TI-OS's, moved by TI-OS's touch task from
 * the touchpad's interrupts. Its position and whether it shows are read back
 * (osptr.c), presses come as the events TI-OS queues for its own GUI. So speed,
 * steps, waking and hiding are TI-OS's, whatever they are set to.
 *
 * Stand-alone (an OS nTune cannot stay resident in) TI-OS is stopped and nTune
 * draws a pointer itself (ownptr.c). */
static bool standalone;
static int pcx = 160, pcy = 120;     /* the arrow's tip */
static bool pshown;
static uint32_t last_move, last_shown;
static bool ptr_shown(void) { return pshown; }

/* What TI-OS's events said, oldest first. One press is taken per frame, so none is
 * lost or merged when nTune was busy for longer than a key stays down (connecting,
 * reading a cover, giving the port back). */
enum { IN_DOWN, IN_UP, IN_CLICK, IN_MIDDLE };
typedef struct { uint8_t what, k, round; bool shift; int16_t x, y; } InEvent;
#define NINQ 64u
static InEvent inq[NINQ];
static unsigned in_rd, in_wr;
static uint8_t in_round;
static uint32_t opened_at;           /* when nTune's screens came up */
static bool ev_down[NKEYS];          /* the key is down, by the events taken so far */
static uint32_t ev_up_at[NKEYS];     /* TI-OS's time of its last release */
static struct {
    bool down;                       /* the pad is pressed */
    bool touch, touch_moved;         /* a finger is down; the pointer has moved during this touch */
} oe;
static void in_push(int what, int k, bool shift, int x, int y)
{
    if (in_wr - in_rd < NINQ) inq[in_wr++ % NINQ] = (InEvent){(uint8_t)what, (uint8_t)k, in_round, shift, (int16_t)x, (int16_t)y};
}

/* TI-OS's codes of the keys nTune uses. The pad's edges are arrow keys to it.
 * Some codes are shared (4 and pi; u, v and w have those of q, r and s, but only
 * in lower case), so the character counts too, and for letters alone. */
static int key_of(unsigned code, unsigned ch)
{
    static const struct { uint8_t code, ch; } map[NKEYS] = {
        [K_UP] = {0x17, 0}, [K_DOWN] = {0x37, 0}, [K_LEFT] = {0x07, 0}, [K_RIGHT] = {0x27, 0}, [K_ENTER] = {0x10, '\r'},
        [K_RET] = {0x00, '\n'}, [K_ESC] = {0x96, 27}, [K_TAB] = {0x95, '\t'}, [K_MENU] = {0x36, 0}, [K_DEL] = {0x15, '\b'},
        [K_PLUS] = {0x11, '+'}, [K_MINUS] = {0x12, '-'}, [K_2] = {0x53, '2'}, [K_4] = {0x72, '4'}, [K_5] = {0x52, '5'},
        [K_6] = {0x32, '6'}, [K_7] = {0x71, '7'}, [K_8] = {0x51, '8'}, [K_9] = {0x31, '9'}, [K_CLICK] = {0xFF, 0xFF},
        [K_HOME] = {0xFD, 0}, [K_SPACE] = {0x20, ' '}, [K_DOC] = {0xFE, 0}, [K_SHIFT] = {0xAB, 0}, [K_QUES] = {0x79, 0}};
    if ((ch | 32u) >= 'a' && (ch | 32u) <= 'z') return K_LETTER + (int)((ch | 32u) - 'a');
    if (code == 0x95 && ch == '|') return K_TAB;                          /* Shift+Tab */
    for (int k = 0; k < K_LETTER; ++k) if (map[k].code == code && map[k].ch == ch) return k;
    return -1;
}

/* Everything in TI-OS's queue that is not a key or the pad belongs to TI-OS (a
 * computer was connected, a document arrived, the calculator is about to go to
 * sleep): it gets those back when nTune's screen closes. Its two metronomes (a
 * battery check every second, the cursor's blinking) are not kept. */
#define NKEPT 48
static struct s_ns_event kept[NKEPT];
static int nkept;
static bool off_key;                 /* Ctrl+On: TI-OS gets it when nTune's screen has closed */

/* For one of those a computer waits: when TI's own link is asked for a file, it has the event task save the
 * document first, should that be the one which is open, and waits for the answer without end. nTune's screens
 * make way for it. (At the message: 1, a file is wanted; at 0x410 where the answer goes.) */
static bool link_waits, made_way;
bool ui_for_link(const struct s_ns_event *e)
{
    uintptr_t m = e->cursor_y;
    return (e->type & 0xFFu) == 0x20 && (e->unknown & 0xFFFFu) == 0x1B9Au && !(m & 3u) && m >= 0x10000000u && m < 0x13FFF000u &&
           *(const uint8_t *)m == 1 && *(const uint32_t *)(m + 0x410u);
}
bool ui_made_way(void) { return made_way; }

static void nudge_pointer(void);
static void os_event(const struct s_ns_event *e)
{
    unsigned key = e->key & 0xFFFFu;
    ui_os_standby(e);
    switch (e->type & 0xFFu) {
    case 1: return;                                     /* moved */
    case 4: oe.down = false; return;
    case 2:                                             /* the pad pressed (or tapped) at the pointer */
        oe.down = true;
        in_push(IN_CLICK, 0, false, (int)e->cursor_x, (int)e->cursor_y);
        return;
    case 8: case 0x10: {
        bool down = (e->type & 0xFFu) == 8;
        if (key == 0xF0) {
            if (down && nkept < NKEPT) { kept[nkept++] = *e; off_key = true; }
            return;
        }
        if (key == 0x01 || key == 0xFB) {                                      /* the middle of the pad, with no pointer showing */
            oe.down = down;
            if (down) in_push(IN_MIDDLE, 0, false, 0, 0);
            return;
        }
        int k = key_of(key & 0xFFu, e->ascii & 0xFFu);
        if (k < 0 || (k == K_HOME && hw_ms() - opened_at < 800)) return;       /* On: it may just have woken TI-OS up */
        if (k <= K_RIGHT) oe.down = down;
        if (!down) {
            ev_up_at[k] = e->timestamp;
            in_push(IN_UP, k, false, 0, 0);
            return;
        }
        /* TI-OS repeats a held edge of the pad as an "up" and a "down" of the same
           moment: it is still the same press */
        if (k <= K_RIGHT && e->timestamp - ev_up_at[k] <= 1) {
            InEvent *last = &inq[(in_wr - 1) % NINQ];
            if (in_wr != in_rd && last->what == IN_UP && last->k == k) --in_wr;
            return;
        }
        /* An edge of the pad is an arrow key to TI-OS, which also hides its
           pointer. But when that finger has just moved the pointer somewhere, it is
           a click there (in the panel, which has no use for arrows, always). */
        uint32_t t = hw_ms();
        bool aimed = oe.touch ? oe.touch_moved : t - last_move < 700;
        if (k <= K_RIGHT && t - last_shown < 1000 && (aimed || panel_open())) {
            in_push(IN_CLICK, 0, false, pcx, pcy);
            nudge_pointer();
        } else in_push(IN_DOWN, k, e->ascii == '|', 0, 0);
        return;
    }
    case 0x20: {
        unsigned cmd = (e->unknown & 0xFFFFu);
        if (cmd == 0x1B71u || cmd == 0x1B72u) return;
        if (ui_for_link(e)) {
            link_waits = true;
            if (nkept == NKEPT) memmove(kept, kept + 1, sizeof *kept * (size_t)--nkept);
        }
        if (nkept < NKEPT) kept[nkept++] = *e;
        return;
    }
    default: return;
    }
}
static void os_events(void)
{
    resident_drain(os_event);
    osptr_not_busy();
}

/* one step out and back: TI-OS shows its pointer again where it was */
static void nudge_pointer(void)
{
    int k = pcx < 300 ? 1 : -1;
    if (osptr_move_by(k, 0)) osptr_move_by(-k, 0);
}

static void poll_os_pointer(void)
{
    int x, y, touch = osptr_touching();
    bool shown;
    if (osptr_now(&x, &y, &shown)) {
        if (x != pcx || y != pcy) {
            pcx = x;
            pcy = y;
            last_move = now;
            oe.touch_moved = true;
        }
        pshown = shown;
    } else pshown = false;
    if (pshown) last_shown = now;
    if (touch >= 0) {
        if (touch && !oe.touch) oe.touch_moved = false;     /* a new touch */
        oe.touch = touch;
    } else oe.touch = false;
}

static bool on_down(void) { return !(R32(0x90140810u) & 0x100u); }

/* is it still down? (never the pad itself: that is TI-OS's) */
static bool held(int k) { return k == K_HOME ? on_down() : resident_key_down(&keymap[k]); }

/* over TI-OS: presses from its events; how long a key stays down, from the keys */
static void poll_os(void)
{
    static uint32_t drained;
    ++in_round;
    if (resident_pending_events() || now - drained >= 40) {     /* often enough for nDrive to serve a computer meanwhile */
        drained = now;
        os_events();
    }
    poll_os_pointer();
    bool tap[NKEYS] = {false}, press = false;
    kprev[K_CLICK] = false;                                      /* each press is an event of its own */
    for (; in_rd != in_wr; ++in_rd) {
        const InEvent *v = &inq[in_rd % NINQ];
        if (v->what == IN_UP) {
            if (v->k <= K_RIGHT && v->round == in_round && in_rd + 1 == in_wr) break;     /* or half of a repeat? */
            ev_down[v->k] = false;
            continue;
        }
        if (press) break;
        if (v->what == IN_DOWN) {
            if (kprev[v->k] || ev_down[v->k]) { ev_down[v->k] = false; break; }           /* seen up in between */
            ev_down[v->k] = tap[v->k] = true;
            if (v->k == K_SHIFT) continue;
            if (v->shift) tap[K_SHIFT] = true;
        } else {
            tap[K_CLICK] = true;
            if (v->what == IN_CLICK) {
                pcx = v->x < 0 ? 0 : v->x > SW - 1 ? SW - 1 : v->x;
                pcy = v->y < 0 ? 0 : v->y > SH - 1 ? SH - 1 : v->y;
                pshown = true;
                last_shown = now;
            }
        }
        press = true;
    }
    bool behind = in_rd != in_wr;
    for (int k = 0; k < NKEYS; ++k) kdown[k] = tap[k] || (ev_down[k] && (behind || k <= K_RIGHT || held(k)));
}

/* stand-alone: everything from the hardware */
static void poll_own(void)
{
    ownptr_poll(!hw_irqs_are_off());
    for (int i = 0; i < NKEYS; ++i)
        kdown[i] = keymap[i].tpad_arrow ? ownptr_pressed_at(keymap[i].tpad_arrow) : isKeyPressed(keymap[i]);
    bool press = ownptr_pressed();
    ownptr_presses_done();
    int dx, dy, taps;
    if (ownptr_take(&dx, &dy, &taps)) {
        if (dx || dy) {
            pcx += dx;
            pcy += dy;
            if (pcx < 0) pcx = 0;
            if (pcy < 0) pcy = 0;
            if (pcx > SW - 1) pcx = SW - 1;
            if (pcy > SH - 1) pcy = SH - 1;
            last_move = now;
        }
        if (taps) kdown[K_CLICK] = true;                         /* "Enable tapping to click" */
    }
    pshown = ownptr_shown();
    if (press && (pshown || panel_open() || kprev[K_CLICK])) {
        kdown[K_CLICK] = true;
        kdown[K_UP] = kdown[K_DOWN] = kdown[K_LEFT] = kdown[K_RIGHT] = false;
    }
}

static void poll_input(void)
{
    memcpy(kprev, kdown, sizeof kdown);
    if (standalone) poll_own();
    else poll_os();
    kdown[K_ENTER] = kdown[K_ENTER] || kdown[K_RET];
    kdown[K_HOME] = kdown[K_HOME] || on_down();
}
static void touch_poll_hook(void) { ownptr_poll(false); }

/* keys held or pressed until now are not nTune's */
static void forget_input(void)
{
    if (!standalone) os_events();
    in_rd = in_wr;
    memset(ev_down, 0, sizeof ev_down);
    oe.down = false;
    now = hw_ms();
    poll_input();
    memcpy(kprev, kdown, sizeof kdown);
    kdown[K_CLICK] = false;
}

static void pointer_describe(char *b, unsigned n)
{
    if (standalone) { ownptr_describe(b, n); return; }
    static const char *const names[5] = {"Slow", "Slow (2)", "Normal", "Fast (4)", "Fast"};
    int speed = osptr_speed_setting(), tap = osptr_tap_setting(), pad = osptr_pad_type();
    snprintf(b, n, "TI-OS's own, everywhere\n%s\n%s, speed %s, tapping to click %s\nNow at (%d,%d), %s\n", osptr_mode(),
             pad == 1 ? "Synaptics pad" : pad == 0 ? "CapTIvate pad" : "Pad unknown", speed < 0 ? "unknown" : names[speed],
             tap < 0 ? "unknown" : tap ? "on" : "off", pcx, pcy, pshown ? "shown" : "hidden");
}

/* ------------------------------------------------------------- views */
typedef enum { V_SONGS, V_ALBUMS, V_ARTISTS, V_FOLDERS, V_ALBUM, V_ARTIST, V_FOLDER, V_NOW, V_QUEUE, V_SETTINGS, V_LOG, V_HELP } VK;
typedef struct { VK k; int arg, sel, top; } View;
enum { TAB_LIB, TAB_NOW, TAB_QUEUE, TAB_SET, NTABS };
static const char *const tab_names[NTABS] = {"Library", "Now Playing", "Queue", "Settings"};
static View stacks[NTABS][6];
static int depth[NTABS];
static int tab;
static VK libsub = V_SONGS;
static char filter[24];
static int *flt, nflt, flt_cap;
static VK flt_kind = (VK)-1;
static char flt_text[24] = "\x01";

static View *cur(void) { return &stacks[tab][depth[tab]]; }

/* toast / osd / menu / hud state */
static char toast_msg[160];
static uint32_t toast_until, vol_until, esc_armed;
static void frames_describe(char *b, unsigned n);
static bool quit_req;
static uint32_t lively_until, last_draw, last_input;     /* when to draw, see draw_due() */

typedef struct { const char *label; int id; } MenuItem;
static struct { bool open; MenuItem it[8]; int n, sel; int target; VK kind; } menu;

static struct { bool open; uint32_t outside_since, last_act; bool seek_ok; } hud;
static bool panel_open(void) { return hud.open; }
static Corner corner;                       /* one hot corner, wherever nTune is */
typedef struct { int x, y, w, h, id; } Hit;
static bool in_rect(int x, int y, const Hit *h) { return x >= h->x && x < h->x + h->w && y >= h->y && y < h->y + h->h; }
static Hit hits[16];
static int nhits;
static Hit hdr_hits[8];
static int nhdr;
static Hit np_bar;                 /* the Now Playing seek bar */
static int list_y0, list_rowh, list_vis, list_top, list_count;

/* cover art */
#define ART 132
static uint16_t art_buf[ART * ART];
static int art_track = -2;
static bool art_ok;
typedef struct { int track; uint32_t id, used; uint16_t px[ART * ART]; } ArtCache;     /* id 0: empty */
static ArtCache *artc;
#define NARTC 6
static struct { char path[256]; int track, slot, result; uint32_t id, library; volatile enum { ART_IDLE, ART_ASKED, ART_DONE } state; } art_job;
static uint32_t art_library;                /* counts the scans: a job from before the last one is worth nothing */

/* log view */
static char **log_lines;
static int nlog;

static const char *const help_lines[] = {
    "TRANSPORT (any screen)",
    "5  play / pause         4 / 6  seek -10 s / +10 s",
    "7 / 9  previous / next  + / -  volume",
    "",
    "HOT CORNER (anywhere, even in other apps)",
    "With a song loaded, playing or paused: push the",
    "pointer into the top-left corner and leave it",
    "there. A ring fills, then the transport panel",
    "opens. Point at a button and press the pad; Esc",
    "or a press outside closes it. For the panel",
    "again, push into the corner again. Once the",
    "pointer has left the corner, the top line is a",
    "seek bar: press on it to jump there.",
    "If TI-OS hid its pointer (after typing), stroke",
    "the pad to bring it back first. It has none",
    "while one of its own menus is open.",
    "",
    "POINTER",
    "It is TI-OS's own, so it moves the same here:",
    "change its speed in TI-OS's Handheld Setup. It",
    "hides when idle and comes back with a stroke.",
    "Press the middle of the pad to click; an edge",
    "is an arrow key, or a click too if that finger",
    "has just moved the pointer.",
    "",
    "SCREENS",
    "Tab / Shift+Tab  next / previous screen",
    "doc  Settings (press again to go back)",
    "?!  this help       Esc  back",
    "",
    "LISTS",
    "Arrows  move        Enter / click  play / open",
    "Left / Right  Songs, Albums, Artists, Folders",
    "Type to search: Del erases, Esc clears",
    "Menu  queue, play next, go to album or artist",
    "Queue: Del removes the selected track",
    "",
    "NOW PLAYING",
    "Left / Right  seek 5 s    Up / Down  volume",
    "Enter  play / pause       S shuffle   R repeat",
    "",
    "LEAVING",
    "Esc twice or Home: back to TI-OS. The music",
    "keeps playing, the top line shows the progress",
    "and the hot corner works in any app. Open",
    "nTune again to come back to this screen.",
    "",
    "STANDBY",
    "After TI-OS's own time, or with Ctrl+On. While",
    "the earphones are in use only the display goes",
    "off and the music plays on; On brings it back.",
    "",
    "MUSIC FILES",
    "Anywhere in My Documents: MP3, FLAC, WAV,",
    "Ogg Vorbis (.ogg .oga) and Opus (.opus), with",
    "or without an extra .tns at the end.",
    "Covers: embedded, or cover.jpg / folder.jpg.",
    "Surround files are mixed down to stereo.",
    "New songs show up when nTune is opened with",
    "nothing playing, or with Rescan in Settings.",
};
#define NHELP ((int)(sizeof help_lines / sizeof *help_lines))

/* settings, in groups; the footer explains the selected one */
enum { S_OUTPUT, S_MATCH, S_BUFFER, S_RELEASE, S_CORNER, S_THEME, S_ACCENT, S_ART, S_RESCAN, S_LOG, S_HELP, S_ABOUT, NSET };
static const struct { const char *caption; int from, to; } set_groups[] = {
    {"PLAYBACK", S_OUTPUT, S_RELEASE}, {"HOT CORNER", S_CORNER, S_CORNER}, {"LOOK", S_THEME, S_ART},
    {"LIBRARY & HELP", S_RESCAN, S_ABOUT}};
#define NSETG 4
#define SET_CAP 15
#define SET_ROW 20
#define SET_GAP 4
static const char *const set_names[NSET] = {"Output", "Match track sample rate", "USB buffer", "Release USB when paused",
                                             "Delay", "Theme", "Accent colour", "Cover art",
                                             "Rescan library", "Diagnostics", "Keys & help", "nTune " NTUNE_VERSION};
static const char *const set_desc[NSET] = {
    "USB audio: a USB-C DAC or EarPods. Silent: no device.",
    "Play each track at its own sample rate if the device can.",
    "Audio queued ahead on the device. Raise it if sound crackles.",
    "Give the USB port back to TI-OS after this long paused.",
    "How long to rest the pointer in the top-left corner.",
    "Tide: blue blocks. Midnight: dark and rounded.",
    "Colour of progress, selection and highlights.",
    "Embedded covers, or cover.jpg / folder.jpg beside the music.",
    "Look again for new, changed or removed music.",
    "Decoder load and the log of recent USB audio sessions.",
    "Every key, the hot corner and the supported files.",
    "by rcdri  \xb7  MP3, FLAC, WAV, Ogg Vorbis, Opus",
};
static bool set_adjustable(int i) { return i < S_RESCAN; }
static const unsigned buf_opts[] = {150, 250, 400, 600};
static const unsigned rel_opts[] = {60, 300, 600, 1800};
static const int corner_opts[] = {1000, 1500, 2000, 3000};
bool g_rescan_request;

void ui_toast(const char *msg)
{
    char m[sizeof toast_msg];                   /* may come from nTune's task (a file that does not open) */
    snprintf(m, sizeof m, "%s", msg);
    uint32_t t = hw_ms() + 2800, c = hw_crit_enter();
    memcpy(toast_msg, m, sizeof m);
    toast_until = t;
    hw_crit_exit(c);
}

/* ------------------------------------------------------------- helpers */
static void fmt_time(char *b, size_t n, uint32_t ms)
{
    uint32_t s = ms / 1000;
    if (s >= 3600) snprintf(b, n, "%lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
    else snprintf(b, n, "%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
}
static void fmt_long(char *b, size_t n, uint32_t ms)
{
    uint32_t m = (ms + 30000) / 60000;
    if (m >= 60) snprintf(b, n, "%lu h %lu min", (unsigned long)(m / 60), (unsigned long)(m % 60));
    else snprintf(b, n, "%lu min", (unsigned long)m);
}

static bool is_root_lib(const View *v) { return v->k <= V_FOLDERS; }

/* "Music/Artist/Album" -> "Album", and "Music/Artist" as where it is */
static const char *path_leaf(const char *p)
{
    const char *sl = strrchr(p, '/');
    return sl && sl[1] ? sl + 1 : p;
}
static void path_parent(char *b, size_t n, const char *p)
{
    const char *sl = strrchr(p, '/');
    size_t k = sl ? (size_t)(sl - p) : 0;
    if (k >= n) k = n - 1;
    memcpy(b, p, k);
    b[k] = 0;
}

static void rebuild_filter(void)
{
    VK k = libsub;
    if (k == flt_kind && !strcmp(filter, flt_text)) return;
    int total = k == V_SONGS ? lib.ntracks : k == V_ALBUMS ? lib.nalbums : k == V_ARTISTS ? lib.nartists : lib.nfolders;
    if (total > flt_cap) {
        free(flt);
        flt = malloc(sizeof(int) * (size_t)total);
        flt_cap = flt ? total : 0;
    }
    nflt = 0;
    char needle[24];
    size_t n = strlen(filter);
    for (size_t i = 0; i <= n; ++i) needle[i] = fold_char((unsigned char)filter[i]);
    for (int i = 0; i < total && flt; ++i) {
        bool ok = true;
        if (needle[0]) {
            if (k == V_SONGS) {
                const Track *t = &lib.tracks[lib.by_title[i]];
                ok = text_contains_folded(t->title, needle) || text_contains_folded(t->artist, needle) ||
                     text_contains_folded(t->album, needle);
            } else if (k == V_ALBUMS)
                ok = text_contains_folded(lib.albums[i].name, needle) || text_contains_folded(lib.albums[i].artist, needle);
            else if (k == V_ARTISTS) ok = text_contains_folded(lib.artists[i].name, needle);
            else ok = text_contains_folded(lib.folders[i].name, needle);
        }
        if (ok) flt[nflt++] = k == V_SONGS ? lib.by_title[i] : i;
    }
    flt_kind = flt || !total ? k : (VK)-1;              /* no memory for it: again the next time */
    snprintf(flt_text, sizeof flt_text, "%s", filter);
}

void ui_library_changed(void)
{
    flt_kind = (VK)-1;
    for (int t = 0; t < NTABS; ++t) {
        depth[t] = 0;
        if (t != TAB_SET) stacks[t][0].sel = stacks[t][0].top = 0;    /* stay on "Rescan library" */
    }
    art_track = -2;
    ++art_library;
    for (int i = 0; artc && i < NARTC; ++i) artc[i].id = 0;
}

static int view_count(const View *v)
{
    switch (v->k) {
    case V_SONGS: case V_ALBUMS: case V_ARTISTS: case V_FOLDERS: rebuild_filter(); return nflt;
    case V_ALBUM: return lib.albums[v->arg].ntracks;
    case V_ARTIST: return 1 + lib.artists[v->arg].nalbums;
    case V_FOLDER: return lib.folders[v->arg].ntracks;
    case V_QUEUE: return player_queue_len();
    case V_SETTINGS: return NSET;
    case V_LOG: return nlog;
    case V_HELP: return NHELP;
    default: return 0;
    }
}
static int view_rowh(const View *v)
{
    if (v->k == V_SETTINGS) return 21;
    if (v->k == V_LOG || v->k == V_HELP) return 12;
    return 26;
}
static int view_header(const View *v) { return (v->k == V_ALBUM || v->k == V_ARTIST || v->k == V_FOLDER) ? 34 : 0; }

static void push(VK k, int arg)
{
    if (depth[tab] >= 5) return;
    View *v = &stacks[tab][++depth[tab]];
    v->k = k;
    v->arg = arg;
    v->sel = v->top = 0;
}

static int *collect(const View *v, int *n)
{
    int *ids = NULL;
    *n = 0;
    if (v->k == V_ALBUM) { *n = lib.albums[v->arg].ntracks; ids = malloc(sizeof(int) * (size_t)*n); if (ids) memcpy(ids, lib.albums[v->arg].tracks, sizeof(int) * (size_t)*n); }
    else if (v->k == V_FOLDER) { *n = lib.folders[v->arg].ntracks; ids = malloc(sizeof(int) * (size_t)*n); if (ids) memcpy(ids, lib.folders[v->arg].tracks, sizeof(int) * (size_t)*n); }
    else if (v->k == V_SONGS) { rebuild_filter(); *n = nflt; ids = malloc(sizeof(int) * (size_t)(nflt ? nflt : 1)); if (ids) memcpy(ids, flt, sizeof(int) * (size_t)nflt); }
    if (!ids) *n = 0;
    return ids;
}
static int *album_ids(int a, int *n)
{
    *n = lib.albums[a].ntracks;
    int *ids = malloc(sizeof(int) * (size_t)*n);
    if (ids) memcpy(ids, lib.albums[a].tracks, sizeof(int) * (size_t)*n);
    else *n = 0;
    return ids;
}
static int *artist_ids(int r, int *n)
{
    const Artist *ar = &lib.artists[r];
    int *ids = malloc(sizeof(int) * (size_t)(ar->ntracks ? ar->ntracks : 1));
    *n = 0;
    for (int i = 0; ids && i < ar->nalbums; ++i) {
        const Album *a = &lib.albums[ar->albums[i]];
        memcpy(ids + *n, a->tracks, sizeof(int) * (size_t)a->ntracks);
        *n += a->ntracks;
    }
    return ids;
}
static int *folder_ids(int f, int *n)
{
    *n = lib.folders[f].ntracks;
    int *ids = malloc(sizeof(int) * (size_t)*n);
    if (ids) memcpy(ids, lib.folders[f].tracks, sizeof(int) * (size_t)*n);
    else *n = 0;
    return ids;
}

static void play_ids(int *ids, int n, int start, bool shuffle)
{
    if (!ids || n <= 0) { free(ids); return; }
    if (shuffle) {
        player_set_shuffle(false);
        pcfg.shuffle = true;
        start = (int)(hw_ms() % (uint32_t)n);
    }
    player_play_list(ids, n, start);
    free(ids);
}
static void queue_ids(int *ids, int n, bool next)
{
    if (!ids) return;
    if (next) for (int i = n - 1; i >= 0; --i) player_queue_add_next(ids[i]);
    else for (int i = 0; i < n; ++i) player_queue_add(ids[i]);
    char m[64];
    snprintf(m, sizeof m, next ? "%d track%s will play next" : "Added %d track%s to the queue", n, n == 1 ? "" : "s");
    ui_toast(m);
    free(ids);
}

/* ------------------------------------------------------------- actions */
enum { A_PLAY = 1, A_SHUFFLE, A_NEXT, A_QUEUE, A_GO_ALBUM, A_GO_ARTIST, A_Q_UP, A_Q_DOWN, A_Q_REMOVE, A_Q_CLEAR, A_Q_PLAY };

/* ids for the row the menu targets */
static int *row_ids(VK kind, int row, int *n, const View *v)
{
    *n = 0;
    switch (kind) {
    case V_SONGS: case V_ALBUM: case V_FOLDER: {
        int t = kind == V_SONGS ? flt[row] : kind == V_ALBUM ? lib.albums[v->arg].tracks[row] : lib.folders[v->arg].tracks[row];
        int *ids = malloc(sizeof(int));
        if (ids) { ids[0] = t; *n = 1; }
        return ids;
    }
    case V_ALBUMS: return album_ids(flt[row], n);
    case V_ARTISTS: return artist_ids(flt[row], n);
    case V_FOLDERS: return folder_ids(flt[row], n);
    case V_ARTIST: return row == 0 ? artist_ids(v->arg, n) : album_ids(lib.artists[v->arg].albums[row - 1], n);
    default: return NULL;
    }
}

static int row_track(const View *v, int row)
{
    switch (v->k) {
    case V_SONGS: return flt[row];
    case V_ALBUM: return lib.albums[v->arg].tracks[row];
    case V_FOLDER: return lib.folders[v->arg].tracks[row];
    case V_QUEUE: return player_queue_track(row);
    default: return -1;
    }
}

static void goto_album(int a)
{
    tab = TAB_LIB;
    depth[tab] = 0;
    push(V_ALBUM, a);
}
static void goto_artist(int r)
{
    tab = TAB_LIB;
    depth[tab] = 0;
    push(V_ARTIST, r);
}

/* doc: Settings and back; ?!: help over the current screen and back */
static int set_return = TAB_LIB;
static void toggle_settings(void)
{
    if (tab == TAB_SET) tab = set_return;
    else {
        set_return = tab;
        tab = TAB_SET;
        depth[TAB_SET] = 0;
    }
}
static void toggle_help(void)
{
    if (cur()->k == V_HELP) { if (depth[tab] > 0) --depth[tab]; }
    else push(V_HELP, 0);
}

static void do_action(int id, VK kind, int row)
{
    View *v = cur();
    int n;
    int *ids;
    switch (id) {
    case A_PLAY:
    case A_SHUFFLE:
        if (kind == V_SONGS || kind == V_ALBUM || kind == V_FOLDER) {
            ids = collect(v, &n);
            play_ids(ids, n, row, id == A_SHUFFLE);
        } else {
            ids = row_ids(kind, row, &n, v);
            play_ids(ids, n, 0, id == A_SHUFFLE);
        }
        break;
    case A_NEXT: ids = row_ids(kind, row, &n, v); queue_ids(ids, n, true); break;
    case A_QUEUE: ids = row_ids(kind, row, &n, v); queue_ids(ids, n, false); break;
    case A_GO_ALBUM: { int t = row_track(v, row); if (t >= 0) goto_album(lib.tracks[t].album_id); break; }
    case A_GO_ARTIST: {
        int t = row_track(v, row);
        if (t >= 0) goto_artist(lib.tracks[t].artist_id);
        else if (kind == V_ALBUMS) goto_artist(lib.albums[flt[row]].artist_id);
        break;
    }
    case A_Q_UP: player_queue_move(row, -1); if (v->sel > 0) --v->sel; break;
    case A_Q_DOWN: player_queue_move(row, 1); if (v->sel + 1 < player_queue_len()) ++v->sel; break;
    case A_Q_REMOVE: player_queue_remove(row); break;
    case A_Q_CLEAR: player_queue_clear(); v->sel = v->top = 0; break;
    case A_Q_PLAY: player_play_index(row); break;
    }
}

static void menu_add(const char *l, int id) { if (menu.n < 8) { menu.it[menu.n].label = l; menu.it[menu.n++].id = id; } }

static void open_menu(void)
{
    View *v = cur();
    int count = view_count(v);
    if (!count || (v->k >= V_NOW && v->k != V_QUEUE)) return;
    menu.n = 0;
    menu.sel = 0;
    menu.target = v->sel;
    menu.kind = v->k;
    switch (v->k) {
    case V_SONGS: case V_ALBUM: case V_FOLDER:
        menu_add("Play from here", A_PLAY); menu_add("Play next", A_NEXT); menu_add("Add to queue", A_QUEUE);
        if (v->k != V_ALBUM) menu_add("Go to album", A_GO_ALBUM);
        menu_add("Go to artist", A_GO_ARTIST);
        menu_add("Shuffle all", A_SHUFFLE);
        break;
    case V_ALBUMS: case V_FOLDERS:
        menu_add("Play", A_PLAY); menu_add("Shuffle", A_SHUFFLE); menu_add("Play next", A_NEXT); menu_add("Add to queue", A_QUEUE);
        if (v->k == V_ALBUMS) menu_add("Go to artist", A_GO_ARTIST);
        break;
    case V_ARTISTS: case V_ARTIST:
        menu_add("Play", A_PLAY); menu_add("Shuffle", A_SHUFFLE); menu_add("Play next", A_NEXT); menu_add("Add to queue", A_QUEUE);
        break;
    case V_QUEUE:
        menu_add("Play this", A_Q_PLAY); menu_add("Move up", A_Q_UP); menu_add("Move down", A_Q_DOWN);
        menu_add("Remove", A_Q_REMOVE); menu_add("Go to album", A_GO_ALBUM); menu_add("Clear queue", A_Q_CLEAR);
        break;
    default: return;
    }
    menu.open = true;
}

static void settings_change(int i, int dir)
{
    switch (i) {
    case S_OUTPUT:
        pcfg.output = pcfg.output == OUT_USB ? OUT_SILENT : OUT_USB;
        player_release_output();
        ui_toast(pcfg.output == OUT_USB ? "Output: USB audio (applies on play)" : "Output: silent (no device needed)");
        break;
    case S_MATCH: pcfg.match_rate = !pcfg.match_rate; break;
    case S_BUFFER: {
        int k = 0;
        for (int j = 0; j < 4; ++j) if (buf_opts[j] == pcfg.lead_ms) k = j;
        pcfg.lead_ms = buf_opts[(k + 4 + dir) % 4];
        break;
    }
    case S_RELEASE: {
        int k = 0;
        for (int j = 0; j < 4; ++j) if (rel_opts[j] == pcfg.idle_close_s) k = j;
        pcfg.idle_close_s = rel_opts[(k + 4 + dir) % 4];
        break;
    }
    case S_CORNER: {
        int k = 0;
        for (int j = 0; j < 4; ++j) if (corner_opts[j] == ucfg.corner_ms) k = j;
        ucfg.corner_ms = corner_opts[(k + 4 + dir) % 4];
        break;
    }
    case S_THEME: ucfg.theme = (ucfg.theme + NTHEMES + dir) % NTHEMES; break;
    case S_ACCENT: ucfg.accent = (ucfg.accent + NACCENT + dir) % NACCENT; break;
    case S_ART: ucfg.art = !ucfg.art; art_track = -2; break;
    case S_RESCAN: g_rescan_request = true; break;
    case S_LOG: {
        free(log_lines);
        nlog = 0;
        const char *s = ua_log();
        unsigned peak, load = player_decode_load(&peak);
        char head[1024];
        char corner[200], ptr[320], power[120], drawing[80];
        frames_describe(drawing, sizeof drawing);
        ui_corner_describe(corner, sizeof corner);
        pointer_describe(ptr, sizeof ptr);
        uint32_t standby = ospower_standby_ms();
        if (standby) snprintf(power, sizeof power, "Standby: %s, after %u min\nFree memory: %u KB\n", ospower_state(),
                              (unsigned)(standby / 60000), (unsigned)(native_heap_free() / 1024));
        else snprintf(power, sizeof power, "Standby: %s\n", ospower_state());
        snprintf(head, sizeof head,
                 "S saves all this, how fast this calculator is and\nwhat the pointer did lately as ntune/report.txt\n\n"
                 "DECODER\n%s\nLoad: %u%% of real time now, %u%% at most (keep under ~70%%)\n%s"
                 "Output: %s\n\nPOINTER\n%s\nHOT CORNER (over TI-OS)\n%s\nPOWER AND MEMORY\n%s\nUSB AUDIO LOG\n",
                 player_format_line()[0] ? player_format_line() : "Nothing playing", load, peak, drawing, player_output_name(), ptr, corner, power);
        if (!*s) s = "No USB session yet. Start playback with Output = USB audio.\n";
        int lines = 1;
        for (const char *p = head; *p; ++p) lines += *p == '\n';
        for (const char *p = s; *p; ++p) lines += *p == '\n';
        static char *copy;
        free(copy);
        copy = malloc(strlen(head) + strlen(s) + 1);
        if (copy) { strcpy(copy, head); strcat(copy, s); }
        log_lines = malloc(sizeof(char *) * (size_t)(lines + 1));
        if (copy && log_lines) {
            char *p = copy;
            while (*p) {
                log_lines[nlog++] = p;
                char *nl = strchr(p, '\n');
                if (!nl) break;
                *nl = 0;
                p = nl + 1;
            }
        }
        push(V_LOG, 0);
        break;
    }
    case S_HELP: push(V_HELP, 0); break;
    default: break;
    }
}

static void activate(void)
{
    View *v = cur();
    int count = view_count(v);
    if (v->k == V_SETTINGS) { settings_change(v->sel, 1); return; }
    if (!count || v->sel >= count) return;
    switch (v->k) {
    case V_SONGS: case V_ALBUM: case V_FOLDER: do_action(A_PLAY, v->k, v->sel); tab = TAB_NOW; break;
    case V_ALBUMS: push(V_ALBUM, flt[v->sel]); break;
    case V_ARTISTS: push(V_ARTIST, flt[v->sel]); break;
    case V_FOLDERS: push(V_FOLDER, flt[v->sel]); break;
    case V_ARTIST:
        if (v->sel == 0) { int n; play_ids(artist_ids(v->arg, &n), n, 0, false); tab = TAB_NOW; }
        else push(V_ALBUM, lib.artists[v->arg].albums[v->sel - 1]);
        break;
    case V_QUEUE: player_play_index(v->sel); break;
    default: break;
    }
}

/* ------------------------------------------------------------- drawing */
static void draw_progress_line(void)
{
    uint32_t d = player_dur_ms(), p = player_pos_ms();
    int w = d ? (int)((uint64_t)p * SW / d) : 0;
    if (w > SW) w = SW;
    int h = hud.open ? 3 : 1;
    fill_rect(0, 0, SW, h, hud.open ? C_TRACK : TH->line_track);
    fill_rect(0, 0, w, h, C_ACC);
}

static void draw_header(void)
{
    View *v = cur();
    nhdr = 0;
    int subs_end = 0;
    fill_rect(0, 1, SW, CONTENT_Y - 1, C_BG);
    if (BLOCKY) tile(2, 2, SW - 4, CONTENT_Y - 4, C_PANEL);
    int x = 10;
    if (depth[tab] > 0) {
        const char *t = tab_names[tab];
        if (v->k == V_ALBUM) t = "Album";
        else if (v->k == V_ARTIST) t = "Artist";
        else if (v->k == V_FOLDER) t = "Folder";
        else if (v->k == V_LOG) t = "Diagnostics";
        else if (v->k == V_HELP) t = "Keys & help";
        draw_text(&font_md, x, 4, "< ", C_TXT2, 0);
        draw_text(&font_md, x + text_width(&font_md, "< "), 4, t, C_TXT, 0);
    } else {
        x += draw_text(&font_md, x, 4, tab_names[tab], C_TXT, 0) + 12;
        if (tab == TAB_LIB) {
            static const char *const subs[] = {"Songs", "Albums", "Artists", "Folders"};
            for (int i = 0; i < 4; ++i) {
                bool on = (VK)i == libsub;
                if (filter[0] && !on) continue;        /* searching: the list being searched, then the query */
                int w = text_width(&font_sm, subs[i]);
                if (BLOCKY && on) { raised(x - 4, 4, w + 8, 16, C_SEL); fill_rect(x - 3, 18, w + 6, 1, C_ACC); }
                draw_text(&font_sm, x, 6, subs[i], on ? C_TXT : C_TXT3, 0);
                if (on && !BLOCKY) fill_rect(x, 20, w, 2, C_ACC);
                if (nhdr < 8) hdr_hits[nhdr++] = (Hit){x - 3, 2, w + 6, 20, i};
                x += w + 10;
            }
            subs_end = x - 6;
        }
    }
    /* settings button (doc key) at the right of every top-level screen */
    int rx = SW - 8;
    if (depth[tab] == 0) {
        Hit g = {SW - 26, 3, 22, 18, -1};
        bool on = tab == TAB_SET, hover = ptr_shown() && in_rect(pcx, pcy, &g);
        if (BLOCKY && (on || hover)) raised(g.x, g.y, g.w, g.h, on ? C_SEL : C_PANEL2);
        else if (hover) fill_round(g.x, g.y, g.w, g.h, RND(6), C_PANEL2);
        draw_icon(IC_GEAR, g.x + 4, g.y + 2, 14, on ? C_ACC : (hover ? C_TXT : C_TXT3));
        if (nhdr < 8) hdr_hits[nhdr++] = g;
        rx = g.x - 6;
    }
    if (tab == TAB_LIB && filter[0] && is_root_lib(v)) {
        /* the chip grows leftwards; when it would reach the list tabs, show the end of the text */
        char ft[sizeof filter + 2];
        int maxw = rx - subs_end - 4;
        snprintf(ft, sizeof ft, "%s", filter);
        for (const char *tail = filter; tail[1] && text_width(&font_sm, ft) + 24 > maxw;)
            snprintf(ft, sizeof ft, "..%s", ++tail);
        int w = text_width(&font_sm, ft) + 24;
        fill_round(rx - w, 4, w, 17, RND(8), C_PANEL2);
        draw_icon(IC_SEARCH, rx - w + 4, 6, 13, C_ACC);
        draw_text(&font_sm, rx - w + 19, 6, ft, C_TXT, 0);
    } else if (tab == TAB_QUEUE && depth[tab] == 0) {
        char b[48], t[24];
        uint32_t total = 0;
        for (int i = 0; i < player_queue_len(); ++i) total += lib.tracks[player_queue_track(i)].dur_ms;
        fmt_long(t, sizeof t, total);
        snprintf(b, sizeof b, "%d track%s \xb7 %s", player_queue_len(), player_queue_len() == 1 ? "" : "s", t);
        draw_text_right(&font_xs, rx - 2, 8, b, C_TXT3);
    }
    if (!BLOCKY) fill_rect(0, CONTENT_Y - 1, SW, 1, C_BORDER);
}

static void draw_scrollbar(int y0, int h, int count, int vis, int top)
{
    if (count <= vis) return;
    int th = h * vis / count;
    if (th < 12) th = 12;
    int ty = y0 + (h - th) * top / (count - vis);
    if (BLOCKY) {
        fill_rect(SW - 9, y0 + 1, 5, h - 2, C_PANEL2);
        raised(SW - 9, ty + 1, 5, th - 2, C_TXT3);
        return;
    }
    fill_round(SW - 4, ty, 2, th, RND(1), C_TXT3);
}

static void draw_row(const View *v, int i, int x, int y, int w, int h, bool sel)
{
    char sub[160], right[24];
    const char *title = "";
    sub[0] = right[0] = 0;
    uint16_t tc = C_TXT;
    Icon ic = IC_NOTE;
    bool show_icon = true;
    int t = row_track(v, i);
    if (sel) {
        fill_round(x + 4, y + 1, w - 10, h - 2, RND(6), C_SEL);
        fill_round(x + 4, y + 5, 3, h - 10, RND(1), C_ACC);
    }
    if (t >= 0) {
        const Track *tr = &lib.tracks[t];
        title = tr->title;
        bool playing = v->k == V_QUEUE ? player_queue_current() == i : player_track() == t;
        if (playing) tc = C_ACC;
        if (v->k == V_ALBUM) {
            snprintf(sub, sizeof sub, "%s", tr->artist);
            show_icon = false;
            char num[8];
            snprintf(num, sizeof num, "%u", tr->track);
            if (playing) draw_icon(player_state() == PS_PLAYING ? IC_VOLUME : IC_PAUSE, x + 10, y + 6, 14, C_ACC);
            else draw_text_center(&font_sm, x + 17, y + 6, tr->track ? num : "-", C_TXT3, 0);
        } else if (v->k == V_FOLDER) snprintf(sub, sizeof sub, "%s \xb7 %s", tr->artist, tr->album);
        else snprintf(sub, sizeof sub, "%s \xb7 %s", tr->artist, tr->album);
        fmt_time(right, sizeof right, tr->dur_ms);
        if (v->k == V_QUEUE) {
            show_icon = false;
            char num[12];
            snprintf(num, sizeof num, "%d", i + 1);
            if (playing) draw_icon(player_state() == PS_PLAYING ? IC_VOLUME : IC_PAUSE, x + 10, y + 6, 14, C_ACC);
            else draw_text_center(&font_xs, x + 17, y + 8, num, i < player_queue_current() ? C_TXT3 : C_TXT2, 0);
            if (i < player_queue_current()) tc = C_TXT2;
        } else if (playing && show_icon) ic = player_state() == PS_PLAYING ? IC_VOLUME : IC_PAUSE;
    } else if (v->k == V_ALBUMS) {
        const Album *a = &lib.albums[flt[i]];
        title = a->name;
        if (a->year) snprintf(sub, sizeof sub, "%s \xb7 %u", a->artist, a->year);
        else snprintf(sub, sizeof sub, "%s", a->artist);
        snprintf(right, sizeof right, "%d", a->ntracks);
        ic = IC_DISC;
        if (player_track() >= 0 && lib.tracks[player_track()].album_id == flt[i]) tc = C_ACC;
    } else if (v->k == V_ARTISTS) {
        const Artist *r = &lib.artists[flt[i]];
        title = r->name;
        snprintf(sub, sizeof sub, "%d album%s \xb7 %d song%s", r->nalbums, r->nalbums == 1 ? "" : "s", r->ntracks, r->ntracks == 1 ? "" : "s");
        ic = IC_PERSON;
        if (player_track() >= 0 && lib.tracks[player_track()].artist_id == flt[i]) tc = C_ACC;
    } else if (v->k == V_FOLDERS) {
        const Folder *f = &lib.folders[flt[i]];
        title = path_leaf(f->name);
        char where[120];
        path_parent(where, sizeof where, f->name);
        if (where[0]) snprintf(sub, sizeof sub, "%d track%s \xb7 in %s", f->ntracks, f->ntracks == 1 ? "" : "s", where);
        else snprintf(sub, sizeof sub, "%d track%s", f->ntracks, f->ntracks == 1 ? "" : "s");
        ic = IC_FOLDER;
    } else if (v->k == V_ARTIST) {
        const Artist *r = &lib.artists[v->arg];
        if (i == 0) {
            title = "All songs";
            snprintf(sub, sizeof sub, "%d songs", r->ntracks);
            ic = IC_PLAY;
        } else {
            const Album *a = &lib.albums[r->albums[i - 1]];
            title = a->name;
            char d[24];
            fmt_long(d, sizeof d, a->dur_ms);
            if (a->year) snprintf(sub, sizeof sub, "%u \xb7 %d tracks \xb7 %s", a->year, a->ntracks, d);
            else snprintf(sub, sizeof sub, "%d tracks \xb7 %s", a->ntracks, d);
            ic = IC_DISC;
        }
    }
    int tx = x + 32;
    if (show_icon) draw_icon(ic, x + 10, y + 6, 14, tc == C_ACC ? C_ACC : (sel ? C_TXT : C_TXT3));
    int rw = right[0] ? text_width(&font_xs, right) + 8 : 0;
    draw_text(&font_sm, tx, y + 2, title, tc, w - (tx - x) - rw - 10);
    draw_text(&font_xs, tx, y + 15, sub, C_TXT2, w - (tx - x) - 14);
    if (right[0]) draw_text_right(&font_xs, x + w - 10, y + 4, right, C_TXT3);
}

static void setting_value(int i, char *b, size_t n)
{
    switch (i) {
    case S_OUTPUT: snprintf(b, n, pcfg.output == OUT_USB ? "USB audio" : "Silent"); break;
    case S_MATCH: snprintf(b, n, pcfg.match_rate ? "On" : "Off"); break;
    case S_BUFFER: snprintf(b, n, "%u ms", pcfg.lead_ms); break;
    case S_RELEASE: snprintf(b, n, "after %u min", pcfg.idle_close_s / 60); break;
    case S_CORNER: snprintf(b, n, "%d.%d s", ucfg.corner_ms / 1000, ucfg.corner_ms % 1000 / 100); break;
    case S_ACCENT: snprintf(b, n, "%s", TH->accent_names[ucfg.accent % NACCENT]); break;
    case S_THEME: snprintf(b, n, "%s", TH->name); break;
    case S_ART: snprintf(b, n, ucfg.art ? "On" : "Off"); break;
    case S_ABOUT: snprintf(b, n, "%d tracks", lib.ntracks); break;
    default: b[0] = 0;
    }
}

/* Settings: captioned groups of rows, scrolled by pixels to keep the selection in view */
static int set_y0;
static int set_row_y(int i)
{
    int y = 0;
    for (int g = 0; g < NSETG; ++g) {
        y += SET_CAP;
        if (i <= set_groups[g].to) return y + (i - set_groups[g].from) * SET_ROW;
        y += (set_groups[g].to - set_groups[g].from + 1) * SET_ROW + SET_GAP;
    }
    return y;
}
static int settings_row_at(int sy)
{
    int cy = sy - set_y0 + stacks[TAB_SET][0].top;
    for (int i = 0; i < NSET; ++i)
        if (cy >= set_row_y(i) && cy < set_row_y(i) + SET_ROW) return i;
    return -1;
}

static void draw_settings(View *v)
{
    int y0 = CONTENT_Y + 1, h = FOOTER_Y - y0 - 2, total = set_row_y(NSET - 1) + SET_ROW + 2;
    if (v->sel < 0) v->sel = 0;
    if (v->sel >= NSET) v->sel = NSET - 1;
    int ry = set_row_y(v->sel), lead = 0;
    for (int g = 0; g < NSETG; ++g)
        if (set_groups[g].from == v->sel) lead = SET_CAP + (g ? SET_GAP : 0);   /* bring its caption along */
    if (ry - lead < v->top) v->top = ry - lead;
    if (ry + SET_ROW > v->top + h) v->top = ry + SET_ROW - h;
    if (v->top > total - h) v->top = total - h;
    if (v->top < 0) v->top = 0;
    set_y0 = y0;
    if (BLOCKY) tile(2, CONTENT_Y, SW - 4, FOOTER_Y - CONTENT_Y - 1, C_PANEL);
    gfx_clip(3, y0, SW - 6, h);
    int y = y0 - v->top, right = SW - (total > h ? 18 : 12);
    for (int g = 0; g < NSETG; ++g) {
        if (BLOCKY) fill_rect(3, y + 1, SW - 6, SET_CAP - 3, C_PANEL2);
        draw_text(&font_xs, 10, y + 2, set_groups[g].caption, BLOCKY ? C_TXT2 : C_TXT3, 0);
        y += SET_CAP;
        for (int i = set_groups[g].from; i <= set_groups[g].to; ++i, y += SET_ROW) {
            bool sel = i == v->sel;
            if (sel) {
                fill_round(4, y, SW - 10, SET_ROW, RND(6), C_SEL);
                fill_round(4, y + 4, 3, SET_ROW - 8, RND(1), C_ACC);
            }
            draw_text(&font_sm, 14, y + 3, set_names[i], i == S_ABOUT && !sel ? C_TXT3 : C_TXT, 0);
            char val[32];
            setting_value(i, val, sizeof val);
            if (!set_adjustable(i)) {
                if (i == S_ABOUT) draw_text_right(&font_sm, right, y + 3, val, sel ? C_TXT2 : C_TXT3);
                else draw_text_right(&font_sm, right, y + 3, ">", sel ? C_ACC : C_TXT3);
                continue;
            }
            int vx = right;
            if (sel) vx -= draw_text_right(&font_sm, right, y + 3, ">", C_TXT3) + 5;
            int vw = draw_text_right(&font_sm, vx, y + 3, val, sel ? C_ACC : C_TXT2);
            if (sel) draw_text_right(&font_sm, vx - vw - 5, y + 3, "<", C_TXT3);
            if (i == S_ACCENT) fill_rect(vx - vw - (sel ? 22 : 14), y + 6, 8, 8, C_ACC);   /* swatch */
        }
        y += SET_GAP;
    }
    gfx_noclip();
    draw_scrollbar(y0, h, total, h, v->top);
    list_y0 = y0; list_rowh = 0; list_vis = 0; list_top = 0; list_count = 0;
}

static void draw_list_view(View *v)
{
    if (v->k == V_SETTINGS) { draw_settings(v); return; }
    int hh = view_header(v);
    int y0 = CONTENT_Y + hh, h = FOOTER_Y - y0;
    int rh = view_rowh(v), count = view_count(v);
    int vis = h / rh;
    if (v->sel >= count) v->sel = count ? count - 1 : 0;
    if (v->sel < 0) v->sel = 0;
    if (v->k == V_LOG || v->k == V_HELP) {
        if (v->top > count - vis) v->top = count - vis;
        if (v->top < 0) v->top = 0;
    } else {
        if (v->sel < v->top) v->top = v->sel;
        if (v->sel >= v->top + vis) v->top = v->sel - vis + 1;
        if (v->top > count - vis) v->top = count - vis > 0 ? count - vis : 0;
    }
    list_y0 = y0; list_rowh = rh; list_vis = vis; list_top = v->top; list_count = count;
    if (BLOCKY) {
        tile(2, CONTENT_Y, SW - 4, FOOTER_Y - CONTENT_Y - 1, C_PANEL);
        if (hh) fill_rect(3, CONTENT_Y + hh - 1, SW - 6, 1, TH->lo);
    }
    if (hh) {
        const char *a = "", *b = "";
        char sub[160];
        sub[0] = 0;
        if (v->k == V_ALBUM) {
            const Album *al = &lib.albums[v->arg];
            a = al->name;
            char d[24];
            fmt_long(d, sizeof d, al->dur_ms);
            if (al->year) snprintf(sub, sizeof sub, "%s \xb7 %u \xb7 %d tracks \xb7 %s", al->artist, al->year, al->ntracks, d);
            else snprintf(sub, sizeof sub, "%s \xb7 %d tracks \xb7 %s", al->artist, al->ntracks, d);
        } else if (v->k == V_ARTIST) {
            const Artist *r = &lib.artists[v->arg];
            a = r->name;
            snprintf(sub, sizeof sub, "%d albums \xb7 %d songs", r->nalbums, r->ntracks);
        } else {
            const Folder *f = &lib.folders[v->arg];
            a = path_leaf(f->name);
            char where[120];
            path_parent(where, sizeof where, f->name);
            if (where[0]) snprintf(sub, sizeof sub, "%d tracks \xb7 in %s", f->ntracks, where);
            else snprintf(sub, sizeof sub, "%d tracks", f->ntracks);
        }
        b = sub;
        draw_text(&font_md, 12, CONTENT_Y + 3, a, C_TXT, SW - 24);
        draw_text(&font_xs, 12, CONTENT_Y + 19, b, C_TXT2, SW - 24);
    }
    if (!count) {
        const char *msg = v->k == V_QUEUE ? "The queue is empty." : (filter[0] ? "Nothing matches." : "No music found.");
        draw_text_center(&font_md, SW / 2, y0 + 50, msg, C_TXT2, 0);
        if (v->k != V_QUEUE && !filter[0] && lib.ntracks == 0) {
            draw_text_center(&font_xs, SW / 2, y0 + 74, "Put MP3, FLAC, WAV, Ogg or Opus files (.tns added", C_TXT3, 0);
            draw_text_center(&font_xs, SW / 2, y0 + 88, "or not) in My Documents, then doc > Rescan library.", C_TXT3, 0);
        }
        if (v->k == V_QUEUE) draw_text_center(&font_xs, SW / 2, y0 + 74, "Menu on a song adds it here.", C_TXT3, 0);
        return;
    }
    if (BLOCKY) gfx_clip(3, y0, SW - 6, h - 2);
    else gfx_clip(0, y0, SW, h);
    int hover = -1;
    if (ptr_shown() && !hud.open && !menu.open && v->k != V_LOG && v->k != V_HELP && pcy >= y0 && pcy < y0 + h)
        hover = v->top + (pcy - y0) / rh;
    for (int r = 0; r <= vis && v->top + r < count; ++r) {
        int i = v->top + r, y = y0 + r * rh;
        if (i == hover && i != v->sel) fill_round(4, y + 1, (count > vis ? SW - 6 : SW) - 10, rh - 2, RND(6), C_PANEL2);
        if (v->k == V_LOG) {
            const char *l = log_lines[i];
            bool head = l[0] >= 'A' && l[0] <= 'Z' && l[1] >= 'A' && l[1] <= 'Z' && l[2] >= 'A' && l[2] <= 'Z';
            draw_text(&font_xs, 8, y, l, head ? C_ACC : C_TXT2, SW - 20);
        } else if (v->k == V_HELP) {
            const char *l = help_lines[i];
            bool head = l[0] >= 'A' && l[0] <= 'Z' && l[1] >= 'A' && l[1] <= 'Z';
            draw_text(&font_xs, 12, y, l, head ? C_ACC : C_TXT2, 0);
        } else {
            draw_row(v, i, 0, y, count > vis ? SW - 6 : SW, rh, i == v->sel);
        }
    }
    gfx_noclip();
    draw_scrollbar(y0, h, count, vis, v->top);
}

/* a deterministic two-tone tile for tracks without a cover */
static void placeholder_art(int x, int y, int s, const char *seed)
{
    uint32_t hsh = 2166136261u;
    for (const char *p = seed; *p; ++p) hsh = (hsh ^ (unsigned char)*p) * 16777619u;
    int r1 = 40 + (int)(hsh & 63), g1 = 30 + (int)(hsh >> 6 & 63), b1 = 50 + (int)(hsh >> 12 & 63);
    uint16_t c1 = RGB(r1, g1, b1), c2 = RGB(r1 / 3, g1 / 3, b1 / 3);
    for (int j = 0; j < s; ++j) fill_rect(x, y + j, s, 1, mix565(c1, c2, j * 256 / s));
    draw_icon(IC_NOTE, x + s / 2 - 24, y + s / 2 - 24, 48, mix565(c1, 0xFFFF, 120));
}

static void draw_now(void)
{
    int t = player_track();
    if (t < 0) {
        if (BLOCKY) tile(2, CONTENT_Y + 1, SW - 4, FOOTER_Y - CONTENT_Y - 2, C_PANEL);
        draw_icon(IC_NOTE, SW / 2 - 24, 70, 48, C_TXT3);
        draw_text_center(&font_md, SW / 2, 128, "Nothing playing", C_TXT2, 0);
        draw_text_center(&font_xs, SW / 2, 150, "Pick something in the Library: Shift+Tab", C_TXT3, 0);
        return;
    }
    const Track *tr = &lib.tracks[t];
    int ax = 12, ay = CONTENT_Y + 10;
    if (BLOCKY) {
        /* Tide: art tile, info tile, up-next tile (DESIGN.md) */
        ax = 8; ay = CONTENT_Y + 6;
        tile(2, CONTENT_Y + 1, ART + 12, ART + 10, C_PANEL);
        tile(ART + 16, CONTENT_Y + 1, SW - ART - 18, ART + 10, C_PANEL);
        strip(ART + 16, CONTENT_Y + 1, SW - ART - 18, player_state() == PS_PLAYING ? "NOW PLAYING" : "PAUSED");
        tile(2, CONTENT_Y + ART + 13, SW - 4, FOOTER_Y - CONTENT_Y - ART - 14, C_PANEL);
        strip(2, CONTENT_Y + ART + 13, SW - 4, "UP NEXT");
    }
    if (ucfg.art && art_ok && art_track == t) blit565(art_buf, ART, ART, ax, ay);
    else placeholder_art(ax, ay, ART, tr->album);
    int x = ax + ART + 14, w = SW - x - 10;
    if (BLOCKY) { x = ART + 22; w = SW - x - 8; ay += 12; }
    int lines = draw_text_wrap(&font_lg, x, ay + 2, w, 2, 22, tr->title, C_TXT);
    int y = ay + 4 + lines * 22;
    draw_text(&font_md, x, y, tr->artist, C_ACC, w);
    y += 18;
    if (BLOCKY && tr->year) {
        char al[110];
        snprintf(al, sizeof al, "%s \xb7 %u", tr->album, tr->year);
        draw_text(&font_sm, x, y, al, C_TXT2, w);
    } else {
        draw_text(&font_sm, x, y, tr->album, C_TXT2, w);
        y += 15;
        if (tr->year) { char yb[8]; snprintf(yb, sizeof yb, "%u", tr->year); draw_text(&font_xs, x, y, yb, C_TXT3, w); }
    }
    if (BLOCKY) ay -= 12;
    /* times, a seek bar (click it to jump), the format */
    char a[16], b[16];
    uint32_t p = player_pos_ms(), d = player_dur_ms();
    fmt_time(a, sizeof a, p);
    fmt_time(b, sizeof b, d);
    int ty = ay + ART - 36 - (BLOCKY ? 2 : 0);
    draw_text(&font_lg, x, ty, a, C_TXT, 0);
    draw_text(&font_xs, x + text_width(&font_lg, a) + 6, ty + 8, "/ ", C_TXT3, 0);
    draw_text(&font_xs, x + text_width(&font_lg, a) + 6 + text_width(&font_xs, "/ "), ty + 8, b, C_TXT3, 0);
    np_bar = (Hit){x, ty + 18, w, 10, 0};
    int fill = d ? (int)((uint64_t)p * (uint32_t)w / d) : 0;
    if (fill > w) fill = w;
    if (BLOCKY) {
        for (int sx = 0; sx < w; sx += 6) {          /* blocks, filled smoothly */
            int sw = sx + 5 <= w ? 5 : w - sx;
            fill_rect(x + sx, ty + 22, sw, 4, C_TRACK);
            if (fill > sx) fill_rect(x + sx, ty + 22, fill - sx < sw ? fill - sx : sw, 4, C_ACC);
        }
    } else {
        fill_round(x, ty + 22, w, 4, RND(2), C_TRACK);
        if (fill > 1) fill_round(x, ty + 22, fill, 4, RND(2), C_ACC);
    }
    draw_text(&font_xs, x, ty + 29, player_format_line(), C_TXT3, w);
    /* state chips */
    int cx = SW - 12;
    if (pcfg.repeat != REP_OFF) { draw_icon(pcfg.repeat == REP_ONE ? IC_REPEAT1 : IC_REPEAT, cx - 16, ty + 2, 16, C_ACC); cx -= 20; }
    if (pcfg.shuffle) { draw_icon(IC_SHUFFLE, cx - 16, ty + 2, 16, C_ACC); cx -= 20; }
    /* up next */
    int ny = ay + ART + 12;
    int qi = player_queue_current(), nq = player_queue_len();
    int ni = qi + 1 < nq ? qi + 1 : (pcfg.repeat == REP_ALL && nq ? 0 : -1);
    if (pcfg.repeat == REP_ONE) ni = qi;
    int nx = 62;
    if (BLOCKY) { ny = CONTENT_Y + ART + 28; nx = 10; }
    else {
        fill_rect(12, ny - 4, SW - 24, 1, C_BORDER);
        draw_text(&font_xs, 12, ny + 1, "UP NEXT", C_TXT3, 0);
    }
    if (ni >= 0) {
        const Track *n = &lib.tracks[player_queue_track(ni)];
        char line[200];
        snprintf(line, sizeof line, "%s \xb7 %s", n->title, n->artist);
        draw_text(&font_sm, nx, ny - 1, line, C_TXT2, SW - nx - 12);
    } else draw_text(&font_sm, nx, ny - 1, "End of queue", C_TXT3, 0);
    if (BLOCKY) ny += 2;
    /* output */
    char out[80];
    snprintf(out, sizeof out, "%s", player_output_name());
    draw_icon(player_output_is_usb() ? IC_USB : IC_SPEAKER_OFF, 10, ny + 14, 12, player_output_is_usb() ? C_TXT2 : C_TXT3);
    draw_text(&font_xs, 26, ny + 16, out, C_TXT3, SW - 40);
}

static void draw_footer(void)
{
    if (BLOCKY) {
        fill_rect(0, FOOTER_Y, SW, SH - FOOTER_Y, C_BG);
        tile(2, FOOTER_Y + 1, SW - 4, SH - FOOTER_Y - 3, C_PANEL);
    } else {
        fill_rect(0, FOOTER_Y, SW, SH - FOOTER_Y, C_PANEL);
        fill_rect(0, FOOTER_Y, SW, 1, C_BORDER);
    }
    if (tab == TAB_NOW && depth[tab] == 0) {
        draw_text_center(&font_xs, SW / 2, FOOTER_Y + 6, "5 play/pause  4\xb7" "6 seek  7\xb7" "9 track  +\xb7- vol  S shuffle  R repeat", C_TXT3, 0);
        return;
    }
    if (tab == TAB_SET && depth[tab] == 0) {
        View *sv = &stacks[TAB_SET][0];
        if (sv->sel >= 0 && sv->sel < NSET) {
            if (sv->sel == S_ABOUT) {
                char b[96];
                snprintf(b, sizeof b, "%s  \xb7  build %.8s", set_desc[S_ABOUT], NTUNE_BUILD_ID);
                draw_text(&font_xs, 10, FOOTER_Y + 6, b, C_TXT2, SW - 20);
            } else draw_text(&font_xs, 10, FOOTER_Y + 6, set_desc[sv->sel], C_TXT2, SW - 20);
        }
        return;
    }
    int t = player_track();
    PlayState st = player_state();
    draw_icon(st == PS_PLAYING ? IC_PAUSE : IC_PLAY, 6, FOOTER_Y + 4, 14, t >= 0 ? C_TXT : C_TXT3);
    char tm[32] = "", a[12], b[12];
    if (t >= 0) {
        fmt_time(a, sizeof a, player_pos_ms());
        fmt_time(b, sizeof b, player_dur_ms());
        snprintf(tm, sizeof tm, "%s / %s", a, b);
    }
    int rw = text_width(&font_xs, tm) + 14;
    int ix = SW - rw;
    if (pcfg.repeat != REP_OFF) { ix -= 15; draw_icon(pcfg.repeat == REP_ONE ? IC_REPEAT1 : IC_REPEAT, ix, FOOTER_Y + 5, 13, C_ACC); }
    if (pcfg.shuffle) { ix -= 15; draw_icon(IC_SHUFFLE, ix, FOOTER_Y + 5, 13, C_ACC); }
    if (t >= 0) {
        const Track *tr = &lib.tracks[t];
        int x = 26;
        int w1 = draw_text(&font_sm, x, FOOTER_Y + 4, tr->title, C_TXT, ix - x - 8);
        if (x + w1 + 30 < ix - 8)
            draw_text(&font_sm, x + w1 + 6, FOOTER_Y + 4, tr->artist, C_TXT2, ix - 8 - (x + w1 + 6));
        draw_text_right(&font_xs, SW - 8, FOOTER_Y + 6, tm, C_TXT2);
    } else draw_text(&font_sm, 26, FOOTER_Y + 4, "Not playing", C_TXT3, 0);
}

static void draw_menu(void)
{
    if (!menu.open) return;
    int w = 150, h = menu.n * 19 + 10, x = (SW - w) / 2, y = (SH - h) / 2;
    blend_rect(0, 1, SW, SH - 1, 0x0000, 110);
    int top = 5;
    if (BLOCKY) {
        h += 12;
        y -= 6;
        tile(x, y, w, h, C_PANEL);
        strip(x, y, w, "ACTIONS");
        top = 17;
    } else {
        fill_round(x - 1, y - 1, w + 2, h + 2, RND(9), C_BORDER);
        fill_round(x, y, w, h, RND(8), C_PANEL);
    }
    for (int i = 0; i < menu.n; ++i) {
        int yy = y + top + i * 19;
        if (i == menu.sel) fill_round(x + 4, yy, w - 8, 18, RND(5), C_SEL);
        draw_text(&font_sm, x + 12, yy + 3, menu.it[i].label, i == menu.sel ? C_ACC : C_TXT, w - 20);
    }
}

/* is it not yet *UNTIL? 0 when that has passed: the clock starts again from 0 after seven weeks */
static bool still(uint32_t *until)
{
    if ((int32_t)(*until - now) <= 0) *until = 0;
    return *until;
}

static void draw_toast(void)
{
    if (still(&vol_until)) {
        char b[16];
        snprintf(b, sizeof b, "%d", pcfg.volume);
        int w = 120, x = SW - w - 8, y = 30;
        if (BLOCKY) raised(x, y, w, 24, C_PANEL2);
        else fill_round(x, y, w, 24, RND(12), C_PANEL2);
        draw_icon(pcfg.volume ? IC_VOLUME : IC_SPEAKER_OFF, x + 6, y + 4, 16, C_TXT);
        fill_round(x + 28, y + 10, 62, 4, RND(2), C_TRACK);
        fill_round(x + 28, y + 10, 62 * pcfg.volume / 100 > 2 ? 62 * pcfg.volume / 100 : 2, 4, RND(2), C_ACC);
        draw_text_right(&font_xs, x + w - 8, y + 7, b, C_TXT);
    }
    if (!still(&toast_until) || !toast_msg[0]) return;
    int w = text_width(&font_sm, toast_msg) + 24;
    if (w > SW - 16) w = SW - 16;
    int x = (SW - w) / 2, y = FOOTER_Y - 30;
    if (BLOCKY) raised(x, y, w, 22, C_PANEL2);
    else fill_round(x, y, w, 22, RND(11), C_PANEL2);
    draw_text(&font_sm, x + 12, y + 4, toast_msg, C_TXT, w - 24);
}

/* ------------------------------------------------------------- HUD */
enum { H_PREV = 1, H_REW, H_PLAY, H_FF, H_NEXT, H_SHUF, H_REP, H_VMINUS, H_VPLUS, H_VBAR };
#define HUD_X 4
#define HUD_Y 6
#define HUD_W 240
#define HUD_H 92


static void draw_hud(void)
{
    nhits = 0;
    if (!hud.open) return;
    int x = HUD_X, y = HUD_Y;
    int mx = pcx, my = pcy;
    if (BLOCKY) {
        fill_rect(x - 2, y - 2, HUD_W + 4, HUD_H + 4, C_BG);
        tile(x, y, HUD_W, HUD_H, C_PANEL);
    } else {
        fill_round(x - 1, y - 1, HUD_W + 2, HUD_H + 2, RND(11), C_BORDER);
        fill_round(x, y, HUD_W, HUD_H, RND(10), C_PANEL);
    }
    int t = player_track();
    const char *title = t >= 0 ? lib.tracks[t].title : "Nothing playing";
    const char *artist = t >= 0 ? lib.tracks[t].artist : "";
    char a[12], b[12], tm[28] = "";
    if (t >= 0) {
        fmt_time(a, sizeof a, player_pos_ms());
        fmt_time(b, sizeof b, player_dur_ms());
        snprintf(tm, sizeof tm, "%s / %s", a, b);
    }
    int tw = text_width(&font_xs, tm);
    draw_text(&font_sm, x + 12, y + 7, title, C_TXT, HUD_W - 30 - tw);
    draw_text(&font_xs, x + 12, y + 21, artist, C_TXT2, HUD_W - 24);
    draw_text_right(&font_xs, x + HUD_W - 12, y + 9, tm, C_TXT2);
    /* transport row */
    struct { int id; Icon ic; int cx, size; } btn[] = {
        {H_PREV, IC_PREV, 26, 16}, {H_REW, IC_REW, 56, 16}, {H_PLAY, player_state() == PS_PLAYING ? IC_PAUSE : IC_PLAY, 92, 18},
        {H_FF, IC_FF, 128, 16}, {H_NEXT, IC_NEXT, 158, 16}, {H_SHUF, IC_SHUFFLE, 194, 15},
        {H_REP, pcfg.repeat == REP_ONE ? IC_REPEAT1 : IC_REPEAT, 222, 15}};
    int by = y + 50;
    for (unsigned i = 0; i < sizeof btn / sizeof *btn; ++i) {
        int bw = btn[i].id == H_PLAY ? 32 : 26;
        Hit hb = {x + btn[i].cx - bw / 2, by - bw / 2, bw, bw, btn[i].id};
        bool hover = in_rect(mx, my, &hb);
        uint16_t col = C_TXT;
        if (btn[i].id == H_PLAY) {
            uint16_t pc = hover ? mix565(C_ACC, 0xFFFF, 50) : C_ACC;
            if (BLOCKY) raised(hb.x, hb.y, hb.w, hb.h, pc);
            else fill_circle(x + btn[i].cx, by, 15, pc);
            col = TH->on_acc;
        } else {
            if (BLOCKY) raised(hb.x, hb.y, hb.w, hb.h, hover ? C_SEL : C_PANEL2);
            else if (hover) fill_circle(x + btn[i].cx, by, 13, C_PANEL2);
            if (btn[i].id == H_SHUF) col = pcfg.shuffle ? C_ACC : C_TXT3;
            if (btn[i].id == H_REP) col = pcfg.repeat != REP_OFF ? C_ACC : C_TXT3;
        }
        int s = btn[i].size;
        draw_icon(btn[i].ic, x + btn[i].cx - s / 2, by - s / 2, s, col);
        if (nhits < 16) hits[nhits++] = hb;
    }
    /* volume row */
    int vy = y + 77;
    Hit hm = {x + 6, vy - 9, 20, 18, H_VMINUS}, hp = {x + 172, vy - 9, 20, 18, H_VPLUS}, hv = {x + 28, vy - 7, 142, 14, H_VBAR};
    if (BLOCKY) {
        raised(x + 7, vy - 8, 18, 16, in_rect(mx, my, &hm) ? C_SEL : C_PANEL2);
        raised(x + 173, vy - 8, 18, 16, in_rect(mx, my, &hp) ? C_SEL : C_PANEL2);
    } else {
        if (in_rect(mx, my, &hm)) fill_circle(x + 16, vy, 9, C_PANEL2);
        if (in_rect(mx, my, &hp)) fill_circle(x + 182, vy, 9, C_PANEL2);
    }
    draw_icon(IC_MINUS, x + 9, vy - 7, 14, C_TXT2);
    draw_icon(IC_PLUS, x + 175, vy - 7, 14, C_TXT2);
    int vw = 138 * pcfg.volume / 100;
    if (BLOCKY) {
        /* segmented block meter */
        for (int k = 0; k < 23; ++k)
            fill_rect(x + 30 + k * 6, vy - 4, 5, 8, k * 6 < vw ? C_ACC : C_TRACK);
        if (in_rect(mx, my, &hv)) fill_rect(x + 30, vy + 6, 138, 1, C_TXT2);
    } else {
        fill_round(x + 30, vy - 2, 138, 4, RND(2), C_TRACK);
        if (vw > 1) fill_round(x + 30, vy - 2, vw, 4, RND(2), C_ACC);
        fill_circle(x + 30 + vw, vy, in_rect(mx, my, &hv) ? 5 : 4, C_TXT);
    }
    char vb[8];
    snprintf(vb, sizeof vb, "%d", pcfg.volume);
    draw_icon(pcfg.volume ? IC_VOLUME : IC_SPEAKER_OFF, x + 198, vy - 7, 14, C_TXT2);
    draw_text_right(&font_xs, x + HUD_W - 10, vy - 5, vb, C_TXT2);
    if (nhits < 16) hits[nhits++] = hm;
    if (nhits < 16) hits[nhits++] = hp;
    if (nhits < 16) hits[nhits++] = hv;
    /* hovering the line: show where a click would seek (not while the pointer is
       still resting in the corner it came from) */
    if (my <= 5 && player_dur_ms() && hud.seek_ok) {
        char s[12];
        fmt_time(s, sizeof s, (uint32_t)((uint64_t)player_dur_ms() * (uint32_t)mx / SW));
        int w = text_width(&font_xs, s) + 12, bx = mx - w / 2;
        if (bx < 2) bx = 2;
        if (bx + w > SW - 2) bx = SW - 2 - w;
        fill_rect(mx, 0, 1, 3, C_TXT);
        fill_round(bx, 5, w, 15, RND(7), C_TXT);
        draw_text(&font_xs, bx + 6, 7, s, TH->on_acc, 0);
    }
}

static bool hud_click(void)
{
    int mx = pcx, my = pcy;
    hud.last_act = now;
    if (my <= 5) {
        uint32_t d = player_dur_ms();
        if (d && hud.seek_ok) player_seek((uint32_t)((uint64_t)d * (uint32_t)mx / SW));
        return true;
    }
    for (int i = 0; i < nhits; ++i) {
        if (!in_rect(mx, my, &hits[i])) continue;
        switch (hits[i].id) {
        case H_PREV: player_prev(); break;
        case H_REW: player_seek_rel(-10000); break;
        case H_PLAY: player_toggle(); break;
        case H_FF: player_seek_rel(10000); break;
        case H_NEXT: player_next(); break;
        case H_SHUF: player_set_shuffle(!pcfg.shuffle); break;
        case H_REP: player_cycle_repeat(); break;
        case H_VMINUS: player_set_volume(pcfg.volume - 5); break;
        case H_VPLUS: player_set_volume(pcfg.volume + 5); break;
        case H_VBAR: player_set_volume((mx - (HUD_X + 30)) * 100 / 138); break;
        }
        return true;
    }
    Hit panel = {HUD_X, HUD_Y, HUD_W, HUD_H, 0};
    if (!in_rect(mx, my, &panel)) { hud.open = false; return true; }
    return true;
}

static void open_panel(void)
{
    hud.open = true;
    hud.last_act = now;
    hud.outside_since = 0;
}

/* The finger on the pad, as nTune's task sees it every 10 ms (its screens look only once a picture) */
static volatile bool finger_on;
static volatile uint32_t finger_at;                 /* since when it is there */
/* Something closed at END: is this finger still the one from before? One that came less than a second earlier is on its way to
 * the corner again: it can be there before nTune has read the key that closes the panel, and has finished its picture. */
static bool finger_stays(uint32_t end) { return standalone ? ownptr_touching() : finger_on && (int32_t)(end - finger_at) > 1000; }
static void corner_off(void) { corner_block(&corner, finger_stays(hw_ms())); }

/* on nTune's own screen: the corner opens the panel; both: when it closes */
static void update_hud(void)
{
    if (!hud.open) {
        if (menu.open || !corner_step(&corner, now, pshown, standalone ? ownptr_touching() : oe.touch, pcx, pcy, (uint32_t)ucfg.corner_ms)) return;
        open_panel();
        hud.seek_ok = true;
        /* hand the pointer to the panel, on Play: one press pauses or resumes */
        int tx = HUD_X + 92, ty = HUD_Y + 50;
        if (standalone) { pcx = tx; pcy = ty; ownptr_wake(); }
        else osptr_move_by(tx - pcx, ty - pcy);
        last_move = now;
        return;
    }
    Hit zone = {0, 0, HUD_X + HUD_W + 10, HUD_Y + HUD_H + 10, 0};
    bool inside = in_rect(pcx, pcy, &zone) || pcy <= 6;
    if (inside) hud.outside_since = 0;
    else if (!hud.outside_since) hud.outside_since = now;
    if (now - last_move < 50) hud.last_act = now;
    /* an overshoot on the way to a button must not lose the panel: only a clear exit
       (2 s outside), a click outside, Esc or 10 s without activity close it */
    if ((hud.outside_since && now - hud.outside_since > 2000) || now - hud.last_act > 10000) hud.open = false;
    if (!hud.open) corner_off();
}

/* the ring sits just below-right of the corner, clear of the arrow resting there */
#define RING_C 22
#define RING_R 11
static void draw_ring(int progress)
{
    fill_circle(RING_C, RING_C, RING_R, C_PANEL);
    ring_arc(RING_C, RING_C, RING_R - 3, 3, progress * 360 / 256, C_ACC, C_TRACK);
}

/* ------------------------------------------------------------- report */
#define REPORT "/documents/ntune/report.txt.tns"
/* What Diagnostics shows, how fast this calculator is, and the finger, pointer and corner of the last minutes. */
static void save_report(void)
{
    size_t room = 4096 + TRACE_TEXT, n;
    for (int i = 0; i < nlog; ++i) room += strlen(log_lines[i]) + 1;
    char *b = malloc(room);
    if (!b) { ui_toast("Not enough memory"); return; }
    int t = player_track();
    n = (size_t)snprintf(b, room, "nTune report 1\nnTune %s\nPAD: type %d speed %d tap %d\nCORNER: %d ms, theme %d, art %d\n", NTUNE_VERSION,
                         osptr_pad_type(), osptr_speed_setting(), osptr_tap_setting(), ucfg.corner_ms, ucfg.theme, (int)ucfg.art);
    for (int i = 0; i < nlog; ++i) n += (size_t)snprintf(b + n, room - n, "%s\n", log_lines[i]);
    n += measure_text(b + n, room - n, t >= 0 ? lib.tracks[t].path : NULL);
    n += (size_t)snprintf(b + n, room - n, "TRACE: ms reports x y px py flags\n");
    n += trace_text(b + n, room - n);
    player_write_later(REPORT, b, n);
    ui_toast("Saved as ntune/report.txt");
}

/* ------------------------------------------------------------- art */
/* a picture decoded before */
static bool art_known(uint32_t id, uint16_t *out)
{
    for (int i = 0; artc && i < NARTC; ++i)
        if (artc[i].id == id) {
            memcpy(out, artc[i].px, sizeof artc[i].px);
            artc[i].used = now;
            return true;
        }
    return false;
}

static void art_take(int track, int slot, uint32_t id)      /* the picture for TRACK is in SLOT */
{
    int k = slot;
    for (int i = 0; i < NARTC; ++i) if (i != slot && artc[i].id == id) k = i;      /* there already, for another track of the album */
    artc[k].track = track;
    artc[k].id = id;
    artc[k].used = now;
}
static void art_show(int track, bool ok, const uint16_t *px)
{
    art_track = track;
    art_ok = ok;
    if (ok && px != art_buf) memcpy(art_buf, px, sizeof art_buf);
    last_draw = now - 1000;
}

static volatile bool os_asleep;             /* see ui_os_standby */
/* Finding, reading and decoding a cover takes 0.1 s to some seconds. nTune's own task does it below TI-OS's
 * priority, so that neither the music nor the screen stops for it, and gives it up when it is needed. */
static bool art_stop(void) { return !ui_active || os_asleep || player_breathe(); }
static void art_work(void)
{
    art_job.result = art_decode(art_job.path, ART, artc[art_job.slot].px, &art_job.id, art_known, art_stop);
    hw_barrier();
    art_job.state = ART_DONE;
}

static void art_service(void)
{
    int t = player_track();
    if (art_job.state == ART_DONE) {
        if (art_job.result >= 0 && art_job.library == art_library) {
            if (art_job.result) art_take(art_job.track, art_job.slot, art_job.id);
            if (t == art_job.track) art_show(t, art_job.result, artc[art_job.slot].px);
        }
        art_job.state = ART_IDLE;
    }
    /* only when there is a place for it */
    if (!ucfg.art || t < 0 || cur()->k != V_NOW) { if (player_buffered_ms()) player_boost_buffer(false); return; }
    if (t == art_track) return;
    if (!artc) artc = calloc(NARTC, sizeof(ArtCache));
    int slot = 0;
    for (int i = 0; artc && i < NARTC; ++i) {
        if (artc[i].id && artc[i].track == t) {
            artc[i].used = now;
            art_show(t, true, artc[i].px);
            return;
        }
        if (!artc[i].id || (artc[slot].id && artc[i].used < artc[slot].used)) slot = i;
    }
    static int titled = -1;
    if (titled != t) { titled = t; last_draw = now - 1000; return; }       /* everything else about the song first */
    if (art_job.state != ART_IDLE) return;                                 /* it is still at the last one */
    if (artc && !hw_irqs_are_off()) {
        artc[slot].id = 0;
        snprintf(art_job.path, sizeof art_job.path, "%s", lib.tracks[t].path);
        art_job.track = t;
        art_job.slot = slot;
        art_job.library = art_library;
        art_job.state = ART_ASKED;
        if (player_background(art_work)) return;
        art_job.state = ART_IDLE;
    }
    /* TI-OS stopped: nothing feeds the device meanwhile, so queue more first */
    if (player_state() == PS_PLAYING && player_output_open() && hw_irqs_are_off()) {
        player_boost_buffer(true);
        if (player_buffered_ms() < 820) return;
    }
    uint32_t id;
    bool ok = art_decode(lib.tracks[t].path, ART, art_buf, &id, art_known, NULL) > 0;
    player_boost_buffer(false);
    if (ok && artc) {
        artc[slot].id = 0;
        memcpy(artc[slot].px, art_buf, sizeof art_buf);
        art_take(t, slot, id);
    }
    art_show(t, ok, art_buf);
}

/* ------------------------------------------------------------- frame */
static void handle_keys(void)
{
    View *v = cur();
    /* global transport */
    if (fired(K_PLUS)) { player_set_volume(pcfg.volume + 2); vol_until = now + 1200; }
    if (fired(K_MINUS)) { player_set_volume(pcfg.volume - 2); vol_until = now + 1200; }
    if (pressed(K_5)) player_toggle();
    if (fired(K_4)) player_seek_rel(-10000);
    if (fired(K_6)) player_seek_rel(10000);
    if (pressed(K_7)) player_prev();
    if (pressed(K_9)) player_next();
    if (pressed(K_HOME)) { quit_req = true; return; }

    if (pressed(K_CLICK) && !hud.open) corner_press(&corner, pcx, pcy);
    if (pressed(K_CLICK) && hud.open) {
        hud_click();
        if (!hud.open) corner_off();
        return;
    }
    if (hud.open && pressed(K_ESC)) { hud.open = false; corner_off(); return; }

    if (menu.open) {
        if (fired(K_UP) || fired(K_8)) menu.sel = (menu.sel + menu.n - 1) % menu.n;
        if (fired(K_DOWN) || fired(K_2)) menu.sel = (menu.sel + 1) % menu.n;
        if (pressed(K_ESC) || pressed(K_MENU)) menu.open = false;
        if (pressed(K_ENTER) || pressed(K_CLICK)) {
            menu.open = false;
            do_action(menu.it[menu.sel].id, menu.kind, menu.target);
        }
        return;
    }

    if (pressed(K_DOC)) { toggle_settings(); return; }
    if (pressed(K_QUES)) { toggle_help(); return; }

    /* pointer click outside the HUD: header buttons, rows */
    if (pressed(K_CLICK) && ptr_shown()) {
        int mx = pcx, my = pcy;
        for (int i = 0; i < nhdr && depth[tab] == 0; ++i)
            if (in_rect(mx, my, &hdr_hits[i])) {
                if (hdr_hits[i].id < 0) toggle_settings();
                else if (tab == TAB_LIB) { libsub = (VK)hdr_hits[i].id; stacks[tab][0].k = libsub; v->sel = v->top = 0; }
                return;
            }
        if (my >= FOOTER_Y && !(tab == TAB_NOW || tab == TAB_SET) && player_track() >= 0) {
            if (mx < 24) player_toggle();       /* the play/pause icon */
            else { tab = TAB_NOW; depth[tab] = 0; }
            return;
        }
        if (v->k == V_NOW && np_bar.w && in_rect(mx, my, &np_bar)) {
            uint32_t d = player_dur_ms();
            if (d) player_seek((uint32_t)((uint64_t)d * (uint32_t)(mx - np_bar.x) / (uint32_t)np_bar.w));
            return;
        }
        if (v->k == V_SETTINGS && my >= list_y0 && my < FOOTER_Y) {
            int r = settings_row_at(my);
            if (r >= 0) { v->sel = r; settings_change(r, 1); }
            return;
        }
        if (my >= list_y0 && my < FOOTER_Y && list_rowh && v->k != V_NOW && v->k != V_LOG && v->k != V_HELP) {
            int r = list_top + (my - list_y0) / list_rowh;
            if (r < list_count) { v->sel = r; activate(); }
            return;
        }
    }

    if (pressed(K_TAB)) {
        int was = tab;
        tab = kdown[K_SHIFT] ? (tab + NTABS - 1) % NTABS : (tab + 1) % NTABS;
        if (tab == TAB_SET) set_return = was;
        if (tab == TAB_QUEUE && depth[tab] == 0) stacks[tab][0].sel = player_queue_current() > 0 ? player_queue_current() : 0;
        return;
    }

    int count = view_count(v);
    int step = 1;
    if (v->k == V_LOG || v->k == V_HELP) {
        if (fired(K_UP)) --v->top;
        if (fired(K_DOWN)) ++v->top;
        if (v->k == V_LOG && pressed(K_LETTER + ('s' - 'a'))) save_report();
    } else if (v->k != V_NOW) {
        if (fired(K_UP) || fired(K_8)) v->sel = v->sel > 0 ? v->sel - step : count - 1;
        if (fired(K_DOWN) || fired(K_2)) v->sel = v->sel + 1 < count ? v->sel + step : 0;
    }
    if (tab == TAB_LIB && depth[tab] == 0) {
        if (pressed(K_LEFT) || pressed(K_RIGHT)) {
            libsub = (VK)(((int)libsub + (pressed(K_LEFT) ? 3 : 1)) % 4);
            v->k = libsub;
            v->sel = v->top = 0;
        }
        /* type to search */
        for (int i = 0; i < 26; ++i)
            if (pressed(K_LETTER + i)) {
                size_t n = strlen(filter);
                if (n + 1 < sizeof filter) { filter[n] = (char)('a' + i); filter[n + 1] = 0; v->sel = v->top = 0; }
            }
        if (pressed(K_SPACE) && filter[0]) {
            size_t n = strlen(filter);
            if (n + 1 < sizeof filter) { filter[n] = ' '; filter[n + 1] = 0; }
        }
        if (fired(K_DEL) && filter[0]) { filter[strlen(filter) - 1] = 0; v->sel = v->top = 0; }
    } else if (v->k == V_SETTINGS) {
        if (pressed(K_LEFT)) settings_change(v->sel, -1);
        if (pressed(K_RIGHT)) settings_change(v->sel, 1);
    } else if (v->k == V_NOW) {
        if (pressed(K_LETTER + ('s' - 'a'))) { player_set_shuffle(!pcfg.shuffle); ui_toast(pcfg.shuffle ? "Shuffle on" : "Shuffle off"); }
        if (pressed(K_LETTER + ('r' - 'a'))) {
            player_cycle_repeat();
            ui_toast(pcfg.repeat == REP_OFF ? "Repeat off" : pcfg.repeat == REP_ALL ? "Repeat all" : "Repeat one");
        }
        if (fired(K_LEFT)) player_seek_rel(-5000);
        if (fired(K_RIGHT)) player_seek_rel(5000);
        if (fired(K_UP)) { player_set_volume(pcfg.volume + 2); vol_until = now + 1200; }
        if (fired(K_DOWN)) { player_set_volume(pcfg.volume - 2); vol_until = now + 1200; }
        if (pressed(K_ENTER) || (pressed(K_CLICK) && !ptr_shown())) player_toggle();
    } else if (v->k == V_QUEUE && depth[tab] == 0) {
        if (pressed(K_DEL)) player_queue_remove(v->sel);
    }
    if (v->k != V_NOW && (pressed(K_ENTER) || pressed(K_CLICK))) activate();
    if (pressed(K_MENU)) open_menu();
    if (pressed(K_ESC)) {
        if (tab == TAB_LIB && filter[0] && depth[tab] == 0) { filter[0] = 0; v->sel = v->top = 0; }
        else if (depth[tab] > 0) --depth[tab];
        else if (tab != TAB_LIB) tab = TAB_LIB;
        else if (esc_armed && now - esc_armed < 2000) quit_req = true;
        else { esc_armed = now; ui_toast(player_state() == PS_PLAYING && !standalone ? "Esc again to leave (music keeps playing)" : "Esc again to leave (Home leaves at once)"); }
    }
}

void ui_init(void)
{
    t_key km[NKEYS] = {KEY_NSPIRE_UP, KEY_NSPIRE_DOWN, KEY_NSPIRE_LEFT, KEY_NSPIRE_RIGHT, KEY_NSPIRE_ENTER, KEY_NSPIRE_RET,
                       KEY_NSPIRE_ESC, KEY_NSPIRE_TAB, KEY_NSPIRE_MENU, KEY_NSPIRE_DEL, KEY_NSPIRE_PLUS, KEY_NSPIRE_MINUS,
                       KEY_NSPIRE_2, KEY_NSPIRE_4, KEY_NSPIRE_5, KEY_NSPIRE_6, KEY_NSPIRE_7, KEY_NSPIRE_8, KEY_NSPIRE_9,
                       KEY_NSPIRE_CLICK, KEY_NSPIRE_HOME, KEY_NSPIRE_SPACE, KEY_NSPIRE_DOC, KEY_NSPIRE_SHIFT,
                       KEY_NSPIRE_QUESEXCL, KEY_NSPIRE_A, KEY_NSPIRE_B, KEY_NSPIRE_C, KEY_NSPIRE_D, KEY_NSPIRE_E, KEY_NSPIRE_F, KEY_NSPIRE_G,
                       KEY_NSPIRE_H, KEY_NSPIRE_I, KEY_NSPIRE_J, KEY_NSPIRE_K, KEY_NSPIRE_L, KEY_NSPIRE_M, KEY_NSPIRE_N,
                       KEY_NSPIRE_O, KEY_NSPIRE_P, KEY_NSPIRE_Q, KEY_NSPIRE_R, KEY_NSPIRE_S, KEY_NSPIRE_T, KEY_NSPIRE_U,
                       KEY_NSPIRE_V, KEY_NSPIRE_W, KEY_NSPIRE_X, KEY_NSPIRE_Y, KEY_NSPIRE_Z};
    memcpy(keymap, km, sizeof km);
    stacks[TAB_LIB][0].k = libsub;
    stacks[TAB_NOW][0].k = V_NOW;
    stacks[TAB_QUEUE][0].k = V_QUEUE;
    stacks[TAB_SET][0].k = V_SETTINGS;
    if (player_track() >= 0) tab = TAB_NOW;
}

void ui_standalone(void)
{
    standalone = true;
    ownptr_start();
    player_set_poll_hook(touch_poll_hook);
    forget_input();
}

/* ------------------------------------------------------------- frame */
/* Drawing the whole screen takes 10 to 20 ms, so it is only done when something
 * can have changed: at 30 frames a second while anything is going on, at once
 * when the position moves on, and four times a second in any case. */
static void note_activity(void)
{
    static uint32_t moved;
    bool any = last_move != moved || corner.resting;
    moved = last_move;
    for (int i = 0; i < NKEYS && !any; ++i) any = kdown[i] || kprev[i];
    if (any) { lively_until = now + 400; last_input = now; }
}
static bool draw_due(void)
{
    static uint32_t shown_s, shown_px, shown_toast, shown_track;
    if (now - last_draw < 33) return false;
    uint32_t p = player_pos_ms(), d = player_dur_ms();
    uint32_t px = d ? (uint32_t)((uint64_t)p * SW / d) : 0, track = (uint32_t)player_track() << 2 | (uint32_t)player_state();
    bool due = (int32_t)(lively_until - now) > 0 || still(&toast_until) || still(&vol_until) ||
               p / 1000 != shown_s || px != shown_px || toast_until != shown_toast || track != shown_track || now - last_draw >= 250;
    if (due) {
        shown_s = p / 1000;
        shown_px = px;
        shown_toast = toast_until;
        shown_track = track;
        last_draw = now;
    }
    return due;
}

static void draw_screen(void)
{
    stacks[TAB_LIB][0].k = libsub;
    fill_rect(0, 0, SW, SH, C_BG);
    draw_header();
    View *v = cur();
    if (v->k == V_NOW) draw_now();
    else draw_list_view(v);
    if (standalone) { ownptr_poll(false); player_service(); }
    draw_footer();
    draw_toast();
    draw_menu();
    draw_hud();
    int ring = corner_progress(&corner, now, (uint32_t)ucfg.corner_ms);
    if (ring) draw_ring(ring);
    draw_progress_line();
    if (standalone && (pshown || hud.open)) draw_cursor(pcx, pcy);
    gfx_present();
}

static uint32_t frames, frames_took, frame_most;   /* 1/32768 s, for Diagnostics */
static void frames_describe(char *b, unsigned n)
{
    if (!frames) { *b = 0; return; }
    snprintf(b, n, "Drawing a screen: %lu ms, at most %lu ms (%lu drawn)\n", (unsigned long)(frames_took / frames * 1000u / 32768u),
             (unsigned long)(frame_most * 1000u / 32768u), (unsigned long)frames);
}
bool ui_frame(void)
{
    now = hw_ms();
    poll_input();
    handle_keys();
    update_hud();
    note_activity();
    player_service();
    art_service();
    now = hw_ms();
    if (draw_due()) {
        uint32_t t = hw_ticks();
        draw_screen();
        t = hw_ticks() - t;
        ++frames;
        frames_took += t;
        if (t > frame_most) frame_most = t;
    }
    return !quit_req;
}

void ui_busy(const char *msg)
{
    fill_rect(0, 0, SW, SH, C_BG);
    int x = 28, y = 72, w = SW - 56, h = 92;
    if (BLOCKY) {
        tile(x, y, w, h, C_PANEL);
        strip(x, y, w, "USB AUDIO");
    } else fill_round(x, y, w, h, RND(10), C_PANEL);
    draw_icon(IC_USB, x + 14, y + 26, 28, C_ACC);
    draw_text(&font_md, x + 52, y + 24, msg, C_TXT, w - 64);
    draw_text(&font_xs, x + 52, y + 44, "A USB-C DAC or EarPods on the top port,", C_TXT2, w - 64);
    draw_text(&font_xs, x + 52, y + 57, "through a passive adapter (no computer).", C_TXT2, w - 64);
    draw_text(&font_xs, x + 52, y + 72, "This takes a few seconds.", C_TXT3, w - 64);
    gfx_present();
    gfx_flush();                    /* TI-OS stands still from here: it must be on the display by then */
}

void ui_scan_progress(int files, int at, int fresh, const char *current)
{
    static uint32_t last, begun, asked;
    uint32_t t = hw_ms();
    if (t - asked > 500 && t - last > 500) begun = t;           /* a new scan: a short one needs no picture */
    asked = t;
    if (t - begun < 250 || t - last < 80) return;
    last = t;
    if (gfx_in_os) os_events();        /* TI-OS keeps queueing meanwhile */
    fill_rect(0, 0, SW, SH, C_BG);
    int x = 36, y = 58, w = SW - 72, h = 118;
    if (BLOCKY) {
        tile(x, y, w, h, C_PANEL);
        strip(x, y, w, current ? "READING TAGS" : "LOOKING FOR MUSIC");
    } else fill_round(x, y, w, h, RND(10), C_PANEL);
    draw_icon(IC_NOTE, x + 14, y + 24, 28, C_ACC);
    draw_text(&font_lg, x + 50, y + 26, "nTune", C_TXT, 0);
    draw_text(&font_xs, x + 51, y + 47, "My Documents, all folders", C_TXT3, 0);
    char b[64];
    if (current) snprintf(b, sizeof b, "File %d of %d \xb7 %d new", at + 1, files, fresh + 1);
    else snprintf(b, sizeof b, "%d music files so far", files);
    draw_text(&font_sm, x + 14, y + 64, b, C_TXT2, w - 28);
    /* progress: blocks for the tag pass, a sweeping block while the folders are walked */
    int bx = x + 14, bw = w - 28, by = y + 82;
    int fill = current && files ? (int)((int64_t)(at + 1) * bw / files) : 0;
    for (int sx = 0; sx < bw; sx += 6) {
        int sw = sx + 5 <= bw ? 5 : bw - sx;
        int k = sx / 6, ph = (int)(t / 60 % (uint32_t)(bw / 6 + 6));
        bool on = current ? fill > sx : k >= ph - 6 && k < ph;
        fill_rect(bx + sx, by, sw, 5, on ? C_ACC : C_TRACK);
    }
    if (current) {
        const char *s = strrchr(current, '/');
        char nm[120];
        utf8_to_latin1(nm, sizeof nm, (const uint8_t *)(s ? s + 1 : current), strlen(s ? s + 1 : current));
        draw_text(&font_xs, x + 14, y + 95, nm, C_TXT3, w - 28);
    }
    gfx_present();
}

/* ===================================================================== */
/*   Over TI-OS: progress line, hot corner, panel and nTune's screens     */
/* ===================================================================== */
bool ui_active;                     /* one of nTune's own pictures is up: no overlay painting */

/* What nTune paints over TI-OS's picture, with the pixels underneath. TI-OS may
 * have drawn there since the last time: a pixel that is not the one nTune left
 * is TI-OS's, and is what goes underneath from then on.
 *
 * A DMA takes that picture to the display, at any moment, and it reads the memory, not the processor's cache. TI-OS never cleans
 * the cache for it. It gets away with that because it only writes there, and what is not in the cache when it is written goes
 * straight to the memory. But whoever reads the picture brings it into the cache, and what is written then, by nTune or by TI-OS, stays there
 * for a while: 16 pixels at a time are old on the display. So nothing of the picture is left in the cache here, and it never
 * holds anything half done: the new one is drawn on the stage, and only pixels that are different are written. */
typedef struct { int x, y, w, h; bool on; uint16_t *under, *mine; } Patch;
static uint16_t row_px[2][SW], ring_px[2][24 * 24], stage[24 * SW];
static Patch row_patch = {0, 0, SW, 1, false, row_px[0], row_px[1]};
static Patch ring_patch = {RING_C - 12, RING_C - 12, 24, 24, false, ring_px[0], ring_px[1]};

static void patch_lift(Patch *p, uint16_t *img)     /* put back what is underneath, in a copy */
{
    if (!p->on) return;
    for (int y = 0, i = 0; y < p->h; ++y) {
        uint16_t *r = img + (p->y + y) * SW + p->x;
        for (int x = 0; x < p->w; ++x, ++i) if (r[x] == p->mine[i]) r[x] = p->under[i];
    }
}
static void patch_begin(Patch *p, const uint16_t *os)   /* what follows is drawn on the stage, over TI-OS's pixels */
{
    for (int y = 0, i = 0; y < p->h; ++y) {
        const uint16_t *r = os + (p->y + y) * SW + p->x;
        uint16_t *s = stage + y * SW + p->x;
        for (int x = 0; x < p->w; ++x, ++i) {
            uint16_t c = r[x];
            if (!p->on || c != p->mine[i]) p->under[i] = c;
            s[x] = p->under[i];
        }
    }
    fb = (uint16_t *)((uintptr_t)stage - (uintptr_t)(p->y * SW) * sizeof *stage);
    gfx_clip(p->x, p->y, p->w, p->h);
}
static void patch_end(Patch *p, uint16_t *os, bool on)  /* and from there into the picture */
{
    for (int y = 0, i = 0; y < p->h; ++y) {
        uint16_t *r = os + (p->y + y) * SW + p->x;
        const uint16_t *s = stage + y * SW + p->x;
        for (int x = 0; x < p->w; ++x, ++i) {
            p->mine[i] = s[x];
            if (r[x] != s[x]) r[x] = s[x];
        }
        hw_dma_clean(r, (size_t)p->w * 2);
    }
    p->on = on;
}

static void paint_line(uint16_t *os)
{
    bool on = player_track() >= 0 && player_state() != PS_STOPPED;
    if (!on && !row_patch.on) return;
    patch_begin(&row_patch, os);
    if (on) {
        uint32_t d = player_dur_ms(), p = player_pos_ms();
        int w = d ? (int)((uint64_t)p * SW / d) : 0;
        if (w > SW) w = SW;
        fill_rect(0, 0, w, 1, C_ACC);
        fill_rect(w, 0, SW - w, 1, TH->line_track);
    }
    patch_end(&row_patch, os, on);
}

/* Called from the OS display timer (~10 Hz) with the OS's logical 320x240 screen. */
void ui_paint_overlay(volatile uint16_t *target)
{
    if (ui_active || !target) return;
    uint16_t *saved_fb = fb, *os = (uint16_t *)target;
    paint_line(os);
    int ring = corner_progress(&corner, hw_ms(), (uint32_t)ucfg.corner_ms);
    if (ring || ring_patch.on) {
        patch_begin(&ring_patch, os);
        if (ring) draw_ring(ring);
        patch_end(&ring_patch, os, ring != 0);
    }
    gfx_noclip();
    fb = saved_fb;
}

/* The hot corner over TI-OS: called every tick (10 ms) from nTune's own task, or
 * from the display timer while that task cannot run. */
static volatile bool corner_fired;
static volatile int seen_x = -1, seen_y = -1;       /* where it last saw the pointer, for Diagnostics */
static volatile uint32_t seen_at;
static void corner_forget(void)                     /* it has fired, but there will be no panel */
{
    if (corner_fired) --corner.opens;
    corner_fired = false;
}

static volatile bool watching;
static volatile uint32_t watched_at;
/* TI-OS's display goes off, with the music playing on, or comes back. The pad still
 * moves the pointer then, but nobody sees where: no panel. TI-OS tells its GUI with
 * command 0x1b98 (upper half: 0x81, 0x82 going to sleep, 0x20, 0x220 awake). A key or a
 * press tells that it is awake, too, but only with the display on: while music plays just the display goes off, and TI-OS
 * still gets the keys (in a pocket, for instance). */
static volatile uint32_t slept_at, lit_at;          /* ms: TI-OS said it goes to sleep; the display went on or off */
/* The display is off. (Only believed of a calculator that has been seen with the display on.) */
bool ui_dark(void)
{
    static volatile bool seen_on;
    if (hw_display_on()) { seen_on = true; return false; }
    return seen_on;
}
static volatile bool lit = true;
static volatile unsigned naps;
bool ui_os_asleep(void) { return os_asleep; }
/* While TI-OS says that it goes to sleep the panel waits: until the display goes off, or TI-OS is awake after all. */
bool ui_corner_pending(void) { return corner_fired && !os_asleep; }
unsigned ui_os_naps(void) { return naps; }
static void os_sleeps(bool yes)
{
    if (yes && !os_asleep) ++naps;
    os_asleep = yes;
    player_unwatched(yes);
}
void ui_os_standby(const struct s_ns_event *e)
{
    static uint32_t heard_at, old_until;
    unsigned type = e->type & 0xFFu, what = (unsigned)e->unknown >> 16;
    uint32_t t = hw_ms();
    /* Has the display gone off and on again since TI-OS's last event? Then an event callback of another program has had the event
       task all that time (nDrive's "Document Received"), and TI-OS's word that it goes to sleep comes when that is over. */
    if (lit && (int32_t)(lit_at - heard_at) > 0) old_until = t + 3000;
    heard_at = t;
    if (type == 0x20 && (e->unknown & 0xFFFFu) == 0x1B98u) {
        if (what & 0x80u) {
            if ((int32_t)(old_until - t) > 0) ++naps;
            else { slept_at = t; hw_barrier(); os_sleeps(true); }
        } else if (what & 0x20u) { old_until = t; os_sleeps(false); }
    } else if ((type == 2 || type == 8) && t - slept_at > 3000 && !ui_dark()) os_sleeps(false);
}

/* None of these reaches nTune while an event callback of another program has TI-OS's event task: nDrive's
 * "Document Received", with the display switched off meanwhile. The display itself tells then. TI-OS speaks
 * 0.3 s before it goes off (up to 4 s when it is busy) and 0.5 s after it has come on. */
static void display_watch(uint32_t t)
{
    static uint32_t day, day_at;
    uint32_t d = hw_seconds();
    bool on = !ui_dark();
    /* In the deep standby the processor is off as well, from one round of this to the next: then only the clock shows that the display was. */
    bool slept = day && d - day > (t - day_at) / 1000 + 1;
    day = d;
    day_at = t;
    if (slept && !os_asleep) ++naps;
    if (on != lit || (on && slept)) { lit = on; lit_at = t; }
    if (on != os_asleep) return;
    bool since_then = !on || (int32_t)(lit_at - slept_at) > 0;       /* or it has not gone off at all */
    if (t - lit_at > 1000 && (since_then || t - slept_at > 10000)) os_sleeps(!on);
}

/* nobody has looked for a while: nTune's task is waiting for the storage */
bool ui_corner_overdue(void) { return !watching && hw_ms() - watched_at > 80; }

void ui_corner_watch(void)
{
    watching = true;
    hw_barrier();
    uint32_t t = watched_at = hw_ms();
    display_watch(t);
    bool finger = osptr_touching() == 1;
    if (finger && !finger_on) finger_at = t;
    finger_on = finger;
    int x = seen_x, y = seen_y;
    bool shown = false, known = osptr_now(&x, &y, &shown);
    if (!known) shown = false;
    if (ui_active) {
        /* not now */
    } else if (corner_fired && corner_lapsed(&corner, shown, x, y)) {
        corner_fired = false;
    } else if (corner_fired && ui_dark()) {
        corner_forget();
    } else if (corner_fired) {
        /* Once is not enough: if TI-OS's event task is in our hook in that very moment, past the place that looks, it hears
           nothing and goes on to wait for its next event, up to a second. (One wake-up at a time waits in its queue.) */
        if (!os_asleep) resident_wake();
    } else if (os_asleep) {
        corner_block(&corner, true);
        player_set_deep(true);
    } else if (!player_loaded()) {
        corner.resting = false;
    } else {
        if (shown) { seen_x = x; seen_y = y; seen_at = t; }
        if (corner_step(&corner, t, shown, finger, x, y, (uint32_t)ucfg.corner_ms)) {
            corner_fired = true;
            resident_wake();                        /* the event thread opens the panel */
        }
        player_set_deep(!corner.resting && !corner_fired);  /* the panel may be coming, with its volume keys */
    }
    trace_step(t, known, x, y, (shown ? TR_SHOWN : 0u) | (corner.resting ? TR_REST : 0u) | (corner.off ? TR_OFF : 0u) |
                               (ui_active ? TR_OURS : 0u) | (os_asleep ? TR_ASLEEP : 0u));
    hw_barrier();
    watching = false;
}

/* TI-OS is about to get a press of the pad at (x, y) */
void ui_corner_press(int x, int y) { corner_press(&corner, x, y); }

void ui_corner_describe(char *b, unsigned n)
{
    char where[48];
    if (seen_x >= 0) snprintf(where, sizeof where, "at (%d,%d) %lu s ago", seen_x, seen_y, (unsigned long)((hw_ms() - seen_at) / 1000));
    else snprintf(where, sizeof where, "not seen yet");
    int k = snprintf(b, n, "Pointer over TI-OS: %s\nRested in the corner %u time%s, panel opened %u time%s\n", where, corner.rests,
                     corner.rests == 1 ? "" : "s", corner.opens, corner.opens == 1 ? "" : "s");
    if (osptr_ghosts() && k > 0 && (unsigned)k < n) snprintf(b + k, n - (unsigned)k, "Fingers TI-OS only believed in: %u\n", osptr_ghosts());
}

/* ---- a picture of nTune's over TI-OS, from an OS event callback ---- */
static uint16_t base[SW * SH];                      /* TI-OS's picture, to put back */
static bool waits;                                  /* nDrive does, since waits_since: see must_go */
static uint32_t waits_since;

static bool over_begin(void)
{
    volatile uint16_t *t = resident_framebuffer();
    if (!t) return false;
    osptr_not_busy();
    ui_active = true;
    waits = false;                                      /* not what nDrive waited for under an earlier screen */
    player_set_deep(false);
    gfx_in_os = true;
    nkept = 0;
    off_key = link_waits = made_way = false;
    /* Before TI-OS reads its next event it may have to paint (after its clock the whole window underneath, which
       can take most of a second): that belongs in the picture. TI-OS draws into one of its own in RAM and copies
       it to the display: that is the one to keep. (The display's memory itself cannot be read back: it is turned
       by the hardware on the way in.) */
    os_events();
    memcpy(base, (const uint16_t *)(uintptr_t)t, sizeof base);
    hw_dma_clean((const uint16_t *)(uintptr_t)t, sizeof base);          /* nothing of it stays in the cache, see Patch */
    patch_lift(&row_patch, base);
    patch_lift(&ring_patch, base);
    row_patch.on = ring_patch.on = false;
    osptr_arrow(true);
    osptr_settle();
    poll_os_pointer();
    finger_at = hw_ms() - 5000;                         /* one that is there now has rested in the corner, or pressed something */
    last_draw = hw_ms() - 1000;
    forget_input();
    return true;
}

static void over_end(void)
{
    uint32_t end = hw_ms();
    uint16_t *pic = fb;
    memcpy(pic, base, sizeof base);
    paint_line(pic);                /* with the line on it at once, not only when TI-OS paints the next time */
    fb = pic;
    gfx_noclip();
    gfx_present();
    osptr_arrow(false);
    /* the release of the key or the pad, and what TI-OS makes of it a little later,
       must not reach the app underneath */
    uint32_t t0 = hw_ms(), quiet = t0;
    while (hw_ms() - quiet < 150 && hw_ms() - t0 < 1500) {
        player_service();
        os_events();
        now = hw_ms();
        for (int i = 0; i < NKEYS; ++i) if (resident_key_down(&keymap[i])) quiet = now;
        if (on_down() || oe.down) quiet = now;
        ui_pause();
    }
    corner_block(&corner, finger_stays(end));
    for (int i = 0; i < nkept; ++i) resident_post(&kept[i]);
    nkept = 0;
    gfx_in_os = false;
    player_set_deep(true);
    ui_active = false;
}

/* between two rounds of a loop over TI-OS: let everything else run for a tick */
void ui_pause(void)
{
    if (ostask_available()) ostask_sleep(1);
    else __asm__ volatile("mcr p15, 0, %0, c7, c0, 4" ::"r"(0));       /* wait for an interrupt */
}
static void over_pause(void)
{
    static uint32_t checked;
    if (now - checked > 300) { checked = now; osptr_arrow(true); osptr_settle(); }     /* TI-OS may have shown its clock */
    ui_pause();
}

/* nDrive has a computer to serve and cannot, because nTune has the screen (only
 * when nTune was started first, see resident.c): make room for it. */
static bool must_go(void)
{
    if (link_waits) return true;
    if (player_output_open() || !resident_others_waiting()) { waits = false; return false; }
    if (!waits) { waits = true; waits_since = now; }
    return now - waits_since > 400;
}

/* The display has gone off underneath nTune's screens: TI-OS may only be able to switch it on again when it gets its events back. */
static bool in_the_dark(void)
{
    static uint32_t since;
    if (!ui_dark()) { since = 0; return false; }
    if (!since) since = now ? now : 1;
    return now - since > 1000;
}

/* The transport panel over whatever TI-OS app is on screen: the same pointer,
 * the same panel as on nTune's own screens. */
static void run_corner_panel(void)
{
    if (!over_begin()) return;
    now = hw_ms();
    open_panel();
    hud.seek_ok = false;            /* the pointer starts on the seek line: not until it has left the corner */
    last_move = now;
    while (hud.open) {
        now = hw_ms();
        poll_input();
        note_activity();
        if (pcx * pcx + pcy * pcy > CORNER_LEAVE * CORNER_LEAVE) hud.seek_ok = true;
        if (pressed(K_CLICK)) hud_click();
        if (pressed(K_ESC) || pressed(K_HOME) || must_go() || in_the_dark()) hud.open = false;
        if (pressed(K_5)) player_toggle();
        if (fired(K_4)) player_seek_rel(-10000);
        if (fired(K_6)) player_seek_rel(10000);
        if (pressed(K_7)) player_prev();
        if (pressed(K_9)) player_next();
        if (fired(K_PLUS)) player_set_volume(pcfg.volume + 2);
        if (fired(K_MINUS)) player_set_volume(pcfg.volume - 2);
        if (kdown[K_4] || kdown[K_6] || kdown[K_5] || kdown[K_7] || kdown[K_9] || kdown[K_PLUS] || kdown[K_MINUS]) hud.last_act = now;
        if (hud.open) update_hud();
        player_service();
        if (hud.open && player_song_missing && player_state() != PS_PLAYING) {
            app_refresh();
            hud.last_act = hw_ms();
        }
        now = hw_ms();
        if (hud.open && draw_due()) {
            memcpy(fb, base, sizeof base);
            draw_hud();
            draw_progress_line();
            draw_toast();
            gfx_present();
        }
        over_pause();
    }
    over_end();
}

/* The OS event thread: open the panel when the pointer has rested long enough. */
bool ui_os_pointer_poll(void)
{
    if (!ui_corner_pending() || ui_dark()) return false;
    run_corner_panel();
    corner_fired = false;
    return true;
}

/* All of nTune's screens, over TI-OS (OS event thread). TI-OS cannot go into
 * standby underneath them, so they close when it would have (its own setting
 * says when) or for Ctrl+On, and it goes; the music plays on. True then: they
 * should come back when it wakes up. They also close when the battery is empty:
 * TI-OS wants to say so, and to switch the calculator off. */
bool ui_run_over_os(bool again)
{
    if (!over_begin()) return false;
    corner_forget();                    /* these screens are up now, not TI-OS */
    quit_req = false;
    esc_armed = 0;
    hud.open = menu.open = false;
    corner_off();
    if (!again) app_refresh();
    if (player_track() >= 0 && !again) { tab = TAB_NOW; depth[tab] = 0; }
    uint32_t standby = ospower_standby_ms();
    bool idle = false;
    last_input = opened_at = now;
    bool dark = false;
    while (ui_frame() && !off_key && !must_go() && !ospower_empty() && !(idle = standby && now - last_input >= standby) && !(dark = in_the_dark())) {
        if (g_rescan_request) {
            g_rescan_request = false;
            app_rescan();
            last_input = hw_ms();
        } else if (player_song_missing && player_state() != PS_PLAYING) {
            app_refresh();
            last_input = hw_ms();
        }
        over_pause();
    }
    bool way = link_waits;
    over_end();
    made_way = way;
    app_save();
    /* without music TI-OS may switch the calculator off altogether next: the files first */
    if ((off_key || idle) && player_state() != PS_PLAYING) player_flush_files();
    if (off_key || dark) return true;
    for (uint32_t t0 = hw_ms(); player_port_leaving() && hw_ms() - t0 < 1500;) ui_pause();
    if (idle) ospower_standby();
    return idle;
}
