/* TCC_Create_Task and TCC_Task_Sleep, found in OS 6.4.0.74 (CX II-T):
 * create copies an 8-byte name to TCB+16, stores priority at TCB+26 and the
 * entry at TCB+92, takes 7 stack arguments and checks NU_PREEMPT (10);
 * sleep suspends the current task with NU_SLEEP_SUSPEND (2) and a timeout.
 * Both are verified by their first instructions before use.
 * TCS_Change_Priority(task, priority) moves a task to another ready list and
 * gives the processor away only when it was called from a task. */
#include "ostask.h"
#include "osmap.h"
#include <stdint.h>
#include <string.h>

#define TCC_CREATE  os_at(0x1042a0b0u)
#define TCC_SLEEP   os_at(0x104299acu)
#define TCC_CURRENT os_at(0x10429278u)
#define TCS_CHANGE_PRIORITY os_at(0x103a7c70u)
#define NU_PREEMPT  10
#define NU_START    12

typedef int (*CreateFn)(void *, const char *, void (*)(unsigned, void *), unsigned, void *, void *, unsigned,
                        unsigned, unsigned, unsigned, unsigned);

static uint8_t tcb[256] __attribute__((aligned(8))), feeder_tcb[256] __attribute__((aligned(8)));
static uint8_t stack[32768] __attribute__((aligned(8))), feeder_stack[4096] __attribute__((aligned(8)));
static bool started, prio_known;
static unsigned gui_prio;

bool ostask_available(void)
{
    static const uint32_t create_head[4] = {0xe92d4ff0u, 0xe24dd00cu, 0xe5dde044u, 0xe1a04000u};
    static const uint32_t sleep_head[4] = {0xe92d4010u, 0xe24dd008u, 0xe1a04000u, 0xeb00072cu};
    static int ok = -1;
    if (ok < 0) ok = OS_SAME(0x1042a0b0u, create_head) && OS_SAME(0x104299acu, sleep_head);
    return ok;
}

__attribute__((used, noreturn)) void ntune_task_body(void (*entry)(void))
{
    entry();
    for (;;) ostask_sleep(1000);           /* never return from a Nucleus task */
}

/* Nucleus starts a task with whatever stack alignment its port leaves, but AAPCS code
   (and GCC's LDRD/STRD on 64-bit stack slots, which ARMv5 wants 8-byte aligned)
   expects SP to be a multiple of 8 */
__attribute__((naked)) static void trampoline(unsigned argc, void *argv)
{
    __asm__ volatile("bic sp, sp, #7\n\t"
                     "mov r0, r1\n\t"
                     "b ntune_task_body\n\t");
}

bool ostask_start(void (*entry)(void), const char **why)
{
    if (started) return true;
    if (!ostask_available()) { *why = "different OS build"; return false; }
    const uint8_t *cur = ((const uint8_t *(*)(void))TCC_CURRENT)();
    unsigned gui = cur ? cur[26] : 50;
    unsigned prio = gui > 1 ? gui - 1 : 0;      /* just above the GUI task */
    static const uint32_t change_head[4] = {0xe92d40f8u, 0xe1a05001u, 0xe1a04000u, 0xeb020e7bu};
    gui_prio = gui;
    prio_known = gui > 1 && gui < 200 && OS_SAME(0x103a7c70u, change_head) &&
                 *(const uint32_t *)(TCS_CHANGE_PRIORITY + 0x18) == 0xe5d4601au && *(const uint32_t *)(TCS_CHANGE_PRIORITY + 0xa0) == 0xe5c4501au;
    memset(tcb, 0, sizeof tcb);
    int rc = ((CreateFn)TCC_CREATE)(tcb, "ntune", trampoline, 0, (void *)entry, stack, sizeof stack, prio, 0, NU_PREEMPT, NU_START);
    if (rc) { *why = "task creation refused"; return false; }
    started = true;
    *why = "running";
    return true;
}

/* TI-OS's touchpad task has priority 5; its USB, storage and wireless tasks begin at 10 */
#define FEEDER_PRIO 6
void ostask_start_feeder(void (*entry)(void))
{
    static bool there;
    if (there || !started || gui_prio != 50) return;
    memset(feeder_tcb, 0, sizeof feeder_tcb);
    there = !((CreateFn)TCC_CREATE)(feeder_tcb, "ntfeed", trampoline, 0, (void *)entry, feeder_stack, sizeof feeder_stack, FEEDER_PRIO, 0,
                                    NU_PREEMPT, NU_START);
}

void ostask_sleep(unsigned ticks) { ((void (*)(unsigned))TCC_SLEEP)(ticks); }

void ostask_give_way(bool yes)
{
    if (started && prio_known) ((unsigned (*)(void *, unsigned))TCS_CHANGE_PRIORITY)(tcb, yes ? gui_prio + 1 : gui_prio - 1);
}
