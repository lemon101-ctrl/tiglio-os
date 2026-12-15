; Funzioni di Windows tradotte in chiamate di Tiglio, per i programmi .exe
; convertiti in .tig. Il convertitore copia questo codice dopo l'immagine del
; programma e collega le importazioni a queste funzioni.
; Convenzione Windows x64: parametri in rcx, rdx, r8, r9; rbx, rsi, rdi, r12-r15
; si conservano. Tiglio: numero in rax, parametri in rdi, rsi, rdx; int 80h.
; SPDX-License-Identifier: MIT

PUBLIC ws_entry, ws_real, ws_heap, ws_heap_end
PUBLIC ws_ExitProcess, ws_GetStdHandle, ws_WriteFile, ws_ReadFile, ws_Sleep
PUBLIC ws_GetTickCount, ws_GetModuleHandle, ws_GetCommandLine, ws_GetProcessHeap
PUBLIC ws_HeapAlloc, ws_HeapFree, ws_HeapReAlloc, ws_VirtualAlloc, ws_VirtualFree
PUBLIC ws_GetLastError, ws_SetLastError, ws_MessageBoxA, ws_lstrlenA, ws_ReturnTrue

.code

; Punto di partenza: chiama il programma e chiude con il suo codice d'uscita.
ws_entry PROC
        sub     rsp, 40
        call    qword ptr [ws_real]
        mov     ecx, eax
        call    ws_ExitProcess
ws_entry ENDP

ALIGN 8
ws_real     dq 0            ; inizio vero del programma (scritto dal convertitore)
ws_heap     dq 0            ; prossimo byte libero della memoria dinamica
ws_heap_end dq 0
ws_empty    dq 0            ; riga di comando vuota

ws_ExitProcess PROC
        xor     eax, eax
        int     80h
        jmp     ws_ExitProcess
ws_ExitProcess ENDP

ws_GetStdHandle PROC
        mov     rax, rcx
        ret
ws_GetStdHandle ENDP

; Stampa rdx byte da rcx, una riga del terminale per volta (al massimo 60).
ws_puts PROC
        push    rbx
        push    r12
        push    rdi
        push    rsi
        mov     rbx, rcx
        mov     r12, rdx
next_line:
        test    r12, r12
        jz      puts_done
        xor     ecx, ecx
scan:
        cmp     rcx, r12
        je      found
        cmp     rcx, 60
        je      found
        cmp     byte ptr [rbx + rcx], 10
        je      found
        inc     rcx
        jmp     scan
found:
        mov     r8, rcx
        mov     rsi, rcx
        test    rsi, rsi
        jz      no_cr
        cmp     byte ptr [rbx + rsi - 1], 13
        jne     no_cr
        dec     rsi
no_cr:
        mov     rdi, rbx
        mov     eax, 1
        push    r8
        int     80h
        pop     r8
        add     rbx, r8
        sub     r12, r8
        test    r12, r12
        jz      puts_done
        cmp     byte ptr [rbx], 10
        jne     next_line
        inc     rbx
        dec     r12
        jmp     next_line
puts_done:
        pop     rsi
        pop     rdi
        pop     r12
        pop     rbx
        ret
ws_puts ENDP

; WriteFile e WriteConsoleA: (handle, testo, lunghezza, scritti*, ...)
ws_WriteFile PROC
        test    r9, r9
        jz      no_count
        mov     dword ptr [r9], r8d
no_count:
        mov     rcx, rdx
        mov     edx, r8d
        sub     rsp, 40
        call    ws_puts
        add     rsp, 40
        mov     eax, 1
        ret
ws_WriteFile ENDP

; ReadFile e ReadConsoleA: per ora non arriva niente (0 byte letti).
ws_ReadFile PROC
        test    r9, r9
        jz      no_read
        mov     dword ptr [r9], 0
no_read:
        mov     eax, 1
        ret
ws_ReadFile ENDP

ws_Sleep PROC
        push    rdi
        mov     eax, ecx
        xor     edx, edx
        mov     ecx, 10
        div     ecx
        mov     edi, eax
        mov     eax, 5
        int     80h
        pop     rdi
        ret
ws_Sleep ENDP

ws_GetTickCount PROC
        mov     eax, 103
        int     80h
        imul    rax, rax, 10
        ret
ws_GetTickCount ENDP

ws_GetModuleHandle PROC
        mov     rax, 8000000000h
        ret
ws_GetModuleHandle ENDP

ws_GetCommandLine PROC
        lea     rax, ws_empty
        ret
ws_GetCommandLine ENDP

ws_GetProcessHeap PROC
        mov     eax, 1
        ret
ws_GetProcessHeap ENDP

; Memoria che cresce soltanto: davanti a ogni blocco la sua misura.
ws_alloc PROC                       ; rcx = byte, ritorna rax (0 se finita)
        add     rcx, 31
        and     rcx, -16
        mov     rax, qword ptr [ws_heap]
        lea     rdx, [rax + rcx]
        cmp     rdx, qword ptr [ws_heap_end]
        ja      no_mem
        mov     qword ptr [ws_heap], rdx
        sub     rcx, 16
        mov     qword ptr [rax], rcx
        add     rax, 16
        ret
no_mem:
        xor     eax, eax
        ret
ws_alloc ENDP

ws_HeapAlloc PROC                   ; (heap, flags, byte): la memoria nuova e' gia' a zero
        mov     rcx, r8
        jmp     ws_alloc
ws_HeapAlloc ENDP

ws_HeapReAlloc PROC                 ; (heap, flags, vecchio, byte)
        push    rsi
        push    rdi
        push    rbx
        mov     rbx, r8
        mov     rcx, r9
        push    r9
        sub     rsp, 32
        call    ws_alloc
        add     rsp, 32
        pop     r9
        test    rax, rax
        jz      re_done
        test    rbx, rbx
        jz      re_done
        mov     rcx, qword ptr [rbx - 16]
        cmp     rcx, r9
        jbe     re_copy
        mov     rcx, r9
re_copy:
        mov     rsi, rbx
        mov     rdi, rax
        rep movsb
re_done:
        pop     rbx
        pop     rdi
        pop     rsi
        ret
ws_HeapReAlloc ENDP

ws_VirtualAlloc PROC                ; (indirizzo, byte, ...): solo memoria nuova
        mov     rcx, rdx
        add     rcx, 4095
        and     rcx, -4096
        mov     rax, qword ptr [ws_heap]
        add     rax, 4095
        and     rax, -4096
        lea     rdx, [rax + rcx]
        cmp     rdx, qword ptr [ws_heap_end]
        ja      no_virtual
        mov     qword ptr [ws_heap], rdx
        ret
no_virtual:
        xor     eax, eax
        ret
ws_VirtualAlloc ENDP

ws_HeapFree PROC
ws_HeapFree ENDP
ws_VirtualFree PROC
ws_VirtualFree ENDP
ws_ReturnTrue PROC
        mov     eax, 1
        ret
ws_ReturnTrue ENDP

ws_GetLastError PROC
        xor     eax, eax
        ret
ws_GetLastError ENDP

ws_SetLastError PROC
        ret
ws_SetLastError ENDP

ws_lstrlenA PROC
        xor     eax, eax
len_loop:
        cmp     byte ptr [rcx + rax], 0
        je      len_done
        inc     rax
        jmp     len_loop
len_done:
        ret
ws_lstrlenA ENDP

; MessageBoxA(finestra, testo, titolo, tipo): titolo e testo nel terminale.
ws_MessageBoxA PROC
        push    rbx
        push    rsi
        sub     rsp, 40
        mov     rbx, rdx
        mov     rsi, r8
        test    rsi, rsi
        jz      no_title
        mov     rcx, rsi
        call    ws_lstrlenA
        mov     rdx, rax
        mov     rcx, rsi
        call    ws_puts
no_title:
        test    rbx, rbx
        jz      box_done
        mov     rcx, rbx
        call    ws_lstrlenA
        mov     rdx, rax
        mov     rcx, rbx
        call    ws_puts
box_done:
        add     rsp, 40
        pop     rsi
        pop     rbx
        mov     eax, 1
        ret
ws_MessageBoxA ENDP

END
