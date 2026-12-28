#include "player.h"
#include "usb_audio.h"
#include "decoder.h"
#include "library.h"
#include "hw.h"
#include "bg.h"
#include "ostask.h"
#include "heap.h"
#include "ospower.h"
#include "osptr.h"
#include "keep.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <math.h>

#define USB_LOG "/documents/ntune/usb_log.txt.tns"

PlayerConfig pcfg = {OUT_USB, 60, false, REP_OFF, 250, true, 600};

typedef struct { int track; uint32_t uid, ord; } QEnt;  /* ord: its place without shuffle */
static QEnt *q;
static int qn, qcap;
static uint32_t next_uid = 1, next_ord;

static volatile PlayState state;
static volatile bool output_open;
static PlayerToast toast_cb;
static PlayerBusy busy_cb;
static void (*poll_hook)(void);   /* stand-alone: the UI's touchpad sampler, run between decode steps */
void player_set_poll_hook(void (*f)(void)) { poll_hook = f; }

static Decoder *dec, *pend;
static uint32_t dec_uid, pend_uid, serial;
static bool pend_switch;
#define NSEG 64u                             /* songs in 5 s of music: more only if they are very short ones */
static struct { uint32_t serial, uid, dur, at; char fmt[80]; } seg[NSEG];     /* at: where in the ring it begins */
static uint32_t next_after;                  /* what comes after this one has to be opened again: the queue has changed */
static bool seg_empty;                       /* nothing has come out of the song being decoded yet */
static uint32_t first_serial;                /* the song that this stream has begun with */
static unsigned empties;                     /* so many before it, one after the other */
static uint32_t heard_uid, heard_pos, heard_dur;
static uint32_t idle_since;
static uint16_t gain_q15 = 32768;
static char fmt_line[80];
static bool boost;
void player_boost_buffer(bool on) { boost = on; }
unsigned player_buffered_ms(void) { return output_open && state == PS_PLAYING ? ua_queued_ms() : 0; }

/* resampler: linear, 16.16 fixed point */
static int16_t inbuf[2 * 512];
static unsigned in_pos, in_n;
static uint32_t rs_step, rs_frac;
static int rs_prev[2], rs_cur[2];
static bool rs_pass, rs_dead;

static unsigned underruns;
static volatile uint32_t r_wr, r_rd;
static unsigned live_beats;
static uint32_t live_last, opened_at;
static unsigned lead_extra;                 /* ms added to the USB queue after it ran dry */
static void toast(const char *m) { if (toast_cb) toast_cb(m); }
static bool stream_lock(void);
static void stream_unlock(void);
static void top_up(void);

/* ------------------------------------------------------------- queue */
static int index_of(uint32_t uid)
{
    for (int i = 0; i < qn; ++i) if (q[i].uid == uid) return i;
    return -1;
}
static bool q_reserve(int n)
{
    if (n <= qcap) return true;
    int nc = qcap ? qcap : 64;
    while (nc < n) nc *= 2;
    QEnt *p = realloc(q, (size_t)nc * sizeof *p);
    if (!p) return false;
    q = p;
    qcap = nc;
    return true;
}
static uint32_t rnd_state = 0x12345678u;
static uint32_t rnd(void)
{
    rnd_state = rnd_state * 1664525u + 1013904223u;
    return rnd_state >> 8;
}
static void shuffle_from(int start)
{
    for (int i = qn - 1; i > start; --i) {
        int j = start + (int)(rnd() % (uint32_t)(i - start + 1));
        QEnt t = q[i]; q[i] = q[j]; q[j] = t;
    }
}
static void number(void)
{
    for (int i = 0; i < qn; ++i) q[i].ord = (uint32_t)i;
    next_ord = (uint32_t)qn;
}
static int cmp_ord(const void *a, const void *b)
{
    uint32_t x = ((const QEnt *)a)->ord, y = ((const QEnt *)b)->ord;
    return x < y ? -1 : x > y;
}

int player_queue_len(void) { return qn; }
int player_queue_track(int qi) { return qi >= 0 && qi < qn ? q[qi].track : -1; }
int player_queue_current(void) { return heard_uid ? index_of(heard_uid) : -1; }
bool player_loaded(void) { return heard_uid != 0; }
int player_track(void) { int i = player_queue_current(); return i >= 0 ? q[i].track : -1; }

static volatile bool task_alive, task_busy;
static void write_files(void);
/* ------------------------------------------------------------- files */
/* Writing a file locks the storage for some tenths of a second, in which nothing
 * can be decoded, and TI-OS's GUI task would stand still for it. So nTune's own
 * task does it, below TI-OS's, and only with enough music decoded ahead. */
static struct { const char *path; char *text; size_t n; } later[3];
static volatile bool log_due;
/* the file PATH (a constant) is to hold TEXT; takes TEXT, which comes from malloc */
void player_write_later(const char *path, char *text, size_t n)
{
    int k = -1;
    uint32_t c = hw_crit_enter();
    for (int i = 0; i < 3; ++i) if (later[i].text && !strcmp(later[i].path, path)) k = i;
    for (int i = 0; i < 3 && k < 0; ++i) if (!later[i].text) k = i;
    char *old = k < 0 ? text : later[k].text;           /* never more than two files wait */
    if (k >= 0) { later[k].path = path; later[k].text = text; later[k].n = n; }
    hw_crit_exit(c);
    free(old);
    if (!task_alive) write_files();
}
static void write_files(void)
{
    if (log_due) { log_due = false; ua_save_log(USB_LOG); }
    for (int i = 0; i < 3; ++i) {
        uint32_t c = hw_crit_enter();
        const char *path = later[i].path;
        char *text = later[i].text;
        size_t n = later[i].n;
        later[i].text = NULL;
        hw_crit_exit(c);
        if (!text) continue;
        keep_write(path, text, n);
        free(text);
    }
}
static void save_log(void)
{
    log_due = true;
    if (!task_alive || hw_irqs_are_off()) write_files();
}

/* ------------------------------------------------------------- output */
/* The port goes back to TI-OS. Until the 5 V have drained away TI-OS must not look at
 * it: nTune's task waits for that, and TI-OS's GUI task goes on. */
static volatile bool leaving;
static void port_left(void)
{
    ua_os_guard(false);
    if (g_os_live) ospower_hold(false);
    save_log();
    hw_barrier();
    leaving = false;
}
bool player_port_leaving(void) { return leaving; }
static void close_output(void)
{
    if (!output_open) return;
    if (ua_kind() == UA_USB) {
        char m[96];
        snprintf(m, sizeof m, "player: underruns %u, ring %lu frames, state %d", underruns, (unsigned long)(r_wr - r_rd), (int)state);
        ua_note(m);
        output_open = false;
        ua_close_begin();
        leaving = true;
        if (task_alive && !hw_irqs_are_off()) return;           /* audio_task does the rest */
        while (!ua_close_step()) hw_service();
        hw_irq_on();
        port_left();
        return;
    }
    output_open = false;
    ua_close();
    hw_irq_on();
    if (g_os_live) ospower_hold(false);
}

/* Connect. TI-OS stands still while the port changes role and the device is
 * enumerated (0.6 s; about 4 s if nothing answers): its own USB driver must not
 * see the port in between. Then, with nTune resident, it runs on, with its
 * charger held off the port (ua_os_guard, bg.c). */
static bool ensure_output(void)
{
    if (output_open) return true;
    if (pcfg.output == OUT_SILENT) {
        ua_open_silent();
        output_open = true;
        return true;
    }
    if (g_os_live && ospower_empty()) { toast("The battery is empty."); return false; }
    if (busy_cb) busy_cb("Connecting to USB audio...");
    char err[160];
    for (uint32_t t0 = hw_ms(); leaving && hw_ms() - t0 < 2000;) ostask_sleep(1);      /* only just left */
    ua_take_port();
    if (ua_open_usb(err, sizeof err)) {
        ua_note(g_os_live ? "mode: TI-OS running" : "mode: TI-OS stopped");
        if (g_os_live) ua_os_guard(true);
        output_open = true;
        live_beats = 0;
        live_last = opened_at = hw_ms();
        lead_extra = 0;
        if (g_os_live) {
            hw_irq_on();
            ospower_hold(true);
        }
        return true;
    }
    hw_irq_on();
    save_log();
    toast(err);
    return false;
}

bool player_output_open(void) { return output_open; }
bool player_output_is_usb(void) { return output_open && ua_kind() == UA_USB; }
const char *player_output_name(void)
{
    if (output_open) return ua_info()->product;
    return pcfg.output == OUT_SILENT ? "Silent output" : "USB audio (not connected)";
}

/* ------------------------------------------------------------- decode side */
static void rs_init(void)
{
    uint32_t src = dec_rate(dec), dst = ua_rate();
    rs_pass = src == dst;
    rs_step = (uint32_t)(((uint64_t)src << 16) / dst);
    rs_frac = 0;
    in_pos = in_n = 0;
    rs_dead = false;
    rs_prev[0] = rs_prev[1] = rs_cur[0] = rs_cur[1] = 0;
}
static bool rs_fetch(void)
{
    if (in_pos >= in_n) {
        in_n = dec_read(dec, inbuf, 512);
        in_pos = 0;
        if (!in_n) return false;
    }
    rs_prev[0] = rs_cur[0];
    rs_prev[1] = rs_cur[1];
    rs_cur[0] = inbuf[2 * in_pos];
    rs_cur[1] = inbuf[2 * in_pos + 1];
    ++in_pos;
    return true;
}
static unsigned resample(int16_t *out, unsigned n)
{
    if (rs_pass) {
        /* drain what the resampler path may have buffered, then read directly */
        unsigned k = 0;
        while (k < n && in_pos < in_n) { out[2 * k] = inbuf[2 * in_pos]; out[2 * k + 1] = inbuf[2 * in_pos + 1]; ++in_pos; ++k; }
        return k + dec_read(dec, out + 2 * k, n - k);
    }
    if (rs_dead) return 0;
    if (in_n == 0 && in_pos == 0 && rs_frac == 0) {
        if (!rs_fetch() || !rs_fetch()) { rs_dead = true; return 0; }
    }
    for (unsigned i = 0; i < n; ++i) {
        while (rs_frac >= 65536u) {
            rs_frac -= 65536u;
            if (!rs_fetch()) { rs_dead = true; return i; }
        }
        for (int c = 0; c < 2; ++c)
            out[2 * i + c] = (int16_t)(rs_prev[c] + (int)(((int64_t)(rs_cur[c] - rs_prev[c]) * (int)rs_frac) >> 16));
        rs_frac += rs_step;
    }
    return n;
}

static void format_of(char *to, size_t cap)
{
    if (!dec) { to[0] = 0; return; }
    static const char *const names[] = {"?", "MP3", "FLAC", "WAV", "Ogg", "Vorbis", "Opus"};
    uint32_t r = dec_rate(dec), o = output_open ? ua_rate() : r;
    char rate[16], out[24] = "", chans[16] = "";
    snprintf(rate, sizeof rate, r % 1000 ? "%lu.%lu kHz" : "%lu kHz", (unsigned long)(r / 1000), (unsigned long)(r % 1000 / 100));
    if (o != r) snprintf(out, sizeof out, " > %lu.%lu kHz", (unsigned long)(o / 1000), (unsigned long)(o % 1000 / 100));
    unsigned ch = dec_channels(dec);
    if (ch == 1) snprintf(chans, sizeof chans, " \xb7 mono");
    else if (ch > 2) snprintf(chans, sizeof chans, " \xb7 %u ch", ch);
    AudioFormat f = dec_format(dec);
    const char *name = (unsigned)f < sizeof names / sizeof names[0] ? names[f] : "?";
    if (f == FMT_MP3 || f == FMT_VORBIS || f == FMT_OPUS)    /* lossy: bitrate says more than bit depth */
        snprintf(to, cap, "%s \xb7 %u kbps \xb7 %s%s%s", name, dec_bitrate_kbps(dec), rate, out, chans);
    else
        snprintf(to, cap, "%s \xb7 %u-bit \xb7 %s%s%s", name, dec_bits(dec), rate, out, chans);
}
static void make_format_line(void) { format_of(fmt_line, sizeof fmt_line); }
const char *player_format_line(void) { return fmt_line; }

#define SEG(s) seg[(s) % NSEG]
static void new_segment(uint32_t at)
{
    ++serial;
    if (!serial) serial = 1;
    SEG(serial).serial = serial;
    SEG(serial).uid = dec_uid;
    SEG(serial).dur = dec_duration_ms(dec);
    SEG(serial).at = at;
    format_of(SEG(serial).fmt, sizeof SEG(serial).fmt);
    seg_empty = true;
}

/* A song that is not where the library says: a computer, or the user, has moved it or thrown it away. The library is read again before
 * the next song has its turn (app_refresh), and it goes on from there, unless that has just been done. */
volatile bool player_song_missing;
static uint32_t missing_at, read_at;
static bool missing_wanted, just_read;
void player_library_read(void) { read_at = hw_ms(); just_read = true; }
static bool read_lately(void) { return just_read && (just_read = hw_ms() - read_at < 3000); }
/* was that song about to be played? */
bool player_missing_wanted(void)
{
    bool yes = player_song_missing && missing_wanted && hw_ms() - missing_at < 3000;
    missing_wanted = false;
    return yes;
}

/* Open the decoder for queue entry qi, skipping entries that fail. But when it is the memory that is missing (a game has it, or a large
 * document) the others would fail just the same: *STARVED, and qi is the one to wait for. With STAY also *STAY: there is no such file. */
static Decoder *open_entry(int *qi, bool *starved, bool *stay)
{
    char why[96];
    *starved = false;
    for (int tries = 0; tries < qn && *qi >= 0 && *qi < qn; ++tries) {
        const Track *t = &lib.tracks[q[*qi].track];
        Decoder *d = dec_open(t->path, why, sizeof why);
        if (d) return d;
        if ((*starved = !strcmp(why, DEC_NO_MEMORY))) return NULL;
        struct stat st;
        if (stat(t->path, &st) && !read_lately()) {
            player_song_missing = true;
            if (stay) { *stay = true; return NULL; }
        }
        char m[200];
        snprintf(m, sizeof m, "%s: %s", t->title, why);
        toast(m);
        ++*qi;
        if (*qi >= qn && pcfg.repeat == REP_ALL) *qi = 0;
    }
    return NULL;
}

static int auto_next(uint32_t uid)
{
    int i = index_of(uid);
    if (i < 0) return -1;
    if (pcfg.repeat == REP_ONE) return i;
    if (i + 1 < qn) return i + 1;
    if (pcfg.repeat == REP_ALL && qn) return 0;
    return -1;
}

/* There is no memory for the song at QI. It is the current one, and Play tries again. */
static uint32_t starved_uid;                /* that will be so when all that is decoded has been heard */
static void wait_at(int qi, uint32_t pos_ms)
{
    const Track *t = &lib.tracks[q[qi].track];
    char m[200];
    state = PS_PAUSED;
    heard_uid = q[qi].uid;
    heard_pos = pos_ms;
    heard_dur = t->dur_ms;
    idle_since = hw_ms();
    make_format_line();
    snprintf(m, sizeof m, "Paused, not enough memory for %.150s", t->title);
    toast(m);
}

static void give_way(void);
static void take_back(void);
/* The song UID has been decoded to its end: on with the next one, which begins at AT in the ring. False: nothing more for now. */
static bool next_song(uint32_t uid, uint32_t at)
{
    int ni = auto_next(uid);
    if (ni < 0) { dec_close(dec); dec = NULL; return false; }
    bool starved;
    unsigned room = heap_free();
    top_up();
    give_way();
    /* little memory: not two songs at a time. TI-OS falls over when its apps do not find their few hundred KB */
    if (room && room < (2u << 20)) { dec_close(dec); dec = NULL; }
    Decoder *d = open_entry(&ni, &starved, NULL);
    if (!d && dec) {
        dec_close(dec);
        dec = NULL;
        if (starved) d = open_entry(&ni, &starved, NULL);   /* in what this one had it may find room */
    }
    take_back();
    if (starved) starved_uid = q[ni].uid;
    if (!d) return false;
    uid = q[ni].uid;
    if (pcfg.match_rate && dec_rate(d) != ua_rate() && ua_supports_rate(dec_rate(d))) {
        /* the device can run at this track's rate: finish this one, then switch */
        pend = d;
        pend_uid = uid;
        pend_switch = true;
        dec_close(dec);
        dec = NULL;
        return false;
    }
    dec_close(dec);
    dec = d;
    dec_uid = uid;
    new_segment(at);
    rs_init();
    return true;
}
/* the next FRAMES of music, which go to AT in the ring */
static unsigned produce(int16_t *lr, unsigned frames, uint32_t at, UaTag *tag)
{
    unsigned done = 0;
    if (!dec && next_after) {
        uint32_t uid = next_after;
        next_after = 0;
        next_song(uid, at);
    }
    while (done < frames && dec) {
        unsigned n = resample(lr + 2 * done, frames - done);
        done += n;
        if (n) { seg_empty = false; empties = 0; }
        if (done >= frames) break;
        /* this track ended: continue with the next one without a gap. But files with nothing in them must not go round and round */
        if (seg_empty && ++empties > (pcfg.repeat == REP_ONE ? 1u : (unsigned)qn)) {
            toast("There is no music in these files");
            dec_close(dec);
            dec = NULL;
            break;
        }
        if (!next_song(dec_uid, at + done)) break;
    }
    if (dec) {
        tag->serial = serial;
        tag->pos_ms = dec_pos_ms(dec);
    }
    return done;
}

/* ------------------------------------------------------------- decode-ahead ring
 * The decoder fills a 5 s PCM ring, the pump moves it on into the USB queue.
 * With nTune resident both are the work of its own task; where that cannot run
 * (another OS build, or no resident copy) the GUI side decodes in
 * player_service. Single producer, single consumer: only the indices are
 * shared. */
#define RINGF (1u << 18)
#define NMK 1024u
typedef struct { uint32_t at; UaTag tag; } Marker;
static int16_t *ring;
static volatile uint32_t r_eos_at, mk_wr, mk_rd;
static volatile bool r_eos, lost_flag;
static Marker mk[NMK];
static UaTag pump_tag, prod_tag;
static volatile int hold;            /* >0: the GUI side wants to change the stream, the task starts nothing new */
static volatile int locked;          /* >0: it is changing it now, nobody else touches the queue */

static void ring_reset(void)
{
    r_rd = r_wr = 0;
    mk_rd = mk_wr = 0;
    r_eos = false;
    r_eos_at = 0;
    starved_uid = 0;
    next_after = 0;
}

/* Decoder load: time spent decoding against the length of the audio it made, over
   windows of a few seconds. Shown in the log screen; above ~70% playback is at risk. */
static uint32_t ld_ticks, ld_frames;
static unsigned ld_pct, ld_peak;
static void load_note(uint32_t ticks, unsigned frames)
{
    if (ticks > 32768u) return;                  /* timer reloaded by TI-OS: not a real span */
    ld_ticks += ticks;
    ld_frames += frames;
    uint32_t rate = ua_rate() ? ua_rate() : 48000;
    if (ld_frames >= rate * 3) {
        ld_pct = (unsigned)((uint64_t)ld_ticks * rate * 100 / ((uint64_t)ld_frames << 15));
        if (ld_pct > ld_peak) ld_peak = ld_pct;
        ld_ticks = ld_frames = 0;
    }
}
unsigned player_decode_load(unsigned *peak)
{
    if (peak) *peak = ld_peak;
    return ld_pct;
}

static void decode_service(unsigned budget)
{
    if (!ring || !output_open || state != PS_PLAYING || r_eos) return;
    uint32_t target = ua_rate() * 5u;
    if (target > RINGF - 4096) target = RINGF - 4096;
    while (budget && r_wr - r_rd < target && mk_wr - mk_rd < NMK - 1) {
        uint32_t pos = r_wr & (RINGF - 1);
        unsigned n = 1024;
        if (n > budget) n = budget;
        if (n > RINGF - pos) n = RINGF - pos;
        uint32_t t0 = hw_ticks();
        unsigned got = produce(ring + 2 * pos, n, r_wr, &prod_tag);
        load_note(hw_ticks() - t0, got);
        hw_barrier();
        r_wr += got;
        mk[mk_wr % NMK].at = r_wr;
        mk[mk_wr % NMK].tag = prod_tag;
        hw_barrier();
        ++mk_wr;
        budget -= got < budget ? got : budget;
        if (got < n) {
            r_eos_at = r_wr;
            hw_barrier();
            r_eos = true;
            break;
        }
        hw_service();
    }
}

static unsigned pump_fill(void *ctx, int16_t *lr, unsigned frames, UaTag *tag)
{
    (void)ctx;
    uint32_t avail = r_wr - r_rd;
    unsigned n = avail < frames ? avail : frames;
    int g = gain_q15;
    for (unsigned i = 0; i < n; ++i) {
        const int16_t *s = ring + 2 * ((r_rd + i) & (RINGF - 1));
        lr[2 * i] = (int16_t)((s[0] * g) >> 15);
        lr[2 * i + 1] = (int16_t)((s[1] * g) >> 15);
    }
    r_rd += n;
    while (mk_rd != mk_wr && mk[mk_rd % NMK].at <= r_rd) { pump_tag = mk[mk_rd % NMK].tag; ++mk_rd; }
    *tag = pump_tag;
    if (n < frames) {
        if (r_eos && r_rd == r_eos_at) return n;            /* real end of the queue */
        for (unsigned i = n; i < frames; ++i) lr[2 * i] = lr[2 * i + 1] = 0;
        ++underruns;
    }
    return frames;
}

/* Queue audio for the device. One caller at a time: nTune's task (or, without
 * one, the GUI side), and the second task when that one is stuck waiting for
 * the storage (player_tick), which can interrupt it but not a pump. */
static volatile bool pumping;
static volatile uint32_t pump_ms;
static void pump_to(unsigned lead)
{
    pumping = true;
    hw_barrier();
    unsigned late = ua_late();
    /* no further than there is audio for, unless this is the end of it */
    unsigned avail = r_eos ? 0xFFFFFFFFu : r_wr - r_rd;
    if (!ua_pump(pump_fill, NULL, lead, avail)) lost_flag = true;
    if (ua_late() != late && lead_extra < 600) lead_extra += 150;      /* it ran dry: keep more queued from now on */
    pump_ms = hw_ms();
    hw_barrier();
    pumping = false;
}
/* Over TI-OS the queue is kept as long as it can be: TI-OS stops everything while
 * Ndless loads a program (0.3 s for nTune itself at 150 MHz, plus the time the key
 * stays down). It is short again where the volume can be changed, which it delays. */
static volatile bool deep;
static volatile bool unwatched;             /* the display is off: no volume keys either */
void player_set_deep(bool on) { deep = on; }
static unsigned lead_ms(void)
{
    if (hw_irqs_are_off()) return boost ? 900 : pcfg.lead_ms;
    if (deep || unwatched || !task_alive) return 940;       /* (without the task: fed from timers that may come late) */
    unsigned l = pcfg.lead_ms + lead_extra;
    return l < 200 ? 200 : l > 940 ? 940 : l;
}
static bool may_pump(void) { return output_open && state == PS_PLAYING && !lost_flag; }
static void pump_raw(void) { pump_to(lead_ms()); }
static void pump(void)
{
    if (may_pump() && !locked) pump_raw();
}
/* before something that may take long on the decoder's side: fill the USB queue */
static void top_up(void)
{
    if (may_pump() && !locked && !hw_irqs_are_off()) pump_to(940);
}

/* ------------------------------------------------------------- audio task
 * Resident, a Nucleus task of nTune's own (priority just above TI-OS's GUI
 * task) decodes and feeds the USB device every tick (10 ms), whatever is on
 * screen. The GUI side only touches the queue, the decoders and the stream
 * under stream_lock(), which waits for the task to be outside its work. */
static volatile uint32_t task_iters, task_last, task_gap_max, rescues;
static const char *task_state = "not started";
static void (*idle_hook)(void);
void player_set_idle_hook(void (*f)(void)) { idle_hook = f; }

/* Finding and opening a file takes TI-OS up to a second of processor time. For the
 * next song nTune's task does that below TI-OS's GUI task, so that nothing on the
 * screen stops for it. If that keeps it from its work (TI-OS plots or runs a
 * script), or somebody waits for it, it goes back up. */
static volatile bool gave_way;
static unsigned buffered_ms(void) { unsigned r = ua_rate(); return r ? (unsigned)((uint64_t)(r_wr - r_rd) * 1000 / r) : 0; }
unsigned player_decoded_ms(void) { return output_open ? buffered_ms() : 0; }
static void take_back(void)
{
    if (!gave_way) return;
    gave_way = false;
    ostask_give_way(false);
}
/* With the display off nobody sees TI-OS stand still; and going to standby keeps its GUI task busy for a second. */
void player_unwatched(bool yes)
{
    unwatched = yes;
    if (yes) take_back();
}
static void give_way(void)
{
    if (!task_alive || !task_busy || locked || hold || unwatched || buffered_ms() < 3500) return;     /* not from the GUI side, and not in a hurry */
    gave_way = true;
    hw_barrier();
    ostask_give_way(true);
}

/* Nobody waits for the task, and there is music enough for some tenths of a second without it. */
static bool calm(void)
{
    return !hold && !hw_irqs_are_off() && (state != PS_PLAYING || !output_open || buffered_ms() > 3500);
}
static void go_below(void)
{
    top_up();
    if (unwatched) return;
    gave_way = true;
    hw_barrier();
    ostask_give_way(true);
}

/* False (nothing locked): the task has been stuck for 10 s; leave things alone. */
static bool stream_lock(void)
{
    ++hold;
    hw_barrier();
    take_back();
    uint32_t t0 = hw_ms();
    while (task_alive && task_busy) {           /* until then the second task keeps the queue filled */
        if (hw_ms() - t0 > 10000) { --hold; toast("Busy reading the file, try again"); return false; }
        if (!hw_irqs_are_off()) ostask_sleep(1);
    }
    ++locked;
    hw_barrier();
    return true;
}
static void stream_unlock(void)
{
    hw_barrier();
    --locked;
    --hold;
}

/* Unplugged while paused or stopped: the port must go back to TI-OS at once, a
 * computer or a charger may be next in it. */
static bool port_gone(void)
{
    return output_open && !hold && state != PS_PLAYING && !lost_flag && !ua_present();
}

static bool task_should_work(void)
{
    return g_os_live && !hw_irqs_are_off() && !hold && output_open && state == PS_PLAYING && !lost_flag;
}

/* Everything queued has been heard: on to the next song at its own sample rate, or the end.
 * Under stream_lock(), or by nTune's task during its work. */
static void rs_init(void);
static void first_audio(void);
static void after_the_last(void)
{
    int waits = starved_uid ? index_of(starved_uid) : -1;
    ua_stop();
    ring_reset();
    if (!pend_switch || !pend) {
        state = PS_STOPPED;
        heard_pos = 0;
        idle_since = hw_ms();
        if (waits >= 0) wait_at(waits, 0);
        return;
    }
    pend_switch = false;
    dec = pend;
    dec_uid = pend_uid;
    pend = NULL;
    ua_set_rate(dec_rate(dec));
    heard_uid = dec_uid;
    heard_pos = 0;
    heard_dur = dec_duration_ms(dec);
    new_segment(r_wr);
    first_serial = serial;
    rs_init();
    make_format_line();
    prod_tag.serial = serial;
    prod_tag.pos_ms = 0;
    pump_tag = prod_tag;
    first_audio();
    if (!ua_start()) lost_flag = true;
}

static void (*volatile background)(void);
bool player_background(void (*job)(void))
{
    if (!task_alive || hw_irqs_are_off()) return false;
    background = job;
    return true;
}
bool player_breathe(void)
{
    static uint32_t last;
    if (hold || lost_flag || leaving || hw_irqs_are_off()) return true;
    if (hw_ms() - last < 5) return false;
    if (idle_hook) idle_hook();
    if (port_gone()) return true;
    if (state == PS_PLAYING && output_open) {
        if (ua_drained()) return true;
        if (buffered_ms() < 4700) decode_service(1024);
        pump();
        /* raised again by the second task: TI-OS needs the processor for itself. Music first, then. */
        while (!gave_way && !unwatched) {
            uint32_t t = hw_ms(), before;
            do {
                before = r_wr;
                decode_service(1024);
                pump();
            } while (r_wr != before && hw_ms() - t < 8);
            if (hold || lost_flag || state != PS_PLAYING) return true;
            if (buffered_ms() > 3500) go_below();
            else if (r_wr == before) return true;           /* the end of the queue is near */
            else ostask_sleep(1);
        }
        task_last = hw_ms();
    }
    last = hw_ms();
    return hold;
}

static void audio_task(void)
{
    for (;;) {
        hw_clock_check();
        if (leaving && ua_close_step()) port_left();
        task_busy = true;
        hw_barrier();
        bool wake = false;
        if ((log_due || later[0].text || later[1].text || later[2].text) && calm()) {
            go_below();
            write_files();
            take_back();
        }
        if (background && calm()) {
            void (*job)(void) = background;
            background = NULL;
            go_below();
            job();
            take_back();
            wake = true;
        }
        if (task_should_work()) {
            uint32_t t = hw_ms();
            if (task_last && t - task_last > task_gap_max) task_gap_max = t - task_last;
            task_last = t;
            ++task_iters;
            pump();
            do {
                uint32_t before = r_wr;
                decode_service(2048);
                pump();
                if (r_wr == before) break;
            } while (hw_ms() - t < 8);
            if (pend_switch && ua_drained() && !hold) {     /* at once, and also while TI-OS computes for minutes */
                ++locked;
                hw_barrier();
                after_the_last();
                hw_barrier();
                --locked;
                pump();
            }
            wake = ua_drained() || lost_flag;   /* the GUI side has something to do: player_service */
        } else {
            task_last = 0;
            if (g_os_live && !hw_irqs_are_off() && (port_gone() || (output_open && !hold && state != PS_PLAYING && !lost_flag && !ua_still_at_hub())))
                lost_flag = wake = true;
        }
        task_busy = false;
        hw_barrier();
        static uint32_t looked;                 /* with the display off TI-OS's GUI task has little to do, and would notice too late */
        if (output_open && hw_ms() - looked >= 500) {
            looked = hw_ms();
            wake = wake || ospower_empty();
        }
        if (wake) bg_wake();
        if (idle_hook) idle_hook();
        ostask_sleep(1);
    }
}

/* A second, small task far above the first (and TI-OS's GUI and storage, but below its touchpad). It only passes on what has been
 * decoded, when the first has not come round to that for a while: it is waiting for the storage, or something above it keeps the
 * processor. */
static void feeder(void)
{
    for (;;) {
        static unsigned round;
        ostask_sleep(4);
        if (hw_irqs_are_off()) continue;
        if (++round % 2) ua_os_guard_tick();
        if (gave_way && state == PS_PLAYING && buffered_ms() < 2500) take_back();
        if (pumping || locked || !may_pump() || hw_ms() - pump_ms <= 60) continue;
        ua_on_timer(true);
        unsigned lead = lead_ms();
        pump_to(lead > 600 ? lead : 600);
        ++rescues;
        ua_on_timer(false);
    }
}

void player_start_task(void)
{
    if (task_alive) return;
    task_alive = ostask_start(audio_task, &task_state);
    if (task_alive) ostask_start_feeder(feeder);
}

/* nLayer's task for nTune, ~10 times a second */
void player_tick(void)
{
    if (hw_irqs_are_off()) return;
    ua_os_guard_tick();
    if (gave_way && state == PS_PLAYING && buffered_ms() < 2500) take_back();
    if (pumping || locked) return;
    ua_on_timer(true);
    if (!task_alive) pump();
    else if (hw_ms() - pump_ms > 80 && may_pump()) {
        /* the task is waiting for the storage, or something above it keeps the
           processor (TI-OS while it loads a program): play on from what it has decoded */
        pump_to(600);
        ++rescues;
    }
    ua_on_timer(false);
}

bool player_wants_events(void) { return output_open || state != PS_STOPPED; }

/* With the port given back nothing is kept open: the next thing in it may be a
 * computer that replaces or deletes these files. Play opens them again. */
static void drop_decoders(void)
{
    dec_close(dec);
    dec_close(pend);
    dec = pend = NULL;
    pend_switch = false;
    next_after = 0;
}

/* Start entry qi at pos_ms (decoder, output, stream). */
static bool start_entry_locked(int qi, uint32_t pos_ms, bool play);
/* Something ready before the first packet; nTune's task then gets ahead by itself. But in the last two
 * seconds of a song the next one is needed first, and opening it can take longer than what is left. */
static void first_audio(void)
{
    unsigned rate = ua_rate(), want = rate / (task_alive ? 5 : 2);
    uint32_t dur = dec ? dec_duration_ms(dec) : 0, pos = dec ? dec_pos_ms(dec) : 0;
    if (dur > pos && dur - pos < 2000) want += (dur - pos) * rate / 1000;
    if (dec) dec_ahead(dec);            /* the first look at the storage that has to wait comes when more than these are decoded */
    decode_service(want);
}
static bool start_entry(int qi, uint32_t pos_ms, bool play)
{
    if (qi < 0 || qi >= qn || !stream_lock()) return false;
    bool ok = start_entry_locked(qi, pos_ms, play);
    stream_unlock();
    return ok;
}

static bool start_entry_locked(int qi, uint32_t pos_ms, bool play)
{
    if (output_open) ua_stop();
    ring_reset();
    lost_flag = false;
    if (!ring) ring = malloc(RINGF * 4);
    if (!ring && play) { drop_decoders(); wait_at(qi, pos_ms); return false; }
    /* within the same track the open file will do: finding and opening it again
       takes TI-OS longer than all the rest */
    Decoder *d = NULL;
    if (dec && dec_uid == q[qi].uid) {
        if (pos_ms >= dec_duration_ms(dec)) pos_ms = 0;
        if (dec_seek(dec, pos_ms)) { d = dec; dec = NULL; }
    }
    dec_close(dec);
    dec_close(pend);
    dec = pend = NULL;
    pend_switch = false;
    if (!d) {
        bool starved, gone = false;
        d = open_entry(&qi, &starved, &gone);
        if (starved) { wait_at(qi, pos_ms); return false; }
        if (gone) {
            state = PS_PAUSED;
            heard_uid = q[qi].uid;
            heard_pos = pos_ms;
            heard_dur = lib.tracks[q[qi].track].dur_ms;
            idle_since = missing_at = hw_ms();
            missing_wanted = play;
            make_format_line();
            return false;
        }
        if (!d) { state = PS_STOPPED; return false; }
        if (!pos_ms || pos_ms >= dec_duration_ms(d) || !dec_seek(d, pos_ms)) pos_ms = 0;
    }
    dec = d;
    dec_uid = q[qi].uid;
    heard_uid = dec_uid;
    heard_pos = pos_ms;
    heard_dur = dec_duration_ms(d);
    if (!play) {
        state = PS_PAUSED;
        idle_since = hw_ms();
        make_format_line();
        if (!output_open) drop_decoders();
        return true;
    }
    if (!ensure_output()) {
        state = PS_PAUSED;
        idle_since = hw_ms();
        make_format_line();
        return false;
    }
    if (pcfg.match_rate && ua_supports_rate(dec_rate(dec))) ua_set_rate(dec_rate(dec));
    new_segment(r_wr);
    first_serial = serial;
    empties = 0;
    rs_init();
    make_format_line();
    state = PS_PLAYING;
    prod_tag.serial = serial;
    prod_tag.pos_ms = pos_ms;
    pump_tag = prod_tag;
    first_audio();
    if (ua_start()) pump_raw();            /* first packets right away, as the probe did */
    else lost_flag = true;
    return true;
}


/* which song is being heard, and where in it; its serial, 0: nobody knows */
static uint32_t note_heard(void)
{
    if (!ua_running()) return 0;
    UaTag t = ua_now();
    if (!t.serial) return first_serial;         /* the first packet is still on its way */
    if (SEG(t.serial).serial != t.serial) return 0;
    heard_uid = SEG(t.serial).uid;
    heard_pos = t.pos_ms;
    heard_dur = SEG(t.serial).dur;
    if (strcmp(fmt_line, SEG(t.serial).fmt)) strcpy(fmt_line, SEG(t.serial).fmt);
    return t.serial;
}

/* The queue, or how it is played, has changed (under stream_lock()). Up to 5 s after the end of the current song are decoded already:
 * whatever does not come next any more goes, and nTune's task opens what does. When it is on its way to the earphones already, the
 * current song starts again from what is being heard. */
static void ahead_again(void)
{
    if (!output_open || !ring || state == PS_STOPPED || lost_flag || !ua_running()) return;
    uint32_t s = note_heard(), cut = r_wr;
    bool sound = s != 0;
    for (; sound; ++s) {
        int ni = auto_next(SEG(s).uid);
        uint32_t want = ni < 0 ? 0 : q[ni].uid;
        if (s != serial) {
            if (SEG(s + 1).serial != s + 1) sound = false;
            else if (SEG(s + 1).uid != want) { cut = SEG(s + 1).at; break; }
            continue;
        }
        if (dec || next_after || (pend ? pend_uid == want : !want)) return;
        break;
    }
    if (!sound || (int32_t)(cut - r_rd) < 0 || (r_eos && r_rd == r_eos_at)) {
        int at = index_of(heard_uid);
        if (at >= 0) start_entry_locked(at, heard_pos, state == PS_PLAYING);
        return;
    }
    drop_decoders();
    r_wr = cut;
    while (mk_wr != mk_rd && (int32_t)(mk[(mk_wr - 1) % NMK].at - cut) > 0) --mk_wr;
    r_eos = false;
    starved_uid = 0;
    serial = s;
    prod_tag.serial = s;
    prod_tag.pos_ms = SEG(s).dur;
    next_after = SEG(s).uid;
}

/* ------------------------------------------------------------- service */
void app_save(void);                                        /* main.c */
void player_service(void)
{
    hw_service();
    if (!output_open) return;
    /* a few status lines in the log while TI-OS runs with the port held */
    static const uint16_t beat_at[] = {2000, 8000, 50000};
    if (!hw_irqs_are_off() && ua_kind() == UA_USB && live_beats < 3 && hw_ms() - live_last > beat_at[live_beats]) {
        char m[160];
        snprintf(m, sizeof m, "%lu ms on: task %lu rounds, longest gap %lu ms, buffer %lu ms, underruns %u, usb late %u, rescued %lu, queue +%u ms",
                 (unsigned long)(hw_ms() - live_last), (unsigned long)task_iters, (unsigned long)task_gap_max,
                 (unsigned long)((uint64_t)(r_wr - r_rd) * 1000 / (ua_rate() ? ua_rate() : 1)), underruns, ua_late(),
                 (unsigned long)rescues, lead_extra);
        ua_note(m);
        task_iters = task_gap_max = 0;
        live_last = hw_ms();
        if (!live_beats++) ua_status("live");
        save_log();
    }
    if (g_os_live && ospower_empty()) {             /* the last moment: the next start may be a cold one */
        player_release_output();
        app_save();
        toast("Paused: the battery is empty.");
        return;
    }
    if (lost_flag || port_gone()) {
        char m[120];
        snprintf(m, sizeof m, state == PS_PLAYING ? "Playback stopped: %s" : "%s", ua_error());
        if (!stream_lock()) return;
        /* A game with sound of its own has had the earphones: they are asked for again. (Not twice in a row.) */
        bool again = lost_flag && state == PS_PLAYING && ua_taken() && hw_ms() - opened_at > 5000;
        int at = player_queue_current();
        if (state == PS_PLAYING) state = PS_PAUSED;
        close_output();
        drop_decoders();
        lost_flag = false;
        if (again && at >= 0) {
            start_entry_locked(at, heard_pos, true);
            stream_unlock();
            return;
        }
        stream_unlock();
        idle_since = hw_ms();
        app_save();
        toast(m);
        return;
    }
    if (state == PS_PLAYING) {
        if (hw_irqs_are_off()) {
            /* TI-OS stopped: decode in small steps for up to 20 ms, feeding the device between steps */
            uint32_t t0 = hw_ms();
            do {
                uint32_t before = r_wr;
                decode_service(1024);
                pump();
                if (poll_hook) poll_hook();
                if (r_wr == before) break;
            } while (hw_ms() - t0 < 20);
        } else if (!task_alive) {
            /* no task of our own to do it: this may be called only a few times a
               second, so fill the buffer by time, up to 60 ms per call normally,
               200 ms when it is running low. */
            uint32_t t0 = hw_ms(), have = r_wr - r_rd;
            uint32_t cap = have < ua_rate() * 2u ? 200u : 60u;
            do {
                uint32_t before = r_wr;
                decode_service(2048);
                if (poll_hook) poll_hook();
                if (r_wr == before) break;
            } while (hw_ms() - t0 < cap);
            pump();
        }
        note_heard();
        if (ua_drained() && stream_lock()) {
            if (ua_drained()) after_the_last();     /* not if nTune's task has gone on meanwhile */
            stream_unlock();
        }
    } else if (hw_ms() - idle_since > (state == PS_STOPPED ? 30000u : pcfg.idle_close_s * 1000u)) {
        if (!stream_lock()) return;
        if (ua_running()) ua_stop();    /* keep the position, drop the stream */
        close_output();
        drop_decoders();
        stream_unlock();
        app_save();     /* TI-OS may sleep now, and after two days of that the calculator starts cold. While the port closes it still waits */
    }
}

void player_init(PlayerToast t, PlayerBusy b)
{
    toast_cb = t;
    busy_cb = b;
    rnd_state ^= hw_ms() * 2654435761u;
    if (!ring) ring = malloc(RINGF * 4);
    player_set_volume(pcfg.volume);
}

/* what a log needs to know about this calculator, once */
void player_log_setup(void)
{
    extern const char *g_charger_guard;
    char m[200];
    snprintf(m, sizeof m, "charger guard: %s; audio task: %s", g_charger_guard, task_state);
    ua_note(m);
    osptr_describe(m, sizeof m);
    ua_note(m);
}

void player_release_output(void)
{
    if (!output_open || !stream_lock()) return;
    if (state == PS_PLAYING) { ua_pause(); state = PS_PAUSED; }
    ua_stop();
    close_output();
    stream_unlock();
    idle_since = hw_ms();
}


/* Another program is about to be opened, a game perhaps, and nothing plays: the port is free for it, now. */
void player_make_way(void)
{
    if (state == PS_PLAYING || hw_irqs_are_off() || !stream_lock()) return;
    if (output_open) {
        ua_stop();
        close_output();
        idle_since = hw_ms();
    }
    drop_decoders();
    stream_unlock();
    for (uint32_t t0 = hw_ms(); leaving && hw_ms() - t0 < 1000;) ostask_sleep(1);
}

void player_shutdown(void)
{
    if (!stream_lock()) return;
    if (state == PS_PLAYING) state = PS_PAUSED;
    if (output_open) ua_stop();
    close_output();
    drop_decoders();
    stream_unlock();
}

/* ------------------------------------------------------------- transport */
PlayState player_state(void) { return state; }
uint32_t player_pos_ms(void) { return heard_pos > heard_dur && heard_dur ? heard_dur : heard_pos; }
uint32_t player_dur_ms(void) { return heard_dur; }

void player_play_index(int qi) { start_entry(qi, 0, true); }

void player_play_list(const int *tracks, int n, int start)
{
    if (n <= 0 || !stream_lock()) return;
    if (!q_reserve(n)) toast(DEC_NO_MEMORY);
    else {
        qn = n;
        for (int i = 0; i < n; ++i) { q[i].track = tracks[i]; q[i].uid = next_uid++; }
        number();
        if (start < 0 || start >= n) start = 0;
        if (pcfg.shuffle) {
            QEnt t = q[0]; q[0] = q[start]; q[start] = t;
            shuffle_from(1);
            start = 0;
        }
        start_entry_locked(start, 0, true);
    }
    stream_unlock();
}

bool player_queue_insert(const int *tracks, int n, bool next)
{
    if (n <= 0 || !stream_lock()) return false;
    note_heard();
    int at = next ? player_queue_current() + 1 : qn;
    bool ok = q_reserve(qn + n), first = !qn;
    if (!ok) toast(DEC_NO_MEMORY);
    else {
        memmove(q + at + n, q + at, sizeof(QEnt) * (size_t)(qn - at));
        for (int i = 0; i < n; ++i) q[at + i] = (QEnt){tracks[i], next_uid++, next_ord++};
        qn += n;
        if (first && state == PS_STOPPED) start_entry_locked(0, 0, false);
        else ahead_again();
    }
    stream_unlock();
    return ok;
}

void player_queue_remove(int qi)
{
    if (qi < 0 || qi >= qn || !stream_lock()) return;
    note_heard();
    bool current = q[qi].uid == heard_uid;
    memmove(q + qi, q + qi + 1, sizeof(QEnt) * (size_t)(qn - qi - 1));
    --qn;
    if (current) {
        if (qi < qn) start_entry_locked(qi, 0, state == PS_PLAYING);
        else {
            state = PS_STOPPED;
            if (output_open) ua_stop();
            ring_reset();
            drop_decoders();
            heard_uid = 0;
            heard_pos = heard_dur = 0;
            idle_since = hw_ms();
        }
    } else ahead_again();
    stream_unlock();
}

void player_queue_move(int qi, int delta)
{
    int to = qi + delta;
    if (qi < 0 || qi >= qn || to < 0 || to >= qn || !stream_lock()) return;
    QEnt t = q[qi];
    if (to > qi) memmove(q + qi, q + qi + 1, sizeof(QEnt) * (size_t)(to - qi));
    else memmove(q + to + 1, q + to, sizeof(QEnt) * (size_t)(qi - to));
    q[to] = t;
    ahead_again();
    stream_unlock();
}

void player_queue_clear(void)
{
    if (!stream_lock()) return;
    player_stop();
    qn = 0;
    next_ord = 0;
    heard_uid = 0;
    heard_pos = heard_dur = 0;
    fmt_line[0] = 0;
    stream_unlock();
}

void player_pause(void)
{
    if (state != PS_PLAYING || !stream_lock()) return;
    state = PS_PAUSED;
    if (output_open) ua_pause();
    stream_unlock();
    idle_since = hw_ms();
}

void player_play(void)
{
    if (state == PS_PLAYING) return;
    if (state == PS_PAUSED && output_open && ua_running() && ua_is_paused() && dec) {
        if (!stream_lock()) return;
        state = PS_PLAYING;
        if (buffered_ms() < 1000) first_audio();        /* paused right after a skip: like a start */
        bool ok = ua_resume();
        if (!ok) state = PS_PAUSED;
        stream_unlock();
        if (ok) return;
    }
    int i = player_queue_current();
    if (i < 0) i = 0;
    if (qn) start_entry(i, state == PS_PAUSED ? heard_pos : 0, true);
}

void player_toggle(void)
{
    if (state == PS_PLAYING) player_pause();
    else player_play();
}

void player_stop(void)
{
    if (!stream_lock()) return;
    state = PS_STOPPED;
    if (output_open) ua_stop();
    ring_reset();
    drop_decoders();
    stream_unlock();
    heard_pos = 0;
    idle_since = hw_ms();
}

void player_next(void)
{
    int i = player_queue_current();
    if (!qn) return;
    int n = i + 1;
    if (n >= qn) {
        if (pcfg.repeat != REP_ALL) { player_stop(); return; }
        n = 0;
    }
    start_entry(n, 0, state == PS_PLAYING);
}

void player_prev(void)
{
    int i = player_queue_current();
    if (!qn) return;
    bool play = state == PS_PLAYING;
    if (player_pos_ms() > 3000 || i <= 0) {
        if (i <= 0 && player_pos_ms() <= 3000 && pcfg.repeat == REP_ALL) i = qn - 1;
        start_entry(i < 0 ? 0 : i, 0, play);
        return;
    }
    start_entry(i - 1, 0, play);
}

void player_seek(uint32_t ms)
{
    int i = player_queue_current();
    if (i < 0) return;
    if (heard_dur && ms >= heard_dur) ms = heard_dur > 1000 ? heard_dur - 1000 : 0;
    start_entry(i, ms, state == PS_PLAYING);
}

void player_seek_rel(int ms)
{
    int64_t p = (int64_t)player_pos_ms() + ms;
    if (p < 0) p = 0;
    player_seek((uint32_t)p);
}

void player_set_shuffle(bool on)
{
    if (on == pcfg.shuffle || !stream_lock()) return;
    pcfg.shuffle = on;
    note_heard();
    int cur = player_queue_current();
    if (on) {
        number();
        if (cur > 0) { QEnt t = q[0]; q[0] = q[cur]; q[cur] = t; }
        shuffle_from(cur >= 0 ? 1 : 0);
    } else if (qn) qsort(q, (size_t)qn, sizeof *q, cmp_ord);    /* back to the order before, what has been added since at the end */
    ahead_again();
    stream_unlock();
}

void player_cycle_repeat(void)
{
    if (!stream_lock()) return;
    pcfg.repeat = (RepeatMode)((pcfg.repeat + 1) % 3);
    ahead_again();
    stream_unlock();
}

void player_set_volume(int v)
{
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    pcfg.volume = v;
    /* 0.4 dB per step: 100 = 0 dB, 60 = -16 dB, 1 = -40 dB, 0 = mute */
    gain_q15 = v ? (uint16_t)(32768.0f * powf(10.0f, (float)(v - 100) * 0.02f)) : 0;
}

/* ------------------------------------------------------------- state file */
/* the queue, the current song and the place in it, as text (malloc) */
char *player_state_text(size_t *len)
{
    size_t n = 40, k;
    for (int i = 0; i < qn; ++i) n += strlen(lib.tracks[q[i].track].path) + 32;
    char *b = malloc(n);
    if (!b) return NULL;
    k = (size_t)snprintf(b, n, "cur=%d\npos=%lu\n", player_queue_current(), (unsigned long)player_pos_ms());
    for (int i = 0; i < qn; ++i) {
        const Track *t = &lib.tracks[q[i].track];
        k += (size_t)snprintf(b + k, n - k, "q=%s\ns=%lu\n", t->path, (unsigned long)t->size);
        if (pcfg.shuffle) k += (size_t)snprintf(b + k, n - k, "o=%lu\n", (unsigned long)q[i].ord);
    }
    *len = k;
    return b;
}
void player_save_state(const char *path)
{
    size_t n;
    char *b = player_state_text(&n);
    if (b) player_write_later(path, b, n);
}
/* what still waits is written now (GUI side, when the files are about to be read) */
void player_flush_files(void)
{
    if (!stream_lock()) return;
    write_files();
    stream_unlock();
}

/* Songs that are not where they were are looked for by name and size: they have been moved. Of those that are nowhere nothing stays, and if
 * the current one is among them the next one takes its place. Changes TEXT. */
void player_load_text(char *text)
{
    int cur = -1, kept = -1, idx = -1, added = -1;
    bool ordered = false;
    uint32_t pos = 0;
    const char *gone = NULL;
    for (char *line = text, *next; line && *line; line = next) {
        if ((next = strchr(line, '\n'))) *next++ = 0;
        int t = -1;
        line[strcspn(line, "\r")] = 0;
        if (!strncmp(line, "cur=", 4)) cur = atoi(line + 4);
        else if (!strncmp(line, "pos=", 4)) pos = (uint32_t)strtoul(line + 4, NULL, 10);
        else if (!strncmp(line, "q=", 2)) {
            ++idx;
            t = library_find_path(line + 2);
            gone = t < 0 ? line + 2 : NULL;
        } else if (!strncmp(line, "s=", 2) && gone) {
            t = library_find_moved(gone, (uint32_t)strtoul(line + 2, NULL, 10));
            gone = NULL;
        } else if (!strncmp(line, "o=", 2) && added == idx && qn) {      /* its place without shuffle */
            q[qn - 1].ord = (uint32_t)strtoul(line + 2, NULL, 10);
            if (q[qn - 1].ord >= next_ord) next_ord = q[qn - 1].ord + 1;
            ordered = true;
        }
        if (t < 0 || !q_reserve(qn + 1)) continue;
        if (kept < 0 && cur >= 0 && idx >= cur) {
            kept = qn;
            if (idx != cur) pos = 0;
        }
        q[qn].track = t;
        q[qn].uid = next_uid++;
        q[qn].ord = next_ord++;
        ++qn;
        added = idx;
    }
    if (!ordered) number();
    if (kept >= 0) start_entry(kept, pos, false);
    else if (qn) start_entry(0, 0, false);
}

void player_load_state(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    char *b = n > 0 ? malloc((size_t)n + 1) : NULL;
    if (b) {
        fseek(f, 0, SEEK_SET);
        b[fread(b, 1, (size_t)n, f)] = 0;
    }
    fclose(f);
    if (b) player_load_text(b);
    free(b);
}
