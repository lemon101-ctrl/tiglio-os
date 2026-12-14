; Programmi utente di prova: girano in ring 3 e parlano col kernel solo con
; int 80h (eax = 0 esci, 1 stampa rsi byte da rdi). Vengono copiati in una
; pagina propria, quindi usano solo indirizzi relativi.
; SPDX-License-Identifier: MIT

SAY MACRO label, len
        lea     rdi, label
        mov     esi, len
        mov     eax, 1
        int     80h
ENDM

QUIT MACRO
        xor     eax, eax
        int     80h
        jmp     $
ENDM

PUBLIC ciao_start, ciao_end, crash_start, crash_end
PUBLIC priv_start, priv_end, spia_start, spia_end

.code

ciao_start LABEL BYTE
        SAY     ciao_msg, 24
        QUIT
ciao_msg db "Ciao da un programma! :)"
ciao_end LABEL BYTE

crash_start LABEL BYTE
        SAY     crash_msg, 30
        mov     eax, 100000h            ; memoria del kernel
        mov     qword ptr [rax], 0
        QUIT
crash_msg db "Provo a scrivere nel kernel..."
crash_end LABEL BYTE

priv_start LABEL BYTE
        SAY     priv_msg, 30
        cli                             ; istruzione riservata al kernel
        QUIT
priv_msg db "Provo a fermare il computer..."
priv_end LABEL BYTE

spia_start LABEL BYTE
        SAY     spia_msg, 30
        mov     edi, 100000h            ; puntatore del kernel passato a print
        mov     esi, 16
        mov     eax, 1
        int     80h
        QUIT
spia_msg db "Chiedo di leggere il kernel..."
spia_end LABEL BYTE

END
