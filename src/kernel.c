/* Desktop, finestre e applicazioni. SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define APPS 10
#define ICONS 9           /* le app con un'icona: tutte tranne lo schermo dei programmi */
#define HEAD 40
#define RADIUS 14
#define COLS 60
#define ROWS 24
#define CW   96
#define CH   60
#define CELL 6

enum { TERM, NOTES, PAINT, ABOUT, FILES, SETTINGS, WEB, CODE, STORE, SCREEN };

typedef struct { const char *title; int x, y, w, h, open, max, min, sx, sy, sw, sh; } Window;
static Window win[APPS] = {
    {"Terminale", 340, 70, 9 * COLS + 30, ROWS * 19 + HEAD + 22, 0},
    {"Note",      250, 90, 780, 560, 0},
    {"Disegno",   200, 60, 790, HEAD + 52 + 420 + 30, 0},
    {"Info",      380, 150, 560, HEAD + 360, 0},
    {"File",      190, 70, 900, 600, 0},
    {"Impostazioni", 280, 44, 800, HEAD + 590, 0},
    {"Web",       150, 46, 1060, 670, 0},
    {"Codice",    90, 40, 1100, 680, 0},
    {"Store",     230, 56, 900, 640, 0},
    {"Programma", 340, 160, CW * CELL + 16, CH * CELL + HEAD + 8, 0}
};
static int order[APPS] = {SCREEN, STORE, CODE, WEB, SETTINGS, FILES, ABOUT, PAINT, NOTES, TERM};   /* l'ultima e' davanti */

static void print(const char *s);
static int setup_step;      /* 1..4 durante il primo avvio, poi 0 */
static int removed;                 /* app disinstallate, un bit ciascuna */
static int from_code;               /* il programma in corso e' dell'app Codice */
static char text_clip[65536];       /* testo copiato negli editor e dalle app */
static u8 prog_back[CH][CW], prog_front[CH][CW];    /* schermo dei programmi */
static int prog_task = -1, prog_key;
static char prog_name[FS_NAME];
static int prog_color;              /* 1 = programma .tig 2, schermo 640x400 a colori */
static u32 app_screen[APP_W * APP_H];
static int app_keys[32], app_head, app_tail, app_dirty, data_dirty;
static int store_row;
static int cursor_style;
static int dark_mode, accent, clock24 = 1, show_icons = 1, dnd, locked;
int auto_update = 1;                /* aggiornamenti automatici */
static int get_answer(const char *cmd);
static void get_start(const char *arg);
static void defender_scan_all(void);
static void settings_key(int type);
static void toggle_max(int id);
static void minimize(int id);
static char screen[ROWS][COLS + 1];
static int rows_used;
static char line[COLS - 2];
static int line_len;
static const u32 palette[6] = {0xffffff, 0x20242b, 0xd9483b, 0x2e9e5b, 0x2f6fd0, 0xf0b429};
static BootInfo *boot;
static u64 note_changed;    /* tick dell'ultima modifica non salvata, 0 = nessuna */
static void note_commit(void);
static void notes_open(const char *path);
static void open_path(const char *path);
static void run_file(const char *name);

static void save(void)
{
    if (disk_state == DISK_OK && !disk_save()) print(T("Errore del disco: file solo in RAM", "Disk error: files in RAM only"));
}

static const char *disk_text(void)
{
    if (disk_state == DISK_OK) return T("Disco dati pronto: i file restano salvati", "Data disk ready: files are kept");
    if (disk_state == DISK_FOREIGN) return T("Disco non riconosciuto: non lo tocco, file in RAM", "Unknown disk: left untouched, files in RAM");
    if (disk_state == DISK_ERROR) return T("Errore del disco: file solo in RAM", "Disk error: files in RAM only");
    return T("Nessun disco dati: file solo in RAM", "No data disk: files in RAM only");
}

/* ---------- terminale ---------- */

static void print(const char *s)
{
    int n;
    do {
        if (rows_used == ROWS - 1) {
            memcpy(screen[0], screen[1], sizeof(screen) - sizeof(screen[0]));
            rows_used--;
        }
        for (n = 0; n < COLS && *s && *s != '\n'; n++) screen[rows_used][n] = *s++;
        screen[rows_used][n] = 0;
        rows_used++;
        if (*s == '\n') s++;
    } while (*s);
}

static void print_value(const char *label, u64 value, const char *unit)
{
    char out[COLS + 1], num[24];
    int n;
    str_copy(out, label, 40);
    n = str_len(out);
    str_num(num, value, 1);
    str_copy(out + n, num, 24);
    n = str_len(out);
    str_copy(out + n, unit, COLS + 1 - n < 12 ? COLS + 1 - n : 12);
    print(out);
}

static u8 cmos(u8 reg) { __outbyte(0x70, reg); return __inbyte(0x71); }

static void clock_text(char *out)    /* ora dell'orologio CMOS */
{
    u8 h, m, b;
    int n = 100000;
    while (n-- && (cmos(0x0A) & 0x80)) ;
    h = cmos(4); m = cmos(2); b = cmos(0x0B);
    if (!(b & 4)) {                  /* BCD */
        m = (u8)((m & 15) + (m >> 4) * 10);
        h = (u8)((h & 15) + ((h & 0x70) >> 4) * 10) | (h & 0x80);
    }
    h &= 0x7f;
    if (!clock24) h = h % 12 ? h % 12 : 12;
    str_num(out, h, 2);
    out[2] = ':';
    str_num(out + 3, m, 2);
}

static void bring_front(int id)
{
    int i, j = 0, was = order[APPS - 1] == id && win[id].open;
    if (removed & (1 << id)) {
        print(T("App disinstallata: reinstallala dallo Store", "App removed: install it again from the Store"));
        return;
    }
    for (i = 0; i < APPS; i++) if (order[i] != id) order[j++] = order[i];
    order[APPS - 1] = id;
    win[id].open = 1;
    win[id].min = 0;
    if (id == CODE) code_open();
    if (id == STORE && !was) store_refresh();
}

static void close_window(int id)
{
    int i;
    win[id].open = 0;
    for (i = 0; i < APPS - 1 && order[i] != id; i++) ;
    for (; i > 0; i--) order[i] = order[i - 1];              /* in fondo */
    order[0] = id;
}

/* 0 = riavvio, 2 = spegnimento. Prima le porte hardware, poi il firmware:
   in VirtualBox la chiamata UEFI non ritorna. */
static void reset(int type)
{
    volatile int wait;
    if (note_changed) note_commit();
    code_commit();
    save();
    if (type != 1) splash_goodbye(type == 0);
    _disable();
    if (type == 2) {
        __outword(0x4004, 0x3400);      /* VirtualBox */
        __outword(0x0604, 0x2000);      /* QEMU */
    } else {
        __outbyte(0x64, 0xFE);          /* controller tastiera: reset CPU */
    }
    for (wait = 0; wait < 100000000; wait++) ;
    ((void (*)(int, u64, u64, void *))boot->reset_system)(type, 0, 0, 0);
    _enable();
}

/* Attivita' dimostrativa: cerca numeri primi senza mai cedere la CPU. */
static void primes_task(void)
{
    Task *me = task_current();
    u64 n, d;
    for (n = 2;; n++) {
        for (d = 2; d * d <= n && n % d; d++) ;
        if (d * d > n) me->work = n;
    }
}

static void list_tasks(void)
{
    int i;
    for (i = 0; i < MAX_TASKS; i++) {
        char out[COLS + 1], num[24];
        if (tasks[i].used != TASK_RUNNING) continue;
        str_num(out, i, 1);
        str_copy(out + str_len(out), "  ", 3);
        str_copy(out + str_len(out), tasks[i].name, 12);
        str_copy(out + str_len(out), "  cpu ", 7);
        str_num(num, tasks[i].ticks, 1);
        str_copy(out + str_len(out), num, 20);
        if (i) {
            str_copy(out + str_len(out), T("  primo ", "  prime "), 9);
            str_num(num, tasks[i].work, 1);
            str_copy(out + str_len(out), num, 20);
        }
        print(out);
    }
}

/* Prende e restituisce blocchi di misure diverse controllando che non si sovrappongano. */
static void memory_test(void)
{
    u8 *p[64];
    u64 size[64], i, j, round, before = mem_free_bytes();
    int ok = 1;

    for (round = 0; round < 20; round++) {
        for (i = 0; i < 64; i++) {
            size[i] = 1 + (i * 977 + round * 131) % 5000;
            p[i] = kmalloc(size[i]);
            if (!p[i]) ok = 0; else memset(p[i], (int)i, size[i]);
        }
        for (i = 0; i < 64; i++)
            for (j = 0; p[i] && j < size[i]; j++)
                if (p[i][j] != (u8)i) ok = 0;
        for (i = 0; i < 64; i += 2) kfree(p[i]);
        for (i = 1; i < 64; i += 2) kfree(p[i]);
    }
    if (mem_free_bytes() != before) ok = 0;
    print(ok ? T("Test memoria: OK (1280 blocchi)", "Memory test: OK (1280 blocks)") : T("Test memoria: ERRORE", "Memory test: ERROR"));
}

/* ---------- Semi ---------- */

static int from_code_flag(void);

void app_print(const char *text)
{
    if (from_code_flag()) code_message(text);
    else print(text);
}

void app_rect(long long x, long long y, long long w, long long h, int color)
{
    long long i, j;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x >= CW || y >= CH || w <= 0 || h <= 0) return;
    if (w > CW - x) w = CW - x;
    if (h > CH - y) h = CH - y;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++) prog_back[j][i] = (u8)color;
}

/* Cifre 3x5, disegnate al doppio. */
void app_number(long long x, long long y, long long value, int color)
{
    static const u16 digit[11] = {0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF, 0x01C0};
    char text[24];
    int i, row, col;
    if (value < 0) { text[0] = '-'; str_num(text + 1, 0 - (u64)value, 1); }
    else str_num(text, (u64)value, 1);
    if (x < -1000 || x > CW || y < -1000 || y > CH) return;
    for (i = 0; text[i] && i < 12; i++) {
        u16 bits = digit[text[i] == '-' ? 10 : text[i] - '0'];
        app_rect(x + i * 8, y, 8, 10, 0);
        for (row = 0; row < 5; row++)
            for (col = 0; col < 3; col++)
                if (bits & (1 << (14 - row * 3 - col))) app_rect(x + i * 8 + col * 2, y + row * 2, 2, 2, color);
    }
}

int app_pixel(long long x, long long y)
{
    if (x < 0 || y < 0 || x >= CW || y >= CH) return 0;
    return prog_back[y][x] + 1;
}

int app_key(void)
{
    int key = prog_key;
    prog_key = 0;
    return key;
}

void app_show(void) { memcpy(prog_front, prog_back, sizeof(prog_front)); }

void ui_request_redraw(void) { app_dirty = 1; }

void app_present(const u32 *pixels)
{
    memcpy(app_screen, pixels, sizeof(app_screen));
    app_dirty = 1;
}

static void app_push(int key)
{
    int next = (app_head + 1) % 32;
    if (next != app_tail) { app_keys[app_head] = key; app_head = next; }
}

static int wallpaper;
int app_theme(void) { return wallpaper; }

int app_event(void)
{
    int key;
    if (app_head == app_tail) return 0;
    key = app_keys[app_tail];
    app_tail = (app_tail + 1) % 32;
    return key;
}

long long app_mouse(void)
{
    int x = mouse_x - win[SCREEN].x, y = mouse_y - win[SCREEN].y - HEAD;
    if (order[APPS - 1] != SCREEN || x < 0 || y < 0 || x >= APP_W || y >= APP_H) return -1;
    return (long long)x | ((long long)y << 16) | ((long long)(mouse_buttons & 3) << 32);
}

/* file di sistema: nella cartella Sistema quando ci sono le cartelle */
static void sys_name(const char *name, char *out)
{
    str_copy(out, fs_v2 ? "Sistema/" : "", FS_NAME);
    str_copy(out + str_len(out), name, FS_NAME - str_len(out));
}

static void data_name(const char *program, char *out)
{
    char base[16];
    int i;
    for (i = 0; i < 11 && program[i] && program[i] != '.'; i++) base[i] = program[i];
    str_copy(base + i, ".dat", 5);
    sys_name(base, out);
}

/* dalla 0.14: i file di sistema e la musica lasciano la cartella principale */
static void tidy_root(void)
{
    int i;
    if (!fs_v2) return;
    for (i = 0; i < FS_FILES; i++) {
        char to[FS_NAME];
        const char *n = fs[i].name;
        int len = str_len(n), k;
        if (!fs[i].used || fs[i].dir) continue;
        for (k = 0; n[k] && n[k] != '/'; k++) ;
        if (n[k]) continue;
        if (len > 4 && (str_eq(n + len - 4, ".cfg") || str_eq(n + len - 4, ".dat"))) sys_name(n, to);
        else if (len > 4 && str_eq(n + len - 4, ".tmu")) { str_copy(to, "Musica/", FS_NAME); str_copy(to + 7, n, FS_NAME - 7); }
        else if ((len > 5 && str_eq(n + len - 5, ".semi")) || (len > 3 && str_eq(n + len - 3, ".js"))) {
            str_copy(to, "Progetti/", FS_NAME); str_copy(to + 9, n, FS_NAME - 9);
        } else if (len > 4 && str_eq(n + len - 4, ".bmp")) { str_copy(to, "Immagini/", FS_NAME); str_copy(to + 9, n, FS_NAME - 9); }
        else continue;
        if (fs_find(to)) continue;                  /* c'e' gia': non si sovrascrive */
        fs_rename(n, to);
    }
}

void app_save(const char *program, const u8 *data, int len)
{
    char name[FS_NAME];
    File *f;
    data_name(program, name);
    f = fs_create(name);
    if (!f || !fs_write(f, data, len)) return;
    data_dirty = 1;                 /* lo scrive su disco il desktop */
}

int app_restore(const char *program, u8 *out, int max)
{
    char name[FS_NAME];
    File *f;
    data_name(program, name);
    f = fs_find(name);
    if (!f) return 0;
    if (max > f->len) max = f->len;
    memcpy(out, f->data, max);
    return max;
}

/* ---------- servizi per le app ---------- */

const char *clipboard_text(void) { return text_clip; }

void app_clipboard(const char *text, int len)
{
    if (len > (int)sizeof(text_clip) - 1) len = (int)sizeof(text_clip) - 1;
    memcpy(text_clip, text, len);
    text_clip[len] = 0;
}

/* I file di musica (.tmu) sono comuni a tutte le app: Tiglio Music li scrive,
   Tiglio Pubblica li legge. Nessun altro file e' raggiungibile cosi'. */
static int music_name(const char *name)
{
    int n = str_len(name), i;
    if (n < 5 || n >= FS_NAME || !str_eq(name + n - 4, ".tmu")) return 0;
    for (i = 0; i < n - 4; i++) {
        char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return 0;
    }
    return 1;
}

static void music_path(const char *name, char *out)
{
    str_copy(out, fs_v2 ? "Musica/" : "", FS_NAME);
    str_copy(out + str_len(out), name, FS_NAME - str_len(out));
}

int app_music_read(const char *name, u8 *out, int max)
{
    char p[FS_NAME];
    File *f;
    if (!music_name(name)) return -1;
    music_path(name, p);
    if (!(f = fs_find(p))) return -1;
    if (max > f->len) max = f->len;
    memcpy(out, f->data, max);
    return max;
}

int app_music_write(const char *name, const u8 *data, int len)
{
    char p[FS_NAME];
    File *f;
    if (!music_name(name) || len < 0 || len > FS_MAX) return 0;
    music_path(name, p);
    if (!(f = fs_create(p)) || !fs_write(f, data, len)) return 0;
    data_dirty = 1;
    return 1;
}

int app_music_name(int index, char *out)
{
    int i;
    for (i = 0; i < FS_FILES; i++)
        if (fs[i].used && !fs[i].dir && music_name(fs_base(fs[i].name)) && (!fs_v2 || (str_len(fs[i].name) > 7 && !memcmp(fs[i].name, "Musica/", 7)))
            && fs_base(fs[i].name) == fs[i].name + (fs_v2 ? 7 : 0) && index-- == 0) { str_copy(out, fs_base(fs[i].name), FS_NAME); return 1; }
    return 0;
}

static int from_code_flag(void) { return from_code && order[APPS - 1] == CODE; }

static void stop_program(void)
{
    if (prog_task > 0) task_kill(prog_task);
    prog_task = -1;
}

/* Un programma alla volta usa lo schermo: il precedente si ferma. */
static void start_program(const char *name, const char *data, int len)
{
    char why[80];
    if (defender_on && defender_check((const u8 *)data, len, why, sizeof(why))) {
        print(T("Tiglio Defender ha bloccato il programma:", "Tiglio Defender blocked the program:"));
        print(why);
        notify("Tiglio Defender", why);
        return;
    }
    stop_program();
    from_code = 0;
    memset(prog_back, 0, sizeof(prog_back));
    memset(prog_front, 0, sizeof(prog_front));
    memset(app_screen, 0, sizeof(app_screen));
    prog_key = app_head = app_tail = 0;
    prog_color = len > 4 && data[3] == '2';
    win[SCREEN].w = prog_color ? APP_W : CW * CELL + 16;
    win[SCREEN].h = HEAD + (prog_color ? APP_H + 2 : CH * CELL + 8);
    str_copy(prog_name, name, FS_NAME);
    prog_task = tig_run(name, data, len);
}

static void open_installed(int slot);

static const char *example_name(int i)
{
    return i == 0 ? T("scala.semi", "stairs.semi") : T("conta.semi", "count.semi");
}

static const char *example_text(int i)
{
    if (i == 0)
        return T("# una scala di quadrati colorati\npulisci\nx = 4\nc = 2\nripeti 10\ncolore c\ny = x / 2\n"
                 "rettangolo x y 8 8\nx = x + 8\nc = c + 1\nse c > 6\nc = 2\nfine\nfine\nscrivi Disegno pronto\n",
                 "# a staircase of colored squares\nclear\nx = 4\nc = 2\nrepeat 10\ncolor c\ny = x / 2\n"
                 "rect x y 8 8\nx = x + 8\nc = c + 1\nif c > 6\nc = 2\nend\nend\nprint Drawing ready\n");
    return T("a = 0\nripeti 5\na = a + 1\nmostra a\nfine\n", "a = 0\nrepeat 5\na = a + 1\nshow a\nend\n");
}

/* Le guide stanno in un file. Righe corte, per stare in una schermata. */
static const char guide_it[] =
    "=== GUIDA DI TIGLIO OS ===\n"
    "Scrivi un comando e premi Invio.\n"
    "FINESTRE  F1 terminale F2 note F3 disegno F4 info\n"
    "          F5 file F6 impostazioni F7 web F8 scheda\n"
    "          Tab cambia, Esc chiude. Col mouse trascini.\n"
    "FILE      ls  cat NOME  write NOME testo  rm NOME\n"
    "          edit NOME apre il file nelle Note (F1 torni)\n"
    "PROGRAMMI run scala.semi   run conta.semi   stop\n"
    "          build scala.semi crea scala.tig (nativo)\n"
    "RETE      net  ping example.com  hw  web example.com\n"
    "          primes avvia un calcolo, ps lista, kill 1\n"
    "SISTEMA   mem  memtest  disk  time  clear\n"
    "          layout it|us  reboot  shutdown\n"
    "SEMI, un comando per riga:\n"
    "  a = 1    a = a + 1    mostra a    scrivi ciao\n"
    "  ripeti 5 ... fine     se a < 3 ... fine\n"
    "  colore 3   punto x y   rettangolo x y largo alto\n"
    "  pulisci        (schermo 96x60, colori 1-6)\n"
    "  sempre ... fine   tasto k   aspetta 10   esci\n"
    "  caso r 6   guarda c x y   numero x y n\n";

static const char guide_en[] =
    "=== TIGLIO OS GUIDE ===\n"
    "Type a command and press Enter.\n"
    "WINDOWS   F1 terminal F2 notes F3 paint F4 info\n"
    "          F5 files F6 settings F7 web F8 next tab\n"
    "          Tab switches, Esc closes. Drag with the mouse.\n"
    "FILES     ls  cat NAME  write NAME text  rm NAME\n"
    "          edit NAME opens it in Notes (F1 to return)\n"
    "PROGRAMS  run stairs.semi   run count.semi   stop\n"
    "          build stairs.semi makes stairs.tig (native)\n"
    "NETWORK   net  ping example.com  hw  web example.com\n"
    "          primes starts a task, ps lists, kill 1\n"
    "SYSTEM    mem  memtest  disk  time  clear\n"
    "          layout it|us  reboot  shutdown\n"
    "SEMI, one command per line:\n"
    "  a = 1    a = a + 1    show a    print hello\n"
    "  repeat 5 ... end      if a < 3 ... end\n"
    "  color 3   point x y   rect x y width height\n"
    "  clear          (screen 96x60, colors 1-6)\n"
    "  forever ... end   key k   wait 10   quit\n"
    "  random r 6   look c x y   number x y n\n";

/* nella cartella giusta quando ci sono le cartelle */
static void place(char *out, const char *dir, const char *name)
{
    str_copy(out, fs_v2 ? dir : "", FS_NAME);
    if (fs_v2) str_copy(out + str_len(out), "/", 2);
    str_copy(out + str_len(out), name, FS_NAME - str_len(out));
}

static void add_file(const char *dir, const char *name, const char *text)
{
    char p[FS_NAME];
    place(p, dir, name);
    if (fs_find(p)) return;             /* non tocca i tuoi file */
    fs_save_file(p, text, str_len(text));
}

static void create_guide(void)
{
    char p[FS_NAME];
    place(p, "Documenti", T("guida.txt", "guide.txt"));
    fs_remove(p);                       /* la guida segue la versione del sistema */
    if (fs_v2) fs_remove(T("guida.txt", "guide.txt"));
    add_file("Documenti", T("guida.txt", "guide.txt"), T(guide_it, guide_en));
    save();
}

static void restore_examples(void)
{
    int i;
    for (i = 0; i < 2; i++) add_file("Progetti", example_name(i), example_text(i));
    save();
}

/* Messaggi e file iniziali, nella lingua scelta. */
static void welcome(int first_time)
{
    rows_used = 0;
    print(T("Benvenuto in Tiglio OS " TIGLIO_VERSION, "Welcome to Tiglio OS " TIGLIO_VERSION));
    print(disk_text());
    if (first_time) {
        add_file("Documenti", T("leggimi.txt", "readme.txt"), T("Benvenuto in Tiglio OS!\n\nI tuoi file stanno in Tiglio File: Documenti, Immagini, Musica, Progetti e Download.\n",
                                                            "Welcome to Tiglio OS!\n\nYour files live in Tiglio Files: Documents, Pictures, Music, Projects and Downloads.\n"));
        restore_examples();
    }
    create_guide();
    print(T("Scrivi help per i comandi, guida per imparare", "Type help for commands, guide to learn"));
}

static int ends_with(const char *name, const char *end)
{
    int a = str_len(name), b = str_len(end);
    return a >= b && str_eq(name + a - b, end);
}

/* nome.semi -> nome.tig */
static void build_file(const char *name)
{
    static char out[FS_SIZE];
    char target[FS_NAME];
    File *f = fs_find(name);
    int n;
    if (!f || !ends_with(name, ".semi") || str_len(name) >= FS_NAME) { print(T("Uso: build FILE.semi", "Usage: build FILE.semi")); return; }
    n = tig_build(f->data, out);
    if (!n) return;
    str_copy(target, name, FS_NAME);
    str_copy(target + str_len(target) - 5, ".tig", 5);
    if (!fs_save_file(target, out, n)) { print(T("Disco pieno", "Disk full")); return; }
    save();
    print_value(T("Creato il programma .tig, byte: ", "Built .tig program, bytes: "), n, "");
}

int code_run_semi(const char *source)
{
    static char out[FS_SIZE];
    int n;
    stop_program();
    from_code = 1;                      /* anche gli errori vanno nell'app */
    n = tig_build(source, out);
    if (!n) return 0;
    start_program("code", out, n);
    from_code = 1;
    return prog_task > 0;
}

void code_stop(void) { if (from_code) stop_program(); }
int  code_running(void) { return from_code && prog_task > 0; }
void system_save(void) { save(); }
void run_path(const char *path) { run_file(path); }

static void run_file(const char *name)
{
    static char out[FS_SIZE];
    File *f = fs_find(name);
    int n;
    if (!f) { print(T("File non trovato", "File not found")); return; }
    bring_front(SCREEN);
    bring_front(TERM);
    if (ends_with(name, ".tig")) start_program(name, f->data, f->len);
    else if ((n = tig_build(f->data, out)) > 0) start_program(name, out, n);
}

/* ---------- Tiglio Store ---------- */

#define SYSTEM_APPS 8       /* le app del desktop prima dello Store, che resta sempre */

static const char *app_name(int id);
static void save_settings(void);

/* Righe dello Store: prima le app di sistema, poi il catalogo online. */
static int store_rows(void) { return SYSTEM_APPS + cat_count; }

static int installed(int row)
{
    if (row < SYSTEM_APPS) return !(removed & (1 << row));
    return apps_find(cat_apps[row - SYSTEM_APPS].id) >= 0;
}

static void toggle_install(int row)
{
    int i = row - SYSTEM_APPS;
    if (row < SYSTEM_APPS) {
        removed ^= 1 << row;
        if (removed & (1 << row)) close_window(row);
        save_settings();
        return;
    }
    if (apps_find(cat_apps[i].id) >= 0) {
        if (str_eq(cat_apps[i].id, prog_name)) stop_program();
        apps_remove(cat_apps[i].id);
    } else store_install(i);
}

/* Apre l'app installata nel posto "slot" del magazzino. */
static void open_installed(int slot)
{
    const AppEntry *e = apps_entry(slot);
    const u8 *data;
    int len;
    if (!e || !(data = apps_data(slot, &len))) return;
    bring_front(SCREEN);
    start_program(e->name, (const char *)data, len);
}

static void open_app(int row)
{
    if (!installed(row)) return;
    if (row < SYSTEM_APPS) bring_front(row);
    else open_installed(apps_find(cat_apps[row - SYSTEM_APPS].id));
}

/* L'n-esima icona del desktop: app di sistema (0..), -2 lo Store,
   1000 + posto per le app scaricate, -1 fine. */
static int desktop_item(int n)
{
    int i;
    for (i = 0; i < SYSTEM_APPS; i++)
        if (installed(i) && n-- == 0) return i;
    if (n-- == 0) return -2;
    for (i = 0; i < APP_SLOTS; i++)
        if (apps_entry(i) && !str_eq(apps_entry(i)->name, "catalog") && !url_starts(apps_entry(i)->name, "dl:") && n-- == 0) return 1000 + i;
    return -1;
}

static void store_action(char action);

/* ---------- hardware e rete ---------- */

static void hex4(char *out, u16 v)
{
    int i;
    for (i = 0; i < 4; i++) out[i] = "0123456789abcdef"[(v >> (12 - i * 4)) & 15];
    out[4] = 0;
}

/* Riga di stato per Wi-Fi e Bluetooth: dice il vero, senza interruttori finti. */
static void radio_text(char *out, const char *what, const PciDevice *d, const char *missing)
{
    str_copy(out, what, 16);
    if (!d) { str_copy(out + str_len(out), missing, 32); return; }
    hex4(out + str_len(out), d->vendor);
    str_copy(out + str_len(out), ":", 2);
    hex4(out + str_len(out), d->device);
    str_copy(out + str_len(out), T(", senza driver", ", no driver"), 20);
}

static void wifi_text(char *out) { radio_text(out, "Wi-Fi: ", pci_wifi(), T("nessun chip trovato", "no chip found")); }
static void bluetooth_text(char *out) { radio_text(out, "Bluetooth: ", pci_bluetooth(), T("serve il driver USB", "needs a USB driver")); }

static void cable_text(char *out)
{
    if (!net_present()) str_copy(out, T("Cavo: nessuna scheda supportata", "Wired: no supported card"), 40);
    else if (!net_ip()) str_copy(out, T("Cavo: in attesa di indirizzo", "Wired: waiting for address"), 40);
    else {
        str_copy(out, T("Cavo: ", "Wired: "), 8);
        net_format_ip(out + str_len(out), net_ip());
    }
}

static void list_hardware(void)
{
    int i;
    for (i = 0; i < pci_count; i++) {
        char out[COLS + 1];
        hex4(out, pci_devices[i].vendor);
        str_copy(out + 4, ":", 2);
        hex4(out + 5, pci_devices[i].device);
        str_copy(out + 9, T("  classe ", "  class "), 10);
        hex4(out + str_len(out), (u16)((pci_devices[i].class_id << 8) | pci_devices[i].subclass));
        print(out);
    }
}

/* programmi in ring 3, definiti in user.asm */
extern u8 ciao_start[], ciao_end[], crash_start[], crash_end[];
extern u8 priv_start[], priv_end[], spia_start[], spia_end[];

static void exec(const char *name)
{
    static const struct { const char *name; u8 *start, *end; } apps[4] = {
        {"ciao", ciao_start, ciao_end}, {"crash", crash_start, crash_end},
        {"priv", priv_start, priv_end}, {"spia", spia_start, spia_end}
    };
    int i;
    for (i = 0; i < 4; i++)
        if (str_eq(name, apps[i].name)) {
            if (task_exec(apps[i].name, apps[i].start, apps[i].end - apps[i].start, 8192, 0) < 0)
                print(T("Troppe attivit\340 o memoria esaurita", "Too many tasks or out of memory"));
            return;
        }
    print(T("Programmi: ciao, crash, priv, spia", "Programs: ciao, crash, priv, spia"));
}

static void run(char *cmd)
{
    char *arg = cmd, *rest;
    File *f;
    int i;

    while (*arg && *arg != ' ') arg++;
    if (*arg) *arg++ = 0;
    while (*arg == ' ') arg++;
    rest = arg;
    while (*rest && *rest != ' ') rest++;

    if (get_answer(cmd)) return;
    if (!*cmd) return;
    if (str_eq(cmd, "help")) {
        print("help  clear  about  echo  time  uptime  mem");
        print(T("ls  cat FILE  write FILE TESTO  rm FILE", "ls  cat FILE  write FILE TEXT  rm FILE"));
        print("open notes|paint|about|files|settings|web|code|store");
        print("disk  reboot  shutdown  audio  beep");
        print("primes  ps  kill N  memtest");
        print("exec ciao|crash|priv|spia");
        print(T("edit FILE  build FILE.semi  run FILE  stop  esempi  layout", "edit FILE  build FILE.semi  run FILE  stop  examples  layout"));
        print(T("net  ping NOME|IP  hw  web INDIRIZZO|RICERCA (F7)", "net  ping NAME|IP  hw  web ADDRESS|SEARCH (F7)"));
        print(T("get INDIRIZZO (anche curl, wget)  downloads", "get ADDRESS (also curl, wget)  downloads"));
        print(T("defender scan|on|off  lock", "defender scan|on|off  lock"));
        print(T("js CODICE (JavaScript)  jsp CODICE (nella pagina)  jslog", "js CODE (JavaScript)  jsp CODE (in the page)  jslog"));
        print(T("F1 terminale  F2 note  F3 disegno  F4 info  Esc chiudi", "F1 terminal  F2 notes  F3 paint  F4 info  Esc close"));
    } else if (str_eq(cmd, "js")) {
        static char out[2048];
        if (!*arg) { print(T("Uso: js CODICE   es. js [1,2,3].map(x=>x*2)", "Usage: js CODE   e.g. js [1,2,3].map(x=>x*2)")); return; }
        js_eval_terminal(arg, out, sizeof(out));
        if (js_console_text()[0]) { print(js_console_text()); js_console_clear(); }
        print(out);
    } else if (str_eq(cmd, "jsp")) {                     /* JavaScript dentro la pagina aperta nel browser */
        static char out[2048];
        if (!*arg) { print(T("Uso: jsp CODICE   es. jsp document.title", "Usage: jsp CODE   e.g. jsp document.title")); return; }
        js_eval_page(arg, out, sizeof(out));
        if (js_console_text()[0]) { print(js_console_text()); js_console_clear(); }
        print(out);
    } else if (str_eq(cmd, "jslog")) {
        const char *s = js_console_text();
        int n = str_len(s), lines = 0, i;
        for (i = n - 1; i > 0 && lines < ROWS - 3; i--) if (s[i - 1] == '\n') lines++;   /* solo la parte che sta sullo schermo */
        print(s[0] ? s + i : T("(console vuota)", "(console empty)"));
        if (str_eq(arg, "clear")) js_console_clear();
    } else if (str_eq(cmd, "clear")) {
        rows_used = 0;
    } else if (str_eq(cmd, "about")) {
        bring_front(ABOUT);
    } else if (str_eq(cmd, "echo")) {
        print(arg);
    } else if (str_eq(cmd, "time")) {
        char t[8];
        clock_text(t);
        print(t);
    } else if (str_eq(cmd, "uptime")) {
        print_value(T("Acceso da ", "Up for "), ticks / 100, T(" secondi", " seconds"));
    } else if (str_eq(cmd, "mem")) {
        print_value(T("RAM rilevata: ", "RAM found: "), boot->ram_bytes / (1024 * 1024), " MB");
        print_value(T("Libera per il kernel: ", "Free for the kernel: "), mem_free_bytes() / 1024, " KB");
    } else if (str_eq(cmd, "memtest")) {
        memory_test();
    } else if (str_eq(cmd, "primes")) {
        int id = task_create("primi", primes_task);
        if (id < 0) print(T("Troppe attivit\340 o memoria esaurita", "Too many tasks or out of memory"));
        else print_value(T("Avviata l'attivit\340 ", "Started task "), id, "");
    } else if (str_eq(cmd, "edit")) {
        if (!*arg || str_len(arg) >= FS_NAME) { print(T("Uso: edit FILE", "Usage: edit FILE")); return; }
        notes_open(arg);
    } else if (str_eq(cmd, "build")) {
        build_file(arg);
    } else if (str_eq(cmd, "run")) {
        run_file(arg);
    } else if (str_eq(cmd, "stop")) {
        stop_program();
        print(T("Programma fermato", "Program stopped"));
    } else if (str_eq(cmd, "store")) {
        bring_front(STORE);
    } else if (str_eq(cmd, "guida") || str_eq(cmd, "guide")) {
        rows_used = 0;
        print(T(guide_it, guide_en));
    } else if (str_eq(cmd, "esempi") || str_eq(cmd, "examples")) {
        restore_examples();
        print(fs_v2 ? T("Esempi in Progetti: scala.semi, conta.semi", "Examples in Projects: stairs.semi, count.semi")
                    : T("Esempi: scala.semi, conta.semi", "Examples: stairs.semi, count.semi"));
    } else if (str_eq(cmd, "layout")) {
        if (str_eq(arg, "it")) layout_it = 1;
        else if (str_eq(arg, "us")) layout_it = 0;
        print(layout_it ? T("Tastiera italiana", "Italian keyboard") : T("Tastiera americana", "US keyboard"));
    } else if (str_eq(cmd, "web")) {
        bring_front(WEB);
        web_open(arg);
    } else if (str_eq(cmd, "net")) {
        char out[COLS + 1];
        cable_text(out); print(out);
        wifi_text(out); print(out);
        bluetooth_text(out); print(out);
    } else if (str_eq(cmd, "ping")) {
        net_ping(arg);
    } else if (str_eq(cmd, "hw")) {
        char sound[64];
        list_hardware();
        audio_text(sound);
        print(sound);
    } else if (str_eq(cmd, "audio")) {
        char sound[64];
        audio_text(sound);
        print(sound);
        audio_debug(sound);
        if (sound[0]) print(sound);
    } else if (str_eq(cmd, "beep")) {
        if (audio_ready()) audio_chime();
        else print(T("Nessuna scheda audio pronta (vedi hw)", "No audio card ready (see hw)"));
    } else if (str_eq(cmd, "exec")) {
        exec(arg);
    } else if (str_eq(cmd, "ps")) {
        list_tasks();
    } else if (str_eq(cmd, "kill")) {
        if (arg[0] >= '0' && arg[0] <= '9' && !arg[1] && task_kill(arg[0] - '0')) print(T("Fermata", "Stopped"));
        else print(T("Uso: kill N (vedi ps, il desktop non si ferma)", "Usage: kill N (see ps)"));
    } else if (str_eq(cmd, "ls")) {
        static int list[FS_FILES];
        int n = fs_list(arg, list, FS_FILES);
        for (i = 0; i < n; i++) {
            char label[FS_NAME + 4];
            str_copy(label, fs_base(fs[list[i]].name), FS_NAME);
            if (fs[list[i]].dir) { str_copy(label + str_len(label), "/", 2); print(label); continue; }
            str_copy(label + str_len(label), "  ", 3);
            print_value(label, fs[list[i]].len, " byte");
        }
        if (!n) print(*arg && !fs_find(arg) ? T("Cartella non trovata", "Folder not found") : T("(vuota)", "(empty)"));
    } else if (str_eq(cmd, "mkdir")) {
        if (*arg && fs_mkdir(arg)) save(); else print(fs_v2 ? T("Uso: mkdir CARTELLA", "Usage: mkdir FOLDER") : T("Le cartelle servono il disco 0.14", "Folders need the 0.14 disk"));
    } else if (str_eq(cmd, "mv") || str_eq(cmd, "cp")) {
        int ok;
        if (*rest) *rest++ = 0;
        while (*rest == ' ') rest++;
        ok = *arg && *rest && (cmd[0] == 'm' ? fs_rename(arg, rest) : fs_copy(arg, rest));
        if (ok) save(); else print(cmd[0] == 'm' ? T("Uso: mv DA A", "Usage: mv FROM TO") : T("Uso: cp DA A", "Usage: cp FROM TO"));
    } else if (str_eq(cmd, "open") && *arg && fs_find(arg)) {
        open_path(arg);
    } else if (str_eq(cmd, "cat")) {
        f = fs_find(arg);
        if (f) print(f->data); else print(T("File non trovato", "File not found"));
    } else if (str_eq(cmd, "write")) {
        if (*rest) *rest++ = 0;
        if (!*arg || !fs_save_file(arg, rest, str_len(rest))) { print(T("Uso: write FILE TESTO", "Usage: write FILE TEXT")); return; }
        save();
        print(disk_state == DISK_OK ? T("Salvato su disco", "Saved to disk") : T("Salvato in RAM", "Saved in RAM"));
    } else if (str_eq(cmd, "rm")) {
        if (*arg && fs_remove(arg)) save(); else print(T("File non trovato", "File not found"));
    } else if (str_eq(cmd, "disk")) {
        print(disk_text());
    } else if (str_eq(cmd, "open")) {
        if (str_eq(arg, "notes")) bring_front(NOTES);
        else if (str_eq(arg, "paint")) bring_front(PAINT);
        else if (str_eq(arg, "about")) bring_front(ABOUT);
        else if (str_eq(arg, "files")) bring_front(FILES);
        else if (str_eq(arg, "settings")) bring_front(SETTINGS);
        else if (str_eq(arg, "web")) bring_front(WEB);
        else if (str_eq(arg, "code")) bring_front(CODE);
        else if (str_eq(arg, "store")) bring_front(STORE);
        else if (apps_find(arg) >= 0 && !str_eq(arg, "catalog")) open_installed(apps_find(arg));
        else print(T("App: notes paint about files settings web code store, o un'app installata", "App: notes paint about files settings web code store, or an installed app"));
    } else if (str_eq(cmd, "downloads")) {
        static char list[600];
        int i, any = 0;
        list[0] = 0;
        for (i = 0; i < APP_SLOTS; i++) {
            const AppEntry *e = apps_entry(i);
            char num[12];
            if (!e || !url_starts(e->name, "dl:")) continue;
            if (str_len(list) > 520) break;
            str_copy(list + str_len(list), e->name, 24);
            str_copy(list + str_len(list), "  ", 3);
            str_num(num, (e->len + 1023) / 1024, 1);
            str_copy(list + str_len(list), num, 12);
            str_copy(list + str_len(list), " KB\n", 5);
            any = 1;
        }
        print(any ? list : T("Nessun download", "No downloads"));
    } else if (str_eq(cmd, "get") || str_eq(cmd, "curl") || str_eq(cmd, "wget")) {
        get_start(arg);
    } else if (str_eq(cmd, "defender")) {
        if (str_eq(arg, "scan")) defender_scan_all();
        else if (str_eq(arg, "on") || str_eq(arg, "off")) { defender_on = str_eq(arg, "on"); save_settings(); }
        print(defender_on ? T("Tiglio Defender: protezione attiva", "Tiglio Defender: protection on")
                          : T("Tiglio Defender: protezione disattivata", "Tiglio Defender: protection off"));
    } else if (str_eq(cmd, "lock")) {
        locked = 1;
    } else if (str_eq(cmd, "reboot")) {
        reset(0);
    } else if (str_eq(cmd, "shutdown")) {
        reset(2);
    } else {
        print(T("Comando sconosciuto. Scrivi help", "Unknown command. Type help"));
    }
}

/* ---------- File e Impostazioni ---------- */

static int wallpaper;
static const char *app_name(int id)
{
    switch (id) {
    case STORE: return "Tiglio Store";
    case CODE: return "Tiglio Code";
    case SCREEN: return store_find(prog_name) >= 0 ? T(cat_apps[store_find(prog_name)].name_it, cat_apps[store_find(prog_name)].name_en) : prog_name;
    case ABOUT: return "Tiglio Info";
    case TERM: return T("Tiglio Terminale", "Tiglio Terminal");
    case NOTES: return T("Tiglio Note", "Tiglio Notes");
    case PAINT: return T("Tiglio Disegno", "Tiglio Paint");
    case FILES: return T("Tiglio File", "Tiglio Files");
    case SETTINGS: return T("Tiglio Impostazioni", "Tiglio Settings");
    case WEB: return "Tiglio Web";
    default: return "Tiglio";
    }
}

static void save_settings(void)
{
    char sp[FS_NAME];
    File *f;
    sys_name("settings.cfg", sp);
    f = fs_create(sp);
    if (!f) return;
    f->data[0] = layout_it ? 'i' : 'u';
    f->data[1] = (char)('0' + wallpaper);
    f->data[2] = lang_it ? 'i' : 'e';
    f->data[3] = (char)('0' + cursor_style);
    f->data[4] = (char)('0' + (removed & 15));
    f->data[5] = (char)('0' + ((removed >> 4) & 15));
    f->data[6] = 'c';
    f->data[7] = (char)('0' + dark_mode);
    f->data[8] = (char)('0' + accent);
    f->data[9] = (char)('0' + clock24);
    f->data[10] = (char)('0' + show_icons);
    f->data[11] = (char)('0' + dnd);
    f->data[12] = (char)('0' + defender_on);
    f->data[13] = (char)('0' + audio_volume / 10);
    f->data[14] = 'v';                          /* dalla 0.14: Tiglio Code e' di sistema */
    f->data[15] = (char)('0' + auto_update);
    f->data[16] = 0;
    f->len = 16;
    save();
}

/* Ritorna 0 se non c'e' ancora nessuna configurazione. */
static int load_settings(void)
{
    char sp[FS_NAME];
    File *f;
    sys_name("settings.cfg", sp);
    f = fs_find(sp);
    if (!f || f->len < 4) return 0;
    layout_it = f->data[0] != 'u';
    if (f->data[1] >= '0' && f->data[1] <= '3') wallpaper = f->data[1] - '0';
    lang_it = f->data[2] == 'i';
    if (f->data[3] >= '0' && f->data[3] <= '3') cursor_style = f->data[3] - '0';
    if (f->len >= 6) removed = ((f->data[4] - '0') & 15) | (((f->data[5] - '0') & 15) << 4);
    if (f->len < 7) removed |= 1 << CODE;       /* configurazione di prima dell'app Codice */
    if (f->len >= 13) {
        dark_mode = f->data[7] == '1';
        if (f->data[8] >= '0' && f->data[8] <= '5') accent = f->data[8] - '0';
        clock24 = f->data[9] != '0';
        show_icons = f->data[10] != '0';
        dnd = f->data[11] == '1';
        defender_on = f->data[12] != '0';
    }
    if (f->len >= 14 && f->data[13] >= '0' && f->data[13] <= ':') audio_volume = (f->data[13] - '0') * 10;
    if (f->len < 16) removed &= ~(1 << CODE);   /* prima della 0.14 Code si scaricava: ora c'e' sempre */
    else auto_update = f->data[15] != '0';
    return 1;
}

static void settings_action(char action)
{
    if (action == 'l') lang_it = !lang_it;
    else if (action == 't') layout_it = !layout_it;
    else if (action == 'p') cursor_style = (cursor_style + 1) % 4;
    else if (action == 's') wallpaper = (wallpaper + 1) % 4;
    else return;
    save_settings();
    if (action == 'l') create_guide();
}

/* ---------- primo avvio ---------- */

static int setup_choices(void) { return setup_step <= 2 ? 2 : 4; }

static int setup_current(void)
{
    if (setup_step == 1) return lang_it ? 1 : 0;
    if (setup_step == 2) return layout_it ? 1 : 0;
    return setup_step == 3 ? cursor_style : wallpaper;
}

static void setup_choose(int i)
{
    if (i < 0 || i >= setup_choices()) return;
    if (setup_step == 1) { lang_it = i; layout_it = i; }    /* tastiera proposta */
    else if (setup_step == 2) layout_it = i;
    else if (setup_step == 3) cursor_style = i;
    else wallpaper = i;
}

static void setup_next(void)
{
    if (++setup_step <= 4) return;
    setup_step = 0;
    save_settings();
    welcome(1);
}

static void setup_key(char c)
{
    if (c >= '1' && c <= '4') setup_choose(c - '1');
    else if (c == '\n') setup_next();
    else if (c == '\b' && setup_step > 1) setup_step--;
}

static const char *setup_label(int i)
{
    if (setup_step == 1) return i ? "Italiano" : "English";
    if (setup_step == 2) return i ? T("Italiana", "Italian") : T("Americana (US)", "American (US)");
    if (setup_step == 3)
        switch (i) {
        case 0: return T("Bianco", "White");
        case 1: return T("Nero", "Black");
        case 2: return T("Giallo", "Yellow");
        default: return T("Grande", "Large");
        }
    switch (i) {
    case 0: return T("Verde", "Green");
    case 1: return T("Blu", "Blue");
    case 2: return T("Viola", "Purple");
    default: return T("Grigio", "Gray");
    }
}

static int inside(int x, int y, int w, int h)
{
    return mouse_x >= x && mouse_x < x + w && mouse_y >= y && mouse_y < y + h;
}

#include "ui.inc"

/* ---------- input ---------- */

static void key_event(KeyEvent *e)
{
    int top = order[APPS - 1];

    if (locked) { locked = 0; return; }
    if (setup_step) {
        if (e->type == EV_KEY) setup_key(e->ch);
        return;
    }
    if (e->type >= EV_F1 && e->type <= EV_F6) { bring_front(e->type - EV_F1); return; }
    if (e->type == EV_F7) { bring_front(WEB); return; }
    if (e->type == EV_F8 && top == WEB && win[WEB].open) { web_key(EV_F8, 0); return; }
    if (dlg.open && dlg.owner == top && win[top].open && !win[top].min) { dlg_key(e->type, e->ch); return; }
    if (win[top].open && !win[top].min && top == CODE && !code_running() && (e->type == EV_TAB || e->type == EV_ESC || e->type == EV_F12)
        && code_key(e->type, e->ch)) return;
    if (win[top].open && !win[top].min && (top == NOTES || top == CODE) && e->type == EV_TAB) { if (top == NOTES) note_key(EV_TAB, 0); return; }
    if (e->type == EV_TAB && top == WEB && win[WEB].open && !win[WEB].min && web_tab_key()) return;   /* campi dei moduli */
    if (e->type == EV_TAB) {
        int i;
        for (i = 0; i < APPS; i++)
            if (win[order[i]].open) { bring_front(order[i]); break; }
        return;
    }
    if (!win[top].open || win[top].min) return;
    if (e->type == EV_F11) { toggle_max(top); return; }         /* schermo intero */
    if (e->type == EV_F10) { minimize(top); return; }           /* riduci nel dock */
    if (top == CODE && code_running()) {            /* i tasti vanno al programma */
        if (e->type == EV_ESC) code_stop();
        else if (e->type == EV_KEY) prog_key = (u8)e->ch;
        else if (e->type == EV_UP) prog_key = 'w';
        else if (e->type == EV_DOWN) prog_key = 's';
        else if (e->type == EV_F9) code_key(EV_F9, 0);
        return;
    }
    if (e->type == EV_ESC) {
        if (top == CODE) { code_stop(); code_commit(); }
        if (top == NOTES) note_commit();
        if (top == SCREEN) stop_program();
        close_window(top);
        return;
    }
    if (top == SCREEN) {
        if (prog_color) {
            if (e->type == EV_KEY) app_push((u8)e->ch);
            else if (e->type == EV_UP) app_push(1000);
            else if (e->type == EV_DOWN) app_push(1001);
            else if (e->type == EV_LEFT) app_push(1002);
            else if (e->type == EV_RIGHT) app_push(1003);
            return;
        }
        if (e->type == EV_KEY) prog_key = (u8)e->ch;
        else if (e->type == EV_UP) prog_key = 'w';
        else if (e->type == EV_DOWN) prog_key = 's';
        return;
    }
    if (top == WEB) { web_key(e->type, e->ch); return; }
    if (top == CODE) { code_key(e->type, e->ch); return; }
    if (top == NOTES) { note_key(e->type, e->ch); return; }
    if (top == FILES) { files_key(e->type, e->ch); return; }
    if (top == PAINT) { paint_key(e->type, e->ch); return; }
    if (top == SETTINGS) { settings_key(e->type == EV_KEY && e->ch == '\n' ? -1 : e->type); return; }
    if (top == STORE && (e->type == EV_UP || e->type == EV_DOWN || e->type == EV_LEFT || e->type == EV_RIGHT)) {     /* frecce come w s a d */
        store_action(e->type == EV_UP ? 'w' : e->type == EV_DOWN ? 's' : e->type == EV_LEFT ? 'a' : 'd');
        return;
    }
    if (e->type != EV_KEY) return;

    if (top == TERM) {
        if (e->ch == '\n') {
            char echo[COLS + 1] = "> ";
            char cmd[COLS];
            line[line_len] = 0;
            str_copy(echo + 2, line, COLS - 2);
            print(echo);
            str_copy(cmd, line, COLS);
            line_len = 0;
            line[0] = 0;
            run(cmd);
        } else if (e->ch == '\b') {
            if (line_len) line[--line_len] = 0;
        } else if (line_len < COLS - 3) {
            line[line_len++] = e->ch;
            line[line_len] = 0;
        }
    } else if (top == STORE) {
        store_action(e->ch);
    } else if (top == SETTINGS) {
        settings_action(e->ch);
    }
}

void code_dialog(int save_mode, const char *dir, const char *name, const char *ext, void (*done)(const char *path))
{
    dlg_show(CODE, save_mode, dir, name, ext, done);
}

static void code_open_file(const char *path)
{
    bring_front(CODE);
    code_open_path(path);
}

/* l'animazione d'avvio aspetta la rete (al massimo 4,5 secondi) */
static int boot_ready(void)
{
    net_poll();
    return net_ip() != 0;
}

void kernel_main(BootInfo *bi)
{
    KeyEvent e;
    u64 last = 0, drawn = 0;
    int dirty = 1, seen_x = -1, seen_y = -1, seen_buttons = 0;

    boot = bi;
    gfx_init(bi);
    mouse_x = screen_w / 2;
    mouse_y = screen_h / 2;

    mem_init(bi->heap_base, bi->heap_size);
    splash_frame(1, 10, "");
    disk_init();
    tidy_root();
    if (load_settings()) welcome(0);
    else setup_step = 1;        /* primo avvio */
    ui_accent = accents[accent];
    splash_frame(3, 10, T("Lettura dei file\342\200\246", "Reading files\342\200\246"));

    apps_init();
    store_init();
    splash_frame(5, 10, T("Preparazione delle app\342\200\246", "Preparing apps\342\200\246"));
    paging_init();
    task_init();
    pci_scan();
    splash_frame(7, 10, T("Ricerca dei dispositivi\342\200\246", "Looking for devices\342\200\246"));
    audio_init();
    net_init();
    splash_frame(9, 10, T("Avvio della rete\342\200\246", "Starting the network\342\200\246"));
    interrupts_init();
    splash_play(boot_ready);
    update_boot_check();
    for (;;) {
        while (input_key(&e)) { key_event(&e); dirty = 1; }
        {
            char message[64];
            int ended = prog_task > 0 && tasks[prog_task].used != TASK_RUNNING;
            while (task_message(message)) {
                if (from_code && message[0] == 'c' && message[1] == 'o' && message[2] == 'd' && message[3] == 'e' && message[4] == ' ') {
                    /* "code ha finito" non serve; un'eccezione invece si mostra */
                    int i;
                    for (i = 5; message[i] && !(message[i] == 'C' && message[i + 1] == 'P'); i++) ;
                    if (message[i]) code_message(T("Fermato: errore CPU", "Stopped: CPU error"));
                } else if (from_code) code_message(message);
                else print(message);
            }
            task_reap();
            if (ended) {
                prog_task = -1;
                if (from_code) code_finished();
            }
            net_poll();
            web_poll();
            ws_poll();
            store_poll();
            code_tick();
            update_poll();
            if (data_dirty) { data_dirty = 0; save(); }
        }
        if (note_changed && ticks - note_changed >= 100) { note_changed = 0; note_commit(); }   /* dopo 1 s di pausa */
        if (ticks - last >= 3) {             /* circa 33 fotogrammi al secondo */
            /* si ridisegna solo se serve: il resto del tempo va a rete e programmi */
            if (mouse_x != seen_x || mouse_y != seen_y || mouse_buttons != seen_buttons || mouse_wheel) dirty = 1;
            seen_x = mouse_x;
            seen_y = mouse_y;
            seen_buttons = mouse_buttons;
            mouse_update();
            if (app_dirty) { app_dirty = 0; dirty = 1; }
            if (dirty || (prog_task > 0 && !prog_color) || ticks - drawn >= (web_loading() || store_busy() ? 12 : 25)) {
                draw();
                dirty = 0;
                drawn = ticks;
            }
            last = ticks;
        }
        __halt();
    }
}
