; GDT e ingressi degli interrupt. SPDX-License-Identifier: MIT
EXTERN interrupt_handler:PROC

.data
ALIGN 16
gdt     dq 0
        dq 00AF9A000000FFFFh    ; 08h codice 64 bit
        dq 00CF92000000FFFFh    ; 10h dati
        dq 00CFF2000000FFFFh    ; 18h dati utente
        dq 00AFFA000000FFFFh    ; 20h codice utente
        dq 0, 0                 ; 28h TSS (riempito da load_gdt)
gdtr    dw 55
        dq OFFSET gdt
tss     db 104 dup (0)

PUBLIC isr_table, isr_syscall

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

; descrittore del TSS e caricamento (dopo load_gdt)
load_tss PROC
        mov     word ptr [tss+102], 104         ; nessuna mappa di porte I/O
        lea     rax, tss
        mov     word ptr [gdt+40], 103
        mov     word ptr [gdt+42], ax
        shr     rax, 16
        mov     byte ptr [gdt+44], al
        mov     byte ptr [gdt+45], 89h
        mov     byte ptr [gdt+46], 0
        mov     byte ptr [gdt+47], ah
        shr     rax, 16
        mov     dword ptr [gdt+48], eax
        mov     ax, 28h
        ltr     ax
        ret
load_tss ENDP

; stack del kernel usato quando un interrupt arriva dal ring 3 (TSS.RSP0)
set_kernel_stack PROC
        mov     qword ptr [tss+4], rcx
        ret
set_kernel_stack ENDP

isr_syscall PROC
        push    0
        push    128
        jmp     common
isr_syscall ENDP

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
