; Aiuti in assembly per JavaScript dentro Tiglio OS. SPDX-License-Identifier: MIT
.code

; __chkstk: la pila e' gia' tutta disponibile, non serve sondarla.
__chkstk PROC
    ret
__chkstk ENDP

; void js_switch_call(void (*fn)(void *), void *arg, void *stack_top)
; Chiama fn(arg) su una pila tutta sua: il motore JavaScript ne usa molta.
js_switch_call PROC
    push rbp
    mov rbp, rsp
    mov rsp, r8
    and rsp, -16
    sub rsp, 32
    mov rax, rcx
    mov rcx, rdx
    call rax
    mov rsp, rbp
    pop rbp
    ret
js_switch_call ENDP

END
