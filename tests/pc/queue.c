/* queue ROUNDS SEED: nTune's player with songs and earphones that are not real, both exact to the sample. Whatever is done to the queue, and
 * however late: the song that is heard next is the one that the queue says is next, whole, and nothing of another one is heard before it.
 * Also: files with nothing in them, a whole album put into the queue, shuffle over a restart, full volume, and saving when it fails. */
#include <sys/stat.h>
#include "../../src/player.c"
#include <assert.h>
#include <unistd.h>

/* ------------------------------------------------------- what is around it */
static uint32_t clock_ms = 1000;
bool g_os_live; const char *g_charger_guard = ""; Library lib; volatile bool gfx_dummy;
uint32_t hw_ms(void) { return clock_ms; }
uint32_t hw_ticks(void) { return clock_ms << 5; }
void hw_service(void) {} bool hw_clock_check(void) { return true; } void hw_barrier(void) {} void hw_irq_on(void) {} void hw_irq_off(void) {}
bool hw_irqs_are_off(void) { return false; }
uint32_t hw_crit_enter(void) { return 0; } void hw_crit_exit(uint32_t s) { (void)s; }
bool ostask_start(void (*f)(void), const char **w) { (void)f; (void)w; return false; }
void ostask_start_feeder(void (*f)(void)) { (void)f; }
void ostask_sleep(unsigned t) { (void)t; } void ostask_give_way(bool y) { (void)y; }
unsigned native_heap_free(void) { return 25u << 20; }
bool ospower_empty(void) { return false; } void ospower_hold(bool y) { (void)y; }
void osptr_describe(char *b, size_t n) { if (n) *b = 0; }
void resident_wake(void) {} bool resident_ready(void) { return false; }
int resident_remove(const char *p) { (void)p; return -1; } int resident_rename(const char *a, const char *b) { (void)a; (void)b; return -1; }
int library_find_path(const char *p) { for (int i = 0; i < lib.ntracks; ++i) if (!strcmp(lib.tracks[i].path, p)) return i; return -1; }
int library_find_moved(const char *p, uint32_t s) { (void)p; (void)s; return -1; }
static int saves; void app_save(void) { ++saves; }
static char said[200]; static void say(const char *m) { snprintf(said, sizeof said, "%s", m); }

/* ------------------------------------------------------- songs: left is the song, right counts its frames */
typedef struct { uint32_t frames, rate; } Song;
#define SONGS 40
static Song song[SONGS]; static Track track[SONGS]; static char paths[SONGS][16]; static int opened, all_opened;
struct Decoder { int k; uint32_t at; };
static int16_t mark(uint32_t at) { return (int16_t)(at % 30011); }
Decoder *dec_open(const char *p, char *e, size_t n) { (void)e; (void)n; Decoder *d = calloc(1, sizeof *d); d->k = atoi(p + 1); ++opened; ++all_opened; return d; }
void dec_close(Decoder *d) { if (d) { --opened; free(d); } }
unsigned dec_read(Decoder *d, int16_t *lr, unsigned n)
{
    if (n > song[d->k].frames - d->at) n = song[d->k].frames - d->at;
    for (unsigned i = 0; i < n; ++i, ++d->at) { lr[2 * i] = (int16_t)(1000 + d->k); lr[2 * i + 1] = mark(d->at); }
    return n;
}
bool dec_seek(Decoder *d, uint32_t ms) { uint64_t f = (uint64_t)ms * song[d->k].rate / 1000; if (f > song[d->k].frames) return false; d->at = (uint32_t)f; return true; }
uint32_t dec_rate(const Decoder *d) { return song[d->k].rate; }
uint32_t dec_duration_ms(const Decoder *d) { return (uint32_t)((uint64_t)song[d->k].frames * 1000 / song[d->k].rate); }
uint32_t dec_pos_ms(const Decoder *d) { return (uint32_t)((uint64_t)d->at * 1000 / song[d->k].rate); }
unsigned dec_channels(const Decoder *d) { (void)d; return 2; } unsigned dec_bits(const Decoder *d) { return 16 + (unsigned)d->k; }
unsigned dec_bitrate_kbps(const Decoder *d) { (void)d; return 128; } AudioFormat dec_format(const Decoder *d) { (void)d; return FMT_WAV; }
void dec_ahead(Decoder *d) { (void)d; }

/* ------------------------------------------------------- earphones: a packet a millisecond, as usb_audio.c does it */
#define Q 1024u
static struct { bool open, running, paused, ending; uint32_t next, checked, end_next, rate, acc; UaTag tags[Q], now; int16_t pcm[Q][400]; unsigned n[Q]; } S;
static void heard(const int16_t *lr, unsigned n);
bool ua_open_silent(void) { memset(&S, 0, sizeof S); S.open = true; S.rate = 48000; return true; }
bool ua_open_usb(char *e, unsigned n) { (void)e; (void)n; return ua_open_silent(); }
void ua_take_port(void) {} void ua_close(void) { S.open = false; } void ua_close_begin(void) {} bool ua_close_step(void) { return true; }
UaKind ua_kind(void) { return S.open ? UA_SILENT : UA_NONE; } const UaInfo *ua_info(void) { static UaInfo i; return &i; }
void ua_os_guard(bool y) { (void)y; } void ua_os_guard_tick(void) {} void ua_status(const char *t) { (void)t; } void ua_note(const char *t) { (void)t; } void ua_save_log(const char *p) { (void)p; }
uint32_t ua_rate(void) { return S.rate; } bool ua_set_rate(uint32_t r) { assert(!S.running); S.rate = r; return true; }
bool ua_supports_rate(uint32_t r) { return r == 44100 || r == 48000; }
bool ua_start(void) { S.running = true; S.paused = S.ending = false; S.next = S.checked = S.acc = 0; S.now.serial = 0; return true; }
bool ua_taken(void) { return false; } void ua_stop(void) { S.running = false; } void ua_pause(void) { S.paused = true; } bool ua_resume(void) { S.paused = false; return true; }
bool ua_is_paused(void) { return S.paused; } bool ua_present(void) { return true; } void ua_on_timer(bool y) { (void)y; } bool ua_running(void) { return S.running; }
bool ua_drained(void) { return S.running && S.ending && S.checked >= S.end_next; } UaTag ua_now(void) { return S.now; }
unsigned ua_queued_ms(void) { return S.next - S.checked; } const char *ua_error(void) { return ""; } unsigned ua_errors(void) { return 0; } unsigned ua_late(void) { return 0; }
bool ua_pump(UaFill fill, void *ctx, unsigned lead, unsigned avail)
{
    if (!S.running || S.paused || S.ending) return true;
    while (S.next - S.checked < lead) {
        uint32_t acc = S.acc; S.acc += S.rate;
        unsigned f = S.acc / 1000; S.acc %= 1000;
        if (f > avail) { S.acc = acc; break; }
        avail -= f;
        UaTag t = S.tags[(S.next - 1) % Q];
        unsigned got = fill(ctx, S.pcm[S.next % Q], f, &t);
        S.n[S.next % Q] = got; S.tags[S.next % Q] = t;
        if (got < f) { S.ending = true; S.end_next = S.next + 1; }
        ++S.next;
        if (S.ending) break;
    }
    return true;
}
static void tick(void)                          /* a millisecond goes by */
{
    ++clock_ms;
    if (!S.running || S.paused) return;
    if (S.checked < S.next) { S.now = S.tags[S.checked % Q]; heard(S.pcm[S.checked % Q], S.n[S.checked % Q]); ++S.checked; }
}

/* ------------------------------------------------------- the listener */
static int cur = -1; static uint32_t at_frame, jumps, changes; static bool may_jump; static int want = -2; static char done_last[100];
static void bad(const char *what, int got) { printf("%s: song %d, frame %lu of %lu, then %d, wanted %d; after: %s\n", what, cur, (unsigned long)at_frame, cur >= 0 ? (unsigned long)song[cur].frames : 0, got, want, done_last); fflush(stdout); abort(); }
static void heard(const int16_t *lr, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) {
        int k = lr[2 * i] - 1000;
        if (lr[2 * i] == 0 && lr[2 * i + 1] == 0) bad("silence", -1);
        if (k == cur && at_frame < song[k].frames && lr[2 * i + 1] == mark(at_frame)) { ++at_frame; continue; }
        bool again = k == want && at_frame == song[cur].frames && lr[2 * i + 1] == 0;      /* repeat one */
        if (k == cur && may_jump && !again) {             /* started again from what was being heard: some packets are heard twice, none is left out */
            uint32_t b = at_frame; while (b && mark(b) != lr[2 * i + 1]) --b;
            if (mark(b) != lr[2 * i + 1] || at_frame - b > S.rate / 5) bad("a jump", k);
            at_frame = b + 1; may_jump = false; ++jumps; continue;
        }
        if (cur >= 0 && at_frame != song[cur].frames) bad("not to its end", k);
        if (want != -2 && k != want) bad("the wrong song", k);
        if (lr[2 * i + 1] != 0) bad("not from its start", k);
        cur = k; at_frame = 1; ++changes; want = -2;
    }
}
static int follows(void)                        /* what the queue says comes after the one that is heard; -1: nothing */
{
    for (int i = 0; i < qn; ++i) if (q[i].track == cur) {      /* (every song is in it once) */
        if (pcfg.repeat == REP_ONE) return cur;
        return i + 1 < qn ? q[i + 1].track : pcfg.repeat == REP_ALL ? q[0].track : -1;
    }
    return -1;
}
static void run(uint32_t ms) { for (uint32_t i = 0; i < ms; ++i) { tick(); if (i % 10 == 0) { want = cur >= 0 ? follows() : -2; player_service(); } } }
static uint32_t rs = 1; static uint32_t rn_(uint32_t n) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs % n; }
static void library(int n, bool mixed)
{
    for (int i = 0; i < n; ++i) {
        song[i].rate = mixed && rn_(2) ? 44100 : 48000; song[i].frames = song[i].rate / 1000 * (rn_(4) ? 6000 + rn_(4000) : 120 + rn_(900)) + rn_(40);
        snprintf(paths[i], sizeof paths[i], "/%d", i); track[i].path = track[i].title = paths[i]; track[i].dur_ms = 1; track[i].size = 7;
    }
    lib.tracks = track; lib.ntracks = n;
}
static void fresh(void) { player_stop(); player_queue_clear(); player_release_output(); pcfg.shuffle = false; pcfg.repeat = REP_OFF; cur = -1; want = -2; may_jump = false; }
static bool in_queue(int t) { for (int i = 0; i < qn; ++i) if (q[i].track == t) return true; return false; }
static bool is(const char *w) { char b[200] = ""; for (int i = 0; i < qn; ++i) { char c[2] = {(char)('A' + q[i].track), 0}; strcat(b, c); } if (strcmp(b, w)) printf("queue %s, not %s\n", b, w); return !strcmp(b, w); }
#define OK(x) do { if (!(x)) { printf("FAILED, line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static void one_round(void)
{
    static const char *const nm[] = {"insert next", "insert at the end", "remove", "move", "shuffle", "repeat", "pause and play"};
    library(8 + (int)rn_(8), rn_(2)); fresh();
    int ids[SONGS], n = 2 + (int)rn_(3); for (int i = 0; i < n; ++i) ids[i] = i;
    pcfg.lead_ms = rn_(2) ? 250 : 600;
    player_play_list(ids, n, 0); cur = -1; run(100);
    for (int e = 0; e < 12 && state == PS_PLAYING; ++e) {
        uint32_t left = (song[cur].frames - at_frame) / (song[cur].rate / 1000), t = rn_(3) ? rn_(5) ? rn_(1200) : rn_(40) : rn_(5000);
        run(left > t ? left - t : rn_(300));                /* near the end of the song, mostly */
        if (at_frame < 1500 || song[cur].frames - at_frame < 100) run(40);           /* nTune knows to 1024 frames where it is */
        if (state != PS_PLAYING || at_frame < 1500) break;
        int op = (int)rn_(7), a = (int)rn_((uint32_t)qn);
        snprintf(done_last, sizeof done_last, "%s, %lu ms before the end", nm[op], (unsigned long)((song[cur].frames - at_frame) / (song[cur].rate / 1000)));
        may_jump = true;
        if (op <= 1) {
            int k = 0, add[3]; for (int i = 0; i < lib.ntracks && k < 1 + (int)rn_(3); ++i) if (!in_queue(i)) add[k++] = i;
            player_queue_insert(add, k, op == 0);
        } else if (op == 2) { if (q[a].track != cur && qn > 1) player_queue_remove(a); }
        else if (op == 3) player_queue_move(a, rn_(2) ? 1 : -1);
        else if (op == 4) player_set_shuffle(!pcfg.shuffle);
        else if (op == 5) player_cycle_repeat();
        else { player_pause(); run(20); player_play(); }
        if (state == PS_PLAYING && player_track() != cur) bad("another song now", player_track());
        want = follows();
    }
    OK(opened <= 2);
}

int main(int argc, char **argv)
{
    int rounds = argc > 1 ? atoi(argv[1]) : 1000; rs = argc > 2 ? (uint32_t)strtoul(argv[2], NULL, 10) | 1 : 1;
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("queue, seed %lu\n", (unsigned long)rs);
    pcfg.output = OUT_SILENT; player_init(say, NULL); player_set_volume(100);
    OK(gain_q15 == 32768); int16_t x[2]; ring[0] = 32767; ring[1] = -32768; r_wr = 1; UaTag tg; pump_fill(NULL, x, 1, &tg); OK(x[0] == 32767 && x[1] == -32768); ring_reset();

    /* an album into an empty queue, and after a song */
    library(8, false); fresh(); int abc[] = {0, 1, 2}, de[] = {3, 4};
    player_queue_insert(abc, 3, true); OK(is("ABC") && player_queue_current() == 0);
    player_queue_insert(de, 2, true); OK(is("ADEBC"));
    fresh(); player_queue_insert(abc, 3, false); player_queue_insert(de, 2, false); OK(is("ABCDE"));

    /* shuffle, a restart, and back */
    for (int r = 0; r < 50; ++r) {
        fresh(); library(8, false); int all[] = {0, 1, 2, 3, 4, 5, 6}, h = 7; pcfg.shuffle = r & 1;
        player_queue_insert(all, 7, false); if (r & 1) { pcfg.shuffle = false; } player_set_shuffle(true);
        if (r % 3 == 0) player_queue_insert(&h, 1, true);
        size_t n; char *b = player_state_text(&n); OK(b && strlen(b) == n); player_queue_clear(); player_load_text(b); free(b);
        OK(qn == (r % 3 ? 7 : 8)); player_set_shuffle(false); OK(is(r % 3 ? "ABCDEFG" : "ABCDEFGH"));
    }

    /* nothing in the files */
    for (int rep = 0; rep < 3; ++rep) {
        library(4, false); fresh(); for (int i = 0; i < 4; ++i) song[i].frames = 0;
        int l[] = {0, 1, 2, 3}; pcfg.repeat = (RepeatMode)rep; all_opened = 0; said[0] = 0;
        player_play_list(l, 4, 0); for (int i = 0; i < 300; ++i) { tick(); player_service(); }
        OK(state == PS_STOPPED && all_opened < 12); if (rep) OK(!strcmp(said, "There is no music in these files"));
    }
    library(4, false); fresh(); song[0].frames = 0; song[1].frames = 200000; pcfg.repeat = REP_ALL; int l[] = {0, 1, 2}; player_play_list(l, 3, 0); for (int i = 0; i < 900; ++i) { tick(); if (i % 10 == 0) player_service(); } OK(state == PS_PLAYING && cur == 1);

    for (int i = 0; i < rounds; ++i) one_round();

    /* files */
    char dir[] = "/tmp/ntq.XXXXXX", p[128], f[128]; OK(mkdtemp(dir)); snprintf(p, sizeof p, "%s/state.tns", dir); keep_name(p, f);
#define HAS(P, T) ({ char b_[64] = ""; FILE *f_ = fopen(P, "rb"); size_t n_ = f_ ? fread(b_, 1, 63, f_) : 0; b_[n_] = 0; if (f_) fclose(f_); f_ && !strcmp(b_, T); })
    OK(keep_write(p, "one", 3) && HAS(p, "one") && access(f, F_OK)); OK(keep_write(p, "two!", 4) && HAS(p, "two!") && access(f, F_OK));
    FILE *g = fopen(f, "wb"); fputs("thr", g); fclose(g); keep_recover(p); OK(HAS(p, "two!") && access(f, F_OK));           /* switched off while writing */
    OK(!rename(p, f)); keep_recover(p); OK(HAS(p, "two!") && access(f, F_OK));                                              /* and between the two steps */
    OK(!mkdir(f, 0700)); OK(keep_write(p, "new", 3) && HAS(p, "new")); rmdir(f); unlink(p); rmdir(dir);                      /* no room for a second file */

    fresh(); player_shutdown();
    printf("%d rounds, %lu changes of song, %lu times started again: all right\n", rounds, (unsigned long)changes, (unsigned long)jumps);
    return 0;
}
