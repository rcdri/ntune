/* nTune - music player for the TI-Nspire CX II with USB audio output through
 * a passive USB-C adapter (no OTG adapter needed).
 * Copyright (C) 2026 rcdri. GNU GPL v3 or later, see LICENSE. */
#include <os.h>
#include <libndls.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <syscall-list.h>
#include <unistd.h>
#include "hw.h"
#include "gfx.h"
#include "ui.h"
#include "player.h"
#include "library.h"
#include "resident.h"
#include "bg.h"
#include "ownptr.h"
#include "usb_audio.h"

#define ROOT "/documents"
#define DIR_CFG "/documents/ntune"
#define CFG_PATH DIR_CFG "/settings.tns"
#define STATE_PATH DIR_CFG "/state.tns"
#define CACHE_PATH DIR_CFG "/library.tns"

extern bool g_rescan_request;

/* nl_no_scr_redraw(), which the SDK declares no function for */
static void no_screen_restore(void)
{
    __asm__ volatile("swi %0" :: "i"(e_nl_no_scr_redraw) : "r0", "r1", "r2", "r3", "r12", "lr", "memory", "cc");
}

static void load_settings(void)
{
    FILE *f = fopen(CFG_PATH, "rb");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        int v = atoi(eq + 1);
        if (v < 0) v = 0;                               /* a file that has come to harm */
        if (!strcmp(line, "output")) pcfg.output = v ? OUT_SILENT : OUT_USB;
        else if (!strcmp(line, "volume")) pcfg.volume = v;
        else if (!strcmp(line, "shuffle")) pcfg.shuffle = v != 0;
        else if (!strcmp(line, "repeat")) pcfg.repeat = (RepeatMode)(v % 3);
        else if (!strcmp(line, "buffer") && v >= 100 && v <= 900) pcfg.lead_ms = (unsigned)v;
        else if (!strcmp(line, "match_rate")) pcfg.match_rate = v != 0;
        else if (!strcmp(line, "release_s") && v >= 30 && v <= 36000) pcfg.idle_close_s = (unsigned)v;
        else if (!strcmp(line, "accent") && v < 100) ucfg.accent = v;
        else if (!strcmp(line, "art")) ucfg.art = v != 0;
        else if (!strcmp(line, "corner_ms") && v >= 300 && v <= 10000) ucfg.corner_ms = v;
        else if (!strcmp(line, "theme")) ucfg.theme = !strncmp(eq + 1, "midnight", 8) ? 1 : 0;   /* by name; old numbers mean the default */
    }
    fclose(f);
}

/* what the settings file holds now; written only when something changed */
static char saved[256];
static void settings_text(char *b, size_t n)
{
    snprintf(b, n, "output=%d\nvolume=%d\nshuffle=%d\nrepeat=%d\nbuffer=%u\nmatch_rate=%d\nrelease_s=%u\naccent=%d\nart=%d\ncorner_ms=%d\ntheme=%s\n",
             pcfg.output == OUT_SILENT, pcfg.volume, pcfg.shuffle, pcfg.repeat, pcfg.lead_ms, pcfg.match_rate, pcfg.idle_close_s,
             ucfg.accent, ucfg.art, ucfg.corner_ms, ucfg.theme == 1 ? "midnight" : "tide");
}

/* The last scan had too little memory. If there is no library then, the queue in the file is the one to keep. */
static bool unread;
static void save_queue(void) { if (!unread || lib.ntracks) player_save_state(STATE_PATH); }

void app_save(void)
{
    char b[sizeof saved];
    save_queue();
    settings_text(b, sizeof b);
    if (!strcmp(b, saved)) return;
    char *t = strdup(b);
    if (!t) return;
    player_write_later(CFG_PATH, t, strlen(t));
    strcpy(saved, b);
}

/* Free space after the last scan: a computer's copying or deleting music shows in it. */
static uint64_t free_then;
static uint64_t free_now(void)
{
    uint64_t total, avail;
    return resident_free_space(&total, &avail) ? avail : 0;
}

/* started by Ndless: nothing on the screen, except while the tags of new songs are read */
static void quiet_progress(int files, int at, int fresh, const char *current)
{
    if (current) ui_scan_progress(files, at, fresh, current);
}

static void set_up(void)
{
    mkdir(DIR_CFG, 0755);
    load_settings();
    settings_text(saved, sizeof saved);
    player_init(ui_toast, ui_busy);
    /* Going through the folders takes TI-OS a tenth of a second for each. When the calculator starts, what the last scan has found
     * must do: app_refresh() looks again when nTune's screens open, if the free space says that something has changed. */
    bool ok = nl_isstartup() && library_recall(ROOT, CACHE_PATH, &free_then);
    if (!ok) {
        ok = library_scan(ROOT, CACHE_PATH, false, free_now(), nl_isstartup() ? quiet_progress : ui_scan_progress);
        free_then = free_now();
    }
    unread = !ok;
    player_load_state(STATE_PATH);
    ui_init();
    if (!ok) ui_toast("Not enough memory for the music library");
}

static bool scan_again(bool full)
{
    size_t n;
    char *queue = unread && !lib.ntracks ? NULL : player_state_text(&n);
    save_queue();
    player_shutdown();
    player_queue_clear();
    bool ok = library_scan(ROOT, CACHE_PATH, full, free_now(), ui_scan_progress);
    unread = !ok;
    ui_library_changed();
    player_library_read();
    if (queue) player_load_text(queue);
    else { player_flush_files(); player_load_state(STATE_PATH); }
    free(queue);
    if (!ok) ui_toast("Not enough memory to look for music");
    free_then = free_now();
    return ok;
}

void app_rescan(void)
{
    char m[64];
    if (!scan_again(true)) return;
    snprintf(m, sizeof m, "Library rescanned: %d tracks", lib.ntracks);
    ui_toast(m);
}

/* nTune's screens are opening again: if files have come or gone since the last
 * scan, look for music (tags already known are kept). Its own small files do
 * not count. The same when a song was not where the library says, which then
 * plays from where it is now. */
void app_refresh(void)
{
    if (player_state() == PS_PLAYING) return;
    uint64_t f = free_now(), d = f > free_then ? f - free_then : free_then - f;
    bool missing = player_song_missing, wanted = player_missing_wanted();
    if (!missing && !unread && (!f || !free_then || d < 200000u)) return;
    player_song_missing = false;
    int before = lib.ntracks;
    bool ok = scan_again(false);
    if (wanted) player_play();
    if (!ok) return;
    char m[64];
    int n = lib.ntracks - before;
    if (!n) {
        if (missing) ui_toast("Some files have moved: library updated");
        return;
    }
    snprintf(m, sizeof m, "Library updated: %d track%s %s", n < 0 ? -n : n, n == 1 || n == -1 ? "" : "s", n < 0 ? "fewer" : "more");
    ui_toast(m);
}

/* An OS nTune cannot stay resident in: run here until the user leaves. */
static int run_standalone(const char *why)
{
    char m[120];
    set_up();
    ui_standalone();
    /* "CX OS ... required": too long for the line it gets */
    snprintf(m, sizeof m, "No background playback: %s", !why || strstr(why, "required") ? "unknown OS version" : why);
    ui_toast(m);
    while (ui_frame()) {
        if (g_rescan_request) {
            g_rescan_request = false;
            app_rescan();
        } else if (player_song_missing) app_refresh();
        if (!hw_irqs_are_off() && !player_output_open()) ownptr_idle();
    }
    app_save();
    player_flush_files();
    player_shutdown();
    library_free();
    gfx_end();
    hw_end();
    return 0;
}

int main(int argc, char **argv)
{
    if (!is_cx2) {
        show_msgbox("nTune", "nTune needs a TI-Nspire CX II (USB audio host on the top port).");
        return 0;
    }
    const char *why = NULL;
    BgStart bg = bg_start(&why);
    /* While Ndless starts the programs in its startup folder, no box and no screen: TI-OS's events would run in the middle of Ndless's
     * installer, which then goes on in memory that is no longer its own. (It also starts all of them twice now and then.) */
    if (nl_isstartup() && bg != BG_INSTALLED) {
        if (bg == BG_ALREADY_RUNNING) bg_this_file(argc > 0 ? argv[0] : NULL);
        return 0;
    }
    if (bg == BG_OLD_BUILD) {
        show_msgbox("nTune", "This is a different version of nTune from the one that is already running in the background. "
                             "Restart the calculator, then open nTune again to use it.");
        return 0;
    }
    /* Ndless would put a copy of the display back when this program returns; on the
       CX II that copy is scrambled, and nTune's screens come up at once anyway */
    if (bg != BG_UNAVAILABLE) no_screen_restore();
    if (bg == BG_INSTALLED || bg == BG_ALREADY_RUNNING) bg_this_file(argc > 0 ? argv[0] : NULL);
    if (bg == BG_ALREADY_RUNNING) {
        bg_open_ui();
        return 0;
    }
    hw_init();
    if (!gfx_init()) {
        hw_end();
        if (!nl_isstartup()) show_msgbox("nTune", "Not enough memory.");
        if (bg == BG_INSTALLED) _exit(0);
        return 0;
    }
    if (bg == BG_UNAVAILABLE) return run_standalone(why);

    set_up();
    player_log_setup();
    lcd_init(SCR_TYPE_INVALID);
    bg_ready();
    if (!nl_isstartup()) {
        char m[96];
        snprintf(m, sizeof m, "%d tracks \xb7 Tab screens \xb7 doc settings \xb7 ?! help", lib.ntracks);
        ui_toast(m);
        bg_open_ui();
    }
    /* Not exit(): that would take the C library's state apart, and everything from
       here on, in TI-OS's callbacks and nTune's own task, still uses it. */
    _exit(0);
}
