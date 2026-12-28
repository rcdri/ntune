/* nLayer. Copyright (C) 2026 rcdri. Mozilla Public License 2.0, see include/layer.h. */
/* Pictures over TI-OS: whole screens, and patches.
 *
 * TI-OS draws into a picture in memory. Ten times a second, or when it is asked to, a DMA copies that to the display. The DMA sees the
 * memory, not the processor's data cache, and TI-OS cleans nothing for it: it only ever writes there, and a write alone does not bring
 * a line into the cache. Reading does. So whatever is read here is written back and thrown out again (os_flush) right away; else a line
 * stays behind in the cache, and what anybody writes to it does not reach the display for a while. */
#include "own.h"
#include <string.h>

static uint16_t canvas[LAYER_W * LAYER_H] __attribute__((aligned(32))), under[LAYER_W * LAYER_H] __attribute__((aligned(32)));
uint16_t *layer_target = canvas;
static volatile bool open_;
void layer_noclip(void);
void layer_clip(int, int, int, int);

volatile uint16_t *os_picture(void)
{
    uint32_t p = R32(osd->display + 4);
    return p >= 0x10000000u && p < 0x14000000u && !(p & 1u) ? (volatile uint16_t *)(uintptr_t)p : NULL;
}
static void refresh(void)
{
    uint32_t was = layer_lock();
    os->refresh((void *)(uintptr_t)osd->display);
    layer_unlock(was);
}

/* ---------------------------------------------------------------------------------------- patches */
#define ROW(img, p, y_) ((img) + ((p)->y + (y_)) * LAYER_W + (p)->x)
extern void *malloc(size_t);
extern void free(void *);

unsigned layer_where(void) { int v = os_find() ? os_view() : -1; return v < 0 ? 0 : 1u << v; }
bool layer_menu(void) { return os_find() && os_menus(); }
static bool elsewhere(const LayerPatch *p) { return p->where && !(p->where & layer_where()); }
/* May a patch that belongs to a screen be drawn now? When TI-OS's GUI task waits for its next event nothing is half painted. It can also be busy
 * for seconds, with the old picture still there: it reads all folders before it shows the file browser for the first time. Then a patch that
 * is there already may stay, as long as neither the view nor the number of open menus has changed. Both change before TI-OS paints. */
static bool may_draw(const LayerPatch *p)
{
    static int view = -2;
    static unsigned menus;
    if (((volatile const uint8_t *)hub->gui)[24] == 4) { view = os_view(); menus = os_menus(); return true; }
    return p->on && view == os_view() && menus == os_menus();
}

/* A patch is made here first: the DMA never finds a half finished one */
static uint16_t *stage;
static int stage_rows;
static bool stage_for(int rows)
{
    if (rows <= stage_rows) return true;
    uint16_t *m = malloc((size_t)rows * LAYER_W * sizeof *stage);
    if (!m) return false;
    free(stage);
    stage = m;
    stage_rows = rows;
    return true;
}

/* ---- behind menus. TI-OS darkens the whole picture and puts the menu on it. What was there before is known (BASE, taken before each
 * event that could open one): where the picture is not just darker, there is the menu. By squares of 8 x 8, filled up between the outermost
 * ones, because a white menu may have a lot in common with a white page; at its edge pixel by pixel. */
static uint16_t *base;
static bool base_good, wants_base;
static uint8_t covered[30][40];
static int darker;                                          /* how many times */
static uint16_t dark(uint16_t c, int times)
{
    while (times--) c = (uint16_t)((c >> 11) * 15 / 16 << 11 | (c >> 5 & 63) * 15 / 16 << 5 | (c & 31) * 15 / 16);
    return c;
}
static bool near_to(uint16_t a, uint16_t b)
{
    int r = (a >> 11) - (b >> 11), g = (a >> 5 & 63) - (b >> 5 & 63), l = (a & 31) - (b & 31);
    return r >= -1 && r <= 1 && g >= -2 && g <= 2 && l >= -1 && l <= 1;
}
static bool only_darker(uint16_t now, uint16_t was) { return near_to(now, dark(was, darker)); }

static void find_menu(uint16_t *pic)
{
    static uint16_t row[LAYER_W];
    static uint8_t n[2][30][40];
    int fits[2] = {0, 0};
    memset(n, 0, sizeof n);
    for (int y = 0; y < LAYER_H; ++y) {
        memcpy(row, pic + y * LAYER_W, sizeof row);
        os_flush(pic + y * LAYER_W, sizeof row);
        for (const LayerPatch *p = hub->patches; p; p = p->next)            /* TI-OS's own pixels */
            if (p->on && y >= p->y && y < p->y + p->h)
                for (int x = 0, i = (y - p->y) * p->w; x < p->w; ++x, ++i) if (row[p->x + x] == p->mine[i]) row[p->x + x] = p->under[i];
        const uint16_t *b = base + y * LAYER_W;
        for (int x = 0; x < LAYER_W; ++x) {
            uint16_t once = dark(b[x], 1);
            if (near_to(row[x], once)) ++fits[0]; else ++n[0][y / 8][x / 8];
            if (near_to(row[x], dark(once, 1))) ++fits[1]; else ++n[1][y / 8][x / 8];
        }
    }
    darker = fits[1] > fits[0] ? 2 : 1;                                     /* a dialog over a dialog */
    memset(covered, 0, sizeof covered);
    for (int y = 0; y < 30; ++y) {
        int a = 40, z = -1;
        for (int x = 0; x < 40; ++x) if (n[darker - 1][y][x] >= 24) { if (x < a) a = x; z = x; }
        for (int x = a; x <= z; ++x) covered[y][x] = 1;
    }
    for (int x = 0; x < 40; ++x) {
        int a = 30, z = -1;
        for (int y = 0; y < 30; ++y) if (covered[y][x]) { if (y < a) a = y; z = y; }
        for (int y = a; y <= z; ++y) covered[y][x] = 1;
    }
}
static bool inside_menu(int x, int y)                       /* and not at its edge */
{
    for (int j = y / 8 - 1; j <= y / 8 + 1; ++j)
        for (int i = x / 8 - 1; i <= x / 8 + 1; ++i)
            if (j >= 0 && j < 30 && i >= 0 && i < 40 && !covered[j][i]) return false;
    return true;
}
void patches_event(const struct s_ns_event *e)
{
    unsigned type = e->type & 0xFFu, cmd = e->unknown & 0xFFFFu;
    if (!wants_base || hub->screens || os_menus() || !(type == 2 || type == 8 || (type == 0x20 && cmd != 0x1B71u && cmd != 0x1B72u))) return;
    uint16_t *pic = (uint16_t *)(uintptr_t)os_picture();
    if (!pic || (!base && !(base = malloc(LAYER_W * LAYER_H * sizeof *base)))) return;
    base_good = false;                                      /* tick may be looking at it: it does not go on while this does */
    memcpy(base, pic, LAYER_W * LAYER_H * sizeof *base);
    os_flush(pic, LAYER_W * LAYER_H * sizeof *base);
    for (const LayerPatch *p = hub->patches; p; p = p->next) {
        if (!p->on) continue;
        for (int y = 0, i = 0; y < p->h; ++y)
            for (int x = 0; x < p->w; ++x, ++i) { uint16_t *b = ROW(base, p, y) + x; if (*b == p->mine[i]) *b = p->under[i]; }
    }
    base_good = true;
}

bool layer_patch(LayerPatch *p, void (*draw)(void))
{
    volatile uint16_t *os_pic = os_picture();
    if (!os_pic || hub->screens || p->x < 0 || p->y < 0 || p->w <= 0 || p->h <= 0 || p->x + p->w > LAYER_W || p->y + p->h > LAYER_H) return false;
    p->draw = draw;
    if (p->behind) wants_base = true;
    if (elsewhere(p)) { p->on = false; return false; }      /* TI-OS paints the whole picture anew: nothing to put back */
    if ((p->where || p->behind) && !may_draw(p)) return false;
    const bool menu = p->behind && os_menus();
    if (menu && !base_good) return false;
    if (!p->under) {
        uint16_t *m = malloc((size_t)p->w * (size_t)p->h * 4u);
        if (!m) return false;
        p->mine = m + p->w * p->h;
        p->on = false;
        p->under = m;
        uint32_t was = layer_lock();
        p->next = hub->patches;
        hub->patches = p;
        layer_unlock(was);
    }
    if (!stage_for(p->h)) return false;
    uint16_t *pic = (uint16_t *)(uintptr_t)os_pic;
    if (menu) find_menu(pic);
    for (int y = 0, i = 0; y < p->h; ++y) {
        const uint16_t *r = ROW(pic, p, y);
        uint16_t *s = stage + y * LAYER_W + p->x;
        for (int x = 0; x < p->w; ++x, ++i) {
            uint16_t c = r[x];
            if (!p->on || c != p->mine[i]) p->under[i] = c;          /* TI-OS has painted here since */
            s[x] = menu ? ROW(base, p, y)[x] : p->under[i];
        }
        os_flush(r, (size_t)p->w * 2);
    }
    uint16_t *before = layer_target;
    layer_target = (uint16_t *)((uintptr_t)stage - (uintptr_t)(p->y * LAYER_W) * sizeof *stage);
    layer_clip(p->x, p->y, p->w, p->h);
    draw();
    layer_target = before;
    layer_noclip();
    if (menu)
        for (int y = 0, i = 0; y < p->h; ++y)
            for (int x = 0; x < p->w; ++x, ++i) {
                uint16_t *s = stage + y * LAYER_W + p->x + x;
                bool hidden = inside_menu(p->x + x, p->y + y) || !only_darker(p->under[i], ROW(base, p, y)[x]);
                *s = hidden ? p->under[i] : dark(*s, darker);
            }
    uint32_t was = layer_lock();                                     /* between a screen that opens and this */
    bool go = !hub->screens && !elsewhere(p) && (!(p->where || p->behind) || may_draw(p));
    if (go) {
        for (int y = 0, i = 0; y < p->h; ++y) {
            uint16_t *r = ROW(pic, p, y);
            const uint16_t *s = stage + y * LAYER_W + p->x;
            for (int x = 0; x < p->w; ++x, ++i) { p->mine[i] = s[x]; r[x] = s[x]; }
            os_flush(r, (size_t)p->w * 2);
        }
        p->on = true;
    }
    layer_unlock(was);
    return go;
}

static bool own_patch(const LayerPatch *p)
{
    static uintptr_t from, to;
    if (!to && !os_heap_block((uintptr_t)&own, &from, &to)) return false;
    return (uintptr_t)p >= from && (uintptr_t)p < to;
}
/* TI-OS paints its whole picture for each arrow key. A patch that belongs to a screen should not blink then: it is looked at every 10 ms */
static uint32_t ptr_moved, ptr_shown;                       /* layer_ms() when it last did, and was */
static int ptr_x, ptr_y;
static bool looked_after(const LayerPatch *p) { return (p->where || p->behind || p->click || p->key) && p->draw && own_patch(p); }
static bool clickable(const LayerPatch *p) { return p->click && p->on && !elsewhere(p) && !(p->behind && os_menus()); }
static bool within(int x, int y, int left, int top, int w, int h) { return x >= left && x < left + w && y >= top && y < top + h; }

void layer_redraw(LayerPatch *p) { p->dirty = true; }
void layer_focus(LayerPatch *p)
{
    if (!hub) return;
    LayerPatch *was = hub->focus;
    if (was) was->dirty = true;
    hub->focus = p;
    if (p) p->dirty = true;
}
bool layer_focused(const LayerPatch *p) { return p && hub && p == hub->focus; }
bool layer_over(const LayerPatch *p, int x, int y, int w, int h)
{
    int px_, py_;
    return clickable(p) && !hub->screens && layer_pointer(&px_, &py_) && within(px_, py_, x, y, w, h);
}

/* In TI-OS's GUI task, for what the user does while no screen of nLayer's is open */
static void fill(LayerInput *, LayerWhat, const struct s_ns_event *, int, int);
bool patches_input(struct s_ns_event *e)
{
    static uint32_t held[8];                                /* keys whose press TI-OS has not seen: it must not see them go up, either */
    static bool pressed;
    unsigned type = e->type & 0xFFu, key = e->key & 0xFFu;
    LayerInput in;
    if (type == 4 && pressed) { pressed = false; return true; }
    if (type == 0x10 && (held[key / 32] & 1u << key % 32)) { held[key / 32] &= ~(1u << key % 32); return true; }
    if (type != 2 && type != 8) return false;
    int x = (int)e->cursor_x, y = (int)e->cursor_y;
    bool click = type == 2;
    /* an edge of the pad is an arrow key to TI-OS, but when the finger has just moved the pointer it means a click there */
    if (type == 8 && (key & 0xCFu) == 0x07 && layer_ms() - ptr_moved < 700 && layer_ms() - ptr_shown < 1000) {    /* it is hidden by now */
        click = true;
        x = ptr_x;
        y = ptr_y;
    }
    if (click) {
        for (LayerPatch *p = hub->patches; p; p = p->next) {
            if (!own_patch(p) || !clickable(p) || !within(x, y, p->x, p->y, p->w, p->h)) continue;
            fill(&in, LAYER_CLICK, e, x, y);
            if (!p->click(&in)) continue;
            if (hub->focus != p) layer_focus(p->key ? p : NULL);
            p->dirty = true;
            if (type == 2) pressed = true;
            else held[key / 32] |= 1u << key % 32;
            return true;
        }
        if (type == 2) { if (hub->focus && own_patch(hub->focus)) layer_focus(NULL); return false; }
    }
    LayerPatch *p = hub->focus;
    if (type != 8 || !p || !own_patch(p)) return false;             /* another program's gets its keys there */
    if (!p->on || elsewhere(p) || (p->behind && os_menus()) || key == LAYER_KEY_HOME) { layer_focus(NULL); return false; }
    if (key == 0xAA || key == 0xAB || key == 0xF0) return false;                        /* Ctrl, Shift, off */
    fill(&in, LAYER_KEY, e, ptr_x, ptr_y);
    bool used = p->key(&in);
    if (!used && key == LAYER_KEY_ESC) { layer_focus(NULL); used = true; }
    if (!used) return false;
    p->dirty = true;
    held[key / 32] |= 1u << key % 32;
    return true;
}
static bool pointer_moves(void)                             /* since the last time */
{
    int x = ptr_x, y = ptr_y;
    bool shown = layer_pointer(&x, &y), was = layer_ms() - ptr_shown < 50;
    bool moved = shown && (x != ptr_x || y != ptr_y);
    if (moved) ptr_moved = layer_ms();
    if (shown) ptr_shown = layer_ms();
    ptr_x = x;
    ptr_y = y;
    return moved || shown != was;
}

bool patches_keep(void)
{
    static uint32_t hovered;
    static bool stirred;
    bool any = false;
    if (pointer_moves()) stirred = true;
    bool hover = stirred && layer_ms() - hovered >= 30;     /* what is under the pointer may look different */
    if (hover) { stirred = false; hovered = layer_ms(); }
    if (hub->screens) return false;
    for (LayerPatch *p = hub->patches; p; p = p->next) {
        if (!looked_after(p)) continue;
        any = true;
        if (elsewhere(p)) { p->on = false; continue; }
        if (!may_draw(p)) continue;
        const uint16_t *pic = (const uint16_t *)(uintptr_t)os_picture();
        static LayerPatch *under_pointer;
        bool in_it = p->click && within(ptr_x, ptr_y, p->x, p->y, p->w, p->h) && layer_ms() - ptr_shown < 50;
        bool there = p->on && pic && !p->dirty && !(hover && (in_it || under_pointer == p));
        if (hover && in_it) under_pointer = p;
        else if (hover && under_pointer == p) under_pointer = NULL;
        p->dirty = false;
        for (int k = 0; k < 64 && there; ++k) {
            int i = (int)((unsigned)k * 2654435u % (unsigned)(p->w * p->h));
            const uint16_t *at = ROW(pic, p, i / p->w) + i % p->w;
            there = *at == p->mine[i];
            os_flush(at, 2);
        }
        if (!there && layer_patch(p, p->draw)) refresh();
    }
    return any;
}

static void lift(const LayerPatch *p, uint16_t *img)
{
    if (!p->on || elsewhere(p)) return;
    for (int y = 0, i = 0; y < p->h; ++y) {
        uint16_t *r = ROW(img, p, y);
        for (int x = 0; x < p->w; ++x, ++i) if (r[x] == p->mine[i]) r[x] = p->under[i];
        os_flush(r, (size_t)p->w * 2);
    }
}
void patches_lift(uint16_t *picture)
{
    for (LayerPatch *p = hub->patches; p; p = p->next) { lift(p, picture); p->on = false; }
}
void layer_patch_off(LayerPatch *p)
{
    p->draw = NULL;
    if (hub && hub->focus == p) hub->focus = NULL;
    if (!p->under) return;
    uint32_t was = layer_lock();
    volatile uint16_t *pic = os_picture();
    if (pic && !hub->screens) lift(p, (uint16_t *)(uintptr_t)pic);
    for (LayerPatch *volatile *at = &hub->patches; *at; at = (LayerPatch *volatile *)&(*at)->next)
        if (*at == p) { *at = p->next; break; }
    layer_unlock(was);
    p->on = false;
    free(p->under);
    p->under = p->mine = NULL;
}
void patches_drop(void)
{
    for (LayerPatch *p = hub->patches, *next; p; p = next) {
        next = p->next;
        if (own_patch(p)) layer_patch_off(p);
    }
    free(stage);
    free(base);
    stage = base = NULL;
    stage_rows = 0;
    base_good = wants_base = false;
}

/* ------------------------------------------------------------------------- what comes in meanwhile */
#define NIN 32u
static LayerInput in[NIN];
static unsigned in_wr, in_rd;
#define NKEPT 48
static struct s_ns_event kept[NKEPT];        /* neither a key nor the pad: TI-OS gets those back */
static int nkept;
static bool leave;
static bool (*raw)(struct s_ns_event *);
static uint32_t opened, last_move, last_shown;
static int px, py;

static void put(LayerWhat what, const struct s_ns_event *e, int x, int y)
{
    if (in_wr - in_rd < NIN) fill(&in[in_wr++ % NIN], what, e, x, y);
}
static void fill(LayerInput *i, LayerWhat what, const struct s_ns_event *e, int x, int y)
{
    memset(i, 0, sizeof *i);
    i->what = what;
    i->key = (uint8_t)e->key;
    i->ch = e->ascii;
    i->shift = (e->modifiers & 3u) != 0;
    i->ctrl = (e->modifiers & 4u) != 0;
    i->x = x < 0 ? 0 : x >= LAYER_W ? LAYER_W - 1 : x;
    i->y = y < 0 ? 0 : y >= LAYER_H ? LAYER_H - 1 : y;
}
static void keep(const struct s_ns_event *e)
{
    if (nkept == NKEPT) memmove(kept, kept + 1, sizeof *kept * (size_t)--nkept);
    kept[nkept++] = *e;
}

/* "Get ready to sleep" */
bool event_for_sleep(const struct s_ns_event *e) { return (e->type & 0xFFu) == 0x20 && (e->unknown & 0xFFFFu) == 0x1B98u && (e->unknown >> 16 & 0x80u); }
/* A computer has asked for a file by TI's own link, and waits until TI-OS has saved the document */
bool event_for_link(const struct s_ns_event *e)
{
    uintptr_t m = e->cursor_y;
    return (e->type & 0xFFu) == 0x20 && (e->unknown & 0xFFFFu) == 0x1B9Au && !(m & 3u) && m >= 0x10000000u && m < 0x13FFF000u &&
           *(const uint8_t *)m == 1 && *(const uint32_t *)(m + 0x410u);
}

static void watch_pointer(void)
{
    int x = px, y = py;
    uint32_t now = layer_ms();
    if (!layer_pointer(&x, &y)) return;
    if (x != px || y != py) last_move = now;
    px = x;
    py = y;
    last_shown = now;
}

void screen_event(struct s_ns_event *e)
{
    unsigned key = e->key & 0xFFFFu, type = e->type & 0xFFu;
    if (hub->over && hub->over(e)) { e->type = 0; return; }
    bool shift = (type == 8 || type == 0x10) && (key == 0xAA || key == 0xAB);           /* or Ctrl: TI-OS shows them at the top */
    if (raw && type) {
        if (!raw(e) || shift) keep(e);
        e->type = 0;
        return;
    }
    if (shift) {
        keep(e);
        e->type = 0;
        return;
    }
    switch (type) {
    case 0: return;
    case 2: put(LAYER_CLICK, e, (int)e->cursor_x, (int)e->cursor_y); break;
    case 8:
        if (key == 0xF0) { keep(e); leave = true; break; }                              /* Ctrl+On */
        if (key == LAYER_KEY_HOME && layer_ms() - opened < 800) break;                  /* it may just have woken TI-OS */
        if (key == 0x01 || key == 0xFB) { put(LAYER_CLICK, e, px, py); break; }         /* the middle of the pad, no pointer showing */
        /* An edge of the pad is an arrow key to TI-OS. But when the finger has just moved the pointer somewhere it means a click there */
        if ((key & 0xCFu) == 0x07 && layer_ms() - last_shown < 1000 && layer_ms() - last_move < 700) { put(LAYER_CLICK, e, px, py); break; }
        put(LAYER_KEY, e, px, py);
        break;
    case 0x20: {
        unsigned cmd = e->unknown & 0xFFFFu;
        if (cmd == 0x1B71u || cmd == 0x1B72u) return;                                   /* TI-OS's second, and the cursor's blinking */
        if (event_for_sleep(e) || event_for_link(e)) leave = true;
        keep(e);
        break;
    }
    default: break;                                                                     /* moved, let go */
    }
    e->type = 0;
}

/* TI-OS's own get_event, as TI-OS would call it: so every hook in there does its work as always, whoever it belongs to, and TI-OS does not
 * think that it is busy and show its clock. It would wait for ever for an event, so only when one is there; now and then one is sent. */
static void pump(void)
{
    static uint32_t last;
    uint32_t now = layer_ms();
    if (now - last >= 300) own_wake();
    for (int n = 0; n < 40 && R32(osd->queue + 0x28) < R32(osd->queue + 0x1c); ++n) {
        struct s_ns_event e;
        memset(&e, 0, sizeof e);
        os->get_event(&e);
        last = now;
    }
    watch_pointer();
}

/* ------------------------------------------------------------------------------------- the screen */
bool layer_is_open(void) { return open_; }
bool layer_taken(void) { return hub && hub->screens && !open_; }
uint16_t *layer_canvas(void) { return canvas; }
const uint16_t *layer_under(void) { return under; }

/* TI-OS's plain arrow, instead of the clock, the hand or the text cursor that may be there. The controller's sprite: 32 x 32, two bits a
 * pixel (0 black, 1 white, 2 clear), turned like the display */
#define CURSOR 0xC0000C00u
static const char *const arrow_shape[16] = {
    ".o", "o#o", "o##o", "o###o", "o####o", "o#####o", "o######o", "o#######o", "o########o", "o#####ooo", "o##o###o", "o#oo###o", ".o..o###o",
    "....o###o", ".....o##o", "......oo"};
static void arrow(bool on)
{
    static uint32_t mine[64], before[64];
    static bool up;
    if (R32(CURSOR + 4) & 1u) return;                                                   /* 64 x 64: not TI-OS's */
    if (!mine[0]) {
        uint8_t *b = (uint8_t *)mine;
        memset(b, 0xAA, sizeof mine);
        for (int v = 0; v < 16; ++v)
            for (int u = 0; arrow_shape[v][u]; ++u) {
                if (arrow_shape[v][u] == '.') continue;
                int i = u * 32 + 31 - v, sh = (3 - (i & 3)) * 2;
                b[i >> 2] = (uint8_t)((b[i >> 2] & ~(3 << sh)) | (arrow_shape[v][u] == 'o' ? 1 << sh : 0));
            }
    }
    uint32_t was = layer_lock(), ctl = R32(CURSOR), at = 0xC0000800u + ((ctl >> 4 & 3u) << 8);
    bool ours = true;
    for (unsigned i = 0; i < 64 && ours; ++i) ours = R32(at + 4 * i) == mine[i];
    const uint32_t *load = on && !ours ? mine : !on && ours && up ? before : NULL;
    if (load) {
        if (on) for (unsigned i = 0; i < 64; ++i) before[i] = R32(at + 4 * i);
        R32(CURSOR) = ctl & ~1u;
        for (unsigned i = 0; i < 64; ++i) R32(at + 4 * i) = load[i];
        R32(CURSOR) = ctl;
    }
    up = on && (up || !ours);
    layer_unlock(was);
    /* after its clock TI-OS leaves the arrow there although its pointer is asleep: it looks usable, but is not */
    if (on && !R32(osd->awake) && R32(osd->shape) != 7)
        for (int n = *(volatile const int16_t *)(uintptr_t)osd->shown; n >= 0 && n < 8; --n) os->hide_pointer();
}

bool layer_open(void)
{
    volatile uint16_t *pic = os_picture();
    if (open_ || hub->screens || !pic || os->current_task() != hub->gui) return false;
    in_wr = in_rd = 0;
    nkept = 0;
    leave = false;
    opened = layer_ms();
    last_move = last_shown = opened - 5000;
    open_ = true;
    uint32_t was = layer_lock();
    own.screen = 1;
    hub->leave = 0;
    ++hub->screens;                                             /* no patch is drawn from here on */
    layer_unlock(was);
    pump();                                                     /* what TI-OS still paints before its next event belongs in the picture */
    in_wr = in_rd = 0;                                          /* and what was pressed until now is not for the screen */
    memcpy(under, (const uint16_t *)(uintptr_t)pic, sizeof under);
    os_flush((const uint16_t *)(uintptr_t)pic, sizeof under);
    patches_lift(under);
    memcpy(canvas, under, sizeof canvas);
    layer_target = canvas;
    layer_noclip();
    arrow(true);
    return true;
}

static void show(const uint16_t *what)
{
    volatile uint16_t *pic = os_picture();
    if (!pic) return;
    memcpy((uint16_t *)(uintptr_t)pic, what, sizeof canvas);
    os_flush((const uint16_t *)(uintptr_t)pic, sizeof canvas);
    refresh();
}
void layer_show(void) { if (open_) show(canvas); }

void layer_over_screens(bool (*fn)(struct s_ns_event *)) { if (hub) hub->over = fn; }
void layer_pump(void) { pump(); }
void layer_events(bool (*fn)(struct s_ns_event *)) { raw = fn; }
bool layer_leaving(void) { return leave || (hub && hub->leave) || layer_quitting(); }

LayerInput layer_input(unsigned wait_ms)
{
    static const LayerInput nothing, go = {.what = LAYER_LEAVE};
    static uint32_t looked;
    if (!open_) return go;
    for (uint32_t t0 = layer_ms();;) {
        pump();
        if (in_rd != in_wr) return in[in_rd++ % NIN];
        if (layer_leaving()) return go;
        uint32_t now = layer_ms();
        if (now - looked > 300) { looked = now; arrow(true); }
        if (now - t0 >= wait_ms) return nothing;
        os->rest(1);
    }
}

/* the keypad's matrix, the On key and the pad's button */
static bool anything_down(void)
{
    for (uint32_t a = 0x900E0010u; a < 0x900E0020u; a += 4) if (R32(a)) return true;
    return !(R32(0x90140810u) & 0x100u) || (layer_finger() && R32(osd->touch + 0x534) != 0);
}

void layer_close(void)
{
    if (!open_) return;
    show(under);
    arrow(false);
    /* letting go of the key that closed the screen is not for the app underneath */
    for (uint32_t t0 = layer_ms(), quiet = t0; layer_ms() - quiet < 100 && layer_ms() - t0 < 1500; os->rest(1)) {
        pump();
        if (anything_down()) quiet = layer_ms();
    }
    open_ = false;
    uint32_t was = layer_lock();
    --hub->screens;
    own.screen = 0;
    hub->leave = 0;
    layer_unlock(was);
    for (int i = 0; i < nkept; ++i) os->send_event(&kept[i]);
    nkept = 0;
}
