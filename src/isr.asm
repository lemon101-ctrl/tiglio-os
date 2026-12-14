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
        push    rbx
        push    rcx
        push    rdx
        push    rsi
        push    rdi
        push    rbp
        push    r8
        push    r9
        push    r10
        push    r11
        push    r12
        push    r13
        push    r14
        push    r15
        sub     rsp, 544            ; shadow space + stato FPU/SSE
        fxsave  [rsp+32]
        mov     rcx, [rsp+664]      ; numero del vettore
        mov     rdx, rsp
        cld
        call    interrupt_handler   ; ritorna lo stack da riprendere
        mov     rsp, rax
        fxrstor [rsp+32]
        add     rsp, 544
        pop     r15
        pop     r14
        pop     r13
        pop     r12
        pop     r11
        pop     r10
        pop     r9
        pop     r8
        pop     rbp
        pop     rdi
        pop     rsi
        pop     rdx
        pop     rcx
        pop     rbx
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
