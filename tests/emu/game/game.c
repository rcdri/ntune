/* What other Ndless programs do to the calculator, for games.py. Its file name says what: gKIND_SECONDS.tns
 *   1  a game as most are: interrupts off (Ndless starts it so), pictures and keys as fast as it can
 *   2  the same with Ndless's msleep(), which borrows TI-OS's tick timer and the interrupt controller
 *   3  an SDL game: SDL's own timer and delay
 *   4  a program that lets TI-OS's interrupts through (it cannot use msleep(): that waits for one that TI-OS then takes away)
 *   5  a game that needs all the memory there is
 *   6  one that uses the first timer for itself, and leaves it stopped
 *   7  the same, but leaves it running, faster and with 16 bits
 *   8  a program with one of TI-OS's boxes
 *   9  a game that is played with the touchpad: it asks the pad itself, where TI-OS's driver may have been in the middle of something */
#include <os.h>
#include <libndls.h>
#include <SDL/SDL.h>
#include <stdlib.h>
#include <string.h>
#define R32(a) (*(volatile unsigned *)(a))
#define SECONDS R32(0x90090000)
static unsigned short fb[320 * 240];
static void picture(unsigned n)
{
    for (unsigned i = 0; i < 320 * 240; ++i) fb[i] = (unsigned short)(i * 7 + n * 0x0841);
    lcd_blit(fb, SCR_320x240_565);
}
int main(int argc, char **argv)
{
    const char *p = argc ? strrchr(argv[0], '/') : NULL;
    unsigned kind = p ? (unsigned)(p[2] - '0') : 1, secs = p && p[3] == '_' ? (unsigned)atoi(p + 4) : 5, n = 0;
    if (kind == 8) { show_msgbox("Game", "One of TI-OS's boxes"); return 0; }
    static void *mem[64];
    unsigned mems = 0;
    if (kind == 3) {
        if (SDL_Init(SDL_INIT_VIDEO)) return 1;
        SDL_Surface *s = SDL_SetVideoMode(320, 240, 16, SDL_SWSURFACE);
        for (unsigned t0 = SDL_GetTicks(); SDL_GetTicks() - t0 < secs * 1000; ++n) {
            SDL_FillRect(s, NULL, n * 0x0841);
            SDL_Flip(s);
            SDL_Event e;
            while (SDL_PollEvent(&e)) {}
            SDL_Delay(10);
        }
        SDL_Quit();
        return 0;
    }
    lcd_init(SCR_320x240_565);
    if (kind == 4) TCT_Local_Control_Interrupts(0);
    if (kind == 5) for (; mems < 64 && (mem[mems] = malloc(1 << 20)); ++mems) memset(mem[mems], (int)mems, 1 << 20);
    if (kind == 6 || kind == 7) {
        R32(0x900C0008) = 0;
        R32(0x900C0080) = 0;                    /* 12 MHz */
        R32(0x900C0000) = kind == 6 ? 0xffffffffu : 0xffffu;
        R32(0x900C0008) = kind == 6 ? 0x82 : 0xC0;
    }
    for (unsigned t0 = SECONDS; SECONDS - t0 < secs; ++n) {
        picture(n);
        if (kind == 2) msleep(20);
        if (kind == 9) { touchpad_report_t r; if (!touchpad_scan(&r) && r.contact) fb[r.x / 8 % 320 + 320 * (r.y / 8 % 240)] = 0xffff; }
        if (isKeyPressed(KEY_NSPIRE_ESC)) break;
    }
    if (kind == 6) R32(0x900C0008) = 0;
    while (mems) free(mem[--mems]);
    lcd_init(SCR_TYPE_INVALID);
    return 0;
}
