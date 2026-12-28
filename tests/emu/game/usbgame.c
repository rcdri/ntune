/* A game with sound of its own through the same earphones, for games.py: uKIND_SECONDS.tns
 *   1  puts the port back as it was      2  just ends
 *   3  takes the port even if somebody has it (the others go without sound then, when they find 5 V there) */
#include "usb_audio.h"
#include "hw.h"
#include <os.h>
#include <libndls.h>
#include <stdlib.h>
#include <string.h>
static unsigned short fb[320 * 240];
static unsigned phase;
static unsigned fill(void *ctx, int16_t *lr, unsigned frames, UaTag *tag)
{
    for (unsigned i = 0; i < frames; ++i, ++phase) lr[2 * i] = lr[2 * i + 1] = (int16_t)((phase & 63) < 32 ? 3000 : -3000);
    tag->serial = 1;
    tag->pos_ms = 0;
    return frames;
}
int main(int argc, char **argv)
{
    const char *p = argc ? strrchr(argv[0], '/') : NULL;
    unsigned kind = p ? (unsigned)(p[2] - '0') : 1, secs = p && p[3] == '_' ? (unsigned)atoi(p + 4) : 5;
    char err[120] = "";
    lcd_init(SCR_320x240_565);
    hw_init();
    hw_irq_off();
    bool ok = (kind == 3 || !(R32(0xB0000080u) & 0x000E0000u)) && ua_open_usb(err, sizeof err);
    if (ok) ok = ua_start();
    unsigned short c = ok ? 0x07E0 : 0xF800;                    /* green: it can be heard; red */
    for (unsigned t0 = hw_ms(), n = 0; hw_ms() - t0 < secs * 1000; ++n) {
        hw_service();
        if (ok && !ua_pump(fill, NULL, 200, 0xFFFFFFFFu)) { ok = false; c = 0xFFE0; }     /* yellow: lost */
        if (n % 64 == 0) {
            for (unsigned i = 0; i < 320 * 240; ++i) fb[i] = c;
            lcd_blit(fb, SCR_320x240_565);
        }
    }
    if (kind != 2) { ua_stop(); ua_close(); }
    hw_irq_on();
    if (kind != 2) hw_end();
    lcd_init(SCR_TYPE_INVALID);
    return 0;
}
