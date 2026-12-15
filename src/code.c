/* App "Codice": lezioni a livelli, manuale, editor, schermo di prova e
   controllo degli esercizi. SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define TEXT_COLS 34
#define EDIT_ROWS 13            /* sotto resta la riga di aiuto */
#define OUT_ROWS  4
#define RIGHT     436           /* dove inizia la colonna dell'editor */
#define MAX_PAGES 40

static char src[FS_SIZE];
static int len, cursor, scroll;
static int page = -1, before_manual;
static char done[MAX_PAGES + 1];

static char output[OUT_ROWS][TEXT_COLS + 1];
static int out_rows;
static char joined[256];        /* tutto cio' che il programma ha scritto, con virgole */
static const char *verdict = "";
static u32 verdict_color;
static int checking;

/* ---------- salvataggio ---------- */

static void file_name(char *name)
{
    str_copy(name, "les00.semi", FS_NAME);
    str_num(name + 3, page + 1, 2);
    str_copy(name + 5, ".semi", 6);
}

static void write_file(const char *name, const char *text)
{
    File *f = fs_create(name);
    if (!f) return;                             /* disco pieno: si continua in RAM */
    str_copy(f->data, text, FS_SIZE);
    f->len = str_len(f->data);
}

/* Il codice si conserva solo se diverso da quello di partenza. */
static void keep_code(void)
{
    char name[FS_NAME], state[MAX_PAGES + 4];
    if (page < 0) return;
    if (lessons[page].expect[0] && !str_eq(src, lessons[page].code)) {
        file_name(name);
        write_file(name, src);
    }
    str_num(state, page, 2);
    str_copy(state + 2, done, MAX_PAGES + 1);
    write_file("code.cfg", state);
    if (disk_state == DISK_OK) disk_save();
}

static void show_page(int p)
{
    char name[FS_NAME];
    File *f;
    if (p < 0 || p >= lesson_count) return;
    lesson_stop();
    page = p;
    file_name(name);
    f = fs_find(name);
    str_copy(src, f ? f->data : lessons[p].code, FS_SIZE);
    len = str_len(src);
    cursor = len;
    scroll = 0;
    out_rows = 0;
    verdict = "";
    checking = 0;
}

static void go(int p)
{
    keep_code();
    show_page(p);
}

void code_open(void)
{
    File *f;
    int i, p = 0;
    if (page >= 0) return;
    for (i = 0; i < MAX_PAGES; i++) done[i] = '0';
    done[MAX_PAGES] = 0;
    f = fs_find("code.cfg");
    if (f && f->len >= 2) {
        p = (f->data[0] - '0') * 10 + f->data[1] - '0';
        for (i = 0; i < MAX_PAGES && i + 2 < f->len; i++)
            if (f->data[i + 2] == '1') done[i] = '1';
    }
    show_page(p >= 0 && p < lesson_count ? p : 0);
}

/* ---------- esecuzione e controllo ---------- */

static void add_output(const char *text)
{
    if (out_rows == OUT_ROWS) {
        memcpy(output[0], output[1], sizeof(output) - sizeof(output[0]));
        out_rows--;
    }
    str_copy(output[out_rows++], text, TEXT_COLS + 1);
}

void code_message(const char *text)
{
    int n = str_len(joined);
    add_output(text);
    if (n && n < (int)sizeof(joined) - 2) joined[n++] = ',';
    str_copy(joined + n, text, (int)sizeof(joined) - n);
}

static int has_word(const char *word)
{
    int i, n = str_len(word);
    for (i = 0; src[i]; i++) {
        int j = 0;
        if (i && src[i - 1] != ' ' && src[i - 1] != '\n') continue;
        while (j < n && src[i + j] == word[j]) j++;
        if (j == n && (!src[i + n] || src[i + n] == ' ' || src[i + n] == '\n')) return 1;
    }
    return 0;
}

static void next_token(const char **p, char *out)
{
    int n = 0;
    while (**p == ' ') (*p)++;
    while (**p && **p != ' ') {
        if (n < 79) out[n++] = **p;
        (*p)++;
    }
    out[n] = 0;
}

static int to_number(const char *s)
{
    int n = 0;
    while (*s >= '0' && *s <= '9') n = n * 10 + *s++ - '0';
    return n;
}

/* expect: "uses parole", "output a,b,c" oppure "pixels x y colore ...". */
static int passed(void)
{
    const char *p = lessons[page].expect;
    char word[80];
    next_token(&p, word);
    if (str_eq(word, "uses")) {
        for (;;) {
            next_token(&p, word);
            if (!word[0]) return 1;
            if (!has_word(word) && !has_word(semi_canon(word))) return 0;
        }
    }
    if (str_eq(word, "output")) {
        while (*p == ' ') p++;
        return str_eq(joined, p);
    }
    for (;;) {
        int x, y;
        next_token(&p, word);
        if (!word[0]) return 1;
        x = to_number(word);
        next_token(&p, word);
        y = to_number(word);
        next_token(&p, word);
        if (app_pixel(x, y) != to_number(word)) return 0;
    }
}

static void judge(void)
{
    checking = 0;
    if (passed()) {
        done[page] = '1';
        verdict = T("GIUSTO! PagGi\371 per continuare", "CORRECT! PgDn to go on");
        verdict_color = 0x2f8f4f;
        keep_code();
    } else {
        verdict = T("Non ancora: rileggi l'esercizio", "Not yet: read the exercise again");
        verdict_color = 0xc0392b;
    }
}

static void run_code(void)
{
    out_rows = 0;
    joined[0] = 0;
    verdict = "";
    checking = 0;
    if (!lessons[page].expect[0] && !len) return;
    keep_code();
    if (!lesson_run(src)) {                     /* errore del compilatore, gia' scritto */
        verdict = T("Il programma ha un errore", "The program has an error");
        verdict_color = 0xc0392b;
        return;
    }
    checking = lessons[page].expect[0] != 0;
}

void code_finished(void)
{
    int i;
    if (!checking) return;
    /* un'eccezione (per esempio divisione per zero) non e' un successo */
    for (i = 0; joined[i]; i++)
        if (joined[i] == 'C' && joined[i + 1] == 'P' && joined[i + 2] == 'U') { checking = 0; return; }
    judge();
}

/* ---------- editor ---------- */

/* Parole del linguaggio Semi, con un aiuto breve: servono ai suggerimenti. */
static const struct { const char *word, *it, *en; } words[] = {
    {"scrivi", "scrivi \"testo\" o un numero", "print \"text\" or a number"},
    {"mostra", "mostra il valore di una variabile", "show the value of a variable"},
    {"ripeti", "ripeti N ... fine: ripete N volte", "repeat N ... end: repeats N times"},
    {"se", "se a < b ... fine: solo se e' vero", "if a < b ... end: only when true"},
    {"fine", "chiude ripeti, se e sempre", "closes repeat, if and forever"},
    {"sempre", "sempre ... fine: ripete per sempre", "forever ... end: repeats forever"},
    {"tasto", "tasto k: k = ultimo tasto premuto", "key k: k = last key pressed"},
    {"caso", "caso n 6: numero a caso da 0 a 5", "random n 6: random number 0 to 5"},
    {"guarda", "guarda c x y: colore del punto", "look c x y: colour of a point"},
    {"aspetta", "aspetta 10: pausa in centesimi", "wait 10: pause in hundredths"},
    {"numero", "numero n 5: crea una variabile", "number n 5: makes a variable"},
    {"esci", "esci: ferma il programma", "quit: stops the program"},
    {"colore", "colore 3: sceglie il colore (0-15)", "color 3: picks the colour (0-15)"},
    {"punto", "punto x y: disegna un punto", "point x y: draws a point"},
    {"rettangolo", "rettangolo x y l a: disegna", "rect x y w h: draws a box"},
    {"pulisci", "pulisci: svuota lo schermo", "clear: empties the screen"},
    {"repeat", "repeat N ... end", "repeat N ... end"}, {"print", "print \"text\"", "print \"text\""},
    {"forever", "forever ... end", "forever ... end"}, {"wait", "wait 10", "wait 10"},
    {"color", "color 3", "color 3"}, {"point", "point x y", "point x y"}, {"rect", "rect x y w h", "rect x y w h"},
    {"clear", "clear", "clear"}, {"number", "number n 5", "number n 5"}, {"random", "random n 6", "random n 6"},
    {"key", "key k", "key k"}, {"look", "look c x y", "look c x y"}, {"show", "show n", "show n"},
    {"if", "if a < b ... end", "if a < b ... end"}, {"end", "end", "end"}, {"quit", "quit", "quit"},
};
#define WORDS ((int)(sizeof(words) / sizeof(words[0])))
static int suggest[4], suggest_count, suggest_pick;
static int line_start(int at);

static int is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

static int word_start(void)
{
    int at = cursor;
    while (at > 0 && is_letter(src[at - 1])) at--;
    return at;
}

static int in_string(int at)
{
    int i = line_start(at), q = 0;
    for (; i < at; i++) if (src[i] == '"') q = !q;
    return q;
}

static void find_suggestions(void)
{
    int start = word_start(), n = cursor - start, i, k;
    suggest_count = 0;
    suggest_pick = 0;
    if (n < 1 || in_string(cursor) || is_letter(src[cursor])) return;
    for (i = 0; i < WORDS && suggest_count < 4; i++) {
        for (k = 0; k < n && words[i].word[k] == src[start + k]; k++) ;
        if (k == n && words[i].word[n]) suggest[suggest_count++] = i;
    }
}

int code_suggesting(void) { return page >= 0 && suggest_count > 0; }

static int line_start(int at)
{
    while (at > 0 && src[at - 1] != '\n') at--;
    return at;
}

static int line_end(int at)
{
    while (src[at] && src[at] != '\n') at++;
    return at;
}

static int line_of(int at)
{
    int i, n = 0;
    for (i = 0; i < at; i++)
        if (src[i] == '\n') n++;
    return n;
}

static void follow(void)
{
    int l = line_of(cursor);
    if (l < scroll) scroll = l;
    if (l >= scroll + EDIT_ROWS) scroll = l - EDIT_ROWS + 1;
}

static void insert(char c);
static void accept_suggestion(void)
{
    const char *w = words[suggest[suggest_pick]].word;
    int i = cursor - word_start();
    for (; w[i]; i++) insert(w[i]);
    insert(' ');
    suggest_count = 0;
}

/* A capo: stesso rientro della riga sopra, due spazi in piu' dopo ripeti, se, sempre. */
static int opens_block(int start)
{
    static const char *const openers[] = {"ripeti", "se", "sempre", "repeat", "if", "forever"};
    int i, k;
    while (src[start] == ' ') start++;
    for (i = 0; i < 6; i++) {
        for (k = 0; openers[i][k] && src[start + k] == openers[i][k]; k++) ;
        if (!openers[i][k] && !is_letter(src[start + k])) return 1;
    }
    return 0;
}

static void insert(char c)
{
    int i;
    if (len >= FS_SIZE - 1) return;
    for (i = len; i > cursor; i--) src[i] = src[i - 1];
    src[cursor++] = c;
    src[++len] = 0;
}

static void erase(void)
{
    int i;
    if (!cursor) return;
    for (i = --cursor; i < len; i++) src[i] = src[i + 1];
    len--;
}

static void move_line(int direction)
{
    int start = line_start(cursor), column = cursor - start, to, end;
    if (direction < 0) {
        if (!start) return;
        to = line_start(start - 1);
    } else {
        to = line_end(cursor);
        if (!src[to]) return;
        to++;
    }
    end = line_end(to);
    cursor = to + column > end ? end : to + column;
}

void code_key(int type, char c)
{
    if (page < 0) return;
    if (type == EV_F9) { run_code(); return; }
    if (type == EV_PGUP) { go(page - 1); return; }
    if (type == EV_PGDN) { go(page + 1); return; }
    if (type == EV_F8) {
        int manual = lesson_count - 1;
        while (manual > 0 && !lessons[manual - 1].level) manual--;
        if (lessons[page].level) { before_manual = page; go(manual); }
        else go(before_manual);
        return;
    }
    if (type == EV_LEFT) { if (cursor) cursor--; }
    else if (type == EV_RIGHT) { if (cursor < len) cursor++; }
    else if (type == EV_UP) move_line(-1);
    else if (type == EV_DOWN) move_line(1);
    else if (type == EV_TAB) { if (suggest_count) accept_suggestion(); }
    else if (type == EV_KEY) {
        if (c == '\b') {
            /* "fine" scritto da solo torna indietro di un livello */
            erase();
        } else if (c == '\n') {
            int start = line_start(cursor), indent = 0;
            while (src[start + indent] == ' ') indent++;
            if (opens_block(start)) indent += 2;
            insert('\n');
            while (indent-- > 0) insert(' ');
        } else if (c >= ' ') {
            insert(c);
            if (c == 'e' && cursor >= 4) {      /* "fine"/"end" all'inizio riga: rientro in meno */
                int start = line_start(cursor), sp = 0;
                while (src[start + sp] == ' ') sp++;
                if (sp >= 2 && ((cursor - start - sp == 4 && src[cursor - 4] == 'f' && src[cursor - 3] == 'i' && src[cursor - 2] == 'n') ||
                                (cursor - start - sp == 3 && src[cursor - 3] == 'e' && src[cursor - 2] == 'n' && src[cursor - 1] == 'd'))) {
                    int i;
                    for (i = start; i < len - 1; i++) src[i] = src[i + 2];
                    len -= 2;
                    cursor -= 2;
                }
            }
        }
        verdict = "";
        checking = 0;
    } else return;
    find_suggestions();
    if (type != EV_KEY) suggest_count = type == EV_TAB ? 0 : suggest_count;
    if (type == EV_LEFT || type == EV_RIGHT || type == EV_UP || type == EV_DOWN) suggest_count = 0;
    follow();
}

/* ---------- interfaccia ---------- */

enum { C_RUN = 20, C_STOP, C_PREV, C_NEXT, C_RESET, C_EDITOR };
#define ROW_H 19
#define ED_X  420                   /* colonna dell'editor */

void code_click(int code, int px, int py)
{
    if (page < 0) return;
    if (code == C_RUN) run_code();
    else if (code == C_STOP) lesson_stop();
    else if (code == C_PREV) go(page - 1);
    else if (code == C_NEXT) go(page + 1);
    else if (code == C_RESET) {                                 /* ricomincia */
        str_copy(src, lessons[page].code, FS_SIZE);
        len = cursor = str_len(src);
        scroll = 0;
        verdict = "";
    } else if (code == C_EDITOR) {                              /* sposta il cursore */
        int row = scroll + (py - 22) / ROW_H, col = (px - ED_X - 48) / ui_char_width('m', F_MONO), at = 0;
        while (row > 0 && src[line_end(at)]) { at = line_end(at) + 1; row--; }
        cursor = at + (col < 0 ? 0 : col);
        if (cursor > line_end(at)) cursor = line_end(at);
    }
}

void code_draw(int x, int y, const u8 *screen, const u32 *palette)
{
    const Lesson *l;
    const char *p;
    char head[64], num[8], text[TEXT_COLS + 8];
    int i, j, row, col, cw = ui_char_width('m', F_MONO), ex = x + ED_X;

    if (page < 0) return;
    l = &lessons[page];

    /* la lezione */
    gfx_round(x + 14, y + 8, 392, 560, 16, 0xf6f5fb, 255);
    if (l->level) {
        str_copy(head, T("LIVELLO ", "LEVEL "), 16);
        str_num(num, l->level, 1);
        str_copy(head + str_len(head), num, 4);
    } else str_copy(head, T("MANUALE", "MANUAL"), 16);
    ui_text(x + 32, y + 22, head, 0x6d28d9, F_BOLD);
    str_num(head, page + 1, 1);
    str_copy(head + str_len(head), " / ", 4);
    str_num(num, lesson_count, 1);
    str_copy(head + str_len(head), num, 4);
    ui_text(x + 388 - ui_width(head, F_SMALL), y + 23, head, 0x8b8fa3, F_SMALL);
    ui_fit(x + 32, y + 44, T(l->title_it, l->title_en), 0x1b1f24, F_TITLE, 356);
    gfx_round(x + 32, y + 80, 356, 6, 3, 0xe4e1f2, 255);
    gfx_round(x + 32, y + 80, 356 * (page + 1) / lesson_count, 6, 3, 0x7c3aed, 255);

    row = 0;
    for (p = T(l->text_it, l->text_en); *p; row++) {
        int n = 0;
        while (*p && *p != '\n') { if (n < TEXT_COLS) text[n++] = *p; p++; }
        text[n] = 0;
        if (*p) p++;
        if (text[0] == ' ') {                                   /* esempio di codice */
            gfx_rect(x + 32, y + 100 + row * 20, 356, 20, 0xebe8f7);
            ui_text(x + 36, y + 101 + row * 20, text, 0x3b2a7a, F_MONO);
        } else {
            int bold = str_eq(text, "ESERCIZIO") || str_eq(text, "EXERCISE");
            ui_text(x + 32, y + 100 + row * 20, text, bold ? 0x6d28d9 : 0x2d333b, bold ? F_BOLD : F_BODY);
        }
    }

    /* l'editor */
    gfx_round(ex, y + 8, 506, 290, 14, 0x161a22, 255);
    gfx_rect(ex, y + 22 + EDIT_ROWS * ROW_H + 2, 506, 1, 0x2a3040);
    ui_hit(ex, y + 8, 506, 290, C_EDITOR);
    for (i = 0; i < EDIT_ROWS; i++) {
        str_num(num, scroll + i + 1, 1);
        ui_text(ex + 34 - ui_width(num, F_MONO), y + 22 + i * ROW_H, num, 0x4b5366, F_MONO);
    }
    {
        int quote = 0, comment = 0, word_end = -1, cur_x = 0, cur_y = 0;
        u32 word_color = 0xdbe2ee;
        gfx_rect(ex + 40, y + 20 + (line_of(cursor) - scroll) * ROW_H, 460, ROW_H, 0x1f2430);
        for (i = 0, row = 0, col = 0; i <= len; i++) {
            u32 color = 0xdbe2ee;
            char ch = src[i];
            if (ch == '\n') { quote = comment = 0; word_end = -1; }
            if (!quote && ch == '#') comment = 1;
            if (comment) color = 0x6b7280;
            else if (ch == '"' || quote) color = 0x86efac;
            else if (ch >= '0' && ch <= '9' && (i == 0 || !is_letter(src[i - 1]))) color = 0xfdba74;
            else if (is_letter(ch)) {
                if (i > word_end) {                     /* inizio di una parola: e' una parola chiave? */
                    char w[16];
                    int k = 0, j;
                    while (is_letter(src[i + k]) && k < 15) { w[k] = src[i + k]; k++; }
                    w[k] = 0;
                    word_end = i + k - 1;
                    word_color = 0xdbe2ee;
                    for (j = 0; j < WORDS; j++)
                        if (str_eq(w, words[j].word)) {
                            word_color = str_eq(semi_canon(w), "fine") || str_eq(semi_canon(w), "ripeti") ||
                                         str_eq(semi_canon(w), "se") || str_eq(semi_canon(w), "sempre") ? 0xc4b5fd : 0x67e8f9;
                            break;
                        }
                }
                color = word_color;
            } else if (ch == '<' || ch == '>' || ch == '=' || ch == '+' || ch == '-' || ch == '*' || ch == '/') color = 0xf9a8d4;
            if (!comment && ch == '"') quote = !quote;
            if (row >= scroll && row < scroll + EDIT_ROWS && col < TEXT_COLS + 14) {
                int cx = ex + 48 + col * cw, cy = y + 22 + (row - scroll) * ROW_H;
                if (i == cursor) { gfx_rect(cx, cy, 2, 17, 0x4ade80); cur_x = cx; cur_y = cy; }
                if (ch && ch != '\n') ui_char(cx, cy, ch, color, F_MONO);
            }
            if (ch == '\n') { row++; col = 0; }
            else col++;
        }
        /* suggerimenti sotto il cursore */
        if (suggest_count && cur_y) {
            int bw = 300, by = cur_y + 20 + suggest_count * 22 + 8 > y + 22 + EDIT_ROWS * ROW_H ? cur_y - 6 - suggest_count * 22 - 8 : cur_y + 20;
            int bx = cur_x - (cursor - word_start()) * cw;
            if (bx + bw > ex + 500) bx = ex + 500 - bw;
            gfx_shadow(bx, by + 4, bw, suggest_count * 22 + 8, 10, 14, 90);
            gfx_round(bx, by, bw, suggest_count * 22 + 8, 10, 0x262c3a, 255);
            for (i = 0; i < suggest_count; i++) {
                int sy = by + 4 + i * 22;
                if (i == suggest_pick) gfx_round(bx + 4, sy, bw - 8, 22, 6, 0x3b3f6b, 255);
                ui_text(bx + 12, sy + 2, words[suggest[i]].word, 0xffffff, F_MONO);
                ui_fit(bx + 110, sy + 4, T(words[suggest[i]].it, words[suggest[i]].en), 0x9aa3b5, F_SMALL, bw - 120);
            }
        }
    }

    /* aiuto sul comando della riga del cursore */
    {
        int start = line_start(cursor), k = 0;
        char w[16];
        while (src[start] == ' ') start++;
        while (is_letter(src[start + k]) && k < 15) { w[k] = src[start + k]; k++; }
        w[k] = 0;
        for (i = 0; i < WORDS; i++)
            if (k && str_eq(w, words[i].word)) {
                ui_fit(ex + 14, y + 22 + EDIT_ROWS * ROW_H + 6, T(words[i].it, words[i].en), 0x9aa3b5, F_SMALL, 300);
                break;
            }
        if (suggest_count) ui_text(ex + 400, y + 22 + EDIT_ROWS * ROW_H + 6, T("Tab completa", "Tab completes"), 0x6ee7b7, F_SMALL);
    }

    /* schermo di prova e risultato */
    gfx_round(ex + 1, y + 309, 250, 162, 8, 0xd7dbe2, 255);
    for (j = 0; j < 60; j++)
        for (i = 0; i < 96; i++)
            gfx_rect(ex + 6 + i * 5 / 2, y + 314 + j * 5 / 2, 3, 3, palette[screen[j * 96 + i]]);
    ui_text(ex + 270, y + 312, T("Uscita", "Output"), 0x8b8fa3, F_BOLD);
    for (i = 0, row = 0; i < out_rows; i++) {                   /* le righe lunghe vanno a capo */
        const char *o = output[i];
        do {
            for (j = 0; j < 25 && o[j]; j++) text[j] = o[j];
            if (o[j])
                while (j > 8 && o[j] != ' ') j--;
            text[j] = 0;
            o += j;
            while (*o == ' ') o++;
            if (row < 5) ui_text(ex + 270, y + 336 + row++ * 20, text, 0x3b2a7a, F_MONO);
        } while (*o);
    }
    if (lesson_running())
        ui_text(ex + 270, y + 448, T("In esecuzione\x85 Esc ferma", "Running\x85 Esc stops"), 0x2563eb, F_SMALL);

    if (verdict[0]) {
        int good = verdict_color == 0x2f8f4f;
        gfx_round(ex, y + 486, 506, 40, 12, good ? 0xdcf5e7 : 0xfdecec, 255);
        ui_text(ex + 16, y + 496, verdict, good ? 0x0f6b47 : 0xb42318, F_BOLD);
    }
    ui_button(ex, y + 534, 130, 34, T("Esegui  F9", "Run  F9"), 0, C_RUN);
    ui_button(ex + 138, y + 534, 90, 34, T("Ferma", "Stop"), lesson_running() ? 2 : 3, C_STOP);
    ui_button(ex + 236, y + 534, 120, 34, T("Ricomincia", "Start over"), 1, C_RESET);
    ui_button(x + 14, y + 576, 150, 34, T("Precedente", "Previous"), page ? 1 : 3, C_PREV);
    ui_button(x + 256, y + 576, 150, 34, T("Avanti", "Next"), page < lesson_count - 1 ? (done[page] == '1' ? 0 : 1) : 3, C_NEXT);
    ui_text(ex, y + 584, T("PagSu / PagGi\xf9 cambiano lezione, F8 manuale", "PgUp / PgDn change lesson, F8 manual"), 0x8b8fa3, F_SMALL);
    if (done[page] == '1') ui_text(x + 190, y + 584, T("Fatta", "Done"), 0x178a5e, F_BOLD);
}
