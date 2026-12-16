/* Tiglio Code: ambiente di sviluppo con cartelle, schede, colori della
   sintassi, completamento, problemi mentre scrivi, esecuzione di Semi e
   JavaScript e il manuale completo. SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define TABS     8
#define OUT_ROWS 120
#define OUT_COLS 110
#define BG       0x12161bu
#define SIDEBG   0x151a1fu
#define BARBG    0x181d23u
#define LINEC    0x0c0f13u
#define TXT      0xd6dde6u
#define DIM      0x7d8894u
#define PURPLE   0xa78bfau
#define RADIUS_HINT 14

enum { C_RUN = 20, C_STOP, C_SAVE, C_MANUAL, C_NEWFILE, C_NEWDIR, C_OPEN, C_EDITOR, C_PANEL_OUT, C_PANEL_PROB, C_CLEAR,
       C_WELCOME_NEW, C_WELCOME_MANUAL, C_MANUAL_BODY, C_TAB = 100, C_TABX = 120, C_TREE = 200, C_TOC = 1200, C_SUGGEST = 1400, C_PROB = 1500 };
enum { L_TEXT, L_SEMI, L_JS };

typedef struct { Editor ed; int used, lang, err_line; char err[64]; u64 checked; } Tab;
static Tab tabs[TABS];
static int active = -1, ready, show_manual, panel, running_js;
static char root[FS_NAME];
static char expanded[24][FS_NAME];
static int expanded_n, tree_sel = -1, tree_scroll;
static int tree_rows[FS_FILES], tree_depth[FS_FILES], tree_count;
static char out_lines[OUT_ROWS][OUT_COLS];
static int out_n, out_scroll;
static u32 out_color[OUT_ROWS];
static u64 last_edit;

/* ---------- utilita' ---------- */

static int ends(const char *s, const char *e) { int a = str_len(s), b = str_len(e); return a >= b && str_eq(s + a - b, e); }
static int lang_of(const char *p) { return ends(p, ".semi") ? L_SEMI : ends(p, ".js") ? L_JS : L_TEXT; }
static int is_word(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }
static Tab *cur(void) { return active >= 0 && tabs[active].used ? &tabs[active] : 0; }
struct Editor *code_editor_ptr(void) { Tab *t = cur(); return t && !show_manual ? &t->ed : 0; }

static void out_add(const char *text, u32 color)
{
    const char *p = text;
    do {
        int n = 0;
        if (out_n == OUT_ROWS) {
            memmove(out_lines[0], out_lines[1], sizeof(out_lines[0]) * (OUT_ROWS - 1));
            memmove(out_color, out_color + 1, sizeof(out_color[0]) * (OUT_ROWS - 1));
            out_n--;
        }
        while (*p && *p != '\n' && n < OUT_COLS - 1) out_lines[out_n][n++] = *p++;
        out_lines[out_n][n] = 0;
        out_color[out_n++] = color;
        if (*p == '\n') p++;
    } while (*p);
    out_scroll = 0;
}

static void out_clear(void) { out_n = 0; out_scroll = 0; }

/* ---------- colori della sintassi ---------- */

static const char *const semi_blocks[] = {"ripeti", "fine", "se", "sempre", "repeat", "end", "if", "forever", 0};
static const char *const semi_cmds[] = {"scrivi", "mostra", "colore", "punto", "rettangolo", "pulisci", "tasto", "aspetta",
    "caso", "guarda", "numero", "esci", "print", "show", "color", "point", "rect", "clear", "key", "wait", "random",
    "look", "number", "quit", 0};
static const char *const js_keys[] = {"function", "return", "if", "else", "for", "while", "do", "let", "const", "var",
    "true", "false", "null", "undefined", "new", "class", "this", "typeof", "break", "continue", "switch", "case",
    "default", "try", "catch", "finally", "throw", "of", "in", "async", "await", "extends", "instanceof", "delete", 0};

static int in_list(const char *w, int n, const char *const *list)
{
    int i;
    for (i = 0; list[i]; i++)
        if (str_len(list[i]) == n && !memcmp(list[i], w, (u64)n)) return 1;
    return 0;
}

static void paint_line(const char *s, int n, u32 *c, int lang)
{
    int i = 0, k;
    for (k = 0; k < n; k++) c[k] = TXT;
    while (i < n) {
        char ch = s[i];
        if ((lang == L_SEMI && ch == '#') || (lang == L_JS && ch == '/' && i + 1 < n && s[i + 1] == '/')) {
            for (; i < n; i++) c[i] = 0x6b7785;
            return;
        }
        if (ch == '"' || (lang == L_JS && (ch == '\'' || ch == '`'))) {
            char q = ch;
            c[i++] = 0xc3e88d;
            while (i < n && s[i] != q) { if (s[i] == '\\' && lang == L_JS) c[i++] = 0xc3e88d; if (i < n) c[i++] = 0xc3e88d; }
            if (i < n) c[i++] = 0xc3e88d;
            continue;
        }
        if (ch >= '0' && ch <= '9') {
            while (i < n && (is_word(s[i]) || s[i] == '.')) c[i++] = 0xe8c872;
            continue;
        }
        if (is_word(ch)) {
            int st = i;
            u32 col = TXT;
            while (i < n && is_word(s[i])) i++;
            if (lang == L_SEMI) {
                if (in_list(s + st, i - st, semi_blocks)) col = 0xc792ea;
                else if (in_list(s + st, i - st, semi_cmds)) col = 0x82aaff;
                else if (i - st == 1 && s[st] >= 'a' && s[st] <= 'z') col = 0x7fd1a8;
            } else if (lang == L_JS) {
                if (in_list(s + st, i - st, js_keys)) col = 0xc792ea;
                else if (i < n && s[i] == '(') col = 0x82aaff;
                else if (st > 0 && s[st - 1] == '.') col = 0x7fd1a8;
            }
            for (k = st; k < i; k++) c[k] = col;
            continue;
        }
        if (lang != L_TEXT && (ch == '=' || ch == '<' || ch == '>' || ch == '+' || ch == '-' || ch == '*' || ch == '/' || ch == '!' || ch == '%' || ch == '&' || ch == '|'))
            c[i] = 0x89ddff;
        i++;
    }
}

static void paint_semi(const char *s, int n, u32 *c) { paint_line(s, n, c, L_SEMI); }
static void paint_js(const char *s, int n, u32 *c) { paint_line(s, n, c, L_JS); }

static int semi_indent(const char *line, int n)
{
    char w[16];
    int i = 0, k = 0;
    while (i < n && line[i] == ' ') i++;
    while (i < n && is_word(line[i]) && k < 15) w[k++] = line[i++];
    return k && in_list(w, k, semi_blocks) && !(k == 4 && !memcmp(w, "fine", 4)) && !(k == 3 && !memcmp(w, "end", 3));
}

static int js_indent(const char *line, int n)
{
    while (n > 0 && line[n - 1] == ' ') n--;
    return n > 0 && (line[n - 1] == '{' || line[n - 1] == '(' || line[n - 1] == '[');
}

/* ---------- completamento ---------- */

typedef struct { const char *word, *insert, *it, *en; int lang; } Item;
static const Item items[] = {
    {"scrivi", "scrivi ", "scrivi testo: scrive il resto della riga", "print text: writes the rest of the line", L_SEMI},
    {"mostra", "mostra ", "mostra a: scrive il valore di una variabile", "show a variable's value", L_SEMI},
    {"ripeti", "ripeti ", "ripeti N ... fine: ripete N volte", "repeat N times until fine", L_SEMI},
    {"se", "se ", "se a < b ... fine: solo se e' vero", "if a < b ... fine", L_SEMI},
    {"sempre", "sempre", "sempre ... fine: per sempre (Esc ferma)", "forever ... fine (Esc stops)", L_SEMI},
    {"fine", "fine", "chiude ripeti, se e sempre", "closes ripeti, se and sempre", L_SEMI},
    {"colore", "colore ", "colore N: 1 bianco 2 nero 3 rosso 4 verde 5 blu 6 giallo", "colour 1 white 2 black 3 red 4 green 5 blue 6 yellow", L_SEMI},
    {"punto", "punto ", "punto x y: un punto sullo schermo 96x60", "a point on the 96x60 screen", L_SEMI},
    {"rettangolo", "rettangolo ", "rettangolo x y largo alto", "filled box x y width height", L_SEMI},
    {"pulisci", "pulisci", "pulisci: svuota lo schermo", "clears the screen", L_SEMI},
    {"tasto", "tasto ", "tasto k: ultimo tasto premuto in k", "last key pressed into k", L_SEMI},
    {"aspetta", "aspetta ", "aspetta N: pausa di N centesimi", "pause N hundredths", L_SEMI},
    {"caso", "caso ", "caso n 6: numero a caso da 0 a 5", "random number 0 to 5", L_SEMI},
    {"guarda", "guarda ", "guarda c x y: colore di un punto", "colour of a point", L_SEMI},
    {"numero", "numero ", "numero x y n: scrive un numero sullo schermo", "draws a number", L_SEMI},
    {"esci", "esci", "esci: ferma il programma", "stops the program", L_SEMI},
    {"repeat", "repeat ", "repeat N ... end", "repeat N ... end: repeats N times", L_SEMI},
    {"print", "print ", "print testo", "print text: writes the rest of the line", L_SEMI},
    {"show", "show ", "show a", "show a variable's value", L_SEMI},
    {"forever", "forever", "forever ... end", "forever ... end (Esc stops)", L_SEMI},
    {"end", "end", "end", "closes repeat, if and forever", L_SEMI},
    {"color", "color ", "color N: 1-6", "colour 1 white 2 black 3 red 4 green 5 blue 6 yellow", L_SEMI},
    {"point", "point ", "point x y", "a point on the 96x60 screen", L_SEMI},
    {"rect", "rect ", "rect x y w h", "filled box x y width height", L_SEMI},
    {"clear", "clear", "clear", "clears the screen", L_SEMI},
    {"key", "key ", "key k", "last key pressed into k", L_SEMI},
    {"wait", "wait ", "wait N", "pause N hundredths", L_SEMI},
    {"random", "random ", "random n 6", "random number 0 to 5", L_SEMI},
    {"look", "look ", "look c x y", "colour of a point", L_SEMI},
    {"number", "number ", "number x y n", "draws a number", L_SEMI},
    {"quit", "quit", "quit", "stops the program", L_SEMI},
    {"function", "function ", "function nome(a, b) { ... }", "function name(a, b) { ... }", L_JS},
    {"return", "return ", "restituisce un valore", "returns a value", L_JS},
    {"const", "const ", "costante", "constant", L_JS},
    {"let", "let ", "variabile", "variable", L_JS},
    {"if", "if (", "if (condizione) { ... }", "if (condition) { ... }", L_JS},
    {"else", "else ", "altrimenti", "otherwise", L_JS},
    {"for", "for (let i = 0; i < 10; i++) {", "ciclo for", "for loop", L_JS},
    {"while", "while (", "ripete finche' e' vero", "repeats while true", L_JS},
    {"class", "class ", "classe", "class", L_JS},
    {"console.log", "console.log(", "scrive nell'uscita", "writes to the output", L_JS},
    {"Math.floor", "Math.floor(", "arrotonda per difetto", "rounds down", L_JS},
    {"Math.round", "Math.round(", "arrotonda", "rounds", L_JS},
    {"Math.random", "Math.random()", "numero a caso tra 0 e 1", "random number 0 to 1", L_JS},
    {"Math.max", "Math.max(", "il piu' grande", "the largest", L_JS},
    {"Math.min", "Math.min(", "il piu' piccolo", "the smallest", L_JS},
    {"Math.sqrt", "Math.sqrt(", "radice quadrata", "square root", L_JS},
    {"Math.PI", "Math.PI", "pi greco", "pi", L_JS},
    {"JSON.stringify", "JSON.stringify(", "oggetto -> testo", "object -> text", L_JS},
    {"JSON.parse", "JSON.parse(", "testo -> oggetto", "text -> object", L_JS},
    {"parseInt", "parseInt(", "testo -> numero intero", "text -> integer", L_JS},
    {"String", "String(", "in testo", "to text", L_JS},
    {"Array.from", "Array.from(", "crea un array", "makes an array", L_JS},
    {"Object.keys", "Object.keys(", "le chiavi di un oggetto", "an object's keys", L_JS},
    {"length", "length", "lunghezza", "length", L_JS},
    {"push", "push(", "aggiunge in fondo all'array", "adds to the end of an array", L_JS},
    {"map", "map(", "trasforma ogni elemento", "transforms each element", L_JS},
    {"filter", "filter(", "tiene gli elementi che vanno bene", "keeps matching elements", L_JS},
    {"forEach", "forEach(", "per ogni elemento", "for each element", L_JS},
    {"join", "join(", "unisce in un testo", "joins into text", L_JS},
    {"split", "split(", "divide un testo", "splits text", L_JS},
    {"toFixed", "toFixed(", "numero con N decimali", "number with N decimals", L_JS},
};
#define ITEMS ((int)(sizeof(items) / sizeof(items[0])))
#define SUGG 8
static struct { const char *word, *insert, *desc; char own[24]; int kind; } sugg[SUGG];
static int sugg_n, sugg_pick, sugg_start, sugg_forced;

static int starts_ci(const char *word, const char *prefix, int n)
{
    int i;
    for (i = 0; i < n; i++) if (!word[i] || lower(word[i]) != lower(prefix[i])) return 0;
    return 1;
}

/* Scrivendo "fine" la riga va al livello del suo "se" o "ripeti", come fanno gli IDE con }. */
static int opens_block(const char *p, int n)
{
    return (n >= 3 && !memcmp(p, "se ", 3)) || (n >= 6 && !memcmp(p, "ripeti", 6)) || (n >= 6 && !memcmp(p, "sempre", 6)) ||
           (n >= 3 && !memcmp(p, "if ", 3)) || (n >= 6 && !memcmp(p, "repeat", 6)) || (n >= 7 && !memcmp(p, "forever", 7));
}

static int closes_block(const char *p, int n)
{
    return (n == 4 && !memcmp(p, "fine", 4)) || (n == 3 && !memcmp(p, "end", 3));
}

static void dedent_fine(Editor *e)
{
    int ls = e->cur, k, sp, depth = 0, p, target = -1;
    while (ls > 0 && e->buf[ls - 1] != '\n') ls--;
    for (k = ls; k < e->cur && e->buf[k] == ' '; k++) ;
    sp = k - ls;
    if (!sp || !closes_block(e->buf + k, e->cur - k) || (e->cur < e->len && e->buf[e->cur] != '\n')) return;
    for (p = ls; p > 0 && target < 0; ) {             /* righe prima, dal basso */
        int s0 = p - 1, q, ind;
        while (s0 > 0 && e->buf[s0 - 1] != '\n') s0--;
        for (q = s0; q < p - 1 && e->buf[q] == ' '; q++) ;
        ind = q - s0;
        if (closes_block(e->buf + q, p - 1 - q)) depth++;
        else if (opens_block(e->buf + q, p - 1 - q)) { if (depth) depth--; else target = ind; }
        p = s0;
    }
    if (target < 0 || target >= sp) return;
    {
        int save = e->cur - (sp - target);
        remove_range_pub(e, ls, ls + sp - target);
        e->cur = e->anchor = save;
    }
}

static void find_suggestions(void)
{
    Tab *t = cur();
    Editor *e;
    char pre[40];
    int n, i;
    sugg_n = 0;
    if (!t || t->lang == L_TEXT) return;
    e = &t->ed;
    sugg_start = ed_word_start(e);
    n = e->cur - sugg_start;
    if ((n < 2 && !sugg_forced) || n > 38) return;          /* da due lettere, come gli IDE */
    memcpy(pre, e->buf + sugg_start, (u64)n);
    pre[n] = 0;
    for (i = 0; i < ITEMS && sugg_n < SUGG; i++)
        if (items[i].lang == t->lang && starts_ci(items[i].word, pre, n) && !(str_len(items[i].word) == n)) {
            sugg[sugg_n].word = items[i].word;
            sugg[sugg_n].insert = items[i].insert;
            sugg[sugg_n].desc = T(items[i].it, items[i].en);
            sugg[sugg_n].kind = 0;
            sugg_n++;
        }
    /* le parole gia' usate nel file */
    for (i = 0; i < e->len && sugg_n < SUGG; ) {
        int st = i, k, dup = 0;
        if (!is_word(e->buf[i]) || (e->buf[i] >= '0' && e->buf[i] <= '9')) { i++; continue; }
        while (i < e->len && is_word(e->buf[i])) i++;
        if (st == sugg_start || i - st < 3 || i - st > 22 || i - st <= n || !starts_ci(e->buf + st, pre, n)) continue;
        for (k = 0; k < sugg_n; k++)
            if (str_len(sugg[k].word) == i - st && !memcmp(sugg[k].word, e->buf + st, (u64)(i - st))) dup = 1;
        if (dup) continue;
        memcpy(sugg[sugg_n].own, e->buf + st, (u64)(i - st));
        sugg[sugg_n].own[i - st] = 0;
        sugg[sugg_n].word = sugg[sugg_n].insert = sugg[sugg_n].own;
        sugg[sugg_n].desc = T("nel file", "in this file");
        sugg[sugg_n].kind = 1;
        sugg_n++;
    }
    if (sugg_pick >= sugg_n) sugg_pick = 0;
}

int code_suggesting(void) { return sugg_n > 0 && !show_manual; }

static void accept_suggestion(void)
{
    Tab *t = cur();
    if (!t || !sugg_n) return;
    ed_replace_word(&t->ed, sugg_start, sugg[sugg_pick].insert);
    sugg_n = 0;
    sugg_forced = 0;
    last_edit = ticks ? ticks : 1;
}

/* ---------- file e schede ---------- */

void system_save(void);

static void tab_save(Tab *t)
{
    if (!t || !t->used || !t->ed.dirty || !t->ed.path[0]) return;
    if (ed_save(&t->ed, 0)) system_save();
}

void code_commit(void)
{
    int i;
    for (i = 0; i < TABS; i++) tab_save(&tabs[i]);
}

static void check_now(Tab *t)
{
    static char out[4096];
    if (!t || t->lang != L_SEMI) { if (t) t->err_line = 0; return; }
    tig_quiet = 1;
    tig_build(t->ed.buf, out);
    tig_quiet = 0;
    t->err_line = tig_error_line;
    str_copy(t->err, tig_error, sizeof(t->err));
    t->checked = ticks;
}

void code_open_path(const char *path)
{
    int i, free_slot = -1;
    File *f = fs_find(path);
    if (!f || f->dir) return;
    for (i = 0; i < TABS; i++)
        if (tabs[i].used && str_eq(tabs[i].ed.path, f->name)) { active = i; show_manual = 0; return; }
    for (i = 0; i < TABS; i++) if (!tabs[i].used) { free_slot = i; break; }
    if (free_slot < 0) {                                    /* scheda piu' vecchia */
        tab_save(&tabs[0]);
        ed_init(&tabs[0].ed, 0);
        memmove(&tabs[0], &tabs[1], sizeof(Tab) * (TABS - 1));
        memset(&tabs[TABS - 1], 0, sizeof(Tab));
        free_slot = TABS - 1;
    }
    {
        Tab *t = &tabs[free_slot];
        ed_init(&t->ed, 0);
        ed_load(&t->ed, f->name);
        t->used = 1;
        t->lang = lang_of(f->name);
        t->ed.auto_indent = 1;
        t->ed.indent_after = t->lang == L_SEMI ? semi_indent : t->lang == L_JS ? js_indent : 0;
        check_now(t);
        active = free_slot;
    }
    show_manual = 0;
    sugg_n = 0;
}

static void close_tab(int i)
{
    if (i < 0 || i >= TABS || !tabs[i].used) return;
    tab_save(&tabs[i]);
    ed_init(&tabs[i].ed, 0);
    tabs[i].used = 0;
    if (active == i) {
        int k;
        active = -1;
        for (k = i; k >= 0; k--) if (tabs[k].used) { active = k; break; }
        if (active < 0) for (k = i; k < TABS; k++) if (tabs[k].used) { active = k; break; }
    }
    sugg_n = 0;
}

static void new_named(const char *path)
{
    char p[FS_NAME];
    str_copy(p, path, FS_NAME);
    if (!ends(p, ".semi") && !ends(p, ".js") && !ends(p, ".txt") && !ends(p, ".md") && str_len(p) < FS_NAME - 6)
        str_copy(p + str_len(p), ".semi", 6);
    if (!fs_find(p)) {
        const char *start = ends(p, ".semi") ? T("# il tuo programma\nscrivi Ciao da Tiglio Code!\n", "# your program\nprint Hello from Tiglio Code!\n")
                          : ends(p, ".js") ? "console.log(\"Ciao da Tiglio Code\");\n" : "";
        if (!fs_save_file(p, start, str_len(start))) { out_add(T("Non posso creare il file", "Cannot create the file"), 0xf87171); return; }
        system_save();
    }
    code_open_path(p);
    if (active >= 0 && tabs[active].used) {          /* il cursore alla fine, pronto per scrivere */
        Editor *e = &tabs[active].ed;
        e->cur = e->anchor = e->len;
    }
}

static void dir_named(const char *path)
{
    if (fs_mkdir(path)) {
        system_save();
        if (expanded_n < 24) str_copy(expanded[expanded_n++], path, FS_NAME);
    } else out_add(T("Le cartelle servono il disco 0.14", "Folders need the 0.14 disk"), 0xf87171);
}

static void open_chosen(const char *path) { code_open_path(path); }

static int is_expanded(const char *p)
{
    int i;
    for (i = 0; i < expanded_n; i++) if (str_eq(expanded[i], p)) return 1;
    return 0;
}

static void toggle_dir(const char *p)
{
    int i;
    for (i = 0; i < expanded_n; i++)
        if (str_eq(expanded[i], p)) { memmove(expanded[i], expanded[i + 1], sizeof(expanded[0]) * (u64)(expanded_n - i - 1)); expanded_n--; return; }
    if (expanded_n < 24) str_copy(expanded[expanded_n++], p, FS_NAME);
}

static void build_tree(const char *dir, int depth)
{
    static int list[8][FS_FILES];
    int n, i;
    if (depth >= 8) return;
    n = fs_list(dir, list[depth], FS_FILES);
    for (i = 0; i < n && tree_count < FS_FILES; i++) {
        File *f = &fs[list[depth][i]];
        if (!fs_v2 && (ends(f->name, ".cfg") || ends(f->name, ".dat"))) continue;
        tree_rows[tree_count] = list[depth][i];
        tree_depth[tree_count++] = depth;
        if (f->dir && is_expanded(f->name)) build_tree(f->name, depth + 1);
    }
}

/* la cartella dove creare: quella scelta nell'albero o la cartella del progetto */
static void target_dir(char *out)
{
    str_copy(out, root, FS_NAME);
    if (tree_sel >= 0 && tree_sel < tree_count) {
        File *f = &fs[tree_rows[tree_sel]];
        str_copy(out, f->name, FS_NAME);
        if (!f->dir) {
            int k = str_len(out);
            while (k > 0 && out[k - 1] != '/') k--;
            out[k > 0 ? k - 1 : 0] = 0;
        }
    }
}

void code_open(void)
{
    int i;
    if (!ready) {
        ready = 1;
        str_copy(root, fs_v2 ? "Progetti" : "", FS_NAME);
        if (fs_v2 && !fs_find(root)) fs_mkdir(root);
        if (fs_v2) str_copy(expanded[expanded_n++], root, FS_NAME);
        out_add(T("Tiglio Code pronto. F9 esegue, Ctrl+Spazio suggerisce, Ctrl+S salva.", "Tiglio Code ready. F9 runs, Ctrl+Space suggests, Ctrl+S saves."), DIM);
        tree_count = 0;
        build_tree(root, 0);
        for (i = 0; i < tree_count; i++)
            if (!fs[tree_rows[i]].dir && ends(fs[tree_rows[i]].name, ".semi")) { code_open_path(fs[tree_rows[i]].name); break; }
    }
}

/* ---------- esecuzione ---------- */

static void run_current(void)
{
    Tab *t = cur();
    if (!t) return;
    tab_save(t);
    out_clear();
    panel = 0;
    if (t->lang == L_SEMI) {
        out_add(T("\342\226\266 Avvio ", "\342\226\266 Running "), 0x7fd1a8);
        str_copy(out_lines[out_n - 1] + str_len(out_lines[out_n - 1]), fs_base(t->ed.path), OUT_COLS - 12);
        if (!code_run_semi(t->ed.buf)) { check_now(t); panel = 1; }
    } else if (t->lang == L_JS) {
        static char result[4096];
        out_add(T("\342\226\266 JavaScript: ", "\342\226\266 JavaScript: "), 0x7fd1a8);
        str_copy(out_lines[out_n - 1] + str_len(out_lines[out_n - 1]), fs_base(t->ed.path), OUT_COLS - 16);
        js_console_clear();
        running_js = 1;
        js_eval_terminal(t->ed.buf, result, sizeof(result));
        running_js = 0;
        if (js_console_text()[0]) out_add(js_console_text(), TXT);
        js_console_clear();
        if (result[0] && !str_eq(result, "undefined")) out_add(url_starts(result, "Errore: ") ? result + 8 : result, url_starts(result, "Errore: ") ? 0xf87171 : 0xe8c872);
        out_add(T("Finito.", "Done."), DIM);
    } else out_add(T("Si eseguono i file .semi e .js", "Only .semi and .js files run"), 0xf87171);
}

void code_message(const char *text)
{
    u32 c = TXT;
    if (url_starts(text, "Compilatore") || url_starts(text, "Compiler") || url_starts(text, "Fermato") || url_starts(text, "Stopped")) c = 0xf87171;
    out_add(text, c);
}

void code_finished(void)
{
    out_add(T("Programma finito.", "Program finished."), DIM);
}

/* ogni tanto dal ciclo principale: salvataggio automatico e controllo */
void code_tick(void)
{
    Tab *t = cur();
    if (!t || !last_edit) return;
    if (ticks - last_edit > 60 && t->checked < last_edit) check_now(t);
    if (ticks - last_edit > 150) { code_commit(); last_edit = 0; }
}

/* ---------- tasti ---------- */

int code_key(int type, char c)
{
    Tab *t = cur();
    if (type == EV_F9) { run_current(); return 1; }
    if (type == EV_F12) { show_manual = !show_manual; sugg_n = 0; return 1; }
    if (type == EV_SAVE) { if (t) { tab_save(t); out_add(T("Salvato.", "Saved."), DIM); } return 1; }
    if (type == EV_OPEN) { code_dialog(0, root, 0, "", open_chosen); return 1; }
    if (type == EV_NEW) { char d[FS_NAME]; target_dir(d); code_dialog(1, d, T("programma.semi", "program.semi"), "", new_named); return 1; }
    if (show_manual) {
        if (type == EV_ESC) { show_manual = 0; return 1; }
        return 0;
    }
    if (!t) return type != EV_ESC;
    if (sugg_n) {
        if (type == EV_UP) { sugg_pick = (sugg_pick + sugg_n - 1) % sugg_n; return 1; }
        if (type == EV_DOWN) { sugg_pick = (sugg_pick + 1) % sugg_n; return 1; }
        if (type == EV_TAB || (type == EV_KEY && c == '\n')) { accept_suggestion(); return 1; }
        if (type == EV_ESC) { sugg_n = 0; sugg_forced = 0; return 1; }
    }
    if (type == EV_ESC) return 0;
    if (type == EV_SUGGEST) { sugg_forced = 1; find_suggestions(); return 1; }
    if (type == EV_COPY || type == EV_CUT) {
        static char clip[65536];
        app_clipboard(clip, ed_copy(&t->ed, clip, sizeof(clip)));
        if (type == EV_CUT) { ed_cut(&t->ed); last_edit = ticks ? ticks : 1; }
        return 1;
    }
    if (type == EV_PASTE) { ed_insert(&t->ed, clipboard_text(), str_len(clipboard_text())); t->ed.group = 0; last_edit = ticks ? ticks : 1; return 1; }
    if (ed_key(&t->ed, type, c)) {
        last_edit = ticks ? ticks : 1;
        if (type == EV_KEY && is_word(c) && t->lang == L_SEMI) dedent_fine(&t->ed);
        if (type == EV_KEY && (is_word(c) || c == '.')) find_suggestions();
        else if (type == EV_KEY && c == '\b' && (sugg_n || sugg_forced)) find_suggestions();
        else { sugg_n = 0; sugg_forced = 0; }
    } else if (type != EV_KEY) { sugg_n = 0; sugg_forced = 0; }
    return 1;
}

/* ---------- manuale ---------- */

typedef struct { const char *p; short n, style, y, h; } MLine;     /* style: 0 testo 1 h1 2 h2 3 h3 4 codice 5 elenco 6 vuota */
#define MLINES 4000
static MLine *ml;
static int ml_count, ml_width = -1, ml_lang = -1, ml_total, ml_scroll;
static int toc[80], toc_n;

static int md_style(const char *p, int n)
{
    if (n >= 2 && p[0] == '#' && p[1] == ' ') return 1;
    if (n >= 3 && p[0] == '#' && p[1] == '#' && p[2] == ' ') return 2;
    if (n >= 4 && p[0] == '#' && p[1] == '#' && p[2] == '#' && p[3] == ' ') return 3;
    if (n >= 4 && p[0] == ' ' && p[1] == ' ' && p[2] == ' ' && p[3] == ' ') return 4;
    if (n >= 2 && (p[0] == '-' || p[0] == '*') && p[1] == ' ') return 5;
    if (n == 0) return 6;
    return 0;
}

static int font_of(int style) { return style == 1 ? F_HERO : style == 2 ? F_TITLE : style == 3 ? F_BOLD : style == 4 ? F_MONO : F_BODY; }

/* larghezza di un pezzo di testo senza i segni del Markdown */
static int md_width(const char *p, int n, int font)
{
    char tmp[512];
    int i, k = 0;
    for (i = 0; i < n && k < 511; i++) if (p[i] != '`' && !(p[i] == '*' && i + 1 < n && p[i + 1] == '*')) tmp[k++] = p[i]; else if (p[i] == '*') i++;
    tmp[k] = 0;
    return ui_width(tmp, font);
}

static void layout_manual(int width)
{
    const char *p = manual_text[lang_it ? 1 : 0];
    int y = 0, fenced = 0;
    if (!ml) ml = kmalloc(sizeof(MLine) * MLINES);
    if (!ml) return;
    ml_count = toc_n = 0;
    while (*p && ml_count < MLINES - 1) {
        const char *e = p;
        int n, style;
        while (*e && *e != '\n') e++;
        n = (int)(e - p);
        if (n >= 3 && p[0] == '`' && p[1] == '`' && p[2] == '`') { fenced = !fenced; p = *e ? e + 1 : e; continue; }
        style = fenced ? 4 : md_style(p, n);
        if (style == 1 || style == 2 || style == 3) { p += style + 1; n -= style + 1; }
        else if (style == 4 && !fenced) { p += 4; n -= 4; }
        if (style == 2 && toc_n < 80) toc[toc_n++] = ml_count;
        if (style == 0 || style == 5 || style == 1 || style == 2 || style == 3) {      /* a capo sulle parole */
            int font = font_of(style), indent = style == 5 ? 22 : 0, lh = style == 1 ? 46 : style == 2 ? 38 : style == 3 ? 28 : 24;
            const char *s = p, *end = p + n;
            if (style == 5) { s += 2; }
            if (style == 1 || style == 2) y += style == 1 ? 6 : 14;
            while (s < end && ml_count < MLINES - 1) {
                const char *best = end, *q = s;
                if (md_width(s, (int)(end - s), font) > width - indent) {
                    best = s;
                    while (q < end) {
                        const char *w = q;
                        while (w < end && *w != ' ') w++;
                        if (md_width(s, (int)(w - s), font) > width - indent && best > s) break;
                        best = w;
                        q = w < end ? w + 1 : w;
                    }
                    if (best == s) best = q;
                }
                ml[ml_count].p = s;
                ml[ml_count].n = (short)(best - s);
                ml[ml_count].style = (short)(style == 5 && s != p + 2 ? 7 : style);   /* 7: seguito di un punto */
                ml[ml_count].y = (short)y;
                ml[ml_count].h = (short)lh;
                ml_count++;
                y += lh;
                s = best;
                while (s < end && *s == ' ') s++;
            }
            if (style == 2) y += 4;
        } else {
            ml[ml_count].p = p;
            ml[ml_count].n = (short)n;
            ml[ml_count].style = (short)style;
            ml[ml_count].y = (short)y;
            ml[ml_count].h = (short)(style == 6 ? 10 : 20);
            y += ml[ml_count].h;
            ml_count++;
        }
        p = *e ? e + 1 : e;
    }
    ml_total = y;
    ml_width = width;
    ml_lang = lang_it;
}

/* scrive una riga col codice `in linea` e il **grassetto** */
static void md_text(int x, int y, const char *p, int n, int font, u32 ink)
{
    char tmp[512];
    int i = 0, k, code = 0, bold = 0;
    while (i < n) {
        k = 0;
        while (i < n && k < 510) {
            if (p[i] == '`') break;
            if (p[i] == '*' && i + 1 < n && p[i + 1] == '*') break;
            tmp[k++] = p[i++];
        }
        tmp[k] = 0;
        if (k) {
            int f = code ? F_MONO : bold && font == F_BODY ? F_BOLD : font, w = ui_width(tmp, f);
            if (code) gfx_round(x - 2, y - 1, w + 4, 21, 4, 0x232a33, 255);
            ui_text(x, y + ui_ascent(font) - ui_ascent(f) + (code ? 1 : 0), tmp, code ? 0xe8c872 : bold ? 0xffffff : ink, f);   /* stessa linea di base */
            x += w + (code ? 4 : 0);
        }
        if (i < n && p[i] == '`') { code = !code; i++; }
        else if (i < n) { bold = !bold; i += 2; }
    }
}

static void draw_manual(int x, int y, int w, int h)
{
    int i, side = 230, cx = x + side + 36, cw = w - side - 72, view = h - 20;
    if (ml_width != cw || ml_lang != lang_it) layout_manual(cw);
    gfx_rect(x, y, w, h, BG);
    gfx_rect(x, y, side, h, SIDEBG);
    gfx_rect(x + side, y, 1, h, LINEC);
    ui_text(x + 18, y + 14, T("MANUALE", "MANUAL"), PURPLE, F_SMALL);
    gfx_clip(x, y + 36, side, h - 36);
    for (i = 0; i < toc_n; i++) {
        MLine *m = &ml[toc[i]];
        char t[64];
        int ty = y + 38 + i * 26, on = ml_scroll >= m->y - 10 && (i + 1 >= toc_n || ml_scroll < ml[toc[i + 1]].y - 10);
        int n = m->n < 63 ? m->n : 63;
        memcpy(t, m->p, (u64)n);
        t[n] = 0;
        if (on || ui_hover(x + 8, ty, side - 16, 24)) gfx_round(x + 8, ty, side - 16, 24, 6, on ? 0x2a2440 : 0x1d232a, 255);
        ui_fit(x + 18, ty + 3, t, on ? 0xe9e3ff : DIM, F_SMALL, side - 36);
        ui_hit(x + 8, ty, side - 16, 24, C_TOC + i);
    }
    gfx_clip_off();
    if (ml_scroll > ml_total - view + 40) ml_scroll = ml_total - view + 40;
    if (ml_scroll < 0) ml_scroll = 0;
    gfx_clip(x + side + 1, y, w - side - 1, h);
    ui_hit(x + side, y, w - side, h, C_MANUAL_BODY);
    for (i = 0; i < ml_count; i++) {
        MLine *m = &ml[i];
        int ly = y + 20 + m->y - ml_scroll;
        if (ly + m->h < y || ly > y + h) continue;
        if (m->style == 4) {
            char t[256];
            int n = m->n < 255 ? m->n : 255;
            gfx_rect(cx - 12, ly, cw + 24, m->h, 0x0d1014);
            memcpy(t, m->p, (u64)n);
            t[n] = 0;
            {
                static u32 colors[256];
                int k;
                char one[2] = {0, 0};
                paint_line(t, n, colors, L_SEMI);
                for (k = 0; k < n; k++) { one[0] = t[k]; ui_text(cx + k * ui_char_width('m', F_MONO), ly + 1, one, colors[k], F_MONO); }
            }
        } else if (m->style == 6) {
        } else {
            int font = font_of(m->style == 7 ? 5 : m->style), indent = m->style == 5 || m->style == 7 ? 22 : 0;
            u32 ink = m->style == 1 ? 0xffffff : m->style == 2 ? 0xe9e3ff : m->style == 3 ? 0xc4b5fd : 0xc5ced8;
            if (m->style == 5) gfx_round(cx + 6, ly + 9, 6, 6, 3, PURPLE, 255);
            if (m->style == 2) gfx_rect(cx, ly + m->h - 4, cw, 1, 0x2a313a);
            md_text(cx + indent, ly + (m->style == 1 ? 4 : 2), m->p, m->n, font, ink);
        }
    }
    {   /* barra di scorrimento */
        if (ml_total > view) {
            int bh = h * view / ml_total, by = y + (h - bh) * ml_scroll / (ml_total - view + 40);
            if (bh < 30) bh = 30;
            gfx_round(x + w - 9, by, 5, bh, 2, 0x3a4350, 255);
        }
    }
    gfx_clip_off();
}

void code_manual_scroll(int d) { ml_scroll += d; }

/* ---------- mouse ---------- */

int code_click(int code, int mx, int my)
{
    static u64 last_at;
    static int last_row = -1;
    Tab *t = cur();
    if (code == C_RUN) run_current();
    else if (code == C_STOP) code_stop();
    else if (code == C_SAVE) { if (t) { tab_save(t); out_add(T("Salvato.", "Saved."), DIM); } }
    else if (code == C_MANUAL || code == C_WELCOME_MANUAL) { show_manual = !show_manual; sugg_n = 0; }
    else if (code == C_NEWFILE || code == C_WELCOME_NEW) { char d[FS_NAME]; target_dir(d); code_dialog(1, d, T("programma.semi", "program.semi"), "", new_named); }
    else if (code == C_NEWDIR) { char d[FS_NAME]; target_dir(d); code_dialog(1, d, T("cartella", "folder"), "", dir_named); }
    else if (code == C_OPEN) code_dialog(0, root, 0, "", open_chosen);
    else if (code == C_PANEL_OUT) panel = 0;
    else if (code == C_PANEL_PROB) panel = 1;
    else if (code == C_CLEAR) out_clear();
    else if (code >= C_TABX && code < C_TABX + TABS) close_tab(code - C_TABX);
    else if (code >= C_TAB && code < C_TAB + TABS) { active = code - C_TAB; show_manual = 0; sugg_n = 0; }
    else if (code >= C_TOC && code < C_TOC + 80) { if (code - C_TOC < toc_n) ml_scroll = ml[toc[code - C_TOC]].y - 10; }
    else if (code >= C_SUGGEST && code < C_SUGGEST + SUGG) { sugg_pick = code - C_SUGGEST; accept_suggestion(); }
    else if (code == C_PROB) { if (t && t->err_line) { int i, l = 1; for (i = 0; i < t->ed.len && l < t->err_line; i++) if (t->ed.buf[i] == '\n') l++; t->ed.cur = i; t->ed.anchor = -1; } }
    else if (code >= C_TREE && code < C_TREE + 1000) {
        int row = code - C_TREE;
        if (row < tree_count) {
            File *f = &fs[tree_rows[row]];
            tree_sel = row;
            if (f->dir) toggle_dir(f->name);
            else if (row == last_row && ticks - last_at < 40) code_open_path(f->name);
            else code_open_path(f->name);
            last_row = row;
            last_at = ticks;
        }
    } else if (code == C_EDITOR && t) {
        sugg_n = 0;
        ed_click(&t->ed, mx - t->ed.text_x, my - t->ed.text_y, 0);
        return 1;
    }
    return 0;
}

/* ---------- disegno ---------- */

static void small_button(int x, int y, int w, const char *label, int glyph, u32 face, u32 ink, int code)
{
    int hover = ui_hover(x, y, w, 30);
    gfx_round(x, y, w, 30, 8, hover ? (face == 0x22a06b ? 0x2bb57d : 0x2a323b) : face, 255);
    if (glyph >= 0) { gfx_glyph(glyph, x + 10, y + 7, ink); ui_text(x + 32, y + 5, label, ink, F_BOLD); }
    else ui_center(x, y + 5, w, label, ink, F_BOLD);
    ui_hit(x, y, w, 30, code);
}

void code_draw(int x, int y, int w, int h, const u8 *screen, const u32 *palette)
{
    static const EdStyle style_semi = {BG, TXT, BG, 0x4b5563, 0xc9d1d9, 0x264f78, 0xa78bfa, 0x171c22, 1, 22, paint_semi};
    static const EdStyle style_js = {BG, TXT, BG, 0x4b5563, 0xc9d1d9, 0x264f78, 0xa78bfa, 0x171c22, 1, 22, paint_js};
    static const EdStyle style_text = {BG, TXT, BG, 0x4b5563, 0xc9d1d9, 0x264f78, 0xa78bfa, 0x171c22, 1, 22, 0};
    int tb = 46, side = 230, tabs_h = 36, pan = 176, sb = 26, i;
    int ex = x + side, ew = w - side, ey = y + tb + tabs_h, eh = h - tb - tabs_h - pan - sb;
    Tab *t = cur();
    char text[FS_NAME + 40];

    code_open();
    gfx_rect(x, y, w, h - RADIUS_HINT, BG);

    /* barra degli strumenti */
    gfx_rect(x, y, w, tb, BARBG);
    gfx_rect(x, y + tb - 1, w, 1, LINEC);
    small_button(x + 14, y + 8, 104, code_running() ? T("Di nuovo", "Again") : T("Esegui", "Run"), G_PLAY, 0x22a06b, 0xffffff, C_RUN);
    if (code_running()) small_button(x + 126, y + 8, 84, T("Ferma", "Stop"), G_STOP, 0x3a2326, 0xfca5a5, C_STOP);
    small_button(x + 218, y + 8, 88, T("Salva", "Save"), G_SAVE, 0x232a33, TXT, C_SAVE);
    small_button(x + 314, y + 8, 84, T("Apri", "Open"), G_FOLDER, 0x232a33, TXT, C_OPEN);
    small_button(x + w - 130, y + 8, 116, T("Manuale", "Manual"), G_BOOK, show_manual ? 0x4c1d95 : 0x232a33, show_manual ? 0xffffff : TXT, C_MANUAL);
    ui_text(x + 414, y + 13, T("F9 esegue \267 Ctrl+Spazio suggerisce \267 F12 manuale", "F9 runs \267 Ctrl+Space suggests \267 F12 manual"), 0x56606b, F_SMALL);

    /* esplora */
    gfx_rect(x, y + tb, side, h - tb - sb, SIDEBG);
    gfx_rect(x + side - 1, y + tb, 1, h - tb - sb, LINEC);
    ui_text(x + 16, y + tb + 12, T("ESPLORA", "EXPLORER"), DIM, F_SMALL);
    {
        int bx = x + side - 62;
        if (ui_hover(bx, y + tb + 8, 24, 24)) gfx_round(bx, y + tb + 8, 24, 24, 6, 0x252c35, 255);
        gfx_glyph(G_PLUS, bx + 4, y + tb + 12, TXT);
        ui_hit(bx, y + tb + 8, 24, 24, C_NEWFILE);
        bx += 28;
        if (ui_hover(bx, y + tb + 8, 24, 24)) gfx_round(bx, y + tb + 8, 24, 24, 6, 0x252c35, 255);
        gfx_glyph(G_FOLDER, bx + 4, y + tb + 12, TXT);
        ui_hit(bx, y + tb + 8, 24, 24, C_NEWDIR);
    }
    tree_count = 0;
    build_tree(root, 0);
    gfx_clip(x, y + tb + 38, side - 1, h - tb - sb - 38);
    for (i = 0; i < tree_count; i++) {
        File *f = &fs[tree_rows[i]];
        int ry = y + tb + 40 + i * 26 - tree_scroll, ix = x + 12 + tree_depth[i] * 14, on = t && !f->dir && str_eq(t->ed.path, f->name);
        if (ry > y + h) break;
        if (on) gfx_rect(x, ry, side - 1, 26, 0x222a35);
        else if (ui_hover(x, ry, side - 1, 26)) gfx_rect(x, ry, side - 1, 26, 0x1b2128);
        if (f->dir) {
            ui_text(ix, ry + 4, is_expanded(f->name) ? "\342\226\276" : "\342\226\270", DIM, F_SMALL);
            gfx_glyph(G_FOLDER, ix + 14, ry + 5, 0xe0a526);
        } else {
            u32 dot = ends(f->name, ".semi") ? 0xa78bfa : ends(f->name, ".js") ? 0xe8c872 : ends(f->name, ".tig") ? 0x34d399 : 0x7d8894;
            gfx_round(ix + 18, ry + 9, 8, 8, 2, dot, 255);
        }
        ui_fit(ix + 36, ry + 4, fs_base(f->name), on ? 0xffffff : 0xb9c2cc, F_SMALL, side - (ix - x) - 44);
        ui_hit(x, ry, side - 1, 26, C_TREE + i);
    }
    if (!tree_count) ui_text(x + 16, y + tb + 44, T("Cartella vuota: premi +", "Empty folder: press +"), DIM, F_SMALL);
    gfx_clip_off();

    /* schede */
    gfx_rect(ex, y + tb, ew, tabs_h, SIDEBG);
    gfx_rect(ex, y + tb + tabs_h - 1, ew, 1, LINEC);
    {
        int tx = ex;
        for (i = 0; i < TABS; i++) {
            const char *name;
            int tw, on;
            if (!tabs[i].used) continue;
            name = fs_base(tabs[i].ed.path);
            tw = ui_width(name, F_SMALL) + 58;
            if (tw > 200) tw = 200;
            if (tx + tw > ex + ew) break;
            on = i == active && !show_manual;
            gfx_rect(tx, y + tb, tw, tabs_h - 1, on ? BG : SIDEBG);
            if (on) gfx_rect(tx, y + tb, tw, 2, PURPLE);
            gfx_rect(tx + tw - 1, y + tb + 6, 1, tabs_h - 12, LINEC);
            gfx_round(tx + 12, y + tb + 14, 8, 8, 2, tabs[i].lang == L_SEMI ? 0xa78bfa : tabs[i].lang == L_JS ? 0xe8c872 : 0x7d8894, 255);
            ui_fit(tx + 28, y + tb + 9, name, on ? 0xffffff : DIM, F_SMALL, tw - 56);
            if (tabs[i].ed.dirty && !ui_hover(tx + tw - 26, y + tb + 8, 20, 20)) gfx_round(tx + tw - 20, y + tb + 14, 8, 8, 4, 0xe8c872, 255);
            else {
                if (ui_hover(tx + tw - 26, y + tb + 8, 20, 20)) gfx_round(tx + tw - 26, y + tb + 8, 20, 20, 5, 0x2a323b, 255);
                gfx_glyph(G_CLOSE, tx + tw - 24, y + tb + 10, DIM);
            }
            ui_hit(tx, y + tb, tw - 28, tabs_h, C_TAB + i);
            ui_hit(tx + tw - 26, y + tb + 8, 20, 20, C_TABX + i);
            tx += tw;
        }
        if (show_manual) {
            int tw = 130;
            gfx_rect(tx, y + tb, tw, tabs_h - 1, BG);
            gfx_rect(tx, y + tb, tw, 2, PURPLE);
            gfx_glyph(G_BOOK, tx + 12, y + tb + 10, PURPLE);
            ui_text(tx + 36, y + tb + 9, T("Manuale", "Manual"), 0xffffff, F_SMALL);
            ui_hit(tx, y + tb, tw, tabs_h, C_MANUAL);
        }
    }

    /* editor, manuale o benvenuto */
    if (show_manual) draw_manual(ex, ey, ew, eh + pan);
    else if (t) {
        const EdStyle *st = t->lang == L_SEMI ? &style_semi : t->lang == L_JS ? &style_js : &style_text;
        ed_draw(&t->ed, ex, ey, ew, eh, st, !code_running());
        ui_hit(ex + 54, ey, ew - 54, eh, C_EDITOR);
        if (t->err_line && t->err_line - 1 >= t->ed.top && t->err_line - 1 < t->ed.top + t->ed.rows) {   /* riga con l'errore */
            int ly = ey + 4 + (t->err_line - 1 - t->ed.top) * t->ed.lh;
            gfx_round(ex + 6, ly + 6, 10, 10, 5, 0xef4444, 255);
            gfx_rect(ex + 54, ly + t->ed.lh - 2, ew - 60, 1, 0xef4444);
        }
        if (sugg_n) {                                       /* suggerimenti */
            int bw = 420, bh = sugg_n * 26 + 8, bx = t->ed.caret_x - (t->ed.cur - sugg_start) * t->ed.cw - 8, by = t->ed.caret_y + t->ed.lh + 2;
            if (bx + bw > ex + ew - 8) bx = ex + ew - 8 - bw;
            if (by + bh > ey + eh) by = t->ed.caret_y - bh - 2;
            gfx_shadow(bx, by + 4, bw, bh, 10, 16, 120);
            gfx_round(bx, by, bw, bh, 8, 0x1d242c, 255);
            gfx_round(bx, by, bw, bh, 8, 0x3a4350, 40);
            for (i = 0; i < sugg_n; i++) {
                int sy = by + 4 + i * 26;
                if (i == sugg_pick) gfx_round(bx + 4, sy, bw - 8, 26, 6, 0x2a3a52, 255);
                gfx_round(bx + 12, sy + 8, 10, 10, 3, sugg[i].kind ? 0x7d8894 : t->lang == L_SEMI ? 0xa78bfa : 0x82aaff, 255);
                ui_text(bx + 32, sy + 3, sugg[i].word, 0xffffff, F_MONO);
                ui_fit(bx + 170, sy + 5, sugg[i].desc, 0x9aa5b1, F_SMALL, bw - 180);
                ui_hit(bx + 4, sy, bw - 8, 26, C_SUGGEST + i);
            }
        }
    } else {
        gfx_rect(ex, ey, ew, eh, BG);
        gfx_glow(ex + ew / 2, ey + eh / 2 - 30, 160, 0x7c3aed, 40);
        ui_center(ex, ey + eh / 2 - 70, ew, "Tiglio Code", 0xffffff, F_HERO);
        ui_center(ex, ey + eh / 2 - 22, ew, T("Scrivi programmi in Semi o JavaScript, con cartelle e completamento.",
                                             "Write Semi or JavaScript programs, with folders and completion."), DIM, F_BODY);
        small_button(ex + ew / 2 - 160, ey + eh / 2 + 14, 150, T("Nuovo file", "New file"), G_PLUS, 0x22a06b, 0xffffff, C_WELCOME_NEW);
        small_button(ex + ew / 2 + 10, ey + eh / 2 + 14, 150, T("Il manuale", "The manual"), G_BOOK, 0x232a33, TXT, C_WELCOME_MANUAL);
    }

    /* pannello in basso: uscita, problemi e schermo del programma */
    if (!show_manual) {
        int py = ey + eh, prob = t && t->err_line ? 1 : 0, sx = ex + ew - 220;
        gfx_rect(ex, py, ew, pan, 0x0f1317);
        gfx_rect(ex, py, ew, 1, LINEC);
        ui_text(ex + 16, py + 9, T("USCITA", "OUTPUT"), panel == 0 ? 0xffffff : DIM, F_SMALL);
        if (panel == 0) gfx_rect(ex + 16, py + 28, ui_width(T("USCITA", "OUTPUT"), F_SMALL), 2, PURPLE);
        ui_hit(ex + 10, py + 4, 80, 26, C_PANEL_OUT);
        str_copy(text, T("PROBLEMI ", "PROBLEMS "), 16);
        str_num(text + str_len(text), (u64)prob, 1);
        ui_text(ex + 100, py + 9, text, panel == 1 ? 0xffffff : prob ? 0xfca5a5 : DIM, F_SMALL);
        if (panel == 1) gfx_rect(ex + 100, py + 28, ui_width(text, F_SMALL), 2, PURPLE);
        ui_hit(ex + 94, py + 4, 110, 26, C_PANEL_PROB);
        ui_text(sx - 70, py + 9, T("pulisci", "clear"), DIM, F_SMALL);
        ui_hit(sx - 76, py + 4, 64, 26, C_CLEAR);
        gfx_clip(ex, py + 34, sx - ex - 12, pan - 38);
        if (panel == 0) {
            int first = out_n > (pan - 40) / 20 ? out_n - (pan - 40) / 20 : 0;
            for (i = first; i < out_n; i++) ui_text(ex + 16, py + 36 + (i - first) * 20, out_lines[i], out_color[i], F_MONO);
        } else if (prob) {
            str_copy(text, T("Riga ", "Line "), 8);
            str_num(text + str_len(text), (u64)t->err_line, 1);
            str_copy(text + str_len(text), ": ", 3);
            str_copy(text + str_len(text), t->err, 64);
            gfx_round(ex + 12, py + 36, 12, 12, 6, 0xef4444, 255);
            ui_text(ex + 32, py + 34, text, 0xfca5a5, F_BODY);
            ui_hit(ex + 10, py + 32, sx - ex - 30, 24, C_PROB);
        } else ui_text(ex + 16, py + 36, T("Nessun problema trovato.", "No problems found."), DIM, F_BODY);
        gfx_clip_off();
        /* schermo 96x60 del programma Semi */
        gfx_round(sx - 2, py + 8, 196 + 4, 124 + 4, 6, 0x2a313a, 255);
        {
            int j, k;
            for (j = 0; j < 60; j++)
                for (k = 0; k < 96; k++)
                    gfx_rect(sx + k * 2, py + 10 + j * 2, 2, 2, palette[screen[j * 96 + k] < 6 ? screen[j * 96 + k] : 0]);
        }
        ui_text(sx, py + 142, code_running() ? T("In esecuzione \267 Esc ferma", "Running \267 Esc stops") : T("Schermo 96 \327 60", "Screen 96 \327 60"),
                code_running() ? 0x7fd1a8 : DIM, F_SMALL);
    }

    /* barra di stato */
    {
        int sy = y + h - sb, line, col;
        gfx_rect(x, sy, w, sb - RADIUS_HINT, 0x6d28d9);
        gfx_round(x, sy, w, sb, RADIUS_HINT, 0x6d28d9, 255);
        str_copy(text, t ? (t->lang == L_SEMI ? "Semi" : t->lang == L_JS ? "JavaScript" : T("Testo", "Text")) : "Tiglio Code", 16);
        if (t && !show_manual) {
            ed_line_col(&t->ed, &line, &col);
            str_copy(text + str_len(text), T("  \267  Riga ", "  \267  Line "), 16);
            str_num(text + str_len(text), (u64)line, 1);
            str_copy(text + str_len(text), T(", Col ", ", Col "), 8);
            str_num(text + str_len(text), (u64)col, 1);
        }
        ui_text(x + 14, sy + 4, text, 0xffffff, F_SMALL);
        if (t) {
            str_copy(text, "UTF-8  \267  ", 12);
            str_copy(text + str_len(text), t->ed.dirty ? T("Da salvare: ", "Unsaved: ") : T("Salvato in ", "Saved in "), 16);
            str_copy(text + str_len(text), t->ed.path, FS_NAME);
            ui_fit(x + w / 2, sy + 4, text, 0xede9fe, F_SMALL, w / 2 - 14);
        }
    }
}
