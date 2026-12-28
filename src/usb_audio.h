/* USB audio output for the TI-Nspire CX II top port through a PASSIVE
 * USB-C -> mini-USB adapter (no OTG adapter), based on otgprobe:
 * VBUS on through GPIO 2, host role through HNP, then plain EHCI-style
 * isochronous OUT transfers, one packet per 1 ms frame.
 *
 * The whole session runs with CPU interrupts OFF (TI-OS frozen), exactly as
 * otgprobe did on hardware. Call hw_irq_off() before ua_open() and
 * hw_irq_on() after ua_close().
 *
 * There is also a "silent" output with the same interface, paced by the
 * 32 kHz timer, so the player works without a device (and in an emulator). */
#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint32_t serial;    /* which decoded segment this audio belongs to */
    uint32_t pos_ms;    /* segment position (ms) at the end of the packet */
} UaTag;

/* Fill `frames` stereo s16 frames at the device rate into lr[]. Return the
 * number produced; fewer than asked means end of stream. *tag describes
 * the position reached after these frames. */
typedef unsigned (*UaFill)(void *ctx, int16_t *lr, unsigned frames, UaTag *tag);

typedef enum { UA_NONE, UA_USB, UA_SILENT } UaKind;

typedef struct {
    char product[48];
    uint16_t vid, pid;
    unsigned uac, channels, bits, subslot, maxpkt, speed;
    unsigned nrates;
    uint32_t rates[8];          /* discrete rates (UAC1), or range lo/hi when range */
    bool range, uac2;
} UaInfo;

void ua_take_port(void);                     /* the interrupts off for ua_open_usb, at a moment that suits TI-OS */
bool ua_open_usb(char *err, unsigned errlen);     /* interrupts must be off */
bool ua_open_silent(void);
void ua_close(void);
void ua_close_begin(void);                   /* the same in two parts, for a task that has something better to do than wait: */
bool ua_close_step(void);                    /* call until it says true */
UaKind ua_kind(void);
const UaInfo *ua_info(void);
void ua_os_guard(bool on);                        /* shield the session from TI-OS cable handling */
void ua_os_guard_tick(void);
bool ua_guard_active(void);
void ua_guard_blocked(void);
void ua_log_irqs(const char *tag);
void ua_status(const char *tag);
void ua_note(const char *text);                   /* add a line to the log */
const char *ua_log(void);                         /* text log of the last bring-up */
void ua_save_log(const char *path);

uint32_t ua_rate(void);
bool ua_set_rate(uint32_t rate);   /* only while stopped; true if the device now runs at `rate` */
bool ua_supports_rate(uint32_t rate);

bool ua_start(void);               /* false: see ua_taken() */
bool ua_taken(void);               /* the stream was lost because another program has used the port: opened again it may go on */
void ua_stop(void);                /* drop queued audio, stop the schedule */
void ua_pause(void);               /* keep queued audio */
bool ua_resume(void);
bool ua_is_paused(void);
bool ua_present(void);
bool ua_still_at_hub(void);
/* Around calls from the display timer, whose stack is too small for the log. */
void ua_on_timer(bool yes);
bool ua_running(void);
/* Service the stream: retire played packets and queue new ones, lead_ms ahead at
 * most and no further than the avail frames fill() can give.
 * Returns false when the device is lost or the controller failed. */
bool ua_pump(UaFill fill, void *ctx, unsigned lead_ms, unsigned avail);
bool ua_drained(void);             /* fill reported the end and everything was played */
UaTag ua_now(void);                /* tag of the packet playing right now */
unsigned ua_queued_ms(void);
const char *ua_error(void);
unsigned ua_errors(void);
unsigned ua_late(void);
