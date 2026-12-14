/* Multitasking preemptivo a turni: il timer cambia attivita' 100 volte al
   secondo. Le attivita' condividono la memoria del kernel (non c'e' ancora
   isolamento). SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define STACK_SIZE  (16 * 1024)
#define FRAME_AREA  544            /* 32 byte di shadow space + 512 di fxsave */
#define FRAME_QWORDS 22            /* 15 registri, vettore, errore, 5 di iretq */

Task tasks[MAX_TASKS];
static int current;
static int started;

void task_init(void)
{
    tasks[0].used = 1;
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
    while (!tasks[current].used);
    return tasks[current].sp;
}

Task *task_current(void) { return &tasks[current]; }

/* Ritorna il numero della nuova attivita', oppure -1. */
int task_create(const char *name, void (*entry)(void))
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
    frame[17] = (u64)entry;        /* RIP */
    frame[18] = 0x08;              /* CS */
    frame[19] = 0x202;             /* RFLAGS: interrupt abilitati */
    frame[20] = top - 8;           /* RSP */
    frame[21] = 0x10;              /* SS */
    area = (u8 *)frame - FRAME_AREA;
    *(u16 *)(area + 32) = 0x037F;          /* controllo FPU */
    *(u32 *)(area + 32 + 24) = 0x1F80;     /* MXCSR */

    _disable();
    tasks[id].stack = stack;
    tasks[id].sp = (u64)area;
    tasks[id].ticks = 0;
    tasks[id].work = 0;
    str_copy(tasks[id].name, name, sizeof(tasks[id].name));
    tasks[id].used = 1;
    _enable();
    return id;
}

int task_kill(int id)
{
    if (id <= 0 || id >= MAX_TASKS || id == current || !tasks[id].used) return 0;
    _disable();
    tasks[id].used = 0;
    _enable();
    kfree(tasks[id].stack);
    return 1;
}
