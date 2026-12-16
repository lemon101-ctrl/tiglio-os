/* Compilatore di Semi: produce codice macchina x86-64 in un file .tig, che
   gira in ring 3 come ogni programma utente. Formato:
     "TIG1", lunghezza del codice (4 byte), codice.
   Nel programma r15 punta alle variabili, sulla sua pagina di dati.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define CODE_MAX    (FS_SIZE - 16)
#define MAX_DEPTH   8
#define MAX_STRINGS 24

/* posizioni (in byte) rispetto a r15 */
#define VAR(c)    (((c) - 'a') * 8)
#define COLOR     (26 * 8)
#define COUNTER(d) ((27 + (d)) * 8)

static u8 code[CODE_MAX];
static int size, overflow;
static struct { int counter, top, exit; } blocks[MAX_DEPTH];
static int depth;
static struct { int at; const char *text; int len; } strings[MAX_STRINGS];
static int string_count;

const char *semi_canon(const char *word)
{
    static const char *alias[16][2] = {
        {"repeat", "ripeti"}, {"end", "fine"}, {"if", "se"}, {"color", "colore"},
        {"point", "punto"}, {"rect", "rettangolo"}, {"clear", "pulisci"},
        {"print", "scrivi"}, {"show", "mostra"},
        {"forever", "sempre"}, {"key", "tasto"}, {"wait", "aspetta"}, {"random", "caso"},
        {"look", "guarda"}, {"number", "numero"}, {"quit", "esci"}
    };
    int i;
    for (i = 0; i < 16; i++)
        if (str_eq(word, alias[i][0])) return alias[i][1];
    return word;
}

static void byte(int b)
{
    if (size < CODE_MAX) code[size++] = (u8)b;
    else overflow = 1;
}

static void bytes(const char *p, int n) { while (n--) byte((u8)*p++); }
static void word32(u32 v) { byte(v); byte(v >> 8); byte(v >> 16); byte(v >> 24); }

static void patch(int at, int target)       /* salto o indirizzo relativo */
{
    u32 rel = (u32)(target - (at + 4));
    if (at + 4 > CODE_MAX) return;
    code[at] = (u8)rel;
    code[at + 1] = (u8)(rel >> 8);
    code[at + 2] = (u8)(rel >> 16);
    code[at + 3] = (u8)(rel >> 24);
}

static void load_var(int offset) { bytes("\x49\x8B\x87", 3); word32(offset); }   /* rax = [r15+o] */
static void store_var(int offset) { bytes("\x49\x89\x87", 3); word32(offset); }  /* [r15+o] = rax */
static void set_eax(u32 v) { byte(0xB8); word32(v); }
static void syscall_number(int n) { set_eax(n); bytes("\xCD\x80", 2); }

static int next_word(const char **p, const char *end, char *out)
{
    int n = 0;
    while (*p < end && **p == ' ') (*p)++;
    while (*p < end && **p != ' ') {
        if (n < 15) out[n++] = **p;
        (*p)++;
    }
    out[n] = 0;
    return n;
}

/* Carica in rax il prossimo valore: numero oppure variabile a..z. */
static int value(const char **p, const char *end)
{
    char w[16];
    u32 n = 0;
    int i;
    if (!next_word(p, end, w)) return 0;
    if (w[0] >= 'a' && w[0] <= 'z' && !w[1]) { load_var(VAR(w[0])); return 1; }
    if (w[0] == '\'' && w[1] && w[2] == '\'') { set_eax((u8)w[1]); return 1; }     /* 'w' */
    for (i = 0; w[i]; i++) {
        if (w[i] < '0' || w[i] > '9' || i > 8) return 0;
        n = n * 10 + (w[i] - '0');
    }
    set_eax(n);
    return 1;
}

/* Mette i valori nei registri dei parametri: rdi, rsi, rdx, rcx. */
static int parameters(const char **p, const char *end, int count)
{
    static const char *move[4] = {"\x48\x89\xC7", "\x48\x89\xC6", "\x48\x89\xC2", "\x48\x89\xC1"};
    int i;
    for (i = 0; i < count; i++) {
        if (!value(p, end)) return 0;
        bytes(move[i], 3);
    }
    return 1;
}

static void set_register(u8 opcode, u32 v) { byte(opcode); word32(v); }

static void call_rect(void)                 /* r8 = colore corrente */
{
    bytes("\x4D\x8B\x87", 3);
    word32(COLOR);
    syscall_number(3);
}

/* Ritorna 0 se la riga va bene, altrimenti il motivo. */
static const char *line(const char *p, const char *end)
{
    char w[16], op[16];

    if (!next_word(&p, end, w) || w[0] == '#') return 0;
    if (str_eq(semi_canon(w), w) == 0) str_copy(w, semi_canon(w), 16);

    if (w[0] >= 'a' && w[0] <= 'z' && !w[1]) {
        if (!next_word(&p, end, op) || !str_eq(op, "=") || !value(&p, end)) return T("scrivi: a = 1", "write: a = 1");
        if (next_word(&p, end, op)) {
            bytes("\x50", 1);                               /* push rax */
            if (!value(&p, end)) return T("manca un valore", "missing value");
            bytes("\x48\x89\xC1\x58", 4);                   /* rcx = rax; pop rax */
            if (str_eq(op, "+")) bytes("\x48\x01\xC8", 3);
            else if (str_eq(op, "-")) bytes("\x48\x29\xC8", 3);
            else if (str_eq(op, "*")) bytes("\x48\x0F\xAF\xC1", 4);
            else if (str_eq(op, "/")) bytes("\x48\x99\x48\xF7\xF9", 5);
            else if (str_eq(op, "%")) bytes("\x48\x99\x48\xF7\xF9\x48\x89\xD0", 8);
            else return T("operatore sconosciuto", "unknown operator");
        }
        store_var(VAR(w[0]));
    } else if (str_eq(w, "scrivi")) {
        while (p < end && *p == ' ') p++;
        if (string_count == MAX_STRINGS) return T("troppi scrivi", "too many prints");
        bytes("\x48\x8D\x3D", 3);                           /* lea rdi, [rip+?] */
        strings[string_count].at = size;
        strings[string_count].text = p;
        strings[string_count].len = (int)(end - p) > 60 ? 60 : (int)(end - p);
        word32(0);
        set_register(0xBE, strings[string_count++].len);    /* mov esi, len */
        syscall_number(1);
    } else if (str_eq(w, "mostra")) {
        if (!parameters(&p, end, 1)) return T("mostra cosa?", "show what?");
        syscall_number(2);
    } else if (str_eq(w, "ripeti")) {
        if (depth == MAX_DEPTH) return T("troppi blocchi annidati", "too many nested blocks");
        if (!value(&p, end)) return T("quante volte?", "how many times?");
        store_var(COUNTER(depth));
        blocks[depth].counter = COUNTER(depth);
        blocks[depth].top = size;
        bytes("\x49\x83\xBF", 3); word32(COUNTER(depth)); byte(0);     /* cmp [c], 0 */
        bytes("\x0F\x8E", 2);                                           /* jle fine */
        blocks[depth++].exit = size;
        word32(0);
    } else if (str_eq(w, "se")) {
        int jump;
        if (depth == MAX_DEPTH) return T("troppi blocchi annidati", "too many nested blocks");
        if (!value(&p, end)) return T("scrivi: se a < 5", "write: if a < 5");
        bytes("\x50", 1);
        if (!next_word(&p, end, op) || !value(&p, end)) return T("scrivi: se a < 5", "write: if a < 5");
        bytes("\x48\x89\xC1\x58\x48\x39\xC8", 7);           /* cmp rax, rcx */
        jump = str_eq(op, "<") ? 0x8D : str_eq(op, ">") ? 0x8E : str_eq(op, "=") ? 0x85 : str_eq(op, "!=") ? 0x84 : 0;
        if (!jump) return T("confronto: < > = !=", "compare with < > = !=");
        byte(0x0F); byte(jump);
        blocks[depth].top = -1;
        blocks[depth++].exit = size;
        word32(0);
    } else if (str_eq(w, "fine")) {
        if (!depth) return T("fine di troppo", "extra end");
        depth--;
        if (blocks[depth].top >= 0) {
            if (blocks[depth].counter >= 0) { bytes("\x49\xFF\x8F", 3); word32(blocks[depth].counter); }  /* dec [c] */
            byte(0xE9); word32(0);
            patch(size - 4, blocks[depth].top);
        }
        if (blocks[depth].exit >= 0) patch(blocks[depth].exit, size);
    } else if (str_eq(w, "sempre")) {
        if (depth == MAX_DEPTH) return T("troppi blocchi annidati", "too many nested blocks");
        blocks[depth].counter = -1;
        blocks[depth].top = size;
        blocks[depth++].exit = -1;
    } else if (str_eq(w, "tasto") || str_eq(w, "caso") || str_eq(w, "guarda")) {
        char name[16];
        if (!next_word(&p, end, name) || name[0] < 'a' || name[0] > 'z' || name[1])
            return T("manca la variabile", "missing variable");
        if (str_eq(w, "caso")) {
            if (!parameters(&p, end, 1)) return T("scrivi: caso r 6", "write: random r 6");
            syscall_number(6);
        } else if (str_eq(w, "guarda")) {
            if (!parameters(&p, end, 2)) return T("scrivi: guarda c x y", "write: look c x y");
            syscall_number(7);
        } else syscall_number(4);
        store_var(VAR(name[0]));
    } else if (str_eq(w, "aspetta")) {
        if (!parameters(&p, end, 1)) return T("aspetta quanto?", "wait how long?");
        syscall_number(5);
    } else if (str_eq(w, "numero")) {
        if (!parameters(&p, end, 3)) return T("scrivi: numero x y v", "write: number x y v");
        bytes("\x4D\x8B\x87", 3);                            /* r8 = colore */
        word32(COLOR);
        syscall_number(8);
    } else if (str_eq(w, "esci")) {
        syscall_number(0);
    } else if (str_eq(w, "colore")) {
        if (!value(&p, end)) return T("colore da 1 a 6", "color from 1 to 6");
        store_var(COLOR);
    } else if (str_eq(w, "punto")) {
        if (!parameters(&p, end, 2)) return T("scrivi: punto x y", "write: point x y");
        set_register(0xBA, 1);                              /* edx = 1 */
        set_register(0xB9, 1);                              /* ecx = 1 */
        call_rect();
    } else if (str_eq(w, "rettangolo")) {
        if (!parameters(&p, end, 4)) return T("rettangolo x y l a", "rect x y w h");
        call_rect();
    } else if (str_eq(w, "pulisci")) {
        set_register(0xBF, 0);
        set_register(0xBE, 0);
        set_register(0xBA, 1000);
        set_register(0xB9, 1000);
        bytes("\x41\xB8\x01\x00\x00\x00", 6);               /* r8 = bianco */
        syscall_number(3);
    } else {
        return T("non capisco", "I don't understand");
    }
    return 0;
}

int tig_quiet;                  /* 1 = controlla soltanto, senza scrivere (Tiglio Code mentre scrivi) */
int tig_error_line;
char tig_error[64];

static void report(int number, const char *why)
{
    char out[64], num[8];
    tig_error_line = number;
    str_copy(tig_error, why, sizeof(tig_error));
    if (tig_quiet) return;
    str_copy(out, T("Compilatore, riga ", "Compiler, line "), 24);
    str_num(num, number, 1);
    str_copy(out + str_len(out), num, 8);
    str_copy(out + str_len(out), ": ", 3);
    str_copy(out + str_len(out), why, 32);
    app_print(out);
}

/* Compila il sorgente in out (almeno FS_SIZE byte). Ritorna la lunghezza o 0. */
int tig_build(const char *source, char *out)
{
    const char *p = source;
    int number = 0, i;

    size = depth = string_count = overflow = 0;
    tig_error_line = 0;
    tig_error[0] = 0;
    bytes("\x49\xBF", 2);                                   /* mov r15, dati */
    word32((u32)(USER_BASE + 4096));
    word32((u32)((USER_BASE + 4096) >> 32));
    bytes("\x49\xC7\x87", 3); word32(COLOR); word32(2);     /* colore iniziale */

    while (*p) {
        const char *end = p, *why;
        while (*end && *end != '\n') end++;
        number++;
        why = line(p, end);
        if (why) { report(number, why); return 0; }
        p = *end ? end + 1 : end;
    }
    if (depth) { report(number, T("manca fine", "missing end")); return 0; }

    syscall_number(0);
    bytes("\xEB\xFE", 2);
    for (i = 0; i < string_count; i++) {
        patch(strings[i].at, size);
        bytes(strings[i].text, strings[i].len);
    }
    if (overflow || size + 8 >= FS_SIZE) { report(number, T("programma troppo grande", "program too big")); return 0; }
    memcpy(out, "TIG1", 4);
    for (i = 0; i < 4; i++) out[4 + i] = (char)(size >> (i * 8));
    memcpy(out + 8, code, size);
    return size + 8;
}

/* Controlla l'intestazione e avvia il programma. */
int tig_run(const char *name, const char *data, int len)
{
    u32 v[3] = {0, 0, 0};
    int i, id;
    if (len < 9 || data[0] != 'T' || data[1] != 'I' || data[2] != 'G' || (data[3] != '1' && data[3] != '2')) {
        app_print(T("Non \350 un programma .tig", "Not a .tig program"));
        return -1;
    }
    for (i = 0; i < 4; i++) v[0] |= (u32)(u8)data[4 + i] << (i * 8);
    if (data[3] == '1') {           /* Semi: codice in una pagina, variabili nella seconda */
        if (!v[0] || v[0] > (u32)len - 8 || v[0] > 4096) { app_print(T("File .tig rovinato", "Damaged .tig file")); return -1; }
        id = task_exec(name, (const u8 *)data + 8, v[0], 8192, 0);
    } else {                        /* 2: dimensione, memoria, punto di partenza */
        for (i = 0; i < 4 && len >= 16; i++) {
            v[1] |= (u32)(u8)data[8 + i] << (i * 8);
            v[2] |= (u32)(u8)data[12 + i] << (i * 8);
        }
        if (!v[0] || len < 16 || v[0] > (u32)len - 16 || v[1] < v[0] || v[1] > 0x800000 || v[2] >= v[0]) {
            app_print(T("File .tig rovinato", "Damaged .tig file"));
            return -1;
        }
        id = task_exec(name, (const u8 *)data + 16, v[0], v[1], v[2]);
    }
    if (id < 0) app_print(T("Troppe attivit\340 o memoria esaurita", "Too many tasks or out of memory"));
    return id;
}
