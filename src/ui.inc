/* Desktop, finestre, Store e primo avvio: disegno e mouse.
   Incluso da kernel.c. SPDX-License-Identifier: MIT */

#define INK    (dark_mode ? 0xe6e8ebu : 0x1b1f24u)
#define MUTED  (dark_mode ? 0x9aa3adu : 0x6b7280u)
#define SOFT   (dark_mode ? 0x2a2f36u : 0xf3f4f6u)
#define RULE   (dark_mode ? 0x3a4048u : 0xe5e7ebu)
#define CARD   (dark_mode ? 0x22262cu : 0xffffffu)
#define ACCENT ui_accent
#define URL_LEN 640
#define TOPBAR 30
#define DESK   100              /* "proprietario" di desktop e dock */

enum { HIT_CLOSE = 1, HIT_APP = 100, HIT_DESK = 200, HIT_GET = 300, HIT_OPEN = 340,
       HIT_REMOVE = 380, HIT_CARD = 420, HIT_CAT = 460, HIT_FILE = 500, HIT_FBTN = 600,
       HIT_SET = 700, HIT_BRUSH = 750, HIT_CHOICE = 800, HIT_NEXT = 850, HIT_REFRESH = 90 };

static void open_installed(int slot);
#include "shell.inc"
#include "desk.inc"

static int store_cat, store_scroll, store_follow = 1;

/* ---------- Store ---------- */

/* 0 gioco, 1 strumento */
static int app_kind(int row) { return row < SYSTEM_APPS || !cat_apps[row - SYSTEM_APPS].game; }

static int in_category(int row)
{
    if (store_cat == 3) return row < SYSTEM_APPS && row != CODE;            /* di sistema */
    if (row < SYSTEM_APPS && row != CODE) return 0;
    return store_cat == 0 || app_kind(row) == store_cat - 1;
}

static int store_list(int *rows)
{
    int i, n = 0;
    if (in_category(CODE)) rows[n++] = CODE;
    for (i = 0; i < store_rows(); i++)
        if (i != CODE && in_category(i)) rows[n++] = i;
    return n;
}

static void store_action(char action)
{
    int rows[64], n = store_list(rows), i;
    for (i = 0; i < n && rows[i] != store_row; i++) ;
    if (i == n) { i = 0; if (n) store_row = rows[0]; }
    store_follow = 1;
    if (action == 'a' || action == 'd') {
        store_cat = (store_cat + (action == 'd' ? 1 : 3)) % 4;
        store_scroll = 0;
        if (store_list(rows)) store_row = rows[0];
    } else if (action == 'r') store_refresh();
    else if (!n) return;
    else if (action == 'w' && i > 0) store_row = rows[i - 1];
    else if (action == 's' && i < n - 1) store_row = rows[i + 1];
    else if (action == 'i') toggle_install(store_row);
    else if (action == '\n') open_app(store_row);
}

/* Icona di un'app scaricata: la sua se la conosciamo, altrimenti un quadrato
   colorato con l'iniziale. size 0 = 56 punti. */
static void app_tile(const char *id, int x, int y)
{
    static const char *const known[] = {"bounce", "catch", "counter", "dice", "dodge", "fireworks", "guess", "pong",
        "reaction", "sketch", "stopwatch", "trail", "calc", "canvas", "snake", "pairs", "music", "publish"};
    static const u32 tint[5] = {0xd9483b, 0x2f6fd0, 0xd97706, 0x6b4fa0, 0x0f766e};
    char initial[2];
    int i, h = 0;
    for (i = 0; i < (int)(sizeof(known) / sizeof(known[0])); i++)
        if (str_eq(id, known[i])) { gfx_icon(STORE + 1 + i, x, y, 0); return; }
    for (i = 0; id[i]; i++) h += id[i];
    initial[0] = (char)(id[0] >= 'a' && id[0] <= 'z' ? id[0] - 32 : id[0]);
    initial[1] = 0;
    gfx_round(x, y, 56, 56, 14, tint[h % 5], 255);
    ui_center(x, y + 4, 56, initial, 0xffffff, F_HERO);
}

static const char *row_name(int row)
{
    if (row < SYSTEM_APPS) return app_name(row);
    return T(cat_apps[row - SYSTEM_APPS].name_it, cat_apps[row - SYSTEM_APPS].name_en);
}

static const char *row_text(int row)
{
    static const char *const it[8] = {"Comandi, file e programmi", "Testi con apri e salva", "Disegna e salva immagini",
        "Il tuo sistema", "Cartelle e file", "Aspetto, rete e sicurezza", "Siti, schede e ricerca", "Scrivi programmi con completamento"};
    static const char *const en[8] = {"Commands, files and programs", "Texts with open and save", "Draw and save images",
        "Your system", "Folders and files", "Look, network and security", "Sites, tabs and search", "Write programs with completion"};
    if (row < SYSTEM_APPS) return T(it[row], en[row]);
    return T(cat_apps[row - SYSTEM_APPS].desc_it, cat_apps[row - SYSTEM_APPS].desc_en);
}

static const char *store_message(void)
{
    switch (store_state) {
    case STORE_LOADING: return T("Aggiorno il catalogo...", "Updating the catalogue...");
    case STORE_OFFLINE: return T("Store non raggiungibile: controlla la rete", "Store unreachable: check the network");
    case STORE_FAILED:  return T("Scaricamento non riuscito", "Download failed");
    case STORE_DAMAGED: return T("File scaricato non valido: non installato", "Downloaded file is not valid: not installed");
    case STORE_FULL:    return T("Spazio per le app esaurito", "No room for more apps");
    }
    return "";
}

static void draw_store(Window *w, int x, int y)
{
    static const char *const cat_it[4] = {"Scopri", "Giochi", "Strumenti", "Sistema"};
    static const char *const cat_en[4] = {"Discover", "Games", "Tools", "System"};
    int rows[64], n = store_list(rows), i, height = w->h - HEAD, top, content, at = 0, y_window = y;

    gfx_rect(x, y, 170, height - 12, SOFT);
    gfx_round(x, y + height - 2 * RADIUS, 170, 2 * RADIUS, RADIUS, SOFT, 255);
    gfx_rect(x + RADIUS, y + height - 2 * RADIUS, 170 - RADIUS, 2 * RADIUS, SOFT);
    ui_text(x + 20, y + 16, "Tiglio Store", INK, F_BOLD);
    for (i = 0; i < 4; i++) {
        int by = y + 52 + i * 40, on = i == store_cat;
        if (on || ui_hover(x + 10, by, 150, 34)) gfx_round(x + 10, by, 150, 34, 10, on ? 0xd9f2e6 : RULE, 255);
        ui_text(x + 24, by + 7, T(cat_it[i], cat_en[i]), on ? 0x0f6b47 : INK, on ? F_BOLD : F_BODY);
        ui_hit(x + 10, by, 150, 34, HIT_CAT + i);
    }
    ui_button(x + 14, y + 222, 142, 30, T("Aggiorna", "Refresh"), 1, HIT_REFRESH);
    ui_text(x + 20, y + height - 40, T("Frecce, I installa, Invio apre", "Arrows, I install, Enter opens"), MUTED, F_SMALL);

    x += 186;
    top = y + 8;
    content = (store_cat == 0 ? 172 : 44) + (n + 1) / 2 * 92;
    for (i = 0; i < n; i++) if (rows[i] == store_row) at = i;
    if (store_follow) {                             /* la scelta resta visibile */
        int cy = (store_cat == 0 ? 172 : 44) + at / 2 * 92;
        if (at < 2) store_scroll = 0;
        else if (cy - store_scroll < 0) store_scroll = cy;
        else if (cy + 92 - store_scroll > height - 12) store_scroll = cy + 92 - (height - 12);
        store_follow = 0;
    }
    if (store_scroll > content - (height - 12)) store_scroll = content - (height - 12);
    if (store_scroll < 0) store_scroll = 0;

    gfx_clip(x - 8, y + 4, w->w - 186, height - 12);
    top -= store_scroll;
    if (store_cat == 0) {                           /* in evidenza */
        int bw = w->w - 204;
        gfx_grad(x, top, bw, 118, 16, 0x6d28d9, 0x1e1b4b);
        gfx_round(x + bw - 190, top - 60, 190, 190, 95, 0xffffff, 18);
        {
            int k, feat = CODE;                     /* Tiglio Music, se lo Store ce l'ha */
            for (k = 0; k < cat_count; k++)
                if (str_eq(cat_apps[k].id, "music")) feat = SYSTEM_APPS + k;
            if (feat == CODE) gfx_icon(CODE, x + 24, top + 31, 0);
            else app_tile("music", x + 24, top + 31);
            ui_text(x + 100, top + 20, T("IN EVIDENZA", "FEATURED"), 0xc4b5fd, F_SMALL);
            ui_text(x + 100, top + 40, feat == CODE ? "Tiglio Code" : "Tiglio Music", 0xffffff, F_TITLE);
            ui_fit(x + 100, top + 74, feat == CODE ? T("Cartelle, completamento e un manuale completo.", "Folders, completion and a complete manual.")
                                                    : T("18 canzoni ufficiali e uno studio per comporre.", "18 official songs and a studio to make music."),
                   0xe9e5ff, F_BODY, bw - 250);
            ui_button(x + bw - 130, top + 42, 106, 34, installed(feat) ? T("Apri", "Open") : T("Ottieni", "Get"), 1,
                      (installed(feat) ? HIT_OPEN : HIT_GET) + feat);
        }
        top += 128;
    }
    ui_text(x, top + 6, T(cat_it[store_cat], cat_en[store_cat]), INK, F_TITLE);
    top += 44;
    for (i = 0; i < n; i++) {
        int row = rows[i], cw = (w->w - 204 - 12) / 2, app = row - SYSTEM_APPS;
        int cx = x + (i % 2) * (cw + 12), cy = top + i / 2 * 92, on = installed(row);
        int progress = row >= SYSTEM_APPS ? store_progress(app) : -1;
        gfx_round(cx, cy, cw, 82, 14, row == store_row ? 0x2bb583 : RULE, 255);
        gfx_round(cx + 2, cy + 2, cw - 4, 78, 12, ui_hover(cx, cy, cw, 82) ? SOFT : CARD, 255);
        ui_hit(cx, cy, cw, 82, HIT_CARD + row);
        if (row < SYSTEM_APPS) gfx_icon(row, cx + 14, cy + 13, 0);
        else app_tile(cat_apps[app].id, cx + 14, cy + 13);
        ui_fit(cx + 84, cy + 8, row_name(row), INK, F_BOLD, cw - 96);
        ui_fit(cx + 84, cy + 28, row_text(row), MUTED, F_SMALL, cw - 96);
        if (progress >= 0) {                            /* scaricamento in corso */
            char percent[8];
            str_num(percent, progress, 1);
            str_copy(percent + str_len(percent), "%", 2);
            ui_progress(cx + 84, cy + 58, 200, 8, progress * 10, RULE);
            ui_text(cx + 294, cy + 52, percent, MUTED, F_SMALL);
            continue;
        }
        ui_button(cx + 84, cy + 49, 90, 26, on ? T("Apri", "Open") : T("Ottieni", "Get"), on ? 1 : 0,
                  (on ? HIT_OPEN : HIT_GET) + row);
        if (row >= SYSTEM_APPS) {                       /* autore e peso veri */
            char info[48];
            str_copy(info, cat_apps[app].author, 20);
            str_copy(info + str_len(info), "  \267  ", 6);
            str_num(info + str_len(info), (cat_apps[app].size + 1023) / 1024, 1);
            str_copy(info + str_len(info), " KB", 4);
            ui_text(cx + 184, cy + 53, info, 0x9ca3af, F_SMALL);
        }
        if (on) {
            int tx = cx + cw - 38, ty = cy + 49;
            if (ui_hover(tx, ty, 26, 26)) gfx_round(tx, ty, 26, 26, 13, 0xfdecec, 255);
            gfx_glyph(G_TRASH, tx + 5, ty + 5, ui_hover(tx, ty, 26, 26) ? 0xc53030 : 0x9ca3af);
            ui_hit(tx, ty, 26, 26, HIT_REMOVE + row);
        }
    }
    if (!n) ui_text(x, top + 8, T("Niente da mostrare per ora.", "Nothing to show yet."), MUTED, F_BODY);
    gfx_clip_off();
    if (store_message()[0]) {
        gfx_round(x, y_window + height - 40, w->w - 204, 28, 14, 0x1b1f24, 235);
        ui_fit(x + 16, y_window + height - 36, store_message(), 0xffffff, F_SMALL, w->w - 240);
    }
}

/* ---------- finestre ---------- */

static void draw_header(int id, Window *w, int active)
{
    int dark = id == TERM || id == CODE || (dark_mode && id != WEB), cx = w->x + w->w - 38, i;
    u32 face = id == TERM ? 0x161a20 : id == CODE ? 0x181d23 : id == WEB ? 0xe8eaed : dark_mode ? 0x23272d : 0xf6f7f8;

    gfx_round(w->x, w->y, w->w, 2 * RADIUS + 4, RADIUS, face, 255);
    gfx_rect(w->x, w->y + RADIUS + 4, w->w, HEAD - RADIUS - 4, face);
    if (id != WEB) {
        const char *title = app_name(id);
        u32 ink = active ? (dark ? 0xe6e8eb : 0x1b1f24) : (dark ? 0x6b7280 : 0x9ca3af);
        int tw = ui_width(title, F_BOLD);
        if (id == NOTES && note_init && note.path[0]) {
            static char t[FS_NAME + 32];
            str_copy(t, fs_base(note.path), FS_NAME);
            str_copy(t + str_len(t), note.dirty ? " • " : " — ", 6);
            str_copy(t + str_len(t), title, 32);
            title = t;
            tw = ui_width(title, F_BOLD);
        }
        if (id < SCREEN) {
            gfx_icon(id, w->x + (w->w - tw) / 2 - 32, w->y + 8, 2);
            ui_text(w->x + (w->w - tw) / 2, w->y + 10, title, ink, F_BOLD);
        } else ui_center(w->x, w->y + 10, w->w, title, ink, F_BOLD);
    }
    if (id != WEB) gfx_rect(w->x, w->y + HEAD - 1, w->w, 1, dark ? 0x0c0f13 : RULE);
    {   /* chiudi: rosso, piu' acceso sotto il mouse */
        int hover = ui_hover(cx, w->y + 7, 26, 26);
        gfx_round(cx, w->y + 7, 26, 26, 13, hover ? 0xe5484d : (dark ? 0x3a2326 : 0xfbe3e4), 255);
        gfx_glyph(G_CLOSE, cx + 5, w->y + 12, hover ? 0xffffff : 0xe5484d);
        ui_hit(cx, w->y + 7, 26, 26, HIT_CLOSE);
    }
    for (i = 0; i < 2; i++) {                       /* ingrandisci e riduci */
        int bx = cx - 32 * (i + 1), by = w->y + 7, can = i == 1 || resizable(id);
        u32 ink = !can ? (dark ? 0x4b5563 : 0xc4c9d0) : dark ? 0xc9d1d9 : 0x4b5563;
        gfx_round(bx, by, 26, 26, 13, can && ui_hover(bx, by, 26, 26) ? (dark ? 0x3a4048 : 0xdfe2e6) : (dark ? 0x262c33 : 0xeceef0), 255);
        if (i == 0) {
            if (w->max) { gfx_rect(bx + 10, by + 7, 9, 1, ink); gfx_rect(bx + 18, by + 7, 1, 9, ink); }
            gfx_rect(bx + 7, by + 10, 9, 1, ink); gfx_rect(bx + 7, by + 18, 9, 1, ink);
            gfx_rect(bx + 7, by + 10, 1, 9, ink); gfx_rect(bx + 15, by + 10, 1, 9, ink);
        } else gfx_rect(bx + 8, by + 13, 10, 2, ink);
        if (can) ui_hit(bx, by, 26, 26, i ? HIT_MIN : HIT_MAX);
    }
}

static void draw_window(int id, int active)
{
    Window *w = &win[id];
    int i, j, x = w->x, y = w->y;
    u32 body = id == TERM ? 0x101318 : id == CODE ? 0x12161b : id == WEB || id == SCREEN ? 0xffffff : CARD;

    ui_hits_owner(id);
    gfx_shadow(x, y + 10, w->w, w->h - 4, RADIUS, active ? 36 : 20, active ? 140 : 80);
    gfx_round(x - 1, y - 1, w->w + 2, w->h + 2, RADIUS + 1, dark_mode || id == TERM || id == CODE ? 0x000000 : 0x1b1f24, active ? 60 : 40);
    gfx_round(x, y, w->w, w->h, RADIUS, body, 255);
    draw_header(id, w, active);
    y += HEAD;

    if (id == TERM) {
        for (i = 0; i < rows_used; i++) ui_text(x + 14, y + 10 + i * 19, screen[i], 0xd5dce6, F_MONO);
        ui_text(x + 14, y + 10 + rows_used * 19, "\xbb", 0x4ade80, F_MONO);
        ui_text(x + 32, y + 10 + rows_used * 19, line, 0xffffff, F_MONO);
        if (active && (ticks / 50) % 2 == 0)
            gfx_rect(x + 32 + ui_width(line, F_MONO), y + 11 + rows_used * 19, 8, 16, 0x4ade80);
        if (get_state == 1) {                       /* download in corso: byte veri */
            char kb[40];
            str_copy(kb, T("Scarico ", "Downloading "), 16);
            str_num(kb + str_len(kb), web_fetch_bytes() / 1024, 1);
            str_copy(kb + str_len(kb), " KB", 4);
            gfx_round(x + w->w - 190, w->y + w->h - 36, 176, 26, 13, 0x2d333b, 255);
            ui_text(x + w->w - 176, w->y + w->h - 32, kb, 0x4ade80, F_SMALL);
        }
    } else if (id == NOTES) {
        draw_notes(w, x, y);
    } else if (id == PAINT) {
        draw_paint(w, x, y);
    } else if (id == FILES) {
        draw_files(w, x, y);
    } else if (id == SCREEN && prog_color) {
        gfx_copy(x, y, APP_W, APP_H, app_screen);
    } else if (id == SCREEN) {
        for (j = 0; j < CH; j++)
            for (i = 0; i < CW; i++)
                gfx_rect(x + 8 + i * CELL, y + j * CELL, CELL, CELL, palette[prog_front[j][i]]);
    } else if (id == CODE) {
        code_draw(x, y, w->w, w->h - HEAD, &prog_front[0][0], palette);
    } else if (id == STORE) {
        draw_store(w, x, y);
    } else if (id == WEB) {
        web_draw(x, w->y, w->w, w->h);
    } else if (id == SETTINGS) {
        settings_draw(w, x, y);
    } else {
        draw_about(w, x, y);
    }
    if (dlg.open && dlg.owner == id) dlg_draw(w);
}

/* ---------- desktop, barra e dock ---------- */

static void draw_desktop(void)
{
    int n, item;
    ui_hits_owner(DESK);
    if (!show_icons) return;
    for (n = 0; (item = desktop_item(n)) != -1; n++) {
        int cx = 18 + n / 6 * 96, cy = TOPBAR + 14 + n % 6 * 104;
        const AppEntry *e = item >= 1000 ? apps_entry(item - 1000) : 0;
        int k = e ? store_find(e->name) : -1;
        const char *name = item == -2 ? "Tiglio Store" : !e ? row_name(item) : k >= 0 ? T(cat_apps[k].name_it, cat_apps[k].name_en) : e->name;
        if (ui_hover(cx, cy, 88, 98)) gfx_round(cx, cy, 88, 98, 14, 0xffffff, 38);
        gfx_shadow(cx + 18, cy + 8, 52, 52, 14, 10, 70);
        if (e) app_tile(e->name, cx + 16, cy + 4);
        else gfx_icon(item == -2 ? STORE : item, cx + 16, cy + 4, 0);
        if (ui_width(name, F_SMALL) > 86 && url_starts(name, "Tiglio ")) {     /* "Tiglio" sopra, il nome sotto */
            ui_center(cx + 1, cy + 63, 88, "Tiglio", 0x000000, F_SMALL);
            ui_center(cx, cy + 62, 88, "Tiglio", 0xdbe4ee, F_SMALL);
            ui_center(cx + 1, cy + 79, 88, name + 7, 0x000000, F_SMALL);
            ui_center(cx, cy + 78, 88, name + 7, 0xffffff, F_SMALL);
        } else {
            ui_center(cx + 1, cy + 63, 88, name, 0x000000, F_SMALL);
            ui_center(cx, cy + 62, 88, name, 0xffffff, F_SMALL);
        }
        ui_hit(cx, cy, 88, 98, HIT_DESK + n);
    }
}

static void date_label(char *out)
{
    static const char *const it_d[7] = {"sab", "dom", "lun", "mar", "mer", "gio", "ven"};
    static const char *const en_d[7] = {"Sat", "Sun", "Mon", "Tue", "Wed", "Thu", "Fri"};
    static const char *const it_m[12] = {"gen", "feb", "mar", "apr", "mag", "giu", "lug", "ago", "set", "ott", "nov", "dic"};
    static const char *const en_m[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    u32 now = clock_now();
    int y, m, d, h, mi;
    if (!now) { out[0] = 0; return; }
    clock_parts(now, &y, &m, &d, &h, &mi);
    str_copy(out, T(it_d[now / 86400 % 7], en_d[now / 86400 % 7]), 8);     /* il 1/1/2000 era sabato */
    str_copy(out + str_len(out), " ", 2);
    str_num(out + str_len(out), (u64)d, 1);
    str_copy(out + str_len(out), " ", 2);
    str_copy(out + str_len(out), T(it_m[m - 1], en_m[m - 1]), 8);
}

static void draw_bars(void)
{
    char t[8], date[24];
    int i, count = 0, x, y = screen_h - 74, width, top = order[APPS - 1];

    ui_hits_owner(DESK);
    gfx_rect(0, 0, screen_w, TOPBAR, 0x05080c);
    gfx_round(0, 0, screen_w, TOPBAR, 0, 0x05080c, 0);
    gfx_rect(0, TOPBAR - 1, screen_w, 1, 0x1f2a2e);
    if (power_menu || ui_hover(4, 2, 104, 26)) gfx_round(4, 2, 104, 26, 9, 0xffffff, 34);
    gfx_logo(10, 3, 24);
    x = 42 + ui_text(42, 5, "Tiglio", 0xffffff, F_BOLD);
    ui_hit(4, 2, 104, 26, HIT_POWER);
    if (win[top].open && !win[top].min) ui_text(x + 22, 5, app_name(top), 0xc9d4dd, F_BODY);
    clock_text(t);
    date_label(date);
    x = screen_w - 16 - ui_width(t, F_BOLD);
    ui_text(x, 5, t, 0xffffff, F_BOLD);
    if (date[0]) { x -= 10 + ui_width(date, F_BODY); ui_text(x, 5, date, 0xc9d4dd, F_BODY); }
    x -= 36;
    if (notice_panel || ui_hover(x - 6, 2, 28, 26)) gfx_round(x - 6, 2, 28, 26, 9, 0xffffff, 34);
    draw_bell(x, 6, 0xffffff);
    if (unread) gfx_round(x + 11, 4, 8, 8, 4, 0xef4444, 255);
    ui_hit(x - 6, 2, 28, 26, HIT_BELL);
    x -= 30;
    gfx_round(x, 11, 8, 8, 4, net_ip() ? 0x4ade80 : 0x9ca3af, 255);
    x -= 8 + ui_width(net_ip() ? "Online" : T("Senza rete", "Offline"), F_SMALL);
    ui_text(x, 6, net_ip() ? "Online" : T("Senza rete", "Offline"), 0xc9d4dd, F_SMALL);
    if (update_state_text()[0]) {                           /* aggiornamento in corso */
        const char *u = update_state_text();
        int uw = ui_width(u, F_SMALL) + 80;
        x -= uw + 14;
        gfx_round(x, 5, uw, 20, 10, 0xffffff, 26);
        ui_text(x + 10, 6, u, 0xe8c872, F_SMALL);
        ui_progress(x + uw - 60, 12, 50, 6, update_progress(), 0x2a3331);
    }

    /* dock di vetro */
    for (i = 0; i < ICONS; i++) if (!(removed & (1 << i))) count++;
    width = count * 58 + 16;
    x = (screen_w - width) / 2;
    gfx_shadow(x, y + 6, width, 66, 22, 22, 70);
    gfx_round(x - 1, y - 1, width + 2, 68, 23, 0xffffff, 40);
    gfx_round(x, y, width, 66, 22, 0x0b1417, 150);
    gfx_round(x + 1, y + 1, width - 2, 32, 21, 0xffffff, 14);
    x += 14;
    for (i = 0; i < ICONS; i++)
        if (!(removed & (1 << i))) {
            int hover = ui_hover(x - 7, y, 58, 66);
            if (hover) gfx_glow(x + 22, y + 30, 36, 0xffffff, 40);
            gfx_icon(i, x, hover ? y + 3 : y + 9, 1);
            if (win[i].open) gfx_round(x + (win[i].min ? 20 : 17), y + 58, win[i].min ? 4 : 10, 4, 2, win[i].min ? 0x9ca3af : 0xffffff, 255);
            if (hover) {
                const char *name = app_name(i);
                int w = ui_width(name, F_SMALL) + 24;
                gfx_shadow(x + 22 - w / 2, y - 38, w, 28, 10, 10, 60);
                gfx_round(x + 22 - w / 2, y - 38, w, 28, 10, 0x111318, 235);
                ui_text(x + 34 - w / 2, y - 33, name, 0xffffff, F_SMALL);
            }
            ui_hit(x - 7, y, 58, 66, HIT_APP + i);
            x += 58;
        }
}

/* ---------- primo avvio ---------- */

static void draw_setup(void)
{
    static const char *const hint_it[4] = {"", "", "", ""};
    int i, x = screen_w / 2 - 260, n = setup_choices();
    const char *title = setup_step == 1 ? "Choose your language \xb7 Scegli la lingua" :
                        setup_step == 2 ? T("La tua tastiera", "Your keyboard") :
                        setup_step == 3 ? T("Il puntatore", "Your pointer") : T("Lo sfondo", "Your wallpaper");
    (void)hint_it;
    ui_hits_owner(DESK);
    gfx_shadow(x, 114, 520, 580, 26, 40, 130);
    gfx_round(x, 100, 520, 580, 26, 0xffffff, 255);
    gfx_logo(screen_w / 2 - 32, 120, 64);
    ui_center(x, 194, 520, T("Benvenuto in Tiglio OS", "Welcome to Tiglio OS"), INK, F_HERO);
    ui_center(x, 250, 520, title, MUTED, F_BODY);
    for (i = 0; i < n; i++) {
        int by = 290 + i * 64, on = i == setup_current();
        gfx_round(x + 40, by, 440, 54, 16, on ? ACCENT : ui_hover(x + 40, by, 440, 54) ? 0xc9d1cd : RULE, 255);
        gfx_round(x + 42, by + 2, 436, 50, 14, on ? 0xeaf7f1 : 0xffffff, 255);
        ui_text(x + 62, by + 16, setup_label(i), INK, on ? F_BOLD : F_BODY);
        gfx_round(x + 440, by + 17, 20, 20, 10, on ? ACCENT : RULE, 255);
        if (on) gfx_round(x + 446, by + 23, 8, 8, 4, 0xffffff, 255);
        ui_hit(x + 40, by, 440, 54, HIT_CHOICE + i);
    }
    for (i = 0; i < 4; i++)
        gfx_round(screen_w / 2 - 34 + i * 20, 566, 8, 8, 4, i + 1 == setup_step ? ACCENT : 0xd1d5db, 255);
    ui_button(screen_w / 2 - 110, 592, 220, 46, setup_step == 4 ? T("Inizia", "Start") : T("Continua", "Continue"), 0, HIT_NEXT);
    ui_center(x, 648, 520, T("Numeri o mouse per scegliere, Invio per continuare",
                             "Numbers or mouse to choose, Enter to continue"), MUTED, F_SMALL);
}

static void draw(void)
{
    int i;
    ui_hits_reset();
    gfx_clip_off();
    gfx_wallpaper(wallpaper);
    if (locked) draw_lock();
    else if (setup_step) draw_setup();
    else {
        draw_desktop();
        for (i = 0; i < APPS; i++)
            if (win[order[i]].open && !win[order[i]].min) draw_window(order[i], i == APPS - 1);
        draw_bars();
        draw_toasts();
        if (notice_panel) draw_notice_panel();
        if (power_menu) draw_power_menu();
    }
    gfx_pointer(cursor_style, mouse_x, mouse_y);
    gfx_flip();
}

/* ---------- mouse ---------- */

static Editor *drag_editor;         /* selezione col mouse in corso */

static void window_click(int id, int code)
{
    Window *w = &win[id];
    if (code == HIT_MAX) toggle_max(id);
    else if (code == HIT_MIN) minimize(id);
    else if (code == HIT_CLOSE) {
        if (id == SCREEN) stop_program();
        if (id == CODE) { code_stop(); code_commit(); }
        if (id == NOTES) note_commit();
        close_window(id);
    } else if (dlg.open && dlg.owner == id) {
        dlg_click(code);
    } else if (id == FILES) {
        files_click(code);
    } else if (id == SETTINGS) {
        if (code >= HIT_ROW) settings_click(settings_section, code - HIT_ROW);
        else if (code >= HIT_SEC) settings_section = code - HIT_SEC;
    } else if (id == NOTES) {
        if (code == HIT_EDITOR) { note_ready(); ed_click(&note, mouse_x - note.text_x, mouse_y - note.text_y, 0); drag_editor = &note; }
        else note_command(code);
    } else if (id == PAINT) {
        if (code != HIT_P_CANVAS) paint_command(code);
    } else if (id == CODE) {
        if (code_click(code, mouse_x, mouse_y)) drag_editor = code_editor_ptr();
    } else if (id == WEB) {
        web_click(code, mouse_x);
    } else if (id == STORE) {
        if (code == HIT_REFRESH) store_refresh();
        else if (code >= HIT_CAT) { store_cat = code - HIT_CAT; store_scroll = 0; store_follow = 0; }
        else if (code >= HIT_CARD) store_row = code - HIT_CARD;
        else if (code >= HIT_REMOVE) { store_row = code - HIT_REMOVE; toggle_install(store_row); }
        else if (code >= HIT_OPEN) { store_row = code - HIT_OPEN; open_app(store_row); }
        else if (code >= HIT_GET) { store_row = code - HIT_GET; toggle_install(store_row); }
    }
}

static void mouse_update(void)
{
    static int was_down, drag = -1, dx, dy;
    int down = mouse_buttons & 1, i, code, turn = mouse_wheel;

    mouse_wheel = 0;
    if (turn && !setup_step) {
        int top = order[APPS - 1];
        if (win[top].open && top == STORE) store_scroll += turn * 60;
        else if (win[top].open && top == WEB) web_scroll(turn * 3);
        else if (win[top].open && dlg.open && dlg.owner == top) dlg.scroll += turn;
        else if (win[top].open && top == NOTES) { note_ready(); ed_scroll(&note, turn * 3); }
        else if (win[top].open && top == CODE && code_editor_ptr()) ed_scroll(code_editor_ptr(), turn * 3);
        else if (win[top].open && top == CODE) code_manual_scroll(turn * 60);
        else if (win[top].open && top == FILES) { fscroll += turn * 2; if (fscroll < 0) fscroll = 0; }
    }
    if (down && !was_down && locked) { locked = 0; was_down = down; return; }
    if (down && !was_down && !setup_step) {           /* barra in alto, notifiche e menu */
        code = ui_hit_at(DESK, mouse_x, mouse_y);
        if (code == HIT_POWER) { power_menu = !power_menu; notice_panel = 0; was_down = down; return; }
        if (code >= HIT_PMENU && code < HIT_PMENU + 3) { power_action(code - HIT_PMENU); was_down = down; return; }
        if (code == HIT_BELL) { notice_panel = !notice_panel; unread = 0; power_menu = 0; was_down = down; return; }
        if (code == HIT_CLEAR) { notice_count = 0; was_down = down; return; }
        if (code == HIT_DND) { dnd = !dnd; save_settings(); was_down = down; return; }
        if (code == HIT_BELL + 1000) { was_down = down; return; }
        if (power_menu || notice_panel) { power_menu = notice_panel = 0; was_down = down; return; }
    }
    if (down && !was_down) {
        if (setup_step) {
            code = ui_hit_at(DESK, mouse_x, mouse_y);
            if (code == HIT_NEXT) setup_next();
            else if (code >= HIT_CHOICE) setup_choose(code - HIT_CHOICE);
        } else if (mouse_y >= screen_h - 70 && (code = ui_hit_at(DESK, mouse_x, mouse_y)) >= HIT_APP && code < HIT_DESK) {
            bring_front(code - HIT_APP);
        } else {
            int hit = 0;
            for (i = APPS - 1; i >= 0; i--) {
                Window *w = &win[order[i]];
                int id = order[i];
                if (!w->open || w->min || !inside(w->x, w->y, w->w, w->h)) continue;
                hit = 1;
                bring_front(id);
                code = ui_hit_at(id, mouse_x, mouse_y);
                if (code) window_click(id, code);
                else if (mouse_y < w->y + HEAD) {
                    static u64 last_click;
                    static int last_id = -1;
                    if (last_id == id && ticks - last_click < 40) { toggle_max(id); last_id = -1; }     /* doppio clic */
                    else {
                        last_id = id;
                        last_click = ticks;
                        if (!w->max) { drag = id; dx = mouse_x - w->x; dy = mouse_y - w->y; }
                    }
                }
                break;
            }
            if (!hit && (code = ui_hit_at(DESK, mouse_x, mouse_y)) >= HIT_DESK) {
                int item = desktop_item(code - HIT_DESK);
                if (item == -2) bring_front(STORE);
                else if (item >= 1000) open_installed(item - 1000);
                else if (item >= 0) open_app(item);
            }
        }
    }
    if (!down) { drag = -1; drag_editor = 0; }
    if (drag_editor && down && was_down) { ed_click(drag_editor, mouse_x - drag_editor->text_x, mouse_y - drag_editor->text_y, 1); app_dirty = 1; }
    if (order[APPS - 1] == PAINT && win[PAINT].open && !win[PAINT].min && !dlg.open && (down || was_down) && drag < 0) paint_mouse(down, was_down);
    if (drag >= 0) {
        win[drag].x = mouse_x - dx;
        win[drag].y = mouse_y - dy;
        if (win[drag].y < TOPBAR) win[drag].y = TOPBAR;
    }
    was_down = down;
}
