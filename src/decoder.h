/* Streaming audio decoders: MP3 (libmad), FLAC (dr_flac), WAV (PCM), Ogg Vorbis
 * (Tremor, fixed point) and Opus (libopus fixed point + opusfile). Output is
 * interleaved stereo s16 at the file's own rate. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

/* FMT_OGG is what a file name says (.ogg .oga .opus); an open decoder reports FMT_VORBIS or FMT_OPUS */
typedef enum { FMT_UNKNOWN, FMT_MP3, FMT_FLAC, FMT_WAV, FMT_OGG, FMT_VORBIS, FMT_OPUS } AudioFormat;

typedef struct Decoder Decoder;

AudioFormat audio_format_of(const char *path);   /* from the file name (.mp3, .flac, .wav, optional .tns) */
Decoder *dec_open(const char *path, char *err, unsigned errlen);
#define DEC_NO_MEMORY "Not enough memory"                /* ERR then: not the file's fault */
void dec_close(Decoder *d);
unsigned dec_read(Decoder *d, int16_t *lr, unsigned frames);   /* 0 = end */
bool dec_seek(Decoder *d, uint32_t ms);
void dec_ahead(Decoder *d);                              /* it will be read from here on: a second or more of the file now */
uint32_t dec_rate(const Decoder *d);
uint32_t dec_duration_ms(const Decoder *d);   /* 0 if unknown */
uint32_t dec_pos_ms(const Decoder *d);
AudioFormat dec_format(const Decoder *d);
unsigned dec_bitrate_kbps(const Decoder *d);  /* average; 0 if not meaningful */
unsigned dec_bits(const Decoder *d);
unsigned dec_channels(const Decoder *d);
