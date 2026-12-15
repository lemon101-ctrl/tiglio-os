/* Multitasking preemptivo a turni: il timer cambia attivita' 100 volte al
   secondo. Le attivita' del kernel condividono la sua memoria; i programmi
   utente girano in ring 3 con tabelle delle pagine proprie.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define STACK_SIZE  (16 * 1024)
#define FRAME_AREA  544            /* 32 byte di shadow space + 512 di fxsave */
#define FRAME_QWORDS 22            /* 15 registri, vettore, errore, 5 di iretq */

/* posizioni nel frame salvato da isr.asm */
enum { R_R8 = 7, R_RCX = 12, R_RDX = 11, R_RSI = 10, R_RDI = 9, R_RAX = 14, R_VECTOR = 15, R_RIP = 17, R_CS = 18 };

Task tasks[MAX_TASKS];
static int current;
static int started;

/* messaggi dei programmi: li stampa il desktop, non l'interrupt */
#define MESSAGES 16
static char messages[MESSAGES][64];
static volatile u32 msg_head, msg_tail;

static int queue_full(void) { return (msg_head + 1) % MESSAGES == msg_tail; }

static void post(const char *text)
{
    u32 next = (msg_head + 1) % MESSAGES;
    if (next == msg_tail) return;           /* coda piena: si perde */
    str_copy(messages[msg_head], text, 64);
    msg_head = next;
}

int task_message(char *out)
{
    if (msg_tail == msg_head) return 0;
    str_copy(out, messages[msg_tail], 64);
    msg_tail = (msg_tail + 1) % MESSAGES;
    return 1;
}

void task_init(void)
{
    tasks[0].used = TASK_RUNNING;
    tasks[0].cr3 = kernel_cr3;
    str_copy(tasks[0].name, "desktop", sizeof(tasks[0].name));
    started = 1;
}

/* Chiamata dal timer: salva lo stack dell'attivita' corrente e sceglie la prossima. */
u64 task_schedule(u64 sp)
{
    if (!started) return sp;
    tasks[current].sp = sp;
    tasks[current].ticks++;
    do current = (current + 1) % MAX_TASKS;
    while (tasks[current].used != TASK_RUNNING);
    if (tasks[current].user_mem)            /* stack da usare al prossimo interrupt */
        set_kernel_stack(((u64)tasks[current].stack + STACK_SIZE) & ~15ULL);
    __writecr3(tasks[current].cr3);
    return tasks[current].sp;
}

Task *task_current(void) { return &tasks[current]; }

static int create(const char *name, u64 rip, u64 rsp, u64 cs, u64 ss,
                  void *user_mem, u64 cr3)
{
    u64 top, *frame;
    u8 *stack, *area;
    int id;

    for (id = 1; id < MAX_TASKS && tasks[id].used; id++) ;
    if (id == MAX_TASKS) return -1;
    stack = kmalloc(STACK_SIZE);
    if (!stack) return -1;
    memset(stack, 0, STACK_SIZE);

    top = ((u64)stack + STACK_SIZE) & ~15ULL;
    frame = (u64 *)(top - FRAME_QWORDS * 8);
    frame[R_RIP] = rip;
    frame[R_CS] = cs;
    frame[19] = 0x202;                     /* RFLAGS: interrupt abilitati */
    frame[20] = rsp ? rsp : top - 8;       /* RSP */
    frame[21] = ss;
    area = (u8 *)frame - FRAME_AREA;
    *(u16 *)(area + 32) = 0x037F;          /* controllo FPU */
    *(u32 *)(area + 32 + 24) = 0x1F80;     /* MXCSR */

    _disable();
    tasks[id].stack = stack;
    tasks[id].user_mem = user_mem;
    tasks[id].cr3 = cr3;
    tasks[id].sp = (u64)area;
    tasks[id].ticks = 0;
    tasks[id].work = 0;
    tasks[id].wake = 0;
    str_copy(tasks[id].name, name, sizeof(tasks[id].name));
    tasks[id].used = TASK_RUNNING;
    _enable();
    return id;
}

/* Attivita' del kernel. Ritorna il suo numero, oppure -1. */
int task_create(const char *name, void (*entry)(void))
{
    return create(name, (u64)entry, 0, 0x08, 0x10, 0, kernel_cr3);
}

/* Programma in ring 3, con l'immagine copiata nella sua memoria. */
int task_exec(const char *name, const u8 *image, u64 size, u64 mem, u64 entry)
{
    u64 cr3;
    int id;
    void *space = user_space_create(image, size, mem, &cr3);
    if (!space) return -1;
    id = create(name, USER_BASE + entry, USER_STACK + USER_STACK_SIZE - 40, 0x23, 0x1B, space, cr3);
    if (id < 0) kfree(space);
    else tasks[id].mem = mem;
    return id;
}

/* Il puntatore di un programma sta tutto nella sua memoria? */
static int owned(u64 ptr, u64 len)
{
    if (len > 0x800000) return 0;
    if (ptr >= USER_BASE && ptr + len <= USER_BASE + tasks[current].mem) return 1;
    return ptr >= USER_STACK && ptr + len <= USER_STACK + USER_STACK_SIZE;
}

static void release(int id)
{
    kfree(tasks[id].stack);
    kfree(tasks[id].user_mem);
    tasks[id].user_mem = 0;
    tasks[id].used = TASK_FREE;
}

int task_kill(int id)
{
    if (id <= 0 || id >= MAX_TASKS || id == current || tasks[id].used != TASK_RUNNING) return 0;
    _disable();
    tasks[id].used = TASK_DEAD;
    _enable();
    release(id);
    return 1;
}

/* Il desktop libera la memoria dei programmi finiti (non possono farlo da soli). */
void task_reap(void)
{
    int id;
    for (id = 1; id < MAX_TASKS; id++)
        if (tasks[id].used == TASK_DEAD) release(id);
}

static void end_current(const char *why, u64 number, int show)
{
    char out[64], num[24];
    str_copy(out, tasks[current].name, 12);
    str_copy(out + str_len(out), why, 40);
    if (show) {
        str_num(num, number, 1);
        str_copy(out + str_len(out), num, 8);
    }
    post(out);
    tasks[current].used = TASK_DEAD;
}

/* Un programma ha causato un'eccezione: muore solo lui. */
u64 task_fault(u64 sp)
{
    u64 *r = (u64 *)(sp + FRAME_AREA);
    end_current(T(" fermato: eccezione CPU ", " stopped: CPU exception "), r[R_VECTOR], 1);
    return task_schedule(sp);
}

/* Copia un testo del programma (finisce con 0) in out; -1 se non e' suo o troppo lungo. */
static int user_text(u64 ptr, char *out, int max)
{
    int i;
    for (i = 0; i < max; i++) {
        if (!owned(ptr + i, 1)) return -1;
        out[i] = ((const char *)ptr)[i];
        if (!out[i]) return i;
    }
    return -1;
}

u64 task_syscall(u64 sp)
{
    u64 *r = (u64 *)(sp + FRAME_AREA);
    u64 ptr = r[R_RDI], len = r[R_RSI];

    if (!tasks[current].user_mem) return sp;
    if (r[R_RAX] == 0) {
        app_show();
        end_current(T(" ha finito", " finished"), 0, 0);
        return task_schedule(sp);
    }
    if ((r[R_RAX] == 1 || r[R_RAX] == 2) && queue_full()) {
        r[R_RIP] -= 2;                  /* ripete int 80h al prossimo turno */
        return task_schedule(sp);
    }
    if (r[R_RAX] == 2) {                /* stampa un numero */
        char num[24];
        long long v = (long long)r[R_RDI];
        if (v < 0) { num[0] = '-'; str_num(num + 1, 0 - (u64)v, 1); }
        else str_num(num, (u64)v, 1);
        post(num);
        return sp;
    }
    if (r[R_RAX] == 4) {                /* tasto */
        app_show();
        r[R_RAX] = (u64)app_key();
        return sp;
    }
    if (r[R_RAX] == 5) {                /* attesa in centesimi di secondo */
        Task *t = &tasks[current];
        if (!t->wake) {
            app_show();
            t->wake = ticks + (ptr > 6000 ? 6000 : ptr) + 1;
        }
        if (ticks < t->wake) {
            r[R_RIP] -= 2;              /* ripete int 80h e intanto cede la CPU */
            return task_schedule(sp);
        }
        t->wake = 0;
        return sp;
    }
    if (r[R_RAX] == 6) {                /* numero a caso da 0 a n-1 */
        static u64 state;
        state = (state + ticks + 1) * 6364136223846793005ULL;
        r[R_RAX] = ptr ? (state >> 33) % ptr : 0;
        return sp;
    }
    if (r[R_RAX] == 7) {                /* colore di un punto */
        r[R_RAX] = (u64)app_pixel(r[R_RDI], r[R_RSI]);
        return sp;
    }
    if (r[R_RAX] == 8) {                /* numero sullo schermo */
        long long color = (long long)r[R_R8];
        if (color >= 1 && color <= 6) app_number(r[R_RDI], r[R_RSI], r[R_RDX], (int)color - 1);
        return sp;
    }
    if (r[R_RAX] == 3) {                /* rettangolo sul disegno */
        long long color = (long long)r[R_R8];
        if (color >= 1 && color <= 6)
            app_rect(r[R_RDI], r[R_RSI], r[R_RDX], r[R_RCX], (int)color - 1);
        return sp;
    }
    if (r[R_RAX] == 100) {              /* mostra lo schermo del programma */
        if (owned(ptr, APP_W * APP_H * 4)) app_present((const u32 *)ptr);
        return sp;
    }
    if (r[R_RAX] == 107) { r[R_RAX] = (u64)app_theme(); return sp; }
    if (r[R_RAX] == 110) {              /* suono: frame stereo a 16 bit, 48 kHz */
        r[R_RAX] = len <= 16384 && owned(ptr, len * 4) ? (u64)audio_write((const short *)ptr, (int)len) : 0;
        return sp;
    }
    if (r[R_RAX] == 111) { r[R_RAX] = (u64)(long long)audio_space(); return sp; }
    if (r[R_RAX] == 112) {              /* copia negli appunti */
        if (len < FS_SIZE && owned(ptr, len)) app_clipboard((const char *)ptr, (int)len);
        return sp;
    }
    if (r[R_RAX] >= 113 && r[R_RAX] <= 115) {   /* file di musica condivisi */
        char name[FS_NAME];
        u64 buf = r[R_RSI], n = r[R_RDX];
        if (r[R_RAX] == 115) {
            r[R_RAX] = owned(buf, FS_NAME) && app_music_name((int)ptr, name) ? (memcpy((void *)buf, name, FS_NAME), 1) : 0;
            return sp;
        }
        if (user_text(ptr, name, FS_NAME) < 0 || n >= FS_SIZE || !owned(buf, n)) { r[R_RAX] = (u64)-1; return sp; }
        r[R_RAX] = r[R_RAX] == 113 ? (u64)(long long)app_music_read(name, (u8 *)buf, (int)n)
                                   : (u64)app_music_write(name, (const u8 *)buf, (int)n);
        return sp;
    }
    if (r[R_RAX] == 116) {              /* notifica */
        char title[40], text[100];
        if (user_text(ptr, title, 40) >= 0 && user_text(len, text, 100) >= 0) {
            notify(title, text);
            audio_chime();
        }
        return sp;
    }
    if (r[R_RAX] == 106) { r[R_RAX] = (u64)lang_it; return sp; }
    if (r[R_RAX] == 101) { r[R_RAX] = (u64)app_event(); return sp; }
    if (r[R_RAX] == 102) { r[R_RAX] = (u64)app_mouse(); return sp; }
    if (r[R_RAX] == 103) { r[R_RAX] = ticks; return sp; }
    if (r[R_RAX] == 104) {              /* salva i dati del programma */
        if (len < FS_SIZE && owned(ptr, len)) app_save(tasks[current].name, (const u8 *)ptr, (int)len);
        return sp;
    }
    if (r[R_RAX] == 105) {
        r[R_RAX] = len < FS_SIZE && owned(ptr, len) ? (u64)app_restore(tasks[current].name, (u8 *)ptr, (int)len) : 0;
        return sp;
    }
    if (r[R_RAX] == 1) {
        char text[61];
        u64 i;
        /* il puntatore deve stare tutto nelle pagine del programma */
        if (len > 60 || !owned(ptr, len)) {
            post(T("Kernel: richiesta di stampa rifiutata", "Kernel: print request refused"));
            r[R_RAX] = (u64)-1;
            return sp;
        }
        for (i = 0; i < len; i++) text[i] = ((const char *)ptr)[i];
        text[len] = 0;
        post(text);
        r[R_RAX] = 0;
    }
    return sp;
}
