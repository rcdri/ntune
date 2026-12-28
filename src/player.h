#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef enum { PS_STOPPED, PS_PLAYING, PS_PAUSED } PlayState;
typedef enum { REP_OFF, REP_ALL, REP_ONE } RepeatMode;
typedef enum { OUT_USB, OUT_SILENT } OutputMode;

typedef struct {
    OutputMode output;
    int volume;            /* 0..100 */
    bool shuffle;
    RepeatMode repeat;
    unsigned lead_ms;      /* USB queue depth */
    bool match_rate;       /* switch the device to each track's sample rate */
    unsigned idle_close_s; /* release USB after this long paused */
} PlayerConfig;

extern PlayerConfig pcfg;

/* UI hooks: show a message / a blocking "connecting" screen */
typedef void (*PlayerToast)(const char *msg);
typedef void (*PlayerBusy)(const char *msg);
void player_init(PlayerToast toast, PlayerBusy busy);
void player_shutdown(void);
void player_start_task(void);             /* resident: start the audio task */
void player_set_idle_hook(void (*f)(void));   /* called by that task every tick, after its work */
void player_log_setup(void);              /* what nTune found on this calculator, into the USB log */
void player_make_way(void);
void player_release_output(void);       /* pause and give the USB port back to TI-OS */
void player_service(void);               /* GUI side: transitions, and decoding where there is no task */
void player_set_poll_hook(void (*f)(void));   /* stand-alone: called between decode steps */
void player_tick(void);                  /* nLayer's task, 10 times a second */
bool player_wants_events(void);
bool player_output_open(void);

/* queue (entries are library track ids) */
int player_queue_len(void);
int player_queue_track(int qi);
int player_queue_current(void);          /* index of the entry being heard, -1 if none */
void player_play_list(const int *tracks, int n, int start);
bool player_queue_insert(const int *tracks, int n, bool next);     /* after the current one, or at the end. False: no memory */
void player_queue_remove(int qi);
void player_queue_move(int qi, int delta);
void player_queue_clear(void);
void player_play_index(int qi);

/* transport */
void player_toggle(void);
void player_pause(void);
void player_play(void);
void player_stop(void);
void player_next(void);
void player_prev(void);
void player_seek(uint32_t ms);
void player_seek_rel(int ms);
void player_set_shuffle(bool on);
void player_cycle_repeat(void);
void player_set_volume(int v);

PlayState player_state(void);
int player_track(void);                  /* library id being heard, -1 */
bool player_loaded(void);                /* there is one (from any task) */
uint32_t player_pos_ms(void);
uint32_t player_dur_ms(void);
unsigned player_decode_load(unsigned *peak); /* % of real time spent decoding, last few s */
const char *player_format_line(void);
extern volatile bool player_song_missing;        /* a song could not be opened because there is no such file any more */
bool player_missing_wanted(void);                /* and it was to be played, just now */
void player_library_read(void);                  /* the library has just been read: songs that are not there are skipped */
const char *player_output_name(void);
bool player_output_is_usb(void);

/* deepen the USB queue to ~0.9 s while doing slow work (cover decoding) */
void player_boost_buffer(bool on);
void player_set_deep(bool on);              /* over TI-OS: keep the longest queue */
unsigned player_buffered_ms(void);

void player_save_state(const char *path);
char *player_state_text(size_t *len);     /* what is in that file; from malloc */
void player_write_later(const char *path, char *text, size_t n);   /* by nTune's own task, at a calm moment; takes TEXT */
void player_flush_files(void);            /* now */
bool player_port_leaving(void);           /* the port is not yet back with TI-OS */
unsigned player_decoded_ms(void);         /* how far ahead of the earphones */
/* Up to some seconds of work for nTune's own task, done below TI-OS's priority once enough music is decoded ahead.
 * The job asks player_breathe() every few ms: that keeps the music going, and says true when the job has to end at
 * once because the task is needed. false: there is no such task, or not now. */
bool player_background(void (*job)(void));
bool player_breathe(void);
void player_unwatched(bool yes);           /* TI-OS switches the display off, or on again */
void player_load_state(const char *path);
void player_load_text(char *text);
