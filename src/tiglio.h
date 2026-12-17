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
typedef struct { const Glyph *glyphs; const u8 *pixels; int line; const u16 *xcp; const Glyph *xglyphs; int xcount, ascent; } Font;
extern const Font fonts[];                  /* generati da tools/art2c.py */
extern const u16 *const unifont_cp;         /* GNU Unifont: tutti gli altri alfabeti */
extern const u32 *const unifont_off;
extern const u8 *const unifont_bits;
extern const int unifont_count;
u32  utf8_get(const char **s);              /* un carattere; un byte non UTF-8 vale come Latin-1 */
int  utf8_put(u32 c, char *out);
int  ui_cp_width(u32 c, int font);
int  ui_width_n(const char *s, int n, int font);
extern const u32 *const icon_art[3];
extern const u8 *const glyph_art, *const cursor_art[4];
#define TIGLIO_VERSION "0.16"
enum { F_SMALL, F_BODY, F_BOLD, F_TITLE, F_HERO, F_MONO, F_ITALIC, F_SERIF, F_SERIF_BIG };
enum { G_CLOSE, G_BACK, G_FORWARD, G_RELOAD, G_LOCK, G_PLUS, G_SEARCH, G_TRASH, G_FOLDER, G_FILE, G_PLAY, G_UP,
       G_PENCIL, G_BRUSH, G_ERASER, G_LINE, G_RECT, G_ELLIPSE, G_FILL, G_BOOK, G_SAVE, G_MINUS, G_SQUARE, G_STOP,
       G_GEAR, G_CHECK, G_HOME };
extern const u32 *const logo_art[2];       /* foglia di tiglio, 128 e 24 punti */
void gfx_hgrad(int x, int y, int w, int h, int r, u32 left, u32 right, int a);
void gfx_glow(int cx, int cy, int radius, u32 color, int strength);
void gfx_logo(int x, int y, int size);
void gfx_alpha(int a);                      /* trasparenza delle immagini disegnate dopo, 255 = piene */
void splash_frame(int done, int total, const char *label);   /* accensione: un fotogramma per passo */
void splash_play(int (*ready)(void));       /* accensione: l'animazione, finche' ready() o 4 secondi */
void splash_goodbye(int restart);           /* spegnimento */
void gfx_image_smooth(int x, int y, int w, int h, const u32 *argb, int sw, int sh);
void ui_progress(int x, int y, int w, int h, int value, u32 track);   /* value 0-1000, -1 = in corso */
int  ui_text_spaced(int x, int y, const char *s, u32 color, int font, int gap);
void gfx_init(BootInfo *bi);
void gfx_flip(void);
void gfx_clip(int x, int y, int w, int h);
void gfx_clip_off(void);
void gfx_target(u32 *buf, int w, int h);      /* disegna in un buffer; 0 = schermo */
void gfx_rect(int x, int y, int w, int h, u32 color);
void gfx_round(int x, int y, int w, int h, int r, u32 color, int alpha);
void gfx_grad(int x, int y, int w, int h, int r, u32 top, u32 bottom);
void gfx_shadow(int x, int y, int w, int h, int r, int spread, int strength);
void gfx_icon(int id, int x, int y, int size);          /* 0 = 56, 1 = 44, 2 = 24 punti */
void gfx_glyph(int id, int x, int y, u32 color);
void gfx_pointer(int style, int x, int y);
void gfx_image(int x, int y, int w, int h, const u32 *argb);
void gfx_copy(int x, int y, int w, int h, const u32 *rgb);
void gfx_wallpaper(int theme);
int  ui_char(int x, int y, char c, u32 color, int font);
int  ui_text(int x, int y, const char *s, u32 color, int font);
void ui_center(int x, int y, int w, const char *s, u32 color, int font);
void ui_fit(int x, int y, const char *s, u32 color, int font, int max);
int  ui_width(const char *s, int font);
int  ui_char_width(char c, int font);
int  ui_height(int font);
int  ui_ascent(int font);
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
       EV_F9, EV_LEFT, EV_RIGHT, EV_PGUP, EV_PGDN, EV_F10, EV_F11,
       EV_HOME, EV_END, EV_DEL, EV_SAVE, EV_OPEN, EV_NEW, EV_SUGGEST, EV_FIND, EV_UNDO, EV_SELALL, EV_F12 };
extern int key_shift;                   /* Maiuscolo tenuto premuto */
typedef struct { int type; char ch; } KeyEvent;
void interrupts_init(void);
int  input_key(KeyEvent *out);
extern volatile u64 ticks;              /* 100 al secondo */
extern volatile int mouse_x, mouse_y, mouse_buttons, mouse_wheel;

/* --- file system (disk.c): cartelle e file grandi su TFS2, 64 file da 2 KB sui dischi piccoli --- */
#define FS_FILES 1024
#define FS_NAME  96              /* percorso intero, es. "Documenti/lettera.txt" */
#define FS_SIZE  2048            /* ogni file aperto ha almeno questo spazio (i vecchi comandi ci contano) */
#define FS_MAX   (8 * 1024 * 1024)
typedef struct {
    int used; char name[FS_NAME]; int len; char *data; int cap;
    u32 lba, secs, sum, mtime; u8 dir, loaded;
} File;
extern File fs[FS_FILES];
extern int fs_v2;                /* 1 = cartelle e file grandi */
File *fs_find(const char *name);         /* carica il contenuto; 0 se non c'e' */
File *fs_create(const char *name);       /* crea anche le cartelle che mancano */
int   fs_write(File *f, const void *data, int len);
int   fs_save_file(const char *name, const void *data, int len);
int   fs_mkdir(const char *name);
int   fs_remove(const char *name);       /* una cartella con tutto dentro */
int   fs_rename(const char *from, const char *to);
int   fs_copy(const char *from, const char *to);
int   fs_list(const char *dir, int *out, int max);   /* indici in fs[], cartelle prima */
const char *fs_base(const char *path);
u64   fs_used_bytes(void);
u64   fs_total_bytes(void);
u32   disk_sectors(void);
u32   clock_now(void);                   /* secondi dal 1/1/2000, orologio del PC */
void  clock_parts(u32 t, int *year, int *month, int *day, int *hour, int *minute);
char  lower(char c);
/* --- editor di testo (editor.c) --- */
#define ED_UNDO 24
typedef struct { char *text; int len, cur; } UndoStep;
typedef struct Editor {
    char path[FS_NAME];
    char *buf; int len, cap;
    int cur, anchor, drag_from, want_col;
    int top, left, rows, cols, vis_cols, cw, lh, text_x, text_y, caret_x, caret_y;
    int wrap, dirty, group, auto_indent;
    int (*indent_after)(const char *line, int len);
    u64 typed;
    UndoStep undo[ED_UNDO]; int undo_count;
} Editor;
typedef struct {
    u32 bg, ink, gutter_bg, number, number_on, sel, caret, line_bg;
    int numbers, line_h;
    void (*paint)(const char *line, int len, u32 *colors);   /* colori della sintassi */
} EdStyle;
void ed_init(Editor *e, int wrap);
void ed_set_text(Editor *e, const char *text, int len);
void remove_range_pub(Editor *e, int from, int to);
int  ed_load(Editor *e, const char *path);
int  ed_save(Editor *e, const char *path);
int  ed_key(Editor *e, int type, char c);         /* 1 se il testo e' cambiato */
void ed_insert(Editor *e, const char *s, int n);
void ed_replace_word(Editor *e, int start, const char *s);
int  ed_copy(Editor *e, char *out, int max);
void ed_cut(Editor *e);
int  ed_has_selection(Editor *e);
void ed_click(Editor *e, int px, int py, int drag);
void ed_scroll(Editor *e, int rows);
void ed_draw(Editor *e, int x, int y, int w, int h, const EdStyle *st, int focused);
void ed_line_col(Editor *e, int *line, int *col);
int  ed_lines(Editor *e);
int  ed_word_start(Editor *e);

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
    u64 mem;                /* byte di memoria del programma */
} Task;
extern Task tasks[MAX_TASKS];
void  task_init(void);
u64   task_schedule(u64 sp);
Task *task_current(void);
int   task_create(const char *name, void (*entry)(void));
int   task_kill(int id);
int   task_exec(const char *name, const u8 *image, u64 size, u64 mem, u64 entry);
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
#define USER_STACK (USER_BASE + 0x800000ULL)    /* 64 KB di stack, oltre gli 8 MB */
#define USER_STACK_SIZE 0x10000
void *user_space_create(const u8 *image, u64 size, u64 mem, u64 *cr3);

/* --- cio' che il desktop offre ai programmi --- */
void app_print(const char *text);                                   /* nel terminale */
void app_rect(long long x, long long y, long long w, long long h, int color);  /* sul suo schermo */
void app_number(long long x, long long y, long long value, int color);
int  app_pixel(long long x, long long y);   /* colore 1-6, 0 fuori dallo schermo */
int  app_key(void);                         /* ultimo tasto premuto, 0 se nessuno */
void app_show(void);                        /* mostra cio' che e' stato disegnato */

/* --- Tiglio Code (code.c) e il suo manuale (manual.c, da docs/manual) --- */
extern const char *const manual_text[2];    /* 0 inglese, 1 italiano: Markdown */
void code_open(void);
void code_open_path(const char *path);
int  code_suggesting(void);
int  code_key(int type, char c);            /* 0 se il tasto non serve all'app */
int  code_click(int code, int mx, int my);  /* 1 se inizia una selezione col mouse */
struct Editor *code_editor_ptr(void);
void code_draw(int x, int y, int w, int h, const u8 *screen, const u32 *palette);
void code_message(const char *text);        /* cio' che scrive il programma */
void code_finished(void);
void code_tick(void);
void code_manual_scroll(int d);                       /* salvataggio e controllo mentre si scrive */
void code_commit(void);
int  code_run_semi(const char *source);     /* 1 se compilato e avviato */
void code_stop(void);
int  code_running(void);
void code_dialog(int save, const char *dir, const char *name, const char *ext, void (*done)(const char *path));
void system_save(void);
void run_path(const char *path);            /* esegue un .tig o .semi dal terminale */

/* --- disco a settori e magazzino delle app (apps.c) --- */
int disk_read(u32 lba, void *out);
int disk_write(u32 lba, const void *in);
int disk_write_fast(u32 lba, const void *in);
int disk_flush(void);
/* --- aggiornamenti automatici (update.c; il caricamento lo fa boot.c) --- */
#ifndef TIGLIO_SERIAL_LOG
#define TIGLIO_SERIAL_LOG 0              /* 1: console delle pagine anche sulla seriale COM1 (prove) */
#endif
#define TIGLIO_VERSION_NUM 16                  /* 0.16 */
#define UPD_LBA   16384u                       /* intestazione; l'immagine dal settore dopo */
#define UPD_MAX_SECS 65535u                    /* 32 MB */
typedef struct {
    char magic[8];                             /* "TIGUPD01" */
    u32 number, size, state, attempts;         /* state: 1 pronto, 2 installato, 3 scartato */
    char version[16];
    char sha[65];
} UpdateHeader;
extern int auto_update;
void update_boot_check(void);
void update_poll(void);
void update_check_now(void);
const char *update_state_text(void);
int  update_progress(void);
const char *update_status_line(void);
#define APP_SLOTS 28
#define APP_MAX   (256 * 1024 - 512)
typedef struct { char name[20]; char version[8]; u32 len; } AppEntry;
void apps_init(void);
const AppEntry *apps_entry(int slot);           /* 0 se il posto e' libero */
int  apps_find(const char *name);
const u8 *apps_data(int slot, int *len);
int  apps_install(const char *name, const char *version, const u8 *data, int len);
void apps_remove(const char *name);

/* --- Tiglio Store (store.c) --- */
#define CAT_MAX 40
typedef struct {
    char id[20], version[8], author[20], name_it[28], name_en[28], desc_it[90], desc_en[90], sha[65];
    int game, semi, size;
} CatApp;
extern CatApp cat_apps[CAT_MAX];
extern int cat_count, store_state;
enum { STORE_IDLE, STORE_LOADING, STORE_READY, STORE_OFFLINE, STORE_FAILED, STORE_DAMAGED, STORE_FULL };
void store_init(void);
void store_refresh(void);
void store_poll(void);
void store_install(int i);
int  store_progress(int i);             /* -1 ferma, altrimenti percentuale */
int  store_find(const char *id);
int  store_busy(void);
void store_cancelled(void);
void sha256_hex(const void *data, int len, char *out);
void sha256_start(void);
void sha256_add(const void *data, int len);
void sha256_finish_hex(char *out);

/* --- scaricamenti (web.c) e immagini (img.c) --- */
typedef void (*FetchDone)(int ok, u8 *data, int len);
int  web_fetch(const char *url, FetchDone done);    /* 0 se il browser e' occupato */
int  web_fetch_busy(void);
int  web_fetch_bytes(void);
u32 *img_load(const u8 *data, int len, int max_w, int max_h, int *w, int *h);

/* --- programmi con schermo a colori (.tig versione 2) --- */
#define APP_W 640
#define APP_H 400
void app_present(const u32 *pixels);
int  app_theme(void);                   /* sfondo scelto nelle Impostazioni, 0-3 */
int  app_event(void);                   /* tasto, 0 se nessuno */
long long app_mouse(void);              /* x | y<<16 | pulsanti<<32 */
void app_save(const char *program, const u8 *data, int len);
int  app_restore(const char *program, u8 *out, int max);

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
void *tlsx_new(const char *host);  /* connessioni cifrate in piu' (WebSocket) */
void tlsx_free(void *t);
int  tlsx_state(void *t);
u8  *tlsx_buffer(void *t, int which, int *len);
void tlsx_done(void *t, int which, int n);
void tlsx_flush(void *t);
int  tlsx_error(void *t);
void sha1_raw(const void *data, int len, u8 out[20]);
void tls_random(u8 *out, int n);
int  net_resolve(const char *name, u32 *ip);   /* 1 trovato, -1 no, 0 in attesa (con cache) */

/* --- browser --- */
void web_receive(u32 from, const u8 *segment, int len);
void web_poll(void);
int  ws_receive(u32 from, const u8 *segment, int len);   /* 1 se era di un WebSocket */
void ws_poll(void);
void web_open(const char *text);
void web_key(int type, char c);
int  web_tab_key(void);
void web_draw(int x, int y, int w, int h);      /* finestra intera */
void web_click(int code, int mx);
void web_scroll(int lines);
int  web_loading(void);

/* --- formato .tig --- */
int  tig_build(const char *source, char *out);      /* lunghezza, 0 se errore */
extern int tig_quiet, tig_error_line;
extern char tig_error[64];
int  tig_run(const char *name, const char *data, int len);      /* attivita', -1 se errore */

/* --- lingua --- */
extern int lang_it;                     /* 1 italiano, 0 inglese */
#define T(it, en) (lang_it ? (it) : (en))
const char *semi_canon(const char *word);   /* parole inglesi di Semi -> italiane */

/* --- stringhe --- */
int  str_len(const char *s);
int  str_eq(const char *a, const char *b);
int  url_starts(const char *s, const char *prefix);
void notify(const char *title, const char *text);           /* notifica in alto a destra */
extern int defender_on;
int  defender_check(const u8 *data, int len, char *why, int max);
int  pe_convert(const u8 *pe, int len, u8 **out, char *report, int max);
extern u32 ui_accent;                                       /* colore principale scelto */

/* --- audio (audio.c) --- */
extern int audio_volume;                    /* 0-100 */
void audio_init(void);
void audio_tick(void);                      /* dal timer */
int  audio_ready(void);
int  audio_space(void);                     /* frame scrivibili, -1 senza audio */
int  audio_write(const short *frames, int count);   /* stereo 48 kHz */
void audio_effect(const short *frames, int count);
void audio_chime(void);
void audio_text(char *out);
void audio_debug(char *out);
int  paging_identity(u64 phys);             /* rende raggiungibili registri sopra i 4 GB */

/* --- servizi per le app --- */
void app_clipboard(const char *text, int len);
const char *clipboard_text(void);
int  js_eval_terminal(const char *src, char *out, int max);
int  js_eval_page(const char *src, char *out, int max);
void debug_log(const char *s, int n);
const char *js_console_text(void);
void js_console_clear(void);
int  app_music_read(const char *name, u8 *out, int max);
int  app_music_write(const char *name, const u8 *data, int len);
int  app_music_name(int index, char *out);
void str_copy(char *dst, const char *src, int max);
void str_num(char *dst, u64 n, int min_digits);
void *memset(void *d, int c, unsigned __int64 n);
void *memcpy(void *d, const void *s, unsigned __int64 n);
