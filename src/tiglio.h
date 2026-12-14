/* Tiglio OS - tipi e interfacce comuni. SPDX-License-Identifier: MIT */
#pragma once

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;

/* intrinsics MSVC, dichiarati a mano per non dipendere da alcun SDK */
void __outbyte(unsigned short, unsigned char);
unsigned char __inbyte(unsigned short);
void __outword(unsigned short, unsigned short);
unsigned short __inword(unsigned short);
#pragma intrinsic(__outword, __inword)
void __outdword(unsigned short, unsigned long);
unsigned long __indword(unsigned short);
#pragma intrinsic(__outdword, __indword)
unsigned __int64 __readmsr(unsigned long);
void __writemsr(unsigned long, unsigned __int64);
void __lidt(void *);
void _enable(void);
void _disable(void);
void __halt(void);
#pragma intrinsic(__outbyte, __inbyte, __readmsr, __writemsr, __lidt, _enable, _disable, __halt)

/* --- dati raccolti dal bootloader --- */
typedef struct {
    u32 *fb;
    u32 width, height, pitch;
    int rgb;            /* 1 se il framebuffer e' RGB invece di BGR */
    u64 ram_bytes;
    u64 heap_base, heap_size;   /* la regione libera piu' grande */
    void *reset_system; /* servizio UEFI runtime per riavvio/spegnimento */
} BootInfo;

void kernel_main(BootInfo *bi);

/* --- grafica (gfx.c) --- */
typedef struct { u32 offset; u8 w, h; signed char x, y; u8 advance; } Glyph;
typedef struct { const Glyph *glyphs; const u8 *pixels; int line; } Font;
extern const Font fonts[];                  /* generati da tools/art2c.py */
extern const u32 *const icon_art[3];
extern const u8 *const glyph_art, *const cursor_art[4];
enum { F_SMALL, F_BODY, F_BOLD, F_TITLE, F_HERO, F_MONO };
enum { G_CLOSE, G_BACK, G_FORWARD, G_RELOAD, G_LOCK, G_PLUS, G_SEARCH, G_TRASH };
void gfx_init(BootInfo *bi);
void gfx_flip(void);
void gfx_clip(int x, int y, int w, int h);
void gfx_clip_off(void);
void gfx_rect(int x, int y, int w, int h, u32 color);
void gfx_round(int x, int y, int w, int h, int r, u32 color, int alpha);
void gfx_grad(int x, int y, int w, int h, int r, u32 top, u32 bottom);
void gfx_shadow(int x, int y, int w, int h, int r, int spread, int strength);
void gfx_icon(int id, int x, int y, int size);          /* 0 = 56, 1 = 44, 2 = 24 punti */
void gfx_glyph(int id, int x, int y, u32 color);
void gfx_pointer(int style, int x, int y);
void gfx_wallpaper(int theme);
int  ui_char(int x, int y, char c, u32 color, int font);
int  ui_text(int x, int y, const char *s, u32 color, int font);
void ui_center(int x, int y, int w, const char *s, u32 color, int font);
void ui_fit(int x, int y, const char *s, u32 color, int font, int max);
int  ui_width(const char *s, int font);
int  ui_char_width(char c, int font);
int  ui_height(int font);
void ui_hits_reset(void);
void ui_hits_owner(int owner);
void ui_hit(int x, int y, int w, int h, int code);
int  ui_hit_at(int owner, int x, int y);
int  ui_hover(int x, int y, int w, int h);
void ui_button(int x, int y, int w, int h, const char *label, int style, int code);
extern int screen_w, screen_h;

/* --- interrupt e input --- */
enum { EV_NONE, EV_KEY, EV_F1, EV_F2, EV_F3, EV_F4, EV_F5, EV_F6, EV_TAB, EV_ESC,
       EV_COPY, EV_CUT, EV_PASTE,
       EV_F7, EV_UP, EV_DOWN, EV_F8,
       EV_F9, EV_LEFT, EV_RIGHT, EV_PGUP, EV_PGDN };
typedef struct { int type; char ch; } KeyEvent;
void interrupts_init(void);
int  input_key(KeyEvent *out);
extern volatile u64 ticks;              /* 100 al secondo */
extern volatile int mouse_x, mouse_y, mouse_buttons, mouse_wheel;

/* --- file system in RAM --- */
#define FS_FILES 64
#define FS_OLD_FILES 16          /* tabella dei dischi fino alla 0.7 */
#define FS_NAME  24
#define FS_SIZE  2048
typedef struct { int used; char name[FS_NAME]; int len; char data[FS_SIZE]; } File;
extern File fs[FS_FILES];
File *fs_find(const char *name);
File *fs_create(const char *name);

/* --- disco --- */
enum { DISK_NONE, DISK_OK, DISK_FOREIGN, DISK_ERROR };
extern int disk_state;
int disk_init(void);    /* 1 se ha caricato i file dal disco */
int disk_save(void);    /* 1 se salvato */

/* --- memoria --- */
void mem_init(u64 base, u64 size);
void *kmalloc(u64 size);
void kfree(void *p);
u64  mem_free_bytes(void);

/* --- attivita' --- */
#define MAX_TASKS 8
#define USER_BASE 0x8000000000ULL   /* dove ogni programma vede se stesso */
enum { TASK_FREE, TASK_RUNNING, TASK_DEAD };
typedef struct {
    int used;
    char name[12];
    u64 sp;
    u64 cr3;
    void *user_mem;         /* 0 per le attivita' del kernel */
    u8 *stack;
    volatile u64 ticks;     /* tempo di CPU ricevuto */
    volatile u64 work;      /* risultato del lavoro, scritto dall'attivita' */
    u64 wake;               /* programma in attesa fino a questo tick */
} Task;
extern Task tasks[MAX_TASKS];
void  task_init(void);
u64   task_schedule(u64 sp);
Task *task_current(void);
int   task_create(const char *name, void (*entry)(void));
int   task_kill(int id);
int   task_exec(const char *name, const u8 *code, u64 size);
void  task_reap(void);
int   task_message(char *out);
u64   task_fault(u64 sp);
u64   task_syscall(u64 sp);
void  set_kernel_stack(u64 top);

/* --- pagine --- */
void __writecr3(unsigned __int64);
#pragma intrinsic(__writecr3)
extern u64 kernel_cr3;
void  paging_init(void);
void *user_space_create(const u8 *code, u64 size, u64 *cr3);

/* --- cio' che il desktop offre ai programmi --- */
void app_print(const char *text);                                   /* nel terminale */
void app_rect(long long x, long long y, long long w, long long h, int color);  /* sul suo schermo */
void app_number(long long x, long long y, long long value, int color);
int  app_pixel(long long x, long long y);   /* colore 1-6, 0 fuori dallo schermo */
int  app_key(void);                         /* ultimo tasto premuto, 0 se nessuno */
void app_show(void);                        /* mostra cio' che e' stato disegnato */

/* --- app Codice (code.c) --- */
typedef struct { int level; const char *title_it, *title_en, *text_it, *text_en, *code, *expect; } Lesson;
extern const Lesson lessons[];
extern const int lesson_count;
void code_open(void);
void code_key(int type, char c);
void code_click(int code, int px, int py);
void code_draw(int x, int y, const u8 *screen, const u32 *palette);
void code_message(const char *text);        /* cio' che scrive il programma */
void code_finished(void);
int  lesson_run(const char *source);        /* 1 se compilato e avviato */
void lesson_stop(void);
int  lesson_running(void);

/* --- Tiglio Store --- */
typedef struct { const char *id, *name_it, *name_en, *desc_it, *desc_en, *source; } StoreApp;
extern const StoreApp store_apps[];
extern const int store_count;
extern int layout_it;       /* 1 = tastiera italiana */

/* --- hardware PCI --- */
#define MAX_PCI 32
typedef struct { u8 bus, slot, function, class_id, subclass; u16 vendor, device; } PciDevice;
extern PciDevice pci_devices[MAX_PCI];
extern int pci_count;
void pci_scan(void);
u32  pci_read(const PciDevice *d, int reg);
void pci_write(const PciDevice *d, int reg, u32 value);
const PciDevice *pci_wifi(void);
const PciDevice *pci_bluetooth(void);

/* --- rete --- */
void net_init(void);
void net_poll(void);
void net_ping(const char *target);
int  net_present(void);
u32  net_ip(void);
void net_format_ip(char *out, u32 ip);

void net_send_tcp(u32 dst, const u8 *segment, int len);
int  net_parse_ip(const char *s, u32 *out);
void net_dns_start(const char *name);
int  net_dns_result(u32 *ip);       /* 1 trovato, -1 fallito, 0 in attesa */

/* --- HTTPS (tls.c) --- */
#define TLS_TO_NET   1      /* record cifrati da spedire */
#define TLS_FROM_NET 2      /* aspetta record dalla rete */
#define TLS_TO_APP   4      /* si puo' scrivere la richiesta */
#define TLS_FROM_APP 8      /* c'e' testo in chiaro da leggere */
#define TLS_CLOSED   16
int  tls_start(const char *host);
int  tls_state(void);
u8  *tls_buffer(int which, int *len);
void tls_done(int which, int n);
void tls_flush(void);
int  tls_error(void);

/* --- browser --- */
void web_receive(u32 from, const u8 *segment, int len);
void web_poll(void);
void web_open(const char *text);
void web_key(int type, char c);
void web_draw(int x, int y, int w, int h);      /* finestra intera */
void web_click(int code, int mx);
void web_scroll(int lines);
int  web_loading(void);

/* --- formato .tig --- */
int  tig_build(const char *source, char *out);      /* lunghezza, 0 se errore */
int  tig_run(const char *name, const char *data, int len);      /* attivita', -1 se errore */

/* --- lingua --- */
extern int lang_it;                     /* 1 italiano, 0 inglese */
#define T(it, en) (lang_it ? (it) : (en))
const char *semi_canon(const char *word);   /* parole inglesi di Semi -> italiane */

/* --- stringhe --- */
int  str_len(const char *s);
int  str_eq(const char *a, const char *b);
void str_copy(char *dst, const char *src, int max);
void str_num(char *dst, u64 n, int min_digits);
void *memset(void *d, int c, unsigned __int64 n);
void *memcpy(void *d, const void *s, unsigned __int64 n);
