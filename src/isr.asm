; GDT e ingressi degli interrupt. SPDX-License-Identifier: MIT
EXTERN interrupt_handler:PROC

.data
ALIGN 16
gdt     dq 0
        dq 00AF9A000000FFFFh    ; 08h codice 64 bit
        dq 00CF92000000FFFFh    ; 10h dati
gdtr    dw 23
        dq OFFSET gdt

PUBLIC isr_table

.code
load_gdt PROC
        lgdt    fword ptr [gdtr]
        mov     ax, 10h
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     fs, ax
        mov     gs, ax
        pop     rax
        push    8
        push    rax
        DB      48h, 0CBh       ; retfq: ricarica CS
load_gdt ENDP

common:
        push    rax
        push    rcx
        push    rdx
        push    r8
        push    r9
        push    r10
        push    r11
        sub     rsp, 128
        movups  [rsp+32], xmm0
        movups  [rsp+48], xmm1
        movups  [rsp+64], xmm2
        movups  [rsp+80], xmm3
        movups  [rsp+96], xmm4
        movups  [rsp+112], xmm5
        mov     rcx, [rsp+184]
        cld
        call    interrupt_handler
        movups  xmm0, [rsp+32]
        movups  xmm1, [rsp+48]
        movups  xmm2, [rsp+64]
        movups  xmm3, [rsp+80]
        movups  xmm4, [rsp+96]
        movups  xmm5, [rsp+112]
        add     rsp, 128
        pop     r11
        pop     r10
        pop     r9
        pop     r8
        pop     rdx
        pop     rcx
        pop     rax
        add     rsp, 16
        iretq

; vettori 8, 10-14, 17, 21 hanno gia' un codice di errore
stub MACRO n
isr&n:
    IF (n EQ 8) OR ((n GE 10) AND (n LE 14)) OR (n EQ 17) OR (n EQ 21)
    ELSE
        push    0
    ENDIF
        push    n
        jmp     common
ENDM

i = 0
REPT 48
        stub    %i
        i = i + 1
ENDM

entry MACRO n
        dq OFFSET isr&n
ENDM

.data
isr_table LABEL QWORD
i = 0
REPT 48
        entry   %i
        i = i + 1
ENDM
END
