/* Desktop, finestre e applicazioni. SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define APPS 7
#define BAR  36
#define HEAD 28
#define COLS 60
#define ROWS 24
#define CW   96
#define CH   60
#define CELL 6

enum { TERM, NOTES, PAINT, ABOUT, FILES, SETTINGS, WEB };

typedef struct { const char *title; int x, y, w, h, open; } Window;
static Window win[APPS] = {
    {"Terminale", 140, 40, 6 * 2 * COLS / 1 + 20, ROWS * 18 + HEAD + 16, 1},
    {"Note",      180, 120, 500, 340, 0},
    {"Disegno",   672, 190,CW * CELL + 16, CH * CELL + HEAD + 44, 0},
    {"Info",      260, 180, 470, 220, 0},
    {"File",      300, 100, 520, 420, 0},
    {"Impostazioni", 360, 120, 560, 370, 0},
    {"Web",       220, 50, WEB_COLS * 12 + 24, WEB_ROWS * 18 + HEAD + 58, 0}
};
static int order[APPS] = {WEB, SETTINGS, FILES, ABOUT, PAINT, NOTES, TERM};   /* l'ultima e' davanti */

static void print(const char *s);
static int setup_step;      /* 1..4 durante il primo avvio, poi 0 */
static int cursor_style;
static char screen[ROWS][COLS + 1];
static int rows_used;
static char line[COLS - 2];
static int line_len;
static u8 canvas[CH][CW];
static const u32 palette[6] = {0xffffff, 0x20242b, 0xd9483b, 0x2e9e5b, 0x2f6fd0, 0xf0b429};
static int brush = 1;
static BootInfo *boot;
static char editing[FS_NAME] = "note.txt";  /* file aperto nella finestra Note */
static u64 note_changed;    /* tick dell'ultima modifica non salvata, 0 = nessuna */

static void save(void)
{
    note_changed = 0;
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
    str_num(out, h & 0x7f, 2);
    out[2] = ':';
    str_num(out + 3, m, 2);
}

static void bring_front(int id)
{
    int i, j = 0;
    for (i = 0; i < APPS; i++) if (order[i] != id) order[j++] = order[i];
    order[APPS - 1] = id;
    win[id].open = 1;
}

static void close_window(int id)
{
    int i;
    win[id].open = 0;
    for (i = APPS - 1; i > 0; i--) order[i] = order[i - 1];  /* in fondo */
    order[0] = id;
}

/* 0 = riavvio, 2 = spegnimento. Prima le porte hardware, poi il firmware:
   in VirtualBox la chiamata UEFI non ritorna. */
static void reset(int type)
{
    volatile int wait;
    if (note_changed) save();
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

void app_print(const char *text) { print(text); }

void app_rect(long long x, long long y, long long w, long long h, int color)
{
    long long i, j;
    if (x < 0 || y < 0 || x >= CW || y >= CH || w <= 0 || h <= 0) return;
    if (w > CW - x) w = CW - x;
    if (h > CH - y) h = CH - y;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++) canvas[j][i] = (u8)color;
}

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
    "          F5 file F6 impostazioni F7 web. Ctrl+C X V\n"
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
    "  pulisci        (foglio: 96 x 60, colori 1-6)\n";

static const char guide_en[] =
    "=== TIGLIO OS GUIDE ===\n"
    "Type a command and press Enter.\n"
    "WINDOWS   F1 terminal F2 notes F3 paint F4 info\n"
    "          F5 files F6 settings F7 web. Ctrl+C X V\n"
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
    "  clear          (canvas: 96 x 60, colors 1-6)\n";

static void add_file(const char *name, const char *text)
{
    File *f;
    if (fs_find(name)) return;          /* non tocca i tuoi file */
    f = fs_create(name);
    if (!f) return;
    str_copy(f->data, text, FS_SIZE);
    f->len = str_len(f->data);
}

static void create_guide(void)
{
    add_file(T("guida.txt", "guide.txt"), T(guide_it, guide_en));
    save();
}

static void restore_examples(void)
{
    int i;
    for (i = 0; i < 2; i++) add_file(example_name(i), example_text(i));
    save();
}

/* Messaggi e file iniziali, nella lingua scelta. */
static void welcome(int first_time)
{
    rows_used = 0;
    print(T("Benvenuto in Tiglio OS 0.8", "Welcome to Tiglio OS 0.8"));
    print(disk_text());
    if (first_time) {
        add_file(T("leggimi.txt", "readme.txt"), T("Benvenuto in Tiglio OS!", "Welcome to Tiglio OS!"));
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
    f = fs_create(target);
    if (!f) { print(T("Disco pieno (massimo 64 file)", "Disk full (64 files at most)")); return; }
    memcpy(f->data, out, n);
    f->len = n;
    save();
    print_value(T("Creato il programma .tig, byte: ", "Built .tig program, bytes: "), n, "");
}

static void run_file(const char *name)
{
    File *f = fs_find(name);
    if (!f) { print(T("File non trovato", "File not found")); return; }
    bring_front(PAINT);
    bring_front(TERM);
    if (ends_with(name, ".tig")) tig_run(name, f->data, f->len);
    else semi_start(f->data);
}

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
            if (task_exec(apps[i].name, apps[i].start, apps[i].end - apps[i].start) < 0)
                print(T("Troppe attivita' o memoria esaurita", "Too many tasks or out of memory"));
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

    if (!*cmd) return;
    if (str_eq(cmd, "help")) {
        print("help  clear  about  echo  time  uptime  mem");
        print(T("ls  cat FILE  write FILE TESTO  rm FILE", "ls  cat FILE  write FILE TEXT  rm FILE"));
        print("open notes|paint|about   disk  reboot  shutdown");
        print("primes  ps  kill N  memtest");
        print("exec ciao|crash|priv|spia");
        print(T("edit FILE  build FILE.semi  run FILE  stop  esempi  layout", "edit FILE  build FILE.semi  run FILE  stop  examples  layout"));
        print(T("net  ping NOME|IP  hw  web INDIRIZZO|RICERCA (F7)", "net  ping NAME|IP  hw  web ADDRESS|SEARCH (F7)"));
        print(T("F1 terminale  F2 note  F3 disegno  F4 info  Esc chiudi", "F1 terminal  F2 notes  F3 paint  F4 info  Esc close"));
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
        if (id < 0) print(T("Troppe attivita' o memoria esaurita", "Too many tasks or out of memory"));
        else print_value(T("Avviata l'attivita' ", "Started task "), id, "");
    } else if (str_eq(cmd, "edit")) {
        if (!*arg || str_len(arg) >= FS_NAME || !fs_create(arg)) { print(T("Uso: edit FILE", "Usage: edit FILE")); return; }
        str_copy(editing, arg, FS_NAME);
        bring_front(NOTES);
    } else if (str_eq(cmd, "build")) {
        build_file(arg);
    } else if (str_eq(cmd, "run")) {
        run_file(arg);
    } else if (str_eq(cmd, "stop")) {
        semi_stop();
        print(T("Semi: fermato", "Semi: stopped"));
    } else if (str_eq(cmd, "guida") || str_eq(cmd, "guide")) {
        create_guide();
        f = fs_find(T("guida.txt", "guide.txt"));
        if (f) { rows_used = 0; print(f->data); }
    } else if (str_eq(cmd, "esempi") || str_eq(cmd, "examples")) {
        restore_examples();
        print(T("Esempi: scala.semi, conta.semi", "Examples: stairs.semi, count.semi"));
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
        list_hardware();
    } else if (str_eq(cmd, "exec")) {
        exec(arg);
    } else if (str_eq(cmd, "ps")) {
        list_tasks();
    } else if (str_eq(cmd, "kill")) {
        if (arg[0] >= '0' && arg[0] <= '9' && !arg[1] && task_kill(arg[0] - '0')) print(T("Fermata", "Stopped"));
        else print(T("Uso: kill N (vedi ps, il desktop non si ferma)", "Usage: kill N (see ps)"));
    } else if (str_eq(cmd, "ls")) {
        for (i = 0; i < FS_FILES; i++)
            if (fs[i].used) {
                char label[FS_NAME + 4];
                str_copy(label, fs[i].name, FS_NAME);
                str_copy(label + str_len(label), "  ", 3);
                print_value(label, fs[i].len, " byte");
            }
    } else if (str_eq(cmd, "cat")) {
        f = fs_find(arg);
        if (f) print(f->data); else print(T("File non trovato", "File not found"));
    } else if (str_eq(cmd, "write")) {
        if (*rest) *rest++ = 0;
        f = *arg ? fs_create(arg) : 0;
        if (!f) { print(T("Uso: write FILE TESTO (massimo 64 file)", "Usage: write FILE TEXT (64 files at most)")); return; }
        str_copy(f->data, rest, FS_SIZE);
        f->len = str_len(f->data);
        save();
        print(disk_state == DISK_OK ? T("Salvato su disco", "Saved to disk") : T("Salvato in RAM", "Saved in RAM"));
    } else if (str_eq(cmd, "rm")) {
        f = fs_find(arg);
        if (f) { f->used = 0; save(); } else print(T("File non trovato", "File not found"));
    } else if (str_eq(cmd, "disk")) {
        print(disk_text());
    } else if (str_eq(cmd, "open")) {
        if (str_eq(arg, "notes")) bring_front(NOTES);
        else if (str_eq(arg, "paint")) bring_front(PAINT);
        else if (str_eq(arg, "about")) bring_front(ABOUT);
        else print("App: notes, paint, about");
    } else if (str_eq(cmd, "reboot")) {
        reset(0);
    } else if (str_eq(cmd, "shutdown")) {
        reset(2);
    } else {
        print(T("Comando sconosciuto. Scrivi help", "Unknown command. Type help"));
    }
}

/* ---------- File e Impostazioni ---------- */

static int selected, confirm_delete = -1, wallpaper;
static int first_row(void) { return selected > 15 ? selected - 15 : 0; }
static File clip;                   /* file copiato */
static int clip_full;
static char text_clip[FS_SIZE];     /* testo copiato nell'editor */
static const char *app_name(int id)
{
    switch (id) {
    case TERM: return T("Terminale", "Terminal");
    case NOTES: return T("Note", "Notes");
    case PAINT: return T("Disegno", "Paint");
    case FILES: return T("File", "Files");
    case SETTINGS: return T("Impostazioni", "Settings");
    case WEB: return "Web";
    default: return "Info";
    }
}

static void save_settings(void)
{
    File *f = fs_create("settings.cfg");
    if (!f) return;
    f->data[0] = layout_it ? 'i' : 'u';
    f->data[1] = (char)('0' + wallpaper);
    f->data[2] = lang_it ? 'i' : 'e';
    f->data[3] = (char)('0' + cursor_style);
    f->data[4] = 0;
    f->len = 4;
    save();
}

/* Ritorna 0 se non c'e' ancora nessuna configurazione. */
static int load_settings(void)
{
    File *f = fs_find("settings.cfg");
    if (!f || f->len < 4) return 0;
    layout_it = f->data[0] != 'u';
    if (f->data[1] >= '0' && f->data[1] <= '3') wallpaper = f->data[1] - '0';
    lang_it = f->data[2] == 'i';
    if (f->data[3] >= '0' && f->data[3] <= '3') cursor_style = f->data[3] - '0';
    return 1;
}

/* Il file alla riga n dell'elenco, oppure 0. */
static File *nth_file(int n)
{
    int i;
    for (i = 0; i < FS_FILES; i++)
        if (fs[i].used && n-- == 0) return &fs[i];
    return 0;
}

static void paste_file(void)
{
    char name[FS_NAME];
    int n;
    File *f;
    if (!clip_full) return;
    str_copy(name, clip.name, FS_NAME);
    for (n = 1; fs_find(name) && n < 10; n++) {     /* nome libero: copia1-... */
        str_copy(name, "copia", 6);
        str_num(name + 5, n, 1);
        str_copy(name + str_len(name), "-", 2);
        str_copy(name + str_len(name), clip.name, FS_NAME - str_len(name));
    }
    if (fs_find(name)) return;
    f = fs_create(name);
    if (!f) return;                                  /* disco pieno */
    memcpy(f->data, clip.data, FS_SIZE);
    f->len = clip.len;
    save();
}

static void files_action(char action)
{
    File *f = nth_file(selected);
    if (action != 'd') confirm_delete = -1;
    if (action == 'w' && selected > 0) selected--;
    else if (action == 's' && nth_file(selected + 1)) selected++;
    else if (action == 'v') paste_file();
    else if (!f) return;
    else if (action == '\n' && !ends_with(f->name, ".tig")) {
        str_copy(editing, f->name, FS_NAME);
        win[NOTES].title = editing;
        bring_front(NOTES);
    } else if (action == 'r') {
        run_file(f->name);
    } else if (action == 'c') {
        memcpy(&clip, f, sizeof(clip));
        clip_full = 1;
    } else if (action == 'd') {
        if (confirm_delete != selected) { confirm_delete = selected; return; }
        f->used = 0;                                 /* seconda pressione: elimina */
        confirm_delete = -1;
        if (selected && !nth_file(selected)) selected--;
        save();
    }
}

static const char *file_button(int i)
{
    switch (i) {
    case 0: return T("Apri", "Open");
    case 1: return T("Avvia", "Run");
    case 2: return T("Copia", "Copy");
    case 3: return T("Incolla", "Paste");
    default: return T("Elimina", "Delete");
    }
}

static const char file_keys[5] = {'\n', 'r', 'c', 'v', 'd'};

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

/* Copia, taglia e incolla tutto il testo del file aperto. */
static void text_action(int type)
{
    File *f = fs_create(editing);
    int n;
    if (!f) return;
    if (type == EV_COPY || type == EV_CUT) {
        str_copy(text_clip, f->data, FS_SIZE);
        if (type == EV_CUT) { f->len = 0; f->data[0] = 0; }
    } else {
        for (n = 0; text_clip[n] && f->len < FS_SIZE - 1; n++) f->data[f->len++] = text_clip[n];
        f->data[f->len] = 0;
    }
    note_changed = ticks ? ticks : 1;
}

/* ---------- input ---------- */

static void key_event(KeyEvent *e)
{
    int top = order[APPS - 1];

    if (setup_step) {
        if (e->type == EV_KEY) setup_key(e->ch);
        return;
    }
    if (e->type >= EV_F1 && e->type <= EV_F6) { bring_front(e->type - EV_F1); return; }
    if (e->type == EV_F7) { bring_front(WEB); return; }
    if (e->type == EV_TAB) {
        int i;
        for (i = 0; i < APPS; i++)
            if (win[order[i]].open) { bring_front(order[i]); break; }
        return;
    }
    if (!win[top].open) return;
    if (e->type == EV_ESC) { close_window(top); return; }
    if (top == WEB) { web_key(e->type, e->ch); return; }
    if (e->type == EV_UP || e->type == EV_DOWN) return;
    if (e->type >= EV_COPY) { if (top == NOTES) text_action(e->type); return; }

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
    } else if (top == NOTES) {
        File *f = fs_create(editing);
        if (!f) return;
        note_changed = ticks ? ticks : 1;
        if (e->ch == '\b') { if (f->len) f->data[--f->len] = 0; }
        else if (f->len < FS_SIZE - 1) { f->data[f->len++] = e->ch; f->data[f->len] = 0; }
    } else if (top == FILES) {
        files_action(e->ch);
    } else if (top == SETTINGS) {
        settings_action(e->ch);
    } else if (top == PAINT) {
        if (e->ch >= '1' && e->ch <= '6') brush = e->ch - '1';
        if (e->ch == 'c') memset(canvas, 0, sizeof(canvas));
    }
}

static int inside(int x, int y, int w, int h)
{
    return mouse_x >= x && mouse_x < x + w && mouse_y >= y && mouse_y < y + h;
}

static void mouse_update(void)
{
    static int was_down, drag = -1, dx, dy;
    int down = mouse_buttons & 1, i;

    if (setup_step) {
        if (down && !was_down) {
            for (i = 0; i < setup_choices(); i++)
                if (inside(screen_w / 2 - 200, 260 + i * 60, 400, 48)) setup_choose(i);
            if (inside(screen_w / 2 - 100, 540, 200, 52)) setup_next();
        }
        was_down = down;
        return;
    }
    if (down && !was_down) {
        if (mouse_y >= screen_h - BAR) {
            for (i = 0; i < APPS; i++)
                if (inside(8 + i * 48, screen_h - BAR, 44, BAR)) bring_front(i);
        } else {
            int hit = 0;
            for (i = APPS - 1; i >= 0; i--) {
                Window *w = &win[order[i]];
                int id = order[i];
                if (!w->open || !inside(w->x, w->y, w->w, w->h)) continue;
                hit = 1;
                bring_front(id);
                if (inside(w->x + w->w - HEAD, w->y, HEAD, HEAD)) close_window(id);
                else if (mouse_y < w->y + HEAD) { drag = id; dx = mouse_x - w->x; dy = mouse_y - w->y; }
                else if (id == FILES) {
                    int row = (mouse_y - w->y - HEAD - 8) / 18;
                    if (mouse_y >= w->y + HEAD + 8 && row < 16 && nth_file(first_row() + row)) {
                        selected = first_row() + row;
                        confirm_delete = -1;
                    }
                    for (i = 0; i < 5; i++)
                        if (inside(w->x + 8 + i * 102, w->y + w->h - 36, 96, 28)) files_action(file_keys[i]);
                } else if (id == SETTINGS) {
                    for (i = 0; i < 4; i++)
                        if (inside(w->x + 16, w->y + HEAD + 12 + i * 36, w->w - 32, 30))
                            settings_action("ltps"[i]);
                } else if (id == WEB) {
                    web_click(mouse_x - w->x, mouse_y - w->y - HEAD);
                } else if (id == PAINT)
                    for (i = 0; i < 6; i++)
                        if (inside(w->x + 8 + i * 30, w->y + HEAD + CH * CELL + 8, 24, 24)) brush = i;
                break;
            }
            if (!hit)                               /* icone sul desktop */
                for (i = 0; i < APPS; i++)
                    if (inside(20, 20 + i * 90, 80, 72)) bring_front(i);
        }
    }
    if (!down) drag = -1;
    if (drag >= 0) {
        win[drag].x = mouse_x - dx;
        win[drag].y = mouse_y - dy;
        if (win[drag].y < 0) win[drag].y = 0;
    } else if (down && order[APPS - 1] == PAINT && win[PAINT].open) {
        int x = mouse_x - win[PAINT].x - 8, y = mouse_y - win[PAINT].y - HEAD;
        if (x >= 0 && y >= 0 && x < CW * CELL && y < CH * CELL) canvas[y / CELL][x / CELL] = (u8)brush;
    }
    was_down = down;
}

/* ---------- disegno ---------- */

static void draw_window(int id, int active)
{
    Window *w = &win[id];
    int i, j, x = w->x, y = w->y;

    gfx_rect(x + 6, y + 6, w->w, w->h, 0x0c2b25);
    gfx_rect(x, y, w->w, w->h, id == TERM ? 0x161a20 : 0xf4f1ea);
    gfx_rect(x, y, w->w, HEAD, active ? 0x3f8f5f : 0x6b7a72);
    gfx_text(x + 10, y + 7, id == NOTES ? editing : app_name(id), 0xffffff, 2);
    gfx_text(x + w->w - 20, y + 7, "x", 0xffffff, 2);
    y += HEAD;

    if (id == TERM) {
        for (i = 0; i < rows_used; i++) gfx_text(x + 10, y + 8 + i * 18, screen[i], 0xd7e3dc, 2);
        gfx_text(x + 10, y + 8 + rows_used * 18, ">", 0x7fd99a, 2);
        gfx_text(x + 34, y + 8 + rows_used * 18, line, 0xffffff, 2);
        if (active && (ticks / 50) % 2 == 0)
            gfx_rect(x + 34 + line_len * 12, y + 8 + rows_used * 18, 10, 14, 0x7fd99a);
    } else if (id == NOTES) {
        File *f = fs_find(editing);
        int cx = 0, cy = 0, first, total = 0;
        for (i = 0; f && i < f->len; i++) {          /* conta le righe a schermo */
            if (f->data[i] == '\n') { cx = 0; total++; continue; }
            if (cx == 40) { cx = 0; total++; }
            cx++;
        }
        first = total > 15 ? total - 15 : 0;         /* si vede sempre il fondo */
        cx = 0;
        for (i = 0; f && i < f->len; i++) {
            if (f->data[i] == '\n') { cx = 0; cy++; continue; }
            if (cx == 40) { cx = 0; cy++; }
            if (cy >= first) gfx_char(x + 10 + cx * 12, y + 10 + (cy - first) * 18, f->data[i], 0x20242b, 2);
            cx++;
        }
        if (active) gfx_rect(x + 10 + cx * 12, y + 10 + (cy - first) * 18, 2, 14, 0x20242b);
    } else if (id == PAINT) {
        gfx_rect(x + 8, y, CW * CELL, CH * CELL, palette[0]);
        for (j = 0; j < CH; j++)
            for (i = 0; i < CW; i++)
                if (canvas[j][i]) gfx_rect(x + 8 + i * CELL, y + j * CELL, CELL, CELL, palette[canvas[j][i]]);
        for (i = 0; i < 6; i++) {
            if (i == brush) gfx_rect(x + 6 + i * 30, y + CH * CELL + 6, 28, 28, 0x3f8f5f);
            gfx_rect(x + 8 + i * 30, y + CH * CELL + 8, 24, 24, palette[i]);
        }
        gfx_text(x + 200, y + CH * CELL + 14, T("1-6 colore, c pulisci", "1-6 color, c clear"), 0x20242b, 2);
    } else if (id == FILES) {
        File *f;
        for (i = 0; i < 16 && (f = nth_file(first_row() + i)) != 0; i++) {
            char num[24];
            if (first_row() + i == selected) gfx_rect(x + 8, y + 6 + i * 18, w->w - 16, 18, 0xbfe3c9);
            gfx_text(x + 14, y + 8 + i * 18, f->name, 0x20242b, 2);
            str_num(num, f->len, 1);
            gfx_text(x + 390, y + 8 + i * 18, num, 0x6b7a72, 2);
        }
        if (confirm_delete >= 0)
            gfx_text(x + 14, w->y + w->h - 54, T("Premi ancora Elimina per confermare", "Press Delete again to confirm"), 0xd9483b, 2);
        for (i = 0; i < 5; i++) {
            gfx_rect(x + 8 + i * 102, w->y + w->h - 36, 96, 28, 0x3f8f5f);
            gfx_text(x + 14 + i * 102, w->y + w->h - 29, file_button(i), 0xffffff, 2);
        }
    } else if (id == WEB) {
        web_draw(x, y);
    } else if (id == SETTINGS) {
        static const char *pointer_it[4] = {"bianco", "nero", "giallo", "grande"};
        static const char *pointer_en[4] = {"white", "black", "yellow", "large"};
        char out[COLS + 1];
        for (i = 0; i < 4; i++) gfx_rect(x + 16, y + 12 + i * 36, w->w - 32, 30, 0xbfe3c9);
        gfx_text(x + 24, y + 20, T("l  Lingua: italiano", "l  Language: English"), 0x20242b, 2);
        gfx_text(x + 24, y + 56, layout_it ? T("t  Tastiera: italiana", "t  Keyboard: Italian")
                                           : T("t  Tastiera: americana", "t  Keyboard: US"), 0x20242b, 2);
        str_copy(out, T("p  Cursore: ", "p  Pointer: "), 20);
        str_copy(out + str_len(out), T(pointer_it[cursor_style], pointer_en[cursor_style]), 12);
        gfx_text(x + 24, y + 92, out, 0x20242b, 2);
        gfx_text(x + 24, y + 128, T("s  Cambia sfondo", "s  Change wallpaper"), 0x20242b, 2);
        gfx_text(x + 24, y + 170, disk_state == DISK_OK ? T("Disco: pronto", "Disk: ready")
                                                        : T("Disco: solo RAM", "Disk: RAM only"), 0x20242b, 2);
        cable_text(out);     gfx_text(x + 24, y + 196, out, 0x20242b, 2);
        wifi_text(out);      gfx_text(x + 24, y + 222, out, 0x20242b, 2);
        bluetooth_text(out); gfx_text(x + 24, y + 248, out, 0x20242b, 2);
        gfx_text(x + 24, y + 290, T("Le scelte vengono salvate.", "Choices are saved."), 0x6b7a72, 2);
    } else {
        gfx_text(x + 20, y + 20, "Tiglio OS 0.8", 0x2f6f48, 4);
        gfx_text(x + 20, y + 72, T("Un sistema operativo da zero.", "An operating system from scratch."), 0x20242b, 2);
        gfx_text(x + 20, y + 100, T("Open source, licenza MIT.", "Open source, MIT license."), 0x20242b, 2);
        gfx_text(x + 20, y + 128, T("Nessun account, nessuna raccolta", "No accounts, no data"), 0x20242b, 2);
        gfx_text(x + 20, y + 152, T("di dati, nessuna rete.", "collection, no telemetry."), 0x20242b, 2);
    }
}

static void draw_cursor(void)
{
    static const char *shape[12] = {
        "X", "XX", "X.X", "X..X", "X...X", "X....X", "X.....X",
        "X......X", "X...XXXXX", "X..X", "X.X", "XX"
    };
    static const u32 fill[4] = {0xffffff, 0x101010, 0xf0b429, 0xffffff};
    int i, j, s = cursor_style == 3 ? 3 : 2;
    u32 edge = cursor_style == 1 ? 0xffffff : 0;
    for (j = 0; j < 12; j++)
        for (i = 0; shape[j][i]; i++)
            gfx_rect(mouse_x + i * s, mouse_y + j * s, s, s, shape[j][i] == 'X' ? edge : fill[cursor_style]);
}

static void draw_setup(void)
{
    char step[24];
    int i, x = screen_w / 2 - 200;
    const char *title = setup_step == 1 ? "Language / Lingua" :
                        setup_step == 2 ? T("Tastiera", "Keyboard") :
                        setup_step == 3 ? T("Cursore", "Pointer") : T("Sfondo", "Wallpaper");

    gfx_text(screen_w / 2 - 162, 80, "Tiglio OS setup", 0xbfe3c9, 4);
    gfx_text(screen_w / 2 - str_len(title) * 9, 170, title, 0xffffff, 3);
    str_copy(step, T("Passo ", "Step "), 8);
    str_num(step + str_len(step), setup_step, 1);
    str_copy(step + str_len(step), "/4", 4);
    gfx_text(screen_w / 2 - str_len(step) * 6, 214, step, 0xbfe3c9, 2);
    for (i = 0; i < setup_choices(); i++) {
        char num[4];
        str_num(num, i + 1, 1);
        gfx_rect(x, 260 + i * 60, 400, 48, i == setup_current() ? 0x3f8f5f : 0xf4f1ea);
        gfx_text(x + 16, 274 + i * 60, num, i == setup_current() ? 0xffffff : 0x20242b, 3);
        gfx_text(x + 60, 274 + i * 60, setup_label(i), i == setup_current() ? 0xffffff : 0x20242b, 3);
    }
    gfx_rect(screen_w / 2 - 100, 540, 200, 52, 0xf0b429);
    gfx_text(screen_w / 2 - 54, 556, setup_step == 4 ? T("Inizia", "Start") : T("Avanti", "Next"), 0x20242b, 3);
    gfx_text(screen_w / 2 - 276, 620, T("Numeri o mouse per scegliere, Invio per continuare",
                                          "Numbers or mouse to choose, Enter to continue"), 0xffffff, 2);
}

static void draw(void)
{
    static const u8 base[4][3] = {{20, 74, 64}, {24, 44, 92}, {70, 34, 82}, {40, 42, 48}};
    char t[8];
    int i;

    for (i = 0; i < screen_h; i += 8)        /* sfondo sfumato */
        gfx_rect(0, i, screen_w, 8, ((u32)(base[wallpaper][0] + i / 24) << 16) | ((u32)(base[wallpaper][1] + i / 14) << 8) |
                 (base[wallpaper][2] + i / 20));
    if (setup_step) {
        draw_setup();
        draw_cursor();
        gfx_flip();
        return;
    }
    gfx_text(screen_w - 200, 24, "Tiglio OS", 0xbfe3c9, 3);

    for (i = 0; i < APPS; i++) {                /* icone sul desktop */
        icon_draw(i, 36, 20 + i * 90, 4);
        gfx_text(60 - str_len(app_name(i)) * 3, 74 + i * 90, app_name(i), 0xffffff, 1);
    }

    for (i = 0; i < APPS; i++)
        if (win[order[i]].open) draw_window(order[i], i == APPS - 1);

    gfx_rect(0, screen_h - BAR, screen_w, BAR, 0x10201c);
    for (i = 0; i < APPS; i++) {
        gfx_rect(8 + i * 48, screen_h - BAR + 3, 44, BAR - 6, win[i].open ? 0x3f8f5f : 0x2a3b35);
        icon_draw(i, 18 + i * 48, screen_h - BAR + 6, 2);
    }
    clock_text(t);
    gfx_text(screen_w - 76, screen_h - BAR + 11, t, 0xffffff, 2);

    draw_cursor();
    gfx_flip();
}

void kernel_main(BootInfo *bi)
{
    KeyEvent e;
    u64 last = 0;

    boot = bi;
    gfx_init(bi);
    mouse_x = screen_w / 2;
    mouse_y = screen_h / 2;

    disk_init();
    if (load_settings()) welcome(0);
    else setup_step = 1;        /* primo avvio */

    mem_init(bi->heap_base, bi->heap_size);
    paging_init();
    task_init();
    pci_scan();
    net_init();
    interrupts_init();
    for (;;) {
        while (input_key(&e)) key_event(&e);
        {
            char message[64];
            while (task_message(message)) print(message);
            task_reap();
            net_poll();
            web_poll();
        }
        if (note_changed && ticks - note_changed >= 100) save();   /* dopo 1 s di pausa */
        if (ticks - last >= 3) {             /* circa 33 fotogrammi al secondo */
            last = ticks;
            semi_step(500);                  /* il programma Semi avanza a ogni fotogramma */
            mouse_update();
            draw();
        }
        __halt();
    }
}
