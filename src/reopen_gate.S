/* In front of Ndless's hook for documents that TI-OS cannot open (reopen.c): every register as it was, whichever way it
 * goes on. 0x784 above the 14 saved registers is the document's path, as in Ndless's plh_hook_44. Four of them, 64 bytes
 * each: when Ndless has put its hook there once more, the next one goes in front of that. The same one again would be a circle:
 * Ndless's second hook goes on to what it found in that place. */
    .arm
    .section .text.reopen_gates, "ax", %progbits
    .align 6
    .global reopen_gates
    .type reopen_gates, %function
reopen_gates:
    .rept 4
    stmfd sp!, {r0-r12, lr}
    add r0, sp, #0x780
    add r0, r0, #4
    mov r4, sp
    bic sp, sp, #7
    bl reopen_ours
    mov sp, r4
    cmp r0, #0
    ldmfd sp!, {r0-r12, lr}
    ldreq pc, [pc, #8]                  /* not ours: word 13, the hook that was there */
    ldr pc, [pc, #8]                    /* ours: word 14, where TI-OS goes on after a program */
    nop
    nop
    .word 0
    .word 0
    .word 0
    .endr
    .size reopen_gates, . - reopen_gates
