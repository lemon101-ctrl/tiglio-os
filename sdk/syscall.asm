; tg_syscall(numero, a, b, c): porta i parametri nei registri di Tiglio e
; chiama il kernel. SPDX-License-Identifier: MIT
PUBLIC tg_syscall
.code
tg_syscall PROC
        push    rdi
        push    rsi
        mov     rax, rcx
        mov     rdi, rdx
        mov     rsi, r8
        mov     rdx, r9
        int     80h
        pop     rsi
        pop     rdi
        ret
tg_syscall ENDP
END
