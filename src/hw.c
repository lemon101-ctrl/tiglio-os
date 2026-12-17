/* Interrupt, timer, tastiera e mouse PS/2. SPDX-License-Identifier: MIT */
#include "tiglio.h"

void load_gdt(void);
void load_tss(void);
void isr_syscall(void);
extern u64 isr_table[48];

#pragma pack(push, 1)
typedef struct { u16 lo, sel; u8 ist, flags; u16 mid; u32 hi, zero; } Gate;
typedef struct { u16 limit; u64 base; } Idtr;
#pragma pack(pop)

static Gate idt[256];
volatile u64 ticks;
volatile int mouse_x, mouse_y, mouse_buttons, mouse_wheel;

static volatile KeyEvent queue[64];
static volatile u32 q_head, q_tail;
static int shift, ctrl, extended;
static u8 packet[4];
static int packet_n, packet_size = 3;

static void push_key(int type, char ch)
{
    u32 next = (q_head + 1) % 64;
    if (next == q_tail) return;
    queue[q_head].type = type;
    queue[q_head].ch = ch;
    q_head = next;
}

int input_key(KeyEvent *out)
{
    if (q_tail == q_head) return 0;
    out->type = queue[q_tail].type;
    out->ch = queue[q_tail].ch;
    q_tail = (q_tail + 1) % 64;
    return 1;
}

/* scancode set 1, disposizione US */
static const char plain[58] =
    "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
static const char upper[58] =
    "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";

/* Disposizione italiana. Le lettere accentate diventano quelle semplici:
   il font non le ha ancora. */
static const char it_plain[58] =
    "\0\0331234567890'i\b\tqwertyuiope+\n\0asdfghjkloa\\\0uzxcvbnm,.-\0*\0 ";
static const char it_upper[58] =
    "\0\033!\"L$%&/()=?^\b\tQWERTYUIOPe*\n\0ASDFGHJKLoa|\0uZXCVBNM;:_\0*\0 ";
int layout_it = 1;
static int altgr;
int key_shift;

static char altgr_char(u8 code)
{
    if (code == 0x27) return '@';
    if (code == 0x28) return '#';
    if (code == 0x1A) return shift ? '{' : '[';
    if (code == 0x1B) return shift ? '}' : ']';
    return 0;
}

static void keyboard(u8 code)
{
    char c;
    if (code == 0xE0) { extended = 1; return; }
    if (extended) {
        extended = 0;
        if (code == 0x48) push_key(EV_UP, 0);                       /* frecce */
        if (code == 0x50) push_key(EV_DOWN, 0);
        if (code == 0x4B) push_key(EV_LEFT, 0);
        if (code == 0x4D) push_key(EV_RIGHT, 0);
        if (code == 0x49) push_key(EV_PGUP, 0);
        if (code == 0x51) push_key(EV_PGDN, 0);
        if (code == 0x47) push_key(EV_HOME, 0);
        if (code == 0x4F) push_key(EV_END, 0);
        if (code == 0x53) push_key(EV_DEL, 0);
        if ((code & 0x7F) == 0x38) altgr = !(code & 0x80);
        if ((code & 0x7F) == 0x1D && !altgr) ctrl = !(code & 0x80);
        return;
    }
    if (code == 0x2A || code == 0x36) { shift = key_shift = 1; return; }
    if (code == 0xAA || code == 0xB6) { shift = key_shift = 0; return; }
    if (code == 0x1D || code == 0x9D) { ctrl = code == 0x1D; return; }
    if (code & 0x80) return;
    if (ctrl && !altgr) {                           /* C, X, V */
        if (code == 0x2E) push_key(EV_COPY, 0);
        if (code == 0x2D) push_key(EV_CUT, 0);
        if (code == 0x2F) push_key(EV_PASTE, 0);
        if (code == 0x1F) push_key(EV_SAVE, 0);         /* S */
        if (code == 0x18) push_key(EV_OPEN, 0);         /* O */
        if (code == 0x31) push_key(EV_NEW, 0);          /* N */
        if (code == 0x39) push_key(EV_SUGGEST, 0);      /* spazio */
        if (code == 0x21) push_key(EV_FIND, 0);         /* F */
        if (code == 0x2C) push_key(EV_UNDO, 0);         /* Z */
        if (code == 0x1E) push_key(EV_SELALL, 0);       /* A */
        return;
    }
    if (code == 0x41) { push_key(EV_F7, 0); return; }
    if (code == 0x42) { push_key(EV_F8, 0); return; }
    if (code == 0x43) { push_key(EV_F9, 0); return; }
    if (code == 0x44) { push_key(EV_F10, 0); return; }
    if (code == 0x57) { push_key(EV_F11, 0); return; }
    if (code == 0x58) { push_key(EV_F12, 0); return; }
    if (code == 0x47 || code == 0x4F || code == 0x53) {       /* tastierino senza Bloc Num */
        push_key(code == 0x47 ? EV_HOME : code == 0x4F ? EV_END : EV_DEL, 0);
        return;
    }
    if (code >= 0x3B && code <= 0x40) { push_key(EV_F1 + (code - 0x3B), 0); return; }
    if (layout_it && code == 0x56) { push_key(EV_KEY, shift ? '>' : '<'); return; }
    if (code >= 58) return;
    if (layout_it && altgr) c = altgr_char(code);
    else if (layout_it) c = shift ? it_upper[code] : it_plain[code];
    else c = shift ? upper[code] : plain[code];
    if (c == '\t') push_key(EV_TAB, 0);
    else if (c == 27) push_key(EV_ESC, 0);
    else if (c) push_key(EV_KEY, c);
}

static void mouse(u8 byte)
{
    int dx, dy, x, y;
    if (packet_n == 0 && !(byte & 0x08)) return;   /* risincronizza */
    packet[packet_n++] = byte;
    if (packet_n < packet_size) return;
    if (packet_size == 4) mouse_wheel += (signed char)packet[3];
    packet_n = 0;
    dx = packet[1] - ((packet[0] & 0x10) ? 256 : 0);
    dy = packet[2] - ((packet[0] & 0x20) ? 256 : 0);
    x = mouse_x + dx;
    y = mouse_y - dy;
    mouse_x = x < 0 ? 0 : x >= screen_w ? screen_w - 1 : x;
    mouse_y = y < 0 ? 0 : y >= screen_h ? screen_h - 1 : y;
    mouse_buttons = packet[0] & 7;
}

u64 interrupt_handler(u64 vector, u64 sp)
{
    if (vector == 128) return task_syscall(sp);
    if (vector < 32) {
        char n[24];
        /* CS salvato: se l'errore viene dal ring 3 muore solo il programma */
        if (((u64 *)(sp + 544))[18] & 3) return task_fault(sp);
        /* altrimenti e' un errore del kernel: panic */
        str_num(n, vector, 1);
        gfx_rect(0, 0, screen_w, screen_h, 0x7a1f1f);
        gfx_clip_off();
        ui_text(40, 40, "KERNEL PANIC - eccezione CPU n.", 0xffffff, F_TITLE);
        ui_text(40, 80, n, 0xffffff, F_HERO);
        gfx_flip();
        _disable();
        for (;;) __halt();
    }
    if (vector == 32) { ticks++; audio_tick(); sp = task_schedule(sp); }
    else if (vector == 33) keyboard(__inbyte(0x60));
    else if (vector == 44) mouse(__inbyte(0x60));
    if (vector >= 40) __outbyte(0xA0, 0x20);
    __outbyte(0x20, 0x20);
    return sp;
}

static void wait_write(void) { int n = 100000; while (n-- && (__inbyte(0x64) & 2)) ; }
static void wait_read(void)  { int n = 100000; while (n-- && !(__inbyte(0x64) & 1)) ; }

static void mouse_cmd(u8 cmd)
{
    wait_write(); __outbyte(0x64, 0xD4);
    wait_write(); __outbyte(0x60, cmd);
    wait_read();  __inbyte(0x60);                   /* ACK */
}

static void ps2_init(void)
{
    u8 config;
    int n = 64;
    while (n-- && (__inbyte(0x64) & 1)) __inbyte(0x60);
    wait_write(); __outbyte(0x64, 0xA8);            /* abilita porta mouse */
    wait_write(); __outbyte(0x64, 0x20);
    wait_read();  config = __inbyte(0x60);
    config = (u8)((config | 0x43) & ~0x30);         /* IRQ1, IRQ12, traduzione */
    wait_write(); __outbyte(0x64, 0x60);
    wait_write(); __outbyte(0x60, config);
    mouse_cmd(0xF6);
    mouse_cmd(0xF3); mouse_cmd(200);                /* sequenza per la rotella */
    mouse_cmd(0xF3); mouse_cmd(100);
    mouse_cmd(0xF3); mouse_cmd(80);
    mouse_cmd(0xF2);
    wait_read();
    if (__inbyte(0x60) == 3) packet_size = 4;
    mouse_cmd(0xF4);
}

void interrupts_init(void)
{
    Idtr idtr;
    int i;

    _disable();
    load_gdt();
    for (i = 0; i < 48; i++) {
        u64 a = isr_table[i];
        idt[i].lo = (u16)a;
        idt[i].sel = 0x08;
        idt[i].flags = 0x8E;
        idt[i].mid = (u16)(a >> 16);
        idt[i].hi = (u32)(a >> 32);
    }
    {                                       /* int 80h, chiamabile dal ring 3 */
        u64 a = (u64)isr_syscall;
        idt[128].lo = (u16)a;
        idt[128].sel = 0x08;
        idt[128].flags = 0xEE;
        idt[128].mid = (u16)(a >> 16);
        idt[128].hi = (u32)(a >> 32);
    }
    load_tss();
    idtr.limit = sizeof(idt) - 1;
    idtr.base = (u64)idt;
    __lidt(&idtr);

    /* spegne l'APIC locale: si usa il PIC classico */
    __writemsr(0x1B, __readmsr(0x1B) & ~(1ULL << 11));

    __outbyte(0x20, 0x11); __outbyte(0xA0, 0x11);
    __outbyte(0x21, 32);   __outbyte(0xA1, 40);
    __outbyte(0x21, 4);    __outbyte(0xA1, 2);
    __outbyte(0x21, 1);    __outbyte(0xA1, 1);

    __outbyte(0x43, 0x36);                          /* PIT a 100 Hz */
    __outbyte(0x40, 11932 & 0xFF);
    __outbyte(0x40, 11932 >> 8);

    ps2_init();
    __outbyte(0x21, 0xF8);                          /* IRQ0, 1, 2 */
    __outbyte(0xA1, 0xEF);                          /* IRQ12 */
    _enable();
}

/* Porta seriale COM1: un diario per chi sviluppa (errori delle pagine, richieste del browser).
   Senza porta seriale i byte si perdono e basta. */
static int serial_ready;
int debug_serial = TIGLIO_SERIAL_LOG;    /* 1: copia la console delle pagine sulla seriale (per provare il browser) */
void debug_log(const char *s, int n)
{
    int i, k;
    if (!debug_serial) return;
    if (!serial_ready) {
        __outbyte(0x3F9, 0); __outbyte(0x3FB, 0x80); __outbyte(0x3F8, 1); __outbyte(0x3F9, 0);
        __outbyte(0x3FB, 3); __outbyte(0x3FA, 0xC7); __outbyte(0x3FC, 3);
        serial_ready = 1;
    }
    for (i = 0; i < n && s[i]; i++) {
        for (k = 0; k < 100000 && !(__inbyte(0x3FD) & 0x20); k++) ;
        __outbyte(0x3F8, (u8)s[i]);
    }
}
