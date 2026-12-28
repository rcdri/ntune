/* USB audio output. The bring-up sequence (PMU power, VBUS through GPIO 2,
 * HNP, port reset, enumeration, UAC1/UAC2 stream selection) and the iTD
 * stream format are based on otgprobe, which played audio on
 * real hardware through a passive adapter. What is new here is that the
 * stream is a non-blocking pump driven by the player's main loop, can be
 * stopped/restarted (pause, seek, skip), and can change the sample rate. */
/* The descriptors of transfers (Qtd, Qh, Itd, Sitd), qtd_init() and the layout of control and split transfers come from nMedia
 * (https://github.com/GigaZelensky/Nspire-MediaPlayer-Ndless, Copyright (C) 2026 GigaZelensky, GPL v3), modified. */
#include "usb_audio.h"
#include "hw.h"
#include "ostask.h"
#include <os.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

/* FOTG210 controller of the top (mini-USB) port */
#define USBB 0xB0000000u
#define U(o) R32(USBB + (o))
enum {
    CAPLEN = 0x000, USBCMD = 0x010, USBSTS = 0x014, USBINTR = 0x018, FRINDEX = 0x01C,
    PERIODIC = 0x024, ASYNCL = 0x028, PORTSC = 0x030, OTGCSR = 0x080, OTGISR = 0x084, OTGIER = 0x088,
    GIMR = 0x0C4, DEVCTRL = 0x100, PHYTMSR = 0x114, DMIGR2 = 0x13C, DIGR2 = 0x14C
};
#define CSR_B_BUS_REQ  (1u << 0)
#define CSR_B_HNP_EN   (1u << 1)
#define CSR_B_SESS_END (1u << 16)
#define CSR_B_SESS_VLD (1u << 17)
#define CSR_A_SESS_VLD (1u << 18)
#define CSR_A_VBUS_VLD (1u << 19)
#define CSR_ROLE_DEV   (1u << 20)
#define CSR_ID_B       (1u << 21)
#define CSR_SPEED(x)   (((x) >> 22) & 3u)
#define CSR_VBUS_ANY   (CSR_B_SESS_VLD | CSR_A_SESS_VLD | CSR_A_VBUS_VLD)
#define ISR_AVBUSERR   (1u << 5)
#define ISR_OVD        (1u << 10)
#define CMD_RUN  (1u << 0)
#define CMD_PSE  (1u << 4)
#define CMD_ASE  (1u << 5)
#define STS_HSE  (1u << 4)
#define STS_HALT (1u << 12)
#define STS_PSS  (1u << 14)
#define STS_ASS  (1u << 15)
#define PO_CONN  (1u << 0)
#define PO_CSC   (1u << 1)
#define PO_EN    (1u << 2)
#define PO_PEC   (1u << 3)
#define PO_RESET (1u << 8)

#define GPIO0_DIR 0x90000010u   /* 1 = input */
#define GPIO0_OUT 0x90000014u
#define VBUS_N    (1u << 2)     /* low = top port 5 V on */
#define CHG_OFF   (1u << 6)     /* high = charger disabled */

#define PMU_GATE   0x90140050u
#define PMU_USBPWR 0x90140008u
#define PMU_USBRDY 0x90140858u
#define GATE_USB   (1u << 5)
#define USB_POWER  0xC00u       /* in PMU_USBPWR: the controller is switched on */

unsigned ua_guard_blocks(void);
/* ------------------------------------------------------------------ log */
static char logbuf[24576];
static volatile size_t loglen;
/* from the GUI side, and nTune's tasks: a line is put together
 * on the caller's stack and added in one go */
static void lg(const char *fmt, ...)
{
    char b[240];
    int k = snprintf(b, sizeof b, "[%6lu] ", (unsigned long)hw_ms());
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b + k, sizeof b - 2 - (size_t)k, fmt, ap);
    va_end(ap);
    if (n > 0) k += n < (int)sizeof b - 3 - k ? n : (int)sizeof b - 3 - k;
    b[k++] = '\n';
    uint32_t c = hw_crit_enter();
    if (loglen + (size_t)k + 1 < sizeof logbuf) {
        memcpy(logbuf + loglen, b, (size_t)k);
        loglen += (size_t)k;
        logbuf[loglen] = 0;
    }
    hw_crit_exit(c);
}
const char *ua_log(void) { return logbuf; }
void ua_save_log(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fwrite(logbuf, 1, loglen, f);
    fclose(f);
}

/* ------------------------------------------------------------ state */
typedef struct { uint32_t next, alt, token, buffer[5]; } Qtd;
typedef struct { uint32_t next, info1, info2, current; Qtd overlay; uint32_t pad[4]; } Qh;
typedef struct { uint32_t next, transaction[8], buffer[7]; } Itd;
typedef struct { uint32_t next, endpoint, schedule, state, buffer[2], back, pad[9]; } Sitd;      /* as large as an Itd, and in its place */
typedef char sitd_fits[sizeof(Sitd) == sizeof(Itd) ? 1 : -1];

/* How a device is reached. A full-speed one behind a high-speed hub is spoken to through that hub's translator: hub and port are in tt. */
typedef struct { uint8_t addr, speed, mps, tt_hub, tt_port; } Route;

typedef struct {
    bool valid;
    uint8_t cfg, ac_if, iface, alt, proto, term, channels, subslot, bits, ep, sync, clock;
    uint16_t maxpkt;
    uint8_t feature;
    uint16_t mute, volume;       /* channel masks, bit 0 is master */
    unsigned nrates;
    uint32_t rates[8];
    bool range, fixed;
    int score;
} Stream;

#define RINGN 1024u
#define PKT 1024u
#define FLISTN 1024u

static struct {
    UaKind kind;
    /* saved hardware state */
    uint32_t gate, pm8;
    bool powered, regs_saved, host_started, polls_held;
    uint32_t s_csr, s_isr, s_digr2, s_poll;
    uint32_t s_cmd, s_intr, s_async, s_ier, s_gimr, s_phy, s_dmigr2, s_periodic;
    uint8_t s_dir, s_out;
    /* device */
    Stream st;
    UaInfo info;
    uint32_t rate;
    Route dev, hub;                     /* what control() talks to: the earphones, in the end; and the hub they are at, if any */
    uint8_t hub_port, next_addr;
    bool hub_seen, hub_full;            /* for the message: there is a hub, and something at it */
    uint32_t hub_looked;
    /* dma */
    uint8_t *ctl_raw, *iso_raw;
    Qh *qh;
    Qtd *qtd;
    uint8_t *setup_buf, *data_buf;
    uint32_t *flist;
    Itd *itds;
    uint8_t *pkts;
    /* stream */
    bool running, started, ending;
    uint32_t last_fr, last_ms, elapsed, next, checked, base, acc, end_next;
    uint32_t t0_ms;
    UaTag tags[RINGN];
    uint32_t txn[RINGN];                /* how long each packet is */
    bool paused;
    UaTag now;
    unsigned errors, late;
    const char *error, *lost;
    uint32_t list_reads, seen, odd;     /* how the controller shows our schedule; when it was last seen running, and since when it is not */
    bool taken;
} S;

static int16_t scratch[2 * 200];
static uint8_t cfgbuf[2048];

UaKind ua_kind(void) { return S.kind; }
const UaInfo *ua_info(void) { return &S.info; }
uint32_t ua_rate(void) { return S.rate; }
const char *ua_error(void) { return S.error ? S.error : ""; }
unsigned ua_errors(void) { return S.errors; }
unsigned ua_late(void) { return S.late; }
bool ua_running(void) { return S.running; }
UaTag ua_now(void) { return S.now; }

/* ------------------------------------------------------- controller utils */
static uint32_t usb_ungate(void)
{
    uint32_t saved = R32(PMU_GATE);
    if (saved & GATE_USB) { R32(PMU_GATE) = saved & ~GATE_USB; hw_barrier(); }
    for (unsigned polls = 0; polls < 200000u && (U(CAPLEN) & 0xffff00ffu) != 0x01000010u; ++polls) {}
    return saved;
}
static void usb_regate(uint32_t saved)
{
    if (saved & GATE_USB) { R32(PMU_GATE) = R32(PMU_GATE) | GATE_USB; hw_barrier(); }
}
static bool wait_reg(unsigned off, uint32_t mask, uint32_t value, uint32_t ms)
{
    uint32_t s = hw_ms();
    while ((U(off) & mask) != value) {
        hw_service();
        if (hw_ms() - s > ms) return false;
    }
    return true;
}
static void snap(const char *tag)
{
    lg("%s: otgcsr=%08lx otgisr=%08lx cmd=%08lx sts=%08lx port=%08lx phy=%08lx gpio0 dir=%02x out=%02x", tag,
       (unsigned long)U(OTGCSR), (unsigned long)U(OTGISR), (unsigned long)U(USBCMD), (unsigned long)U(USBSTS),
       (unsigned long)U(PORTSC), (unsigned long)U(PHYTMSR), R8(GPIO0_DIR), R8(GPIO0_OUT));
}
/* Poll for `ms` until `until` holds; false on over-current / VBUS error. */
static bool watch(uint32_t ms, bool (*until)(void))
{
    uint32_t s = hw_ms(), lc = U(OTGCSR);
    while (hw_ms() - s < ms) {
        hw_service();
        if (!hw_irqs_are_off() && ostask_available()) ostask_sleep(1);
        uint32_t c = U(OTGCSR), i = U(OTGISR);
        if (c != lc) { lg("  csr=%08lx isr=%08lx port=%08lx", (unsigned long)c, (unsigned long)i, (unsigned long)U(PORTSC)); lc = c; }
        if (i & (ISR_OVD | ISR_AVBUSERR)) {
            lg("  over-current / VBUS error (isr=%08lx)", (unsigned long)i);
            return false;
        }
        if (until && until()) return true;
    }
    return true;
}
static bool vbus_valid(void) { return (U(OTGCSR) & (CSR_B_SESS_VLD | CSR_A_VBUS_VLD)) != 0; }
static bool role_host(void) { return !(U(OTGCSR) & CSR_ROLE_DEV); }
static bool data_plus_high(void) { return (U(PORTSC) & (3u << 10)) == (2u << 10); }
static bool port_connected(void) { return (U(PORTSC) & PO_CONN) != 0; }
/* our 5 V has drained away: the port looks to TI-OS as it did before */
static bool port_at_rest(void) { return ((U(OTGCSR) ^ S.s_csr) & 0x3F0000u) == 0; }

/* A program that has used the port and just ended, or has come to an end it did not expect: its 5 V are still on, and look like a
 * computer's. True: so it was, and they are off now. */
static bool vbus_gone(void) { return !(U(OTGCSR) & CSR_VBUS_ANY); }
static bool clear_leftovers(void)
{
    if (vbus_gone() || (R8(GPIO0_DIR) & VBUS_N) || (R8(GPIO0_OUT) & VBUS_N)) return false;
    lg("another program has left its 5 V on");
    U(USBCMD) &= ~(CMD_ASE | CMD_PSE);
    U(USBCMD) &= ~CMD_RUN;
    wait_reg(USBSTS, STS_HALT, STS_HALT, 100);
    U(OTGCSR) = U(OTGCSR) & ~(CSR_B_BUS_REQ | CSR_B_HNP_EN);
    R8(GPIO0_OUT) = (uint8_t)(R8(GPIO0_OUT) | VBUS_N);
    watch(1000, vbus_gone);
    return true;
}

/* With nothing plugged in, TI-OS's USB driver looks at the port 2.7 times a
 * second (OS 6.4.0.74: the second timer of the 0x900C0000 block interrupts every
 * 12000 cycles of 32 kHz), and every fourth time it switches the controller off
 * for 75 ms. It must not find our own 5 V there: it takes that for a computer,
 * sets the controller up as a device, and 5 s later has the charger draw from
 * it, also when our session is over by then, and then for good. So these looks
 * stop while the port is ours and go on afterwards, with nothing changed. */
#define POLL_LOAD 0x900C0020u
#define POLL_CTL  0x900C0028u
#define POLL_CLR  0x900C002Cu
static void hold_polls(void)
{
    uint32_t c = R32(POLL_CTL);
    if ((c & 0xA0u) != 0xA0u) return;               /* not counting with interrupts: it is not looking */
    S.s_poll = c;
    R32(POLL_CTL) = c & ~0xA0u;
    R32(POLL_CLR) = 1;
    hw_barrier();
    S.polls_held = true;
}
static void resume_polls(void)
{
    if (!S.polls_held) return;
    S.polls_held = false;
    if ((R32(POLL_CTL) & 0xA0u) != 0) return;       /* TI-OS has started it itself */
    R32(POLL_LOAD) = R32(POLL_LOAD);                 /* a whole period from now */
    R32(POLL_CLR) = 1;
    R32(POLL_CTL) = S.s_poll;
    hw_barrier();
}

/* The interrupts go off for ua_open_usb, but not in the middle of one of those
 * 75 ms: TI-OS would switch the controller on again under our session, and we,
 * who found it off, would leave it off at the end. TI-OS would not notice and
 * never see a computer again. So the look that counts comes when TI-OS cannot
 * do anything any more; the one a tick earlier says that the controller has had
 * time to come up. */
void ua_take_port(void)
{
    bool live = !hw_irqs_are_off() && ostask_available(), before = false;
    for (uint32_t t0 = hw_ms();;) {
        hw_irq_off();
        bool on = (R32(PMU_USBPWR) & USB_POWER) == USB_POWER;
        if (!live || (on && before) || hw_ms() - t0 > 300) return;
        hw_irq_on();
        before = on;
        ostask_sleep(1);
    }
}

/* ------------------------------------------------------------- control */
static void qtd_init(Qtd *q, void *buffer, unsigned length, unsigned pid, unsigned toggle)
{
    memset(q, 0, sizeof *q);
    q->next = q->alt = 1;
    q->token = (length << 16) | (toggle << 31) | (3u << 10) | (pid << 8) | 0x80;
    uintptr_t a = (uintptr_t)buffer;
    q->buffer[0] = (uint32_t)a;
    for (unsigned i = 1; i < 5; ++i) q->buffer[i] = (uint32_t)((a + 4096 * i) & ~(uintptr_t)4095);
}

/* One control transfer (otgprobe / nMedia layout). IN data left in data_buf. */
static int control_once(uint8_t type, uint8_t req, uint16_t value, uint16_t index, const void *out, uint16_t length)
{
    bool input = (type & 0x80) != 0;
    if (length > 4096) length = 4096;
    uint8_t *sb = S.setup_buf, *db = S.data_buf;
    sb[0] = type; sb[1] = req;
    sb[2] = value & 0xFF; sb[3] = value >> 8;
    sb[4] = index & 0xFF; sb[5] = index >> 8;
    sb[6] = length & 0xFF; sb[7] = length >> 8;
    memset(db, 0, 4096);
    if (!input && length && out) memcpy(db, out, length);
    Qh *qh = S.qh;
    Qtd *qtd = S.qtd;
    memset(qh, 0, sizeof *qh);
    qtd_init(qtd, sb, 8, 2, 0);
    qtd_init(qtd + 1, db, length, input ? 1 : 0, 1);
    qtd_init(qtd + 2, db, 0, input ? 0 : 1, 1);
    qtd[0].next = (uint32_t)(uintptr_t)(qtd + (length ? 1 : 2));
    qtd[1].next = qtd[1].alt = (uint32_t)(uintptr_t)(qtd + 2);
    qh->next = (uint32_t)(uintptr_t)qh | 2;
    qh->info1 = S.dev.addr | ((uint32_t)S.dev.mps << 16) | (1u << 14) | (1u << 15) |
                (S.dev.speed == 2 ? 2u << 12 : (S.dev.speed == 1 ? 1u << 12 : 0u) | (1u << 27)) | (4u << 28);
    qh->info2 = (1u << 30) | (S.dev.tt_hub ? 1u << 11 : 0u) | ((uint32_t)S.dev.tt_hub << 16) | ((uint32_t)S.dev.tt_port << 23);
    qh->overlay.next = (uint32_t)(uintptr_t)qtd;
    qh->overlay.alt = 1;
    hw_dma_clean(sb, 4096 * 2);
    hw_dma_clean(qtd, 3 * sizeof(Qtd));
    hw_dma_clean(qh, sizeof *qh);
    U(ASYNCL) = (uint32_t)(uintptr_t)qh;
    U(USBCMD) = (U(USBCMD) & ~(CMD_ASE | (1u << 6))) | CMD_RUN | CMD_ASE;
    if (!wait_reg(USBSTS, STS_ASS, STS_ASS, 50)) {
        lg("  control %02x/%02x: async schedule did not start (sts=%08lx)", type, req, (unsigned long)U(USBSTS));
        return -1;
    }
    uint32_t s = hw_ms();
    int result = -1;
    for (;;) {
        hw_service();
        hw_dma_invalidate(qtd, 3 * sizeof(Qtd));
        uint32_t t2 = qtd[2].token;
        if (!(t2 & 0x80)) {
            if (!(t2 & 0x7c)) result = length ? (int)length - (int)((qtd[1].token >> 16) & 0x7fff) : 0;
            break;
        }
        if ((qtd[0].token | qtd[1].token) & 0x7c) break;
        if (hw_ms() - s > 500) break;
    }
    if (result < 0)
        lg("  control %02x/%02x val=%04x idx=%04x len=%u failed: q0=%08lx q1=%08lx q2=%08lx port=%08lx", type, req,
           value, index, length, (unsigned long)qtd[0].token, (unsigned long)qtd[1].token,
           (unsigned long)qtd[2].token, (unsigned long)U(PORTSC));
    U(USBCMD) &= ~CMD_ASE;
    wait_reg(USBSTS, STS_ASS, 0, 50);
    hw_dma_invalidate(db, 4096);
    return result;
}
static int control(uint8_t type, uint8_t req, uint16_t value, uint16_t index, const void *out, uint16_t length)
{
    int n = control_once(type, req, value, index, out, length);
    if (n < 0 && S.dev.tt_hub) {
        /* what was given up may still be in the hub's translator, which then takes nothing new: CLEAR_TT_BUFFER, both directions */
        Route dev = S.dev;
        S.dev = (Route){.addr = dev.tt_hub, .speed = 2, .mps = 64};
        control_once(0x23, 8, (uint16_t)(dev.addr << 4 | 0x8000u), 1, NULL, 0);
        control_once(0x23, 8, (uint16_t)(dev.addr << 4), 1, NULL, 0);
        S.dev = dev;
    }
    return n;
}
static int control_in(uint8_t type, uint8_t req, uint16_t value, uint16_t index, uint16_t length)
{
    return control(type, req, value, index, NULL, length);
}
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* ------------------------------------------------------- descriptor parse */
static bool fits_packet(const Stream *st, uint32_t rate)
{
    if (rate < 8000 || rate > 192000) return false;
    unsigned bytes = (rate + 999) / 1000 * st->channels * st->subslot;
    return bytes <= st->maxpkt && bytes <= PKT;
}

/* AB13X adapters have separate playback and microphone feature units.
 * Follow the OUT stream's terminal link, independent of interface order,
 * product string and the IDs assigned by a particular firmware. */
static void uac1_feature(const uint8_t *d, int n, Stream *st)
{
    bool ac = false, playback = false;
    if (!st->term) return;
    for (int i = 0; i + 1 < n;) {
        const uint8_t *e = d + i;
        int len = e[0];
        if (len < 2 || len > n - i) break;
        i += len;
        if (e[1] == 4) {
            ac = len >= 9 && e[2] == st->ac_if && e[5] == 1 && e[6] == 1 && e[7] == 0;
            continue;
        }
        if (!ac || e[1] != 0x24 || len < 8) continue;
        if (e[2] == 2 && e[3] == st->term && e[4] == 1 && e[5] == 1)
            playback = true;           /* USB streaming input terminal */
        if (e[2] != 6 || !e[3] || e[4] != st->term || !e[5]) continue;
        st->feature = e[3];
        st->mute = st->volume = 0;
        for (unsigned ch = 0; ch <= st->channels && 7 + (ch + 1) * e[5] <= (unsigned)len; ++ch) {
            uint8_t controls = e[6 + ch * e[5]];
            if (controls & 1) st->mute |= 1u << ch;
            if (controls & 2) st->volume |= 1u << ch;
        }
    }
    if (!playback) st->feature = 0;
}

static void parse_config(const uint8_t *d, int n, Stream *best)
{
    bool selected = false, pcm = false;
    uint8_t clocks[8], nclocks = 0, term_id[8], term_clk[8], nterms = 0;
    int ifclass = -1, ifsub = 0, ifproto = 0, ifnum = 0, ifalt = 0, ac_if = 0;
    Stream cur;
    memset(&cur, 0, sizeof cur);
    for (int i = 0; i + 1 < n;) {
        int len = d[i], typ = d[i + 1];
        if (len < 2 || i + len > n) break;
        const uint8_t *e = d + i;
        if (typ == 4 && len >= 9) {
            ifnum = e[2]; ifalt = e[3]; ifclass = e[5]; ifsub = e[6]; ifproto = e[7];
            if (ifclass == 1 && ifsub == 1) ac_if = ifnum;
            memset(&cur, 0, sizeof cur);
            pcm = false;
            cur.cfg = d[5]; cur.ac_if = (uint8_t)ac_if; cur.iface = (uint8_t)ifnum; cur.alt = (uint8_t)ifalt;
            cur.proto = (uint8_t)ifproto;
        } else if (typ == 0x24 && len >= 3 && ifclass == 1 && ifsub == 1 && ifproto == 0x20) {
            if (e[2] == 0x0A && len >= 4 && nclocks < 8) clocks[nclocks++] = e[3];
            if (e[2] == 0x02 && len >= 8 && nterms < 8) { term_id[nterms] = e[3]; term_clk[nterms++] = e[7]; }
        } else if (typ == 0x24 && len >= 3 && ifclass == 1 && ifsub == 2) {
            if (ifproto == 0x20) {
                if (e[2] == 1 && len >= 11) { cur.term = e[3]; cur.channels = e[10]; }
                if (e[2] == 2 && len >= 6) { cur.subslot = e[4]; cur.bits = e[5]; }
            } else {
                if (e[2] == 1 && len >= 7) {
                    cur.term = e[3];
                    pcm = e[5] == 1 && e[6] == 0;
                }
                if (e[2] == 2 && len >= 8 && e[3] == 1) {
                    cur.channels = e[4]; cur.subslot = e[5]; cur.bits = e[6];
                    unsigned k = e[7];
                    cur.fixed = k == 1 && len >= 11;
                    if (k == 0 && len >= 14) {
                        cur.range = true;
                        cur.rates[0] = e[8] | e[9] << 8 | (uint32_t)e[10] << 16;
                        cur.rates[1] = e[11] | e[12] << 8 | (uint32_t)e[13] << 16;
                        cur.fixed = cur.rates[0] == cur.rates[1];
                    }
                    for (unsigned j = 0; j < k && cur.nrates < 8 && 8 + 3 * (int)j + 2 < len; ++j)
                        cur.rates[cur.nrates++] = e[8 + 3 * j] | e[9 + 3 * j] << 8 | (uint32_t)e[10 + 3 * j] << 16;
                }
            }
        } else if (typ == 5 && len >= 7 && ifclass == 1 && ifsub == 2 && ifalt > 0) {
            if (!(e[2] & 0x80) && (e[3] & 3) == 1 && !cur.ep) {
                cur.ep = e[2]; cur.sync = (e[3] >> 2) & 3; cur.maxpkt = (uint16_t)((e[4] | e[5] << 8) & 0x7ff);
                cur.clock = nclocks ? clocks[0] : 0;
                for (unsigned t = 0; t < nterms; ++t)
                    if (term_id[t] == cur.term)
                        for (unsigned c = 0; c < nclocks; ++c)
                            if (clocks[c] == term_clk[t]) cur.clock = clocks[c];
                cur.valid = cur.channels >= 1 && cur.channels <= 8 && cur.subslot >= 2 && cur.subslot <= 4 &&
                            (ifproto == 0x20 || (ifproto == 0 && pcm));
                cur.score = (cur.subslot == 2 ? 8 : 0) + (cur.channels == 2 ? 4 : cur.channels == 1 ? 2 : 0) +
                            (ifproto == 0 ? 1 : 0);
                if (cur.valid && ifproto == 0 && cur.nrates) {
                    unsigned count = 0;
                    for (unsigned j = 0; j < cur.nrates; ++j)
                        if (fits_packet(&cur, cur.rates[j])) cur.rates[count++] = cur.rates[j];
                    cur.nrates = count;
                    if (!count) cur.valid = false;
                }
                lg("  cfg %u if %u alt %u: UAC%c OUT ep %02x maxpkt %u sync %u, %u ch, %u-byte/%u-bit%s", cur.cfg,
                   cur.iface, cur.alt, ifproto == 0x20 ? '2' : '1', cur.ep, cur.maxpkt, cur.sync, cur.channels,
                   cur.subslot, cur.bits, cur.valid ? "" : " (unusable)");
                if (cur.valid && (!best->valid || cur.score > best->score)) {
                    *best = cur;
                    selected = true;
                }
            }
        }
        i += len;
    }
    if (selected && best->proto == 0) uac1_feature(d, n, best);
}

/* ------------------------------------------------------------ restore */
/* What the controller works on is given back to TI-OS only once it has stopped. */
static void *kept_ctl, *kept_iso;
static void *kept_or_new(void **kept, size_t size)
{
    void *p = *kept;
    *kept = NULL;
    return p ? p : malloc(size);
}

static bool stopped;                    /* the controller has said so */
static uint32_t left_at;
static bool left;                       /* 5 V are off, the port is not yet back with TI-OS */
static void restore_begin(void)
{
    stopped = left = true;
    lg("restore");
    if (S.iso_raw) {
        U(USBCMD) &= ~CMD_PSE;
        wait_reg(USBSTS, STS_PSS, 0, 30);
    }
    if (S.regs_saved) {
        if (S.host_started) {
            U(USBCMD) &= ~(CMD_ASE | CMD_PSE);
            wait_reg(USBSTS, STS_ASS, 0, 30);
            U(USBCMD) &= ~CMD_RUN;
            stopped = wait_reg(USBSTS, STS_HALT, STS_HALT, 100);
        }
        U(PERIODIC) = S.s_periodic;
        U(ASYNCL) = S.s_async;
        U(OTGCSR) = U(OTGCSR) & ~(CSR_B_BUS_REQ | CSR_B_HNP_EN);
        /* 5 V off like TI_JUNGO_USB_os_turn_vbus_off(0), then GPIO 2 back to
         * how TI-OS left it */
        R8(GPIO0_OUT) = (uint8_t)(R8(GPIO0_OUT) | VBUS_N);
        if (S.s_dir & VBUS_N) {
            R8(GPIO0_DIR) = (uint8_t)(R8(GPIO0_DIR) | VBUS_N);
            R8(GPIO0_OUT) = (uint8_t)((R8(GPIO0_OUT) & ~VBUS_N) | (S.s_out & VBUS_N));
        }
    }
    left_at = hw_ms();
}
/* once port_at_rest() or after 0.8 s */
static void restore_end(void)
{
    left = false;
    if (S.regs_saved) {
        /* what the session left behind for TI-OS's interrupt handlers */
        U(PORTSC) = U(PORTSC) & ~PO_EN;             /* writes back, and so clears, its two change bits */
        U(USBSTS) = 0x3Fu;
        U(OTGISR) = U(OTGISR) & ~S.s_isr;
        U(DIGR2) = U(DIGR2) & ~S.s_digr2;
        U(PHYTMSR) = S.s_phy;
        U(DMIGR2) = S.s_dmigr2;
        U(USBCMD) = S.s_cmd;
        U(USBINTR) = S.s_intr;
        U(OTGIER) = S.s_ier;
        U(GIMR) = S.s_gimr;
        snap("end");
    }
    if (S.powered) {
        R32(PMU_USBPWR) = R32(PMU_USBPWR) & ~0xC00u;
        R32(PMU_USBPWR) = R32(PMU_USBPWR) | (1u << 24);
        hw_barrier();
        lg("powered down again: pmu08=%08lx", (unsigned long)R32(PMU_USBPWR));
    }
    usb_regate(S.gate);
    if (stopped) {
        free(S.ctl_raw);
        free(S.iso_raw);
    } else {
        lg("the controller did not say that it has stopped: its memory is kept for the next session");
        kept_ctl = S.ctl_raw;
        kept_iso = S.iso_raw;
    }
    S.ctl_raw = S.iso_raw = NULL;
    S.regs_saved = S.host_started = S.powered = false;
    resume_polls();
}
static void restore_all(void)
{
    restore_begin();
    /* (not with watch(): on some CX IIs the controller calls it an error when our own 5 V go away, and they are still draining then) */
    while (S.regs_saved && !port_at_rest() && hw_ms() - left_at < 800) {
        hw_service();
        if (!hw_irqs_are_off() && ostask_available()) ostask_sleep(1);
    }
    restore_end();
}

/* nTune controls the level in software. Leave finite device gain alone.
 * Some adapters power up muted or at UAC1 silence (0x8000). Only attempt
 * changes to readable playback controls. A stall need not stop playback. */
static int uac1_volume(uint16_t idx, uint16_t selector, uint8_t req)
{
    if (control_in(0xa1, req, selector, idx, 2) != 2) return 32768;
    return (int16_t)(S.data_buf[0] | S.data_buf[1] << 8);
}

static void uac1_playback(void)
{
    if (!S.st.feature) return;
    uint16_t idx = (uint16_t)(S.st.feature << 8 | S.st.ac_if);
    lg("uac1 playback unit %u, mute mask %x, volume mask %x", S.st.feature, S.st.mute, S.st.volume);
    for (unsigned ch = 0; ch <= S.st.channels; ++ch) {
        uint16_t vol = (uint16_t)(0x200 | ch), mute = (uint16_t)(0x100 | ch);
        if ((S.st.volume & (1u << ch)) && uac1_volume(idx, vol, 0x81) == -32768) {
            int lo = uac1_volume(idx, vol, 0x82), hi = uac1_volume(idx, vol, 0x83);
            int step = uac1_volume(idx, vol, 0x84);
            int target = hi < -12 * 256 ? hi : -12 * 256;
            if (lo <= target && hi < 32768 && step > 0 && step < 32768) {
                int gain = lo + (target - lo) / step * step;
                uint8_t data[2] = {(uint8_t)gain, (uint8_t)((uint16_t)gain >> 8)};
                control(0x21, 1, vol, idx, data, 2);
            }
        }
        if ((S.st.mute & (1u << ch)) && control_in(0xa1, 0x81, mute, idx, 1) == 1 && S.data_buf[0] == 1) {
            uint8_t off = 0;
            control(0x21, 1, mute, idx, &off, 1);
        }
    }
}

/* ------------------------------------------------------------ rates */
static bool uac2_get_rate(uint32_t *rate)
{
    uint16_t idx = (uint16_t)((S.st.clock << 8) | S.st.ac_if);
    if (control_in(0xA1, 1, 0x0100, idx, 4) != 4) return false;
    *rate = le32(S.data_buf);
    return true;
}
static void uac2_get_ranges(void)
{
    uint16_t idx = (uint16_t)((S.st.clock << 8) | S.st.ac_if);
    if (control_in(0xA1, 2, 0x0100, idx, 2) != 2) return;
    unsigned n = S.data_buf[0] | S.data_buf[1] << 8;
    if (!n || n > 32) return;
    int got = control_in(0xA1, 2, 0x0100, idx, (uint16_t)(2 + 12 * n));
    if (got < 14) return;
    S.info.nrates = 0;
    for (unsigned i = 0; i < n && 2 + 12 * (int)i + 12 <= got; ++i) {
        uint32_t lo = le32(S.data_buf + 2 + 12 * i), hi = le32(S.data_buf + 6 + 12 * i);
        lg("  clock range %lu..%lu", (unsigned long)lo, (unsigned long)hi);
        if (lo == hi) {
            if (S.info.nrates < 6) S.info.rates[S.info.nrates++] = lo;          /* the last two are a range */
        } else if (!S.info.range) {
            S.info.range = true;
            S.info.rates[6] = lo;
            S.info.rates[7] = hi;
        }
    }
}

bool ua_supports_rate(uint32_t rate)
{
    if (S.kind == UA_SILENT) return rate >= 8000 && rate <= 192000;
    if (S.kind != UA_USB || !fits_packet(&S.st, rate)) return false;
    for (unsigned i = 0; i < S.info.nrates && i < 8; ++i)
        if (S.info.rates[i] == rate) return true;
    if (S.info.range) {
        uint32_t lo = S.info.uac2 ? S.info.rates[6] : S.info.rates[0];
        uint32_t hi = S.info.uac2 ? S.info.rates[7] : S.info.rates[1];
        return rate >= lo && rate <= hi;
    }
    return false;
}

static bool usb_apply_rate(uint32_t rate)
{
    if (!fits_packet(&S.st, rate)) return false;
    if (S.st.proto == 0x20) {
        uint16_t idx = (uint16_t)((S.st.clock << 8) | S.st.ac_if);
        uint8_t want[4] = {(uint8_t)rate, (uint8_t)(rate >> 8), (uint8_t)(rate >> 16), 0};
        control(0x01, 11, 0, S.st.iface, NULL, 0);           /* alt 0 while the clock changes */
        int w = control(0x21, 1, 0x0100, idx, want, 4);
        uint32_t now = 0;
        bool ok = uac2_get_rate(&now) && now == rate;
        control(0x01, 11, S.st.alt, S.st.iface, NULL, 0);
        lg("uac2 set %lu: %s, now %lu", (unsigned long)rate, w < 0 ? "refused" : "ok", (unsigned long)now);
        if (ok) S.rate = rate;
        else if (now >= 8000) S.rate = now;
        return ok;
    }
    if (S.st.fixed) {
        if (S.st.rates[0] != rate) return false;
        S.rate = rate;
        return true;
    }
    uint8_t want[3] = {(uint8_t)rate, (uint8_t)(rate >> 8), (uint8_t)(rate >> 16)};
    int w = control(0x22, 1, 0x0100, S.st.ep, want, 3);
    lg("uac1 endpoint rate %lu: %s", (unsigned long)rate, w == 3 ? "ok" : "refused");
    if (w != 3) return false;
    S.rate = rate;
    return true;
}

static bool uac1_open_rate(void)
{
    uint32_t want = 48000;
    if (ua_supports_rate(44100)) want = 44100;
    else if (!ua_supports_rate(48000) && (S.st.nrates || S.st.range)) want = S.st.rates[0];
    if (usb_apply_rate(want)) return true;

    /* A multirate adapter may refuse SET_CUR. Resample to the actual
     * clock instead of claiming the requested rate. */
    if (control_in(0xa2, 0x81, 0x0100, S.st.ep, 3) == 3) {
        uint32_t now = S.data_buf[0] | S.data_buf[1] << 8 | (uint32_t)S.data_buf[2] << 16;
        if (ua_supports_rate(now)) {
            S.rate = now;
            return true;
        }
    }
    return want != 48000 && ua_supports_rate(48000) && usb_apply_rate(48000);
}

bool ua_set_rate(uint32_t rate)
{
    if (S.running) return false;
    if (S.kind == UA_SILENT) { S.rate = rate; return true; }
    if (S.kind != UA_USB || !ua_supports_rate(rate)) return false;
    if (rate == S.rate) return true;
    return usb_apply_rate(rate);
}

/* ------------------------------------------------------------ open */
static bool fail(char *err, unsigned errlen, const char *msg)
{
    lg("FAILED: %s", msg);
    snprintf(err, errlen, "%s", msg);
    restore_all();
    S.kind = UA_NONE;
    return false;
}

/* ------------------------------------------------------------ hubs */
#define HUB_DEPTH 4             /* hubs one behind the other: a dock often has two */
#define PORT_CONN  0x0001u
#define PORT_ON    0x0002u
#define PORT_LOW   0x0200u
#define PORT_HIGH  0x0400u
#define PORT_WAS_RESET (0x10u << 16)
static bool hub_port(unsigned port, uint32_t *status)
{
    if (control_in(0xA3, 0, 0, (uint16_t)port, 4) != 4) return false;
    *status = le32(S.data_buf);
    return true;
}
static bool hub_set(unsigned port, unsigned feature) { return control(0x23, 3, (uint16_t)feature, (uint16_t)port, NULL, 0) >= 0; }
static bool hub_clear(unsigned port, unsigned feature) { return control(0x23, 1, (uint16_t)feature, (uint16_t)port, NULL, 0) >= 0; }

static const char *look_at(Stream *best, unsigned depth);
/* S.dev is a hub with an address: is there sound behind it? If so S.dev is what makes it, and *best how. */
static bool look_behind(uint8_t cfg, Stream *best, unsigned depth)
{
    Route hub = S.dev;
    S.hub_seen = true;
    if (control(0x00, 9, cfg, 0, NULL, 0) < 0) return false;
    if (control_in(0xA0, 6, 0x2900, 0, 15) < 7) return false;
    unsigned ports = S.data_buf[2], good = S.data_buf[5] * 2u;
    lg("hub at address %u: %u ports, on after %u ms", hub.addr, ports, good);
    if (ports > 15) ports = 15;
    for (unsigned p = 1; p <= ports; ++p) hub_set(p, 8);                /* PORT_POWER */
    hw_wait_ms(good > 100 ? good : 100);
    uint32_t tried = 0;
    /* what is built in may take its time to show up */
    for (uint32_t t0 = hw_ms(); hw_ms() - t0 < 1000; hw_wait_ms(50)) {
        for (unsigned p = 1; p <= ports; ++p) {
            uint32_t st, now;
            if ((tried & (1u << p)) || S.next_addr > 100) continue;
            if (!hub_port(p, &st)) return false;                        /* (S.dev is the hub here) */
            if (!(st & PORT_CONN)) continue;
            tried |= 1u << p;
            S.hub_full = true;
            hw_wait_ms(100);                                            /* it is being pushed in, maybe */
            hub_clear(p, 16);                                           /* C_PORT_CONNECTION */
            if (!hub_set(p, 4)) continue;                               /* PORT_RESET */
            now = 0;
            for (uint32_t t1 = hw_ms(); hw_ms() - t1 < 500 && !(now & PORT_WAS_RESET); hw_wait_ms(10))
                if (!hub_port(p, &now)) return false;
            hub_clear(p, 20);                                           /* C_PORT_RESET */
            hw_wait_ms(20);
            lg("hub %u port %u: %08lx, then %08lx", hub.addr, p, (unsigned long)st, (unsigned long)now);
            if ((now & (PORT_CONN | PORT_ON)) != (PORT_CONN | PORT_ON)) continue;
            if (now & PORT_LOW) { hub_clear(p, 1); continue; }          /* a keyboard, a mouse: low speed knows no sound */
            S.dev = (Route){.speed = now & PORT_HIGH ? 2 : 0};
            if (S.dev.speed != 2) {
                S.dev.tt_hub = hub.speed == 2 ? hub.addr : hub.tt_hub;
                S.dev.tt_port = hub.speed == 2 ? (uint8_t)p : hub.tt_port;
            }
            const char *why = look_at(best, depth + 1);
            if (best->valid) {
                if (!S.hub_port) { S.hub = hub; S.hub_port = (uint8_t)p; }
                return true;
            }
            lg("hub %u port %u: %s", hub.addr, p, why);
            bool nameless = !S.dev.addr;
            S.dev = hub;
            if (nameless) hub_clear(p, 1);                              /* PORT_ENABLE off: address 0 is for the next one */
        }
    }
    return false;
}
/* are they still at their hub? The port of the calculator does not say so. (Not from the display timer.) */
static bool at_hub(void)
{
    if (!S.hub_port || hw_ms() - S.hub_looked < 1000) return true;
    Route dev = S.dev;
    uint32_t st;
    S.dev = S.hub;
    bool ok = hub_port(S.hub_port, &st) || hub_port(S.hub_port, &st);
    S.dev = dev;
    S.hub_looked = hw_ms();
    if (ok && (st & (PORT_CONN | PORT_ON)) == (PORT_CONN | PORT_ON)) return true;
    lg("hub port %u: %08lx", S.hub_port, ok ? (unsigned long)st : 0xffffffffUL);
    return false;
}

/* A device that has just been reset, at address 0: S.dev says how to reach it. It gets an address; *best is valid afterwards if there is
 * sound in it, or behind it. Otherwise: why not. */
static const char *look_at(Stream *best, unsigned depth)
{
    S.dev.addr = 0;
    S.info.speed = S.dev.speed;
    S.info.product[0] = 0;
    S.dev.mps = S.dev.speed == 2 ? 64 : 8;
    int n = control_in(0x80, 6, 0x0100, 0, 8);
    if (n < 8) return "The USB device did not answer (device descriptor)";
    S.dev.mps = S.data_buf[7] ? S.data_buf[7] : S.dev.mps;
    n = control_in(0x80, 6, 0x0100, 0, 18);
    if (n < 18) return "The USB device did not answer (device descriptor)";
    uint8_t dev[18];
    memcpy(dev, S.data_buf, 18);
    S.info.vid = (uint16_t)(dev[8] | dev[9] << 8);
    S.info.pid = (uint16_t)(dev[10] | dev[11] << 8);
    lg("device: usb %x.%02x vid=%04x pid=%04x configs=%u class=%u speed=%u tt=%u/%u", dev[3], dev[2], S.info.vid, S.info.pid, dev[17],
       dev[4], S.dev.speed, S.dev.tt_hub, S.dev.tt_port);
    if (dev[15]) {
        n = control_in(0x80, 6, (uint16_t)(0x0300 | dev[15]), 0x0409, 255);
        if (n > 2) {
            unsigned k = 0;
            for (int i = 2; i + 1 < n && k + 1 < sizeof S.info.product; i += 2)
                S.info.product[k++] = S.data_buf[i + 1] ? '?' : (char)S.data_buf[i];
            S.info.product[k] = 0;
            lg("product: \"%s\"", S.info.product);
        }
    }
    if (!S.info.product[0]) snprintf(S.info.product, sizeof S.info.product, "USB audio %04x:%04x", S.info.vid, S.info.pid);
    uint8_t addr = ++S.next_addr;
    if (control(0x00, 5, addr, 0, NULL, 0) < 0) return "SET_ADDRESS failed";
    hw_wait_ms(10);
    S.dev.addr = addr;

    uint8_t first = 1;
    for (unsigned c = 0; c < dev[17] && c < 4; ++c) {
        n = control_in(0x80, 6, (uint16_t)(0x0200 | c), 0, 9);
        if (n < 9) continue;
        unsigned total = (unsigned)(S.data_buf[2] | S.data_buf[3] << 8);
        if (total > sizeof cfgbuf) total = sizeof cfgbuf;
        n = control_in(0x80, 6, (uint16_t)(0x0200 | c), 0, (uint16_t)total);
        if (n < 9) continue;
        memcpy(cfgbuf, S.data_buf, (size_t)n);
        if (!c) first = cfgbuf[5];
        lg("configuration %u: value %u, %d bytes", c, cfgbuf[5], n);
        parse_config(cfgbuf, n, best);
    }
    if (best->valid) return NULL;
    if (dev[4] == 9 && depth < HUB_DEPTH && look_behind(first, best, depth)) return NULL;
    if (S.hub_seen && !depth)
        return S.hub_full ? "Nothing at the USB hub has a usable audio output" : "There is nothing plugged into the USB hub";
    return "This USB device has no usable audio output";
}

static bool enumerate(char *err, unsigned errlen)
{
    Stream best;
    memset(&best, 0, sizeof best);
    S.dev = (Route){.speed = (uint8_t)CSR_SPEED(U(OTGCSR))};
    const char *why = look_at(&best, 0);
    if (!best.valid) return fail(err, errlen, why);
    S.st = best;
    S.info.uac2 = best.proto == 0x20;
    S.info.uac = S.info.uac2 ? 2 : 1;
    S.info.channels = best.channels;
    S.info.bits = best.bits;
    S.info.subslot = best.subslot;
    S.info.maxpkt = best.maxpkt;
    if (!S.info.uac2) {
        S.info.nrates = best.nrates;
        memcpy(S.info.rates, best.rates, sizeof best.rates);
        S.info.range = best.range;
    }
    lg("chosen: cfg %u if %u alt %u (UAC%u)", best.cfg, best.iface, best.alt, S.info.uac);
    if (control(0x00, 9, best.cfg, 0, NULL, 0) < 0) return fail(err, errlen, "SET_CONFIGURATION failed");
    hw_wait_ms(20);
    uint32_t rate = 48000;
    if (S.info.uac2) {
        uac2_get_ranges();
        uac2_get_rate(&rate);
        lg("clock %u current rate %lu", best.clock, (unsigned long)rate);
    }
    if (control(0x01, 11, best.alt, best.iface, NULL, 0) < 0) return fail(err, errlen, "SET_INTERFACE failed");
    S.rate = rate;
    if (!S.info.uac2) {
        if (!uac1_open_rate()) return fail(err, errlen, "Could not set the USB audio sample rate");
        uac1_playback();
    } else if (rate != 44100 && ua_supports_rate(44100)) {
        usb_apply_rate(44100);
    }
    if (S.rate < 8000 || S.rate > 192000) return fail(err, errlen, "The device reported an unusable sample rate");
    hw_wait_ms(30);
    return true;
}

/* As with watch(), false means over-current. */
static bool wait_hnp(unsigned timeout)
{
    /* B_HNP_EN can clear after 50-110 ms while still in device mode.
     * Rearm it within the original time budget for slower attachments. */
    while (timeout && !role_host()) {
        unsigned slice = timeout < 300 ? timeout : 300;
        if (!watch(slice, role_host)) return false;
        timeout -= slice;
        if (timeout && !role_host() && !(U(OTGCSR) & CSR_B_HNP_EN)) {
            lg("retry hnp, port=%08lx", (unsigned long)U(PORTSC));
            U(OTGCSR) |= CSR_B_HNP_EN;
        }
    }
    return true;
}

bool ua_open_usb(char *err, unsigned errlen)
{
    memset(&S, 0, sizeof S);
    if (loglen > sizeof logbuf - 9000) { loglen = 0; logbuf[0] = 0; }   /* keep earlier sessions while there is room */
    S.kind = UA_USB;
    lg("---- ntune usb open ----");
    hold_polls();
    S.ctl_raw = kept_or_new(&kept_ctl, 3 * 4096 + 4096);
    size_t iso_size = 4096 + RINGN * sizeof(Itd) + RINGN * PKT;
    S.iso_raw = kept_or_new(&kept_iso, iso_size + 4096);
    if (!S.ctl_raw || !S.iso_raw) return fail(err, errlen, "Out of memory");
    uint8_t *base = (uint8_t *)(((uintptr_t)S.ctl_raw + 4095) & ~(uintptr_t)4095);
    memset(base, 0, 3 * 4096);
    S.qh = (Qh *)base;
    S.qtd = (Qtd *)(base + 256);
    S.setup_buf = base + 4096;
    S.data_buf = base + 8192;
    hw_dma_clean(base, 3 * 4096);
    uintptr_t a = ((uintptr_t)S.iso_raw + 4095) & ~(uintptr_t)4095;
    S.flist = (uint32_t *)a;
    S.itds = (Itd *)(a + 4096);
    S.pkts = (uint8_t *)(S.itds + RINGN);
    for (unsigned i = 0; i < FLISTN; ++i) S.flist[i] = 1;
    hw_dma_clean(S.flist, 4096);

    S.gate = usb_ungate();
    S.pm8 = R32(PMU_USBPWR);
    uint32_t cap = U(CAPLEN);
    lg("gate=%08lx pmu08=%08lx cap=%08lx dir=%02x out=%02x polls=%08lx/%lu", (unsigned long)S.gate, (unsigned long)S.pm8,
       (unsigned long)cap, R8(GPIO0_DIR), R8(GPIO0_OUT), (unsigned long)R32(POLL_CTL), (unsigned long)R32(POLL_LOAD));
    if ((cap & 0xffff00ffu) != 0x01000010u) {
        R32(PMU_USBPWR) = S.pm8 | 0x01000C00u;
        hw_barrier();
        S.powered = true;
        uint32_t s0 = hw_ms();
        while (hw_ms() - s0 < 500 &&
               ((R32(PMU_USBRDY) & 0xCu) != 0xCu || (U(CAPLEN) & 0xffff00ffu) != 0x01000010u))
            hw_service();
        hw_wait_ms(20);
        cap = U(CAPLEN);
        lg("powered up: cap=%08lx", (unsigned long)cap);
    }
    if ((cap & 0xffff00ffu) != 0x01000010u) return fail(err, errlen, "The USB controller did not power up");
    bool inherited = clear_leftovers();
    uint32_t csr = U(OTGCSR);
    if (!(csr & CSR_ID_B))
        return fail(err, errlen, "An OTG adapter is plugged in. Use the passive USB-C adapter.");
    if (csr & CSR_VBUS_ANY) return fail(err, errlen, "USB power is present: unplug the computer or charger.");
    if (!(R8(GPIO0_OUT) & CHG_OFF))
        return fail(err, errlen, "The charger is still on (cable removed just now?). Wait 5 s and retry.");
    if (S.powered && !(U(DEVCTRL) & 0x20u)) U(DEVCTRL) = U(DEVCTRL) | 0x20u;

    S.s_csr = U(OTGCSR); S.s_isr = U(OTGISR); S.s_digr2 = U(DIGR2);
    S.s_cmd = U(USBCMD); S.s_intr = U(USBINTR); S.s_async = U(ASYNCL); S.s_ier = U(OTGIER);
    S.s_gimr = U(GIMR); S.s_phy = U(PHYTMSR); S.s_dmigr2 = U(DMIGR2); S.s_periodic = U(PERIODIC);
    S.s_dir = R8(GPIO0_DIR); S.s_out = R8(GPIO0_OUT);
    /* what TI-OS gets back is how it had them, not how that program has left them */
    static struct { uint32_t csr, isr, digr2, cmd, intr, async, ier, gimr, phy, dmigr2, periodic; uint8_t dir, out; bool known; } usual;
    if (!inherited) {
        usual.csr = S.s_csr; usual.isr = S.s_isr; usual.digr2 = S.s_digr2; usual.cmd = S.s_cmd; usual.intr = S.s_intr; usual.async = S.s_async;
        usual.ier = S.s_ier; usual.gimr = S.s_gimr; usual.phy = S.s_phy; usual.dmigr2 = S.s_dmigr2; usual.periodic = S.s_periodic;
        usual.dir = S.s_dir; usual.out = S.s_out; usual.known = true;
    } else if (usual.known) {
        S.s_csr = usual.csr; S.s_isr = usual.isr; S.s_digr2 = usual.digr2; S.s_cmd = usual.cmd; S.s_intr = usual.intr; S.s_async = usual.async;
        S.s_ier = usual.ier; S.s_gimr = usual.gimr; S.s_phy = usual.phy; S.s_dmigr2 = usual.dmigr2; S.s_periodic = usual.periodic;
        S.s_dir = usual.dir; S.s_out = usual.out;
    }
    S.regs_saved = true;
    snap("start");
    U(GIMR) = S.s_gimr | 7u;

    /* 1. 5 V on, exactly like TI_JUNGO_USB_os_turn_vbus_on(0) */
    R8(GPIO0_DIR) = (uint8_t)(R8(GPIO0_DIR) & ~VBUS_N);
    R8(GPIO0_OUT) = (uint8_t)(R8(GPIO0_OUT) & ~VBUS_N);
    if (!watch(400, vbus_valid)) return fail(err, errlen, "USB 5 V over-current: switched off");
    if (!vbus_valid()) return fail(err, errlen, "The USB 5 V output did not come up");
    /* Some adapters already signal on D+ when VBUS becomes valid. */
    if (!watch(60, data_plus_high)) return fail(err, errlen, "USB 5 V over-current: switched off");

    /* 2. host role through HNP (TI-OS f210_otg command 7) */
    bool host = false;
    for (unsigned v = 0; v < 3 && !host; ++v) {
        lg("hnp variant %u", v);
        U(OTGCSR) = U(OTGCSR) & ~(CSR_B_BUS_REQ | CSR_B_HNP_EN);
        if (v == 0) U(PHYTMSR) = U(PHYTMSR) & ~1u;
        if (v == 1) U(PHYTMSR) = U(PHYTMSR) | 1u;
        if (v == 2) { U(PHYTMSR) = U(PHYTMSR) & ~1u; hw_wait_ms(30); }
        U(DMIGR2) = U(DMIGR2) | 2u | 4u;
        U(OTGCSR) = U(OTGCSR) | CSR_B_BUS_REQ;
        U(OTGCSR) = U(OTGCSR) | CSR_B_HNP_EN;
        if (v == 2) { hw_wait_ms(5); U(PHYTMSR) = U(PHYTMSR) | 1u; }
        if (!wait_hnp(v == 0 ? 1500 : 900)) return fail(err, errlen, "USB 5 V over-current: switched off");
        host = role_host();
    }
    if (!host) return fail(err, errlen, "No USB audio device found (controller stayed in device role)");
    snap("host");

    /* 3. host side: run, connect, reset, enumerate */
    U(USBCMD) = (U(USBCMD) & ~(CMD_ASE | CMD_PSE)) | CMD_RUN;
    S.host_started = true;
    wait_reg(USBSTS, STS_HALT, 0, 30);
    if (!watch(300, port_connected)) return fail(err, errlen, "USB 5 V over-current: switched off");
    if (!port_connected()) return fail(err, errlen, "No device on the USB port");
    U(PORTSC) = (U(PORTSC) & ~(PO_CSC | PO_PEC | PO_EN)) | PO_RESET;
    hw_wait_ms(55);
    U(PORTSC) = U(PORTSC) & ~(PO_CSC | PO_PEC | PO_RESET);
    wait_reg(PORTSC, PO_RESET, 0, 50);
    hw_wait_ms(20);
    snap("after reset");
    if (!(U(PORTSC) & PO_EN)) return fail(err, errlen, "The USB port did not enable after reset");
    if (!enumerate(err, errlen)) return false;
    U(PERIODIC) = (uint32_t)(uintptr_t)S.flist;
    S.seen = hw_ms();
    lg("ready: %lu Hz, %u ch, %u-byte samples, maxpkt %u", (unsigned long)S.rate, S.st.channels, S.st.subslot, S.st.maxpkt);
    return true;
}

bool ua_open_silent(void)
{
    memset(&S, 0, sizeof S);
    S.kind = UA_SILENT;
    S.rate = 44100;
    snprintf(S.info.product, sizeof S.info.product, "Silent output");
    S.info.channels = 2;
    S.info.bits = 16;
    return true;
}

void ua_note(const char *text) { lg("%s", text); }

/* one status line of the running stream, for the log */
void ua_status(const char *tag)
{
    lg("%s: queued %lu, played %lu, iso errors %u, late %u, running %d", tag, (unsigned long)S.next,
       (unsigned long)S.checked, S.errors, S.late, (int)S.running);
    if (S.kind == UA_USB) { snap(tag); ua_log_irqs(tag); }
}

/* Interrupt controller (PL190 at 0xDC000000) and power-management interrupt state. */
#define VIC_RAW 0xDC000008u
#define VIC_EN  0xDC000010u
#define VIC_CLR 0xDC000014u
static unsigned guard_clears;

void ua_log_irqs(const char *tag)
{
    lg("%s: vic raw=%08lx enabled=%08lx pmu20=%08lx pmu24=%08lx clears=%u charger-blocks=%u", tag,
       (unsigned long)R32(VIC_RAW), (unsigned long)R32(VIC_EN), (unsigned long)R32(0x90140020u),
       (unsigned long)R32(0x90140024u), guard_clears, ua_guard_blocks());
}

/* TI-OS is about to run while we hold the port as host. Hardware log: the
 * power-management unit latches an event (0x90140024 bit 28) when our own 5 V
 * comes up, and some hundreds of ms after TI-OS resumes it turns the charger
 * on and re-initialises the port as a device, which kills the session. Clear
 * that latched event before the OS runs and keep clearing it while we play. */
#define PMU_EVENTS 0x90140024u
#define PMU_CABLE  (1u << 28)
static bool guard_active;

void ua_os_guard(bool on)
{
    if (on) {
        ua_log_irqs("guard on, before");
        R32(PMU_EVENTS) = PMU_CABLE;            /* write 1 to clear */
        hw_barrier();
        guard_active = true;
        guard_clears = 0;
        ua_log_irqs("guard on, after");
    } else if (guard_active) {
        R32(PMU_EVENTS) = PMU_CABLE;            /* our 5 V going away */
        hw_barrier();
        guard_active = false;
        lg("guard off: cleared the cable event %u more times", guard_clears);
        ua_log_irqs("guard off");
    }
}

bool ua_guard_active(void) { return guard_active; }
static unsigned guard_blocks;
void ua_guard_blocked(void) { ++guard_blocks; }
unsigned ua_guard_blocks(void) { return guard_blocks; }

/* from nTune's second task, ~12 times a second */
void ua_os_guard_tick(void)
{
    if (!guard_active || S.kind != UA_USB) return;
    if (R32(PMU_EVENTS) & PMU_CABLE) {
        R32(PMU_EVENTS) = PMU_CABLE;
        ++guard_clears;
    }
}

static void tell_lost(void);
/* The stream ends and the 5 V go off. They take 0.4 s to drain away, and TI-OS must
 * not find them: until ua_close_step() says that everything is as it was. */
void ua_close_begin(void)
{
    if (S.kind == UA_USB) {
        tell_lost();
        lg("close: queued %lu, played %lu, iso errors %u, late %u, rate %lu", (unsigned long)S.next,
           (unsigned long)S.checked, S.errors, S.late, (unsigned long)S.rate);
        snap("before close");
        ua_stop();
        restore_begin();
    }
    S.kind = UA_NONE;
    S.running = false;
}
bool ua_close_step(void)
{
    if (!left) return true;
    if (S.regs_saved && !port_at_rest() && hw_ms() - left_at < 800) return false;
    restore_end();
    return true;
}
void ua_close(void)
{
    ua_close_begin();
    if (!left) return;
    /* (not with watch(): on some CX IIs the controller calls it an error when our own 5 V go away, and they are still draining then) */
    while (S.regs_saved && !port_at_rest() && hw_ms() - left_at < 800) {
        hw_service();
        if (!hw_irqs_are_off() && ostask_available()) ostask_sleep(1);
    }
    restore_end();
}

/* ------------------------------------------------------------ stream */
static volatile int on_timer;
static bool lost(const char *why);
void ua_log_irqs(const char *tag);
/* Packet r of `bytes`, for the frame list: an iTD, or for a full-speed device at a high-speed hub a siTD, which gives it to the hub in
 * pieces of 188 bytes, one in each eighth of a millisecond. The controller changes both, so they are made again after a pause. */
static uint32_t put_packet(unsigned r, unsigned bytes)
{
    uintptr_t pk = (uintptr_t)(S.pkts + r * PKT), page = pk & ~(uintptr_t)4095;
    Itd *it = S.itds + r;
    memset(it, 0, sizeof *it);
    it->next = 1;
    if (S.dev.tt_hub) {
        Sitd *si = (Sitd *)(void *)it;
        unsigned parts = bytes ? (bytes + 187) / 188 : 1;
        si->endpoint = S.dev.addr | ((uint32_t)(S.st.ep & 15) << 8) | ((uint32_t)S.dev.tt_hub << 16) | ((uint32_t)S.dev.tt_port << 24);
        si->schedule = (1u << parts) - 1;
        si->state = 0x80u | (bytes << 16);
        si->buffer[0] = (uint32_t)pk;
        si->buffer[1] = (uint32_t)(page + 4096) | parts | (parts > 1 ? 1u << 3 : 0);
        si->back = 1;
    } else {
        it->buffer[0] = (uint32_t)page | S.dev.addr | ((uint32_t)(S.st.ep & 15) << 8);
        it->buffer[1] = (uint32_t)(page + 4096) | S.st.maxpkt;
        it->buffer[2] = (uint32_t)(page + 8192) | 1;
        it->transaction[0] = 0x80000000u | (bytes << 16) | ((uint32_t)pk & 4095u);
    }
    hw_dma_clean(it, sizeof *it);
    return (uint32_t)(uintptr_t)it | (S.dev.tt_hub ? 4u : 0u);
}
static uint32_t frame_clock(void)
{
    if (S.kind == UA_USB) return (U(FRINDEX) >> 3) & 1023u;
    return hw_ms() & 1023u;
}
/* From now on time is counted from here. */
static void clock_start(void)
{
    S.last_fr = frame_clock();
    S.last_ms = hw_ms();
}
/* Add the frames gone by since the last look to S.elapsed. The controller's
 * counter wraps every 1024; if nobody could look for that long (TI-OS keeps the
 * interrupts off while Ndless loads a program), the clock says how often. */
static void clock_look(void)
{
    uint32_t cur = frame_clock(), t = hw_ms(), d = (cur - S.last_fr) & 1023u;
    int32_t more = (int32_t)(t - S.last_ms - d) + 512;
    S.elapsed += d;
    if (more >= 1024) S.elapsed += (uint32_t)more & ~1023u;
    S.last_fr = cur;
    S.last_ms = t;
}

/* A program that runs with TI-OS stopped can use the same port: a game with sound of its own. It may put everything back when it ends, or not,
 * and the earphones do not remember who they belonged to: everything would look as if it played. So when nobody has been able to look for
 * a while, they are asked whether they are still set as we want them. (With the periodic schedule off.) */
#define ALONE_MS 1500u
static bool as_it_was(void)
{
    if (S.taken) return false;
    if (S.kind != UA_USB || hw_ms() - S.seen < ALONE_MS) return true;
    uint32_t rate = 0;
    bool ok = port_connected() && (U(PORTSC) & PO_EN) && role_host();
    if (ok) ok = control_in(0x81, 10, 0, S.st.iface, 1) == 1 && S.data_buf[0] == S.st.alt &&
                 (S.st.proto != 0x20 || (uac2_get_rate(&rate) && rate == S.rate));
    if (!ok && port_connected() && (U(PORTSC) & PO_EN) && role_host()) {
        ok = (S.info.uac2 || control(0x01, 11, S.st.alt, S.st.iface, NULL, 0) >= 0) && usb_apply_rate(S.rate);
        if (ok && !S.info.uac2) uac1_playback();
    }
    lg("back after %lu ms: %s", (unsigned long)(hw_ms() - S.seen), ok ? "as it was" : "somebody has used the earphones");
    S.seen = hw_ms();
    S.taken = !ok;
    return ok;
}
bool ua_taken(void) { return S.taken; }

bool ua_start(void)
{
    if (S.kind == UA_NONE) return false;
    if (S.running) return true;
    S.error = NULL;
    if (!as_it_was()) return false;
    S.started = S.ending = false;
    S.acc = 0;
    S.next = S.checked = S.elapsed = 0;
    S.end_next = 0;
    S.now.serial = 0;       /* nothing of it has been heard yet; the last packet before says nothing about this one */
    S.paused = false;
    if (S.kind == UA_USB) {
        for (unsigned i = 0; i < FLISTN; ++i) S.flist[i] = 1;
        hw_dma_clean(S.flist, 4096);
        U(PERIODIC) = (uint32_t)(uintptr_t)S.flist;
        S.list_reads = U(PERIODIC);
        U(USBCMD) = (U(USBCMD) & ~(CMD_ASE | CMD_PSE)) | CMD_RUN;
    }
    S.odd = 0;
    clock_start();
    S.base = (S.last_fr + 8) & 1023u;
    S.running = true;
    return true;
}

void ua_stop(void)
{
    if (!S.running) return;
    if (S.kind == UA_USB) {
        U(USBCMD) &= ~CMD_PSE;
        wait_reg(USBSTS, STS_PSS, 0, 50);
        for (unsigned i = 0; i < FLISTN; ++i) S.flist[i] = 1;
        hw_dma_clean(S.flist, 4096);
    }
    S.running = false;
    S.paused = false;
}

/* Pause keeps the queued packets; resume re-schedules them from the next
 * frame, so playback continues exactly where it stopped. */
void ua_pause(void)
{
    if (!S.running || S.paused) return;
    if (S.kind == UA_USB) {
        U(USBCMD) &= ~CMD_PSE;
        wait_reg(USBSTS, STS_PSS, 0, 50);
    }
    clock_look();
    uint32_t played = S.elapsed > 8 ? S.elapsed - 8 : 0;
    /* the packet of the current frame may have gone out: count it as played */
    if (played < S.next) ++played;
    while (S.checked < played && S.checked < S.next) S.now = S.tags[S.checked++ & (RINGN - 1)];
    if (S.kind == UA_USB) {
        for (unsigned i = 0; i < FLISTN; ++i) S.flist[i] = 1;
        hw_dma_clean(S.flist, 4096);
    }
    S.paused = true;
}

bool ua_resume(void)
{
    if (!S.running || !S.paused) return false;
    if (!as_it_was()) return lost("Another program has used the earphones");
    S.paused = false;
    S.odd = 0;
    clock_start();
    /* packet `checked` goes to the 8th frame from now, as at a fresh start */
    S.elapsed = S.checked;
    S.base = (S.last_fr + 8 - S.checked) & 1023u;
    if (S.kind == UA_USB) {
        for (uint32_t k = S.checked; k < S.next; ++k) {
            unsigned r = k & (RINGN - 1);
            S.flist[(S.base + k) & 1023u] = put_packet(r, S.txn[r]);
        }
        hw_dma_clean(S.flist, 4096);
        U(PERIODIC) = (uint32_t)(uintptr_t)S.flist;
        U(USBCMD) = (U(USBCMD) & ~CMD_ASE) | CMD_RUN | CMD_PSE;
        if (!wait_reg(USBSTS, STS_PSS, STS_PSS, 50)) return lost("The periodic schedule did not restart");
    }
    return true;
}

bool ua_is_paused(void) { return S.paused; }

/* False once the device has been unplugged. ua_pump finds that out by itself;
 * this is for while nothing is played. */
bool ua_present(void)
{
    if (S.kind != UA_USB || port_connected()) return true;
    S.error = "The USB audio device was unplugged";
    return false;
}

/* The same for one at a hub, where the port says nothing: the hub is asked, once a second. From nTune's task alone, while nothing is played. */
bool ua_still_at_hub(void)
{
    if (S.kind != UA_USB || (S.running && !S.paused) || at_hub()) return true;
    S.error = "The USB audio device was unplugged";
    return false;
}

bool ua_drained(void) { return S.ending && S.checked >= S.end_next; }

unsigned ua_queued_ms(void) { return S.next > S.checked ? S.next - S.checked : 0; }

/* The display timer keeps the queue filled when nTune's task cannot. It runs on
 * TI-OS's system timer stack, 1 KB in all, which printing alone would use up:
 * from there nothing goes to the log, and a lost device is only noted. */
void ua_on_timer(bool yes) { on_timer += yes ? 1 : -1; }            /* (the display timer can come while nTune's small task is at it) */

/* the story of a lost device, and the end of the stream */
static void tell_lost(void)
{
    const char *why = S.lost;
    if (!why) return;
    S.lost = NULL;
    lg("LOST: %s (queued %lu, played %lu, iso errors %u, late %u)", why, (unsigned long)S.next, (unsigned long)S.checked,
       S.errors, S.late);
    snap("lost");
    lg("  pmu08=%08lx pmu50=%08lx gimr=%08lx intr=%08lx otgier=%08lx", (unsigned long)R32(PMU_USBPWR),
       (unsigned long)R32(PMU_GATE), (unsigned long)U(GIMR), (unsigned long)U(USBINTR), (unsigned long)U(OTGIER));
    ua_log_irqs("lost");
    ua_stop();
}
static bool lost(const char *why)
{
    S.error = S.lost = why;
    if (!on_timer) tell_lost();                 /* otherwise ua_close() does it */
    return false;
}

bool ua_pump(UaFill fill, void *ctx, unsigned lead_ms, unsigned avail)
{
    if (!S.running || S.paused) return true;
    if (lead_ms < 40) lead_ms = 40;
    if (lead_ms > RINGN - 64) lead_ms = RINGN - 64;
    if (S.kind == UA_USB && S.started && !on_timer) {
        if (hw_ms() - S.seen >= ALONE_MS) {                 /* what was queued has long been played */
            U(USBCMD) &= ~CMD_PSE;
            wait_reg(USBSTS, STS_PSS, 0, 50);
            if (!as_it_was()) return lost("Another program has used the earphones");
            U(PERIODIC) = (uint32_t)(uintptr_t)S.flist;
            U(USBCMD) = (U(USBCMD) & ~CMD_ASE) | CMD_RUN | CMD_PSE;
            if (!wait_reg(USBSTS, STS_PSS, STS_PSS, 50)) return lost("The periodic schedule did not restart");
        }
        S.seen = hw_ms();
    }
    clock_look();
    uint32_t played = S.elapsed > 8 ? S.elapsed - 8 : 0;
    while (S.checked < played && S.checked < S.next) {
        unsigned r = S.checked & (RINGN - 1);
        if (S.kind == UA_USB) {
            Itd *it = S.itds + r;
            hw_dma_invalidate(it, sizeof *it);
            uint32_t bad = S.dev.tt_hub ? ((Sitd *)(void *)it)->state & 0x3ff00fcu : it->transaction[0] & 0xf0000000u;
            if (bad && S.errors++ < 6 && !on_timer) lg("iso frame %lu status %08lx", (unsigned long)S.checked, (unsigned long)bad);
            uint32_t slot = (S.base + S.checked) & 1023u;
            S.flist[slot] = 1;
            hw_dma_clean(S.flist + slot, 4);
        }
        S.now = S.tags[r];
        ++S.checked;
    }
    if (S.ending) {
        if (S.checked >= S.end_next) return true;
    } else {
        if (S.started && S.next <= played) {
            /* fell behind (slow decode / storage): skip ahead instead of stopping */
            ++S.late;
            S.next = S.checked = played + 2;
        }
        unsigned bytes_per = S.kind == UA_USB ? S.st.channels * S.st.subslot : 4;
        while (S.next < played + lead_ms && S.next - S.checked < RINGN - 8) {
            unsigned r = S.next & (RINGN - 1);
            uint32_t acc = S.acc;
            S.acc += S.rate;
            unsigned frames = S.acc / 1000u;
            S.acc %= 1000u;
            if (frames > 199) frames = 199;
            if (frames > avail) { S.acc = acc; break; }          /* the decoder is not there yet */
            avail -= frames;
            UaTag tag = S.tags[(S.next - 1) & (RINGN - 1)];
            unsigned got = fill(ctx, scratch, frames, &tag);
            if (got < frames) {
                memset(scratch + 2 * got, 0, (frames - got) * 4);
                S.ending = true;
                S.end_next = S.next + 1;
            }
            S.tags[r] = tag;
            if (S.kind == UA_USB) {
                unsigned bytes = frames * bytes_per;
                if (bytes > S.st.maxpkt || bytes > PKT) return lost("Packet larger than the endpoint allows");
                uint8_t *pk = S.pkts + r * PKT;
                unsigned ch = S.st.channels, ss = S.st.subslot;
                if (ch == 2 && ss == 2) {
                    memcpy(pk, scratch, frames * 4);
                } else {
                    for (unsigned i = 0; i < frames; ++i)
                        for (unsigned c = 0; c < ch; ++c) {
                            int32_t x = c < 2 ? (int32_t)((uint32_t)(int32_t)scratch[2 * i + c] << (8 * (ss - 2))) : 0;
                            if (ch == 1) x = (int32_t)((uint32_t)(((int32_t)scratch[2 * i] + scratch[2 * i + 1]) / 2) << (8 * (ss - 2)));
                            for (unsigned k = 0; k < ss; ++k) pk[(i * ch + c) * ss + k] = (uint8_t)(x >> (8 * k));
                        }
                }
                hw_dma_clean(pk, bytes ? bytes : 4);
                S.txn[r] = bytes;
                uint32_t slot = (S.base + S.next) & 1023u;
                S.flist[slot] = put_packet(r, bytes);
                hw_dma_clean(S.flist + slot, 4);
            }
            ++S.next;
            if (S.ending) break;
            if (S.started && (S.next & 7) == 0) {
                /* re-read the frame clock while decoding a big batch */
                clock_look();
                played = S.elapsed > 8 ? S.elapsed - 8 : 0;
            }
        }
    }
    if (!S.started) {
        if (S.kind == UA_USB) {
            U(USBCMD) |= CMD_PSE;
            if (!wait_reg(USBSTS, STS_PSS, STS_PSS, 50)) return lost("The periodic schedule did not start");
        }
        S.started = true;
        S.seen = hw_ms();
    }
    if (S.kind == UA_USB) {
        uint32_t po = U(PORTSC), sts = U(USBSTS);
        if (!(po & PO_CONN)) {
            S.taken = (R8(GPIO0_OUT) & VBUS_N) != 0;        /* not pulled out: somebody has switched our 5 V off */
            return lost("USB audio device disconnected");
        }
        if (!on_timer && !at_hub()) return lost("USB audio device disconnected");
        if (sts & STS_HSE) return lost("USB host system error");
        /* they are in, but the port is off, or it is not our schedule that runs. (When they are pulled out it may look so for a moment.) */
        if ((po & PO_EN) && (sts & STS_PSS) && U(PERIODIC) == S.list_reads) S.odd = 0;
        else if (!S.odd) S.odd = hw_ms() | 1u;
        else if (hw_ms() - S.odd > 60) {
            S.taken = true;
            return lost("Another program has used the earphones");
        }
    }
    return true;
}
