/* Semi: il piccolo linguaggio di Tiglio. Un'istruzione per riga:
     a = 5          a = a + 1        (operatori + - * / %)
     scrivi Ciao!   mostra a
     ripeti 10 ... fine              se a < 5 ... fine
     colore 3       punto x y        rettangolo x y l a      pulisci
   Gira a piccoli passi dentro il desktop: un ciclo infinito non blocca nulla.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define MAX_LINES 128
#define MAX_DEPTH 8
#define LINE_LEN  64

typedef long long i64;
typedef struct { int start; i64 left; } Loop;

static char source[FS_SIZE];
static char *lines[MAX_LINES];
static int count, pc, depth, color, active;
static i64 vars[26];
static Loop loops[MAX_DEPTH];

int semi_active(void) { return active; }
void semi_stop(void) { active = 0; }

static void fail(const char *why)
{
    char out[64], num[8];
    str_copy(out, T("Semi, riga ", "Semi, line "), 16);
    str_num(num, pc + 1, 1);
    str_copy(out + str_len(out), num, 8);
    str_copy(out + str_len(out), ": ", 3);
    str_copy(out + str_len(out), why, 32);
    app_print(out);
    active = 0;
}

void semi_start(const char *text)
{
    char *p;
    str_copy(source, text, FS_SIZE);
    count = pc = depth = 0;
    color = 1;
    memset(vars, 0, sizeof(vars));
    active = 1;
    for (p = source; *p;) {
        if (count == MAX_LINES) { fail(T("programma troppo lungo", "program too long")); return; }
        while (*p == ' ') p++;
        lines[count++] = p;
        while (*p && *p != '\n') p++;
        if (*p) *p++ = 0;
    }
}

/* Copia la prossima parola della riga; ritorna 0 se non ce ne sono. */
static int word(const char **p, char *out)
{
    int n = 0;
    while (**p == ' ') (*p)++;
    while (**p && **p != ' ') {
        if (n < 15) out[n++] = **p;
        (*p)++;
    }
    out[n] = 0;
    return n;
}

const char *semi_canon(const char *word)
{
    static const char *alias[9][2] = {
        {"repeat", "ripeti"}, {"end", "fine"}, {"if", "se"}, {"color", "colore"},
        {"point", "punto"}, {"rect", "rettangolo"}, {"clear", "pulisci"},
        {"print", "scrivi"}, {"show", "mostra"}
    };
    int i;
    for (i = 0; i < 9; i++)
        if (str_eq(word, alias[i][0])) return alias[i][1];
    return word;
}

/* Un valore e' un numero oppure una variabile a..z. */
static int value(const char **p, i64 *out)
{
    char w[16];
    int i;
    if (!word(p, w)) return 0;
    if (w[0] >= 'a' && w[0] <= 'z' && !w[1]) { *out = vars[w[0] - 'a']; return 1; }
    *out = 0;
    for (i = 0; w[i]; i++) {
        if (w[i] < '0' || w[i] > '9' || i > 8) return 0;
        *out = *out * 10 + (w[i] - '0');
    }
    return 1;
}

static int opens_block(const char *line)
{
    char w[16];
    word(&line, w);
    str_copy(w, semi_canon(w), 16);
    return str_eq(w, "ripeti") || str_eq(w, "se");
}

/* Salta alla riga dopo il "fine" che chiude il blocco aperto qui. */
static void skip_block(void)
{
    int level = 0;
    for (; pc < count; pc++) {
        const char *p = lines[pc];
        char w[16];
        if (opens_block(p)) level++;
        word(&p, w);
        str_copy(w, semi_canon(w), 16);
        if (str_eq(w, "fine") && --level == 0) { pc++; return; }
    }
    pc = count - 1;
    fail(T("manca fine", "missing end"));
}

/* kind: -1 per "se" (nessuna ripetizione) */
static void push_block(int start, i64 times)
{
    if (depth == MAX_DEPTH) { fail(T("troppi blocchi annidati", "too many nested blocks")); return; }
    loops[depth].start = start;
    loops[depth].left = times;
    depth++;
}

static void step(void)
{
    const char *p = lines[pc];
    char w[16], op[16];
    i64 a, b, c, d;

    if (!word(&p, w) || w[0] == '#') { pc++; return; }
    if (str_eq(semi_canon(w), w) == 0) str_copy(w, semi_canon(w), 16);

    if (w[0] >= 'a' && w[0] <= 'z' && !w[1]) {                  /* assegnazione */
        if (!word(&p, op) || !str_eq(op, "=") || !value(&p, &a)) { fail(T("scrivi: a = 1", "write: a = 1")); return; }
        if (word(&p, op)) {
            if (!value(&p, &b)) { fail(T("manca un valore", "missing value")); return; }
            if ((op[0] == '/' || op[0] == '%') && b == 0) { fail(T("divisione per zero", "division by zero")); return; }
            /* b == -1 a parte: il minimo intero diviso -1 farebbe fermare la CPU */
            if (str_eq(op, "+")) a = (i64)((u64)a + (u64)b);
            else if (str_eq(op, "-")) a = (i64)((u64)a - (u64)b);
            else if (str_eq(op, "*")) a = (i64)((u64)a * (u64)b);
            else if (str_eq(op, "/")) a = b == -1 ? (i64)(0 - (u64)a) : a / b;
            else if (str_eq(op, "%")) a = b == -1 ? 0 : a % b;
            else { fail(T("operatore sconosciuto", "unknown operator")); return; }
        }
        vars[w[0] - 'a'] = a;
        pc++;
    } else if (str_eq(w, "scrivi")) {
        while (*p == ' ') p++;
        app_print(p);
        pc++;
    } else if (str_eq(w, "mostra")) {
        char num[24];
        if (!value(&p, &a)) { fail(T("mostra cosa?", "show what?")); return; }
        if (a < 0) {
            num[0] = '-';
            str_num(num + 1, 0 - (u64)a, 1);
        } else str_num(num, (u64)a, 1);
        app_print(num);
        pc++;
    } else if (str_eq(w, "ripeti")) {
        if (!value(&p, &a)) { fail(T("quante volte?", "how many times?")); return; }
        if (a <= 0) skip_block();
        else { push_block(pc + 1, a); pc++; }
    } else if (str_eq(w, "se")) {
        if (!value(&p, &a) || !word(&p, op) || !value(&p, &b)) { fail(T("scrivi: se a < 5", "write: if a < 5")); return; }
        if (str_eq(op, "<") ? a < b : str_eq(op, ">") ? a > b : str_eq(op, "=") ? a == b : 0) {
            push_block(-1, 0);
            pc++;
        } else skip_block();
    } else if (str_eq(w, "fine")) {
        if (!depth) { fail(T("fine di troppo", "extra end")); return; }
        if (loops[depth - 1].start >= 0 && --loops[depth - 1].left > 0) pc = loops[depth - 1].start;
        else { depth--; pc++; }
    } else if (str_eq(w, "colore")) {
        if (!value(&p, &a) || a < 1 || a > 6) { fail(T("colore da 1 a 6", "color from 1 to 6")); return; }
        color = (int)a - 1;
        pc++;
    } else if (str_eq(w, "punto")) {
        if (!value(&p, &a) || !value(&p, &b)) { fail(T("scrivi: punto x y", "write: point x y")); return; }
        app_rect(a, b, 1, 1, color);
        pc++;
    } else if (str_eq(w, "rettangolo")) {
        if (!value(&p, &a) || !value(&p, &b) || !value(&p, &c) || !value(&p, &d)) {
            fail(T("rettangolo x y l a", "rect x y w h"));
            return;
        }
        app_rect(a, b, c, d, color);
        pc++;
    } else if (str_eq(w, "pulisci")) {
        app_rect(0, 0, 1000, 1000, 0);
        pc++;
    } else {
        fail(T("non capisco", "I don't understand"));
    }
}

/* Esegue al massimo budget istruzioni. */
void semi_step(int budget)
{
    while (active && budget--) {
        if (pc >= count) {
            if (depth) { pc = count - 1; fail(T("manca fine", "missing end")); }
            else { active = 0; app_print(T("Semi: finito", "Semi: done")); }
            return;
        }
        step();
    }
}
