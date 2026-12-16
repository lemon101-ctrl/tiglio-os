/* Le app di sistema: Tiglio File, Tiglio Note, Tiglio Disegno, Tiglio Info e la
   finestra comune per aprire e salvare. Incluso da ui.inc. SPDX-License-Identifier: MIT */

enum { HIT_DLG_ROW = 5000, HIT_DLG_OK = 5900, HIT_DLG_CANCEL, HIT_DLG_UP, HIT_DLG_NEWDIR, HIT_DLG_NAME, HIT_DLG_PLACE = 5920,
       HIT_F_ROW = 2000, HIT_F_PLACE = 3000, HIT_F_BACK = 3050, HIT_F_UP, HIT_F_NEWDIR, HIT_F_NEWFILE, HIT_F_OPEN,
       HIT_F_RUN, HIT_F_RENAME, HIT_F_COPY, HIT_F_CUT, HIT_F_PASTE, HIT_F_DELETE, HIT_F_CRUMB = 3080, HIT_F_SEARCH = 3099,
       HIT_N_NEW = 3200, HIT_N_OPEN, HIT_N_SAVE, HIT_N_SAVEAS, HIT_EDITOR = 4000,
       HIT_P_TOOL = 3300, HIT_P_COLOR = 3320, HIT_P_SIZE = 3340, HIT_P_NEW = 3350, HIT_P_OPEN, HIT_P_SAVE, HIT_P_UNDO, HIT_P_CANVAS };

#define PANEL  (dark_mode ? 0x1d2126u : 0xf6f7f8u)
#define SIDE   (dark_mode ? 0x1a1e23u : 0xf8f9fau)
#define PICK   (dark_mode ? 0x1f3a2fu : 0xdff3eau)
#define PICKFG (dark_mode ? 0x6ee7b7u : 0x0f6b47u)
#define ROWSEL (dark_mode ? 0x1c3329u : 0xe7f6efu)

/* nome mostrato delle cartelle di sistema */
static const char *folder_label(const char *name)
{
    static const char *const it[6] = {"Documenti", "Immagini", "Musica", "Progetti", "Download", "Sistema"};
    static const char *const en[6] = {"Documents", "Pictures", "Music", "Projects", "Downloads", "System"};
    int i;
    for (i = 0; i < 6; i++) if (str_eq(name, it[i])) return T(it[i], en[i]);
    return name;
}

static int ext_is(const char *name, const char *ext) { return ends_with(name, ext); }
static int is_image(const char *n) { return ext_is(n, ".png") || ext_is(n, ".jpg") || ext_is(n, ".jpeg") || ext_is(n, ".bmp") || ext_is(n, ".gif"); }

static const char *file_kind(const File *f)
{
    const char *n = f->name;
    if (f->dir) return T("Cartella", "Folder");
    if (ext_is(n, ".txt") || ext_is(n, ".md")) return T("Testo", "Text");
    if (ext_is(n, ".semi")) return T("Codice Semi", "Semi code");
    if (ext_is(n, ".tig")) return T("Programma", "Program");
    if (is_image(n)) return T("Immagine", "Image");
    if (ext_is(n, ".tmu")) return T("Musica", "Music");
    if (ext_is(n, ".cfg")) return T("Impostazioni", "Settings");
    if (ext_is(n, ".dat")) return T("Dati di un'app", "App data");
    if (ext_is(n, ".html") || ext_is(n, ".htm")) return T("Pagina web", "Web page");
    if (ext_is(n, ".js")) return "JavaScript";
    return "File";
}

/* icona piccola di un file: quadrato colorato con un simbolo */
static void file_icon(const File *f, int x, int y, int size)
{
    u32 c = 0x64748b;
    int g = G_FILE;
    const char *n = f->name;
    if (f->dir) { c = 0xe0a526; g = G_FOLDER; }
    else if (ext_is(n, ".semi")) { c = 0x7c3aed; g = G_PLAY; }
    else if (ext_is(n, ".tig")) { c = 0x0f766e; g = G_PLAY; }
    else if (is_image(n)) { c = 0xdb2777; g = G_BRUSH; }
    else if (ext_is(n, ".tmu")) { c = 0x6d28d9; g = G_FILE; }
    else if (ext_is(n, ".txt") || ext_is(n, ".md")) { c = 0x2563eb; g = G_FILE; }
    else if (ext_is(n, ".cfg") || ext_is(n, ".dat")) { c = 0x6b7280; g = G_GEAR; }
    gfx_round(x, y, size, size, size / 4, c, 255);
    gfx_glyph(g, x + (size - 16) / 2, y + (size - 16) / 2, 0xffffff);
}

static void size_text(char *out, u64 bytes)
{
    if (bytes < 1024) { str_num(out, bytes, 1); str_copy(out + str_len(out), " byte", 6); }
    else if (bytes < 1024 * 1024) { str_num(out, (bytes + 1023) / 1024, 1); str_copy(out + str_len(out), " KB", 4); }
    else {
        str_num(out, bytes / (1024 * 1024), 1);
        str_copy(out + str_len(out), ",", 2);
        str_num(out + str_len(out), bytes % (1024 * 1024) * 10 / (1024 * 1024), 1);
        str_copy(out + str_len(out), " MB", 4);
    }
}

static void date_text(char *out, u32 t)
{
    int y, m, d, h, mi;
    if (!t) { str_copy(out, "\342\200\224", 4); return; }
    clock_parts(t, &y, &m, &d, &h, &mi);
    str_num(out, (u64)d, 2); out[2] = '/';
    str_num(out + 3, (u64)m, 2); out[5] = '/';
    str_num(out + 6, (u64)y, 4); out[10] = ' ';
    str_num(out + 11, (u64)h, 2); out[13] = ':';
    str_num(out + 14, (u64)mi, 2);
}

static void join_path(char *out, const char *dir, const char *name)
{
    str_copy(out, dir, FS_NAME);
    if (dir[0]) str_copy(out + str_len(out), "/", 2);
    str_copy(out + str_len(out), name, FS_NAME - str_len(out));
}

static void parent_of(char *dir)
{
    int i = str_len(dir);
    while (i > 0 && dir[i - 1] != '/') i--;
    dir[i > 0 ? i - 1 : 0] = 0;
}

/* nome libero: "nome (2).txt" se "nome.txt" c'e' gia' */
static void free_name(char *path)
{
    char base[FS_NAME], ext[16], try_name[FS_NAME];
    int n, dot = str_len(path), k;
    if (!fs_find(path)) return;
    for (k = dot - 1; k > 0 && path[k] != '/' && path[k] != '.'; k--) ;
    if (k > 0 && path[k] == '.') dot = k;
    str_copy(base, path, dot + 1 < FS_NAME ? dot + 1 : FS_NAME);
    str_copy(ext, path + dot, 16);
    for (n = 2; n < 100; n++) {
        str_copy(try_name, base, FS_NAME);
        str_copy(try_name + str_len(try_name), " (", 3);
        str_num(try_name + str_len(try_name), (u64)n, 1);
        str_copy(try_name + str_len(try_name), ")", 2);
        str_copy(try_name + str_len(try_name), ext, FS_NAME - str_len(try_name));
        if (!fs_find(try_name)) { str_copy(path, try_name, FS_NAME); return; }
    }
}

/* una riga di testo che si scrive (nomi dei file, ricerca) */
static int line_edit(char *buf, int max, int type, char c)
{
    int n = str_len(buf);
    if (type != EV_KEY) return 0;
    if (c == '\b') { if (n) buf[n - 1] = 0; return 1; }
    if (c == '\n' || c == '/' || c == '\\' || (u8)c < 32 || n >= max - 1) return 0;
    buf[n] = c;
    buf[n + 1] = 0;
    return 1;
}

static void text_field(int x, int y, int w, int h, const char *text, const char *hint, int focused, int code)
{
    gfx_round(x, y, w, h, 9, focused ? ACCENT : RULE, 255);
    gfx_round(x + 1, y + 1, w - 2, h - 2, 8, CARD, 255);
    if (text[0]) ui_fit(x + 12, y + (h - 18) / 2, text, INK, F_BODY, w - 24);
    else ui_fit(x + 12, y + (h - 18) / 2, hint, MUTED, F_BODY, w - 24);
    if (focused && (ticks / 50) % 2 == 0) {
        int tw = ui_width(text, F_BODY);
        if (tw > w - 24) tw = w - 24;
        gfx_rect(x + 12 + tw + 1, y + 8, 2, h - 16, ACCENT);
    }
    if (code) ui_hit(x, y, w, h, code);
}

static void tool_button(int x, int y, int w, int glyph, const char *label, int code, int primary)
{
    int hover = ui_hover(x, y, w, 32);
    u32 face = primary ? (hover ? 0x1ea372 : 0x178a5e) : hover ? (dark_mode ? 0x343a42 : 0xe6e9ec) : (dark_mode ? 0x2a2f36 : 0xffffff);
    u32 ink = primary ? 0xffffff : INK;
    if (!primary) gfx_round(x - 1, y - 1, w + 2, 34, 9, RULE, 255);
    gfx_round(x, y, w, 32, 8, face, 255);
    if (label && label[0]) {
        int tw = ui_width(label, F_BOLD) + (glyph >= 0 ? 24 : 0), sx = x + (w - tw) / 2;
        if (glyph >= 0) { gfx_glyph(glyph, sx, y + 8, ink); sx += 24; }
        ui_text(sx, y + 6, label, ink, F_BOLD);
    } else if (glyph >= 0) gfx_glyph(glyph, x + (w - 16) / 2, y + 8, ink);
    ui_hit(x, y, w, 32, code);
}

/* ================= finestra Apri / Salva ================= */

typedef struct {
    int open, owner, save, fresh;
    char dir[FS_NAME], name[FS_NAME];
    const char *ext;
    int sel, scroll, rows[FS_FILES], count;
    void (*done)(const char *path);
} FileDialog;
static FileDialog dlg;

static int dlg_filter(const File *f)
{
    if (f->dir) return 1;
    if (!dlg.ext || !dlg.ext[0]) return 1;
    if (str_eq(dlg.ext, "image")) return is_image(f->name);
    return ends_with(f->name, dlg.ext);
}

static void dlg_refresh(void)
{
    static int all[FS_FILES];
    int n = fs_list(dlg.dir, all, FS_FILES), i;
    dlg.count = 0;
    for (i = 0; i < n; i++) if (dlg_filter(&fs[all[i]])) dlg.rows[dlg.count++] = all[i];
    if (dlg.sel >= dlg.count) dlg.sel = dlg.count - 1;
}

static void dlg_show(int owner, int save, const char *dir, const char *name, const char *ext, void (*done)(const char *))
{
    memset(&dlg, 0, sizeof(dlg));
    dlg.open = 1;
    dlg.owner = owner;
    dlg.save = save;
    dlg.ext = ext;
    dlg.done = done;
    dlg.sel = save ? -1 : 0;
    str_copy(dlg.dir, fs_v2 ? dir : "", FS_NAME);
    if (fs_v2 && dlg.dir[0] && !fs_find(dlg.dir)) fs_mkdir(dlg.dir);
    str_copy(dlg.name, name ? name : "", FS_NAME);
    dlg.fresh = dlg.name[0] != 0;               /* il primo tasto sostituisce il nome proposto */
    dlg_refresh();
}

static void dlg_enter(int i)
{
    File *f;
    if (i < 0 || i >= dlg.count) return;
    f = &fs[dlg.rows[i]];
    if (f->dir) {
        str_copy(dlg.dir, f->name, FS_NAME);
        dlg.sel = dlg.save ? -1 : 0;
        dlg.scroll = 0;
        dlg_refresh();
        return;
    }
    if (dlg.save) { str_copy(dlg.name, fs_base(f->name), FS_NAME); return; }
    dlg.open = 0;
    dlg.done(f->name);
}

static void dlg_confirm(void)
{
    char path[FS_NAME];
    if (!dlg.save) { dlg_enter(dlg.sel); return; }
    if (!dlg.name[0]) return;
    if (dlg.ext && dlg.ext[0] == '.' && !ends_with(dlg.name, dlg.ext) && str_len(dlg.name) + str_len(dlg.ext) < FS_NAME - 1)
        str_copy(dlg.name + str_len(dlg.name), dlg.ext, 16);
    join_path(path, dlg.dir, dlg.name);
    dlg.open = 0;
    dlg.done(path);
}

static void dlg_key(int type, char c)
{
    if (type == EV_ESC) { dlg.open = 0; return; }
    if (type == EV_UP && dlg.sel > 0) dlg.sel--;
    else if (type == EV_DOWN && dlg.sel < dlg.count - 1) dlg.sel++;
    else if (type == EV_KEY && c == '\n') {
        if (dlg.sel >= 0 && dlg.sel < dlg.count && fs[dlg.rows[dlg.sel]].dir) dlg_enter(dlg.sel);
        else dlg_confirm();
    } else if (dlg.save) {
        if (dlg.fresh == 1 && type == EV_KEY) {     /* si tiene l'estensione */
            char ext[16];
            int k = str_len(dlg.name);
            while (k > 0 && dlg.name[k - 1] != '.') k--;
            str_copy(ext, k > 0 ? dlg.name + k - 1 : "", 16);
            dlg.name[0] = 0;
            if (c != '\b') line_edit(dlg.name, FS_NAME - 20, type, c);
            str_copy(dlg.name + str_len(dlg.name), ext, 16);
            dlg.fresh = 2;
        } else if (dlg.fresh == 2 && type == EV_KEY) {  /* si scrive prima dell'estensione */
            char ext[16];
            int k = str_len(dlg.name);
            while (k > 0 && dlg.name[k - 1] != '.') k--;
            if (k > 1) {
                str_copy(ext, dlg.name + k - 1, 16);
                dlg.name[k - 1] = 0;
                line_edit(dlg.name, FS_NAME - 20, type, c);
                str_copy(dlg.name + str_len(dlg.name), ext, 16);
            } else line_edit(dlg.name, FS_NAME - 20, type, c);
        } else line_edit(dlg.name, FS_NAME - 20, type, c);
        dlg.fresh = dlg.fresh ? 2 : 0;
    }
    else if (type == EV_KEY && c == '\b' && dlg.dir[0]) { parent_of(dlg.dir); dlg.sel = 0; dlg_refresh(); }
    if (dlg.sel >= 0 && dlg.sel < dlg.scroll) dlg.scroll = dlg.sel;
    if (dlg.sel >= dlg.scroll + 8) dlg.scroll = dlg.sel - 7;
}

static void dlg_click(int code)
{
    static u64 last_at;
    static int last_row = -1;
    if (code == HIT_DLG_CANCEL) dlg.open = 0;
    else if (code == HIT_DLG_OK) dlg_confirm();
    else if (code == HIT_DLG_UP && dlg.dir[0]) { parent_of(dlg.dir); dlg.sel = dlg.save ? -1 : 0; dlg.scroll = 0; dlg_refresh(); }
    else if (code == HIT_DLG_NEWDIR) {
        char path[FS_NAME];
        join_path(path, dlg.dir, T("Nuova cartella", "New folder"));
        free_name(path);
        if (fs_mkdir(path)) { data_dirty = 1; dlg_refresh(); }
    } else if (code >= HIT_DLG_PLACE && code < HIT_DLG_PLACE + 7) {
        static const char *const places[7] = {"", "Documenti", "Immagini", "Musica", "Progetti", "Download", "Sistema"};
        str_copy(dlg.dir, places[code - HIT_DLG_PLACE], FS_NAME);
        dlg.sel = dlg.save ? -1 : 0;
        dlg.scroll = 0;
        dlg_refresh();
    } else if (code >= HIT_DLG_ROW && code < HIT_DLG_ROW + 800) {
        int row = code - HIT_DLG_ROW;
        if (row == last_row && ticks - last_at < 40) { dlg_enter(row); last_row = -1; return; }
        dlg.sel = row;
        if (dlg.save && row < dlg.count && !fs[dlg.rows[row]].dir) { str_copy(dlg.name, fs_base(fs[dlg.rows[row]].name), FS_NAME); dlg.fresh = 0; }
        last_row = row;
        last_at = ticks;
    }
}

static void dlg_draw(Window *w)
{
    int x, y, dw = 560, dh = 420, i, lx, ly;
    char crumb[FS_NAME + 8];
    gfx_round(w->x, w->y + HEAD, w->w, w->h - HEAD, 0, 0x000000, 90);
    if (dw > w->w - 40) dw = w->w - 40;
    if (dh > w->h - HEAD - 20) dh = w->h - HEAD - 20;
    x = w->x + (w->w - dw) / 2;
    y = w->y + HEAD + (w->h - HEAD - dh) / 2;
    gfx_shadow(x, y + 6, dw, dh, 16, 28, 110);
    gfx_round(x, y, dw, dh, 16, CARD, 255);
    ui_hit(x, y, dw, dh, HIT_DLG_ROW + 900);              /* i clic restano nella finestra */
    ui_text(x + 22, y + 18, dlg.save ? T("Salva come", "Save as") : T("Apri un file", "Open a file"), INK, F_TITLE);

    /* luoghi */
    lx = x + 14; ly = y + 60;
    if (fs_v2) {
        static const char *const places[7] = {"", "Documenti", "Immagini", "Musica", "Progetti", "Download", "Sistema"};
        for (i = 0; i < 6; i++) {
            int on = str_eq(dlg.dir, places[i]), ry = ly + i * 34;
            if (on || ui_hover(lx, ry, 130, 30)) gfx_round(lx, ry, 130, 30, 8, on ? PICK : SOFT, 255);
            gfx_glyph(i ? G_FOLDER : G_HOME, lx + 10, ry + 7, on ? PICKFG : MUTED);
            ui_fit(lx + 34, ry + 5, i ? folder_label(places[i]) : "Home", on ? PICKFG : INK, on ? F_BOLD : F_BODY, 90);
            ui_hit(lx, ry, 130, 30, HIT_DLG_PLACE + i);
        }
    }
    /* percorso e elenco */
    lx = x + (fs_v2 ? 156 : 18);
    {
        int lw = x + dw - 18 - lx, rows_h = dh - 60 - 30 - (dlg.save ? 70 : 0) - 82, shown = rows_h / 34;
        str_copy(crumb, "Home", 6);
        if (dlg.dir[0]) { str_copy(crumb + 4, " \342\200\272 ", 6); str_copy(crumb + str_len(crumb), dlg.dir, FS_NAME); }
        if (dlg.dir[0]) {
            if (ui_hover(lx, ly - 2, 28, 26)) gfx_round(lx, ly - 2, 28, 26, 8, SOFT, 255);
            gfx_glyph(G_BACK, lx + 6, ly + 3, INK);
            ui_hit(lx, ly - 2, 28, 26, HIT_DLG_UP);
        }
        ui_fit(lx + 34, ly, crumb, MUTED, F_SMALL, lw - 150);
        if (fs_v2) {
            gfx_glyph(G_PLUS, x + dw - 130, ly + 3, ACCENT);
            ui_text(x + dw - 110, ly, T("Cartella", "Folder"), ACCENT, F_SMALL);
            ui_hit(x + dw - 136, ly - 4, 118, 26, HIT_DLG_NEWDIR);
        }
        ly += 30;
        gfx_round(lx, ly, lw, rows_h, 10, RULE, 255);
        gfx_round(lx + 1, ly + 1, lw - 2, rows_h - 2, 9, CARD, 255);
        if (dlg.scroll > dlg.count - shown) dlg.scroll = dlg.count - shown;
        if (dlg.scroll < 0) dlg.scroll = 0;
        gfx_clip(lx + 2, ly + 2, lw - 4, rows_h - 4);
        for (i = 0; i < shown && dlg.scroll + i < dlg.count; i++) {
            int k = dlg.scroll + i, ry = ly + 4 + i * 34;
            File *f = &fs[dlg.rows[k]];
            if (k == dlg.sel) gfx_round(lx + 4, ry, lw - 8, 32, 7, ROWSEL, 255);
            else if (ui_hover(lx + 4, ry, lw - 8, 32)) gfx_round(lx + 4, ry, lw - 8, 32, 7, SOFT, 255);
            file_icon(f, lx + 12, ry + 4, 24);
            ui_fit(lx + 46, ry + 6, f->dir ? folder_label(fs_base(f->name)) : fs_base(f->name), INK, F_BODY, lw - 150);
            if (!f->dir) { char sz[24]; size_text(sz, (u64)f->len); ui_text(lx + lw - 16 - ui_width(sz, F_SMALL), ry + 8, sz, MUTED, F_SMALL); }
            ui_hit(lx + 4, ry, lw - 8, 32, HIT_DLG_ROW + k);
        }
        if (!dlg.count) ui_text(lx + 16, ly + 14, T("Cartella vuota", "Empty folder"), MUTED, F_BODY);
        gfx_clip_off();
        ly += rows_h + 12;
        if (dlg.save) {
            ui_text(lx, ly, T("Nome del file", "File name"), MUTED, F_SMALL);
            text_field(lx, ly + 20, lw, 38, dlg.name, T("senza nome", "untitled"), 1, HIT_DLG_NAME);
        }
    }
    gfx_rect(x, y + dh - 64, dw, 1, RULE);
    ui_button(x + dw - 248, y + dh - 50, 110, 36, T("Annulla", "Cancel"), 1, HIT_DLG_CANCEL);
    ui_button(x + dw - 128, y + dh - 50, 110, 36, dlg.save ? T("Salva", "Save") : T("Apri", "Open"), 0, HIT_DLG_OK);
}

/* ================= Tiglio Note ================= */

static Editor note;
static int note_init;
static char note_status[64];
static u64 note_status_at;

static void note_ready(void)
{
    if (!note_init) { ed_init(&note, 1); note.auto_indent = 1; note_init = 1; }
}

static void note_flash(const char *text)
{
    str_copy(note_status, text, sizeof(note_status));
    note_status_at = ticks ? ticks : 1;
}

/* salva su disco quello che e' cambiato (il file ha gia' un nome) */
static void note_commit(void)
{
    if (!note_init || !note.dirty || !note.path[0]) return;
    if (ed_save(&note, 0)) save();
    else note_flash(T("Non salvato: file troppo grande per questo disco", "Not saved: file too big for this disk"));
}

static void note_saved_as(const char *path)
{
    note_ready();
    if (ed_save(&note, path)) { save(); note_flash(T("Salvato", "Saved")); }
    else note_flash(T("Non salvato: nome o spazio non validi", "Not saved: invalid name or no room"));
}

static void notes_open(const char *path)
{
    note_ready();
    note_commit();
    if (!ed_load(&note, path)) {
        File *f = fs_create(path);
        if (!f) { print(T("Impossibile creare il file", "Cannot create the file")); return; }
        ed_set_text(&note, "", 0);
        str_copy(note.path, f->name, FS_NAME);
    }
    bring_front(NOTES);
}

static void note_opened(const char *path) { notes_open(path); }

static void note_new(void)
{
    note_ready();
    note_commit();
    ed_set_text(&note, "", 0);
    note.path[0] = 0;
}

static void note_save_as(void)
{
    char name[FS_NAME];
    str_copy(name, note.path[0] ? fs_base(note.path) : T("appunti.txt", "notes.txt"), FS_NAME);
    dlg_show(NOTES, 1, fs_v2 ? "Documenti" : "", name, ".txt", note_saved_as);
}

static void note_command(int code)
{
    note_ready();
    if (code == HIT_N_NEW) note_new();
    else if (code == HIT_N_OPEN) { note_commit(); dlg_show(NOTES, 0, fs_v2 ? "Documenti" : "", 0, "", note_opened); }
    else if (code == HIT_N_SAVE) { if (note.path[0]) { note_commit(); note_flash(T("Salvato", "Saved")); } else note_save_as(); }
    else if (code == HIT_N_SAVEAS) note_save_as();
}

static void note_key(int type, char c)
{
    note_ready();
    if (type == EV_SAVE) { note_command(HIT_N_SAVE); return; }
    if (type == EV_OPEN) { note_command(HIT_N_OPEN); return; }
    if (type == EV_NEW) { note_command(HIT_N_NEW); return; }
    if (type == EV_COPY) { ed_copy(&note, text_clip, sizeof(text_clip)); return; }
    if (type == EV_CUT) { ed_copy(&note, text_clip, sizeof(text_clip)); ed_cut(&note); note_changed = ticks ? ticks : 1; return; }
    if (type == EV_PASTE) { ed_insert(&note, text_clip, str_len(text_clip)); note.group = 0; note_changed = ticks ? ticks : 1; return; }
    if (ed_key(&note, type, c)) note_changed = ticks ? ticks : 1;
}

static void draw_notes(Window *w, int x, int y)
{
    static const EdStyle light = {0xffffff, 0x1b1f24, 0xffffff, 0xa0a6b0, 0x1b1f24, 0xcdeedd, 0x178a5e, 0xf6faf8, 0, 22, 0};
    static const EdStyle dark = {0x1b1f24, 0xe6e8eb, 0x1b1f24, 0x6b7280, 0xe6e8eb, 0x22543f, 0x34d399, 0x20252b, 0, 22, 0};
    int tb = 52, sb = 30, i, words = 0, in_word = 0, line, col;
    char status[96], num[16];
    note_ready();
    gfx_rect(x, y, w->w, tb, PANEL);
    gfx_rect(x, y + tb - 1, w->w, 1, RULE);
    tool_button(x + 14, y + 10, 90, G_PLUS, T("Nuovo", "New"), HIT_N_NEW, 0);
    tool_button(x + 112, y + 10, 84, G_FOLDER, T("Apri", "Open"), HIT_N_OPEN, 0);
    tool_button(x + 204, y + 10, 96, G_SAVE, T("Salva", "Save"), HIT_N_SAVE, 1);
    tool_button(x + 308, y + 10, 120, -1, T("Salva come\342\200\246", "Save as\342\200\246"), HIT_N_SAVEAS, 0);
    {
        const char *name = note.path[0] ? note.path : T("Senza titolo", "Untitled");
        int nx = x + 446;
        ui_fit(nx, y + 9, name, INK, F_BOLD, w->w - 460);
        ui_text(nx, y + 29, !note.path[0] ? T("Non ancora salvato", "Not saved yet") : note.dirty ? T("Modifiche in corso\342\200\246", "Editing\342\200\246")
                                                : T("Salvato sul disco", "Saved to disk"), note.dirty || !note.path[0] ? 0xd97706 : 0x16a34a, F_SMALL);
    }
    ed_draw(&note, x + 28, y + tb + 12, w->w - 56, w->h - HEAD - tb - sb - 16, dark_mode ? &dark : &light, order[APPS - 1] == NOTES && !dlg.open);
    if (dark_mode) gfx_rect(x, y + tb, 28, w->h - HEAD - tb - sb, dark.bg), gfx_rect(x + w->w - 28, y + tb, 28, w->h - HEAD - tb - sb, dark.bg);
    ui_hit(x + 28, y + tb + 12, w->w - 56, w->h - HEAD - tb - sb - 16, HIT_EDITOR);

    /* barra di stato */
    for (i = 0; i < note.len; i++) {
        int sp = note.buf[i] == ' ' || note.buf[i] == '\n' || note.buf[i] == '\t';
        if (!sp && !in_word) words++;
        in_word = !sp;
    }
    ed_line_col(&note, &line, &col);
    gfx_rect(x, w->y + w->h - sb, w->w, sb - RADIUS, PANEL);
    gfx_round(x, w->y + w->h - sb, w->w, sb, RADIUS, PANEL, 255);
    gfx_rect(x, w->y + w->h - sb, w->w, 1, RULE);
    str_copy(status, T("Riga ", "Line "), 8);
    str_num(num, (u64)line, 1); str_copy(status + str_len(status), num, 16);
    str_copy(status + str_len(status), T(", colonna ", ", column "), 12);
    str_num(num, (u64)col, 1); str_copy(status + str_len(status), num, 16);
    str_copy(status + str_len(status), "   \267   ", 8);
    str_num(num, (u64)words, 1); str_copy(status + str_len(status), num, 16);
    str_copy(status + str_len(status), T(" parole", " words"), 10);
    ui_text(x + 16, w->y + w->h - sb + 6, status, MUTED, F_SMALL);
    if (note_status_at && ticks - note_status_at < 300) {
        int tw = ui_width(note_status, F_SMALL);
        ui_text(x + w->w - 20 - tw, w->y + w->h - sb + 6, note_status, ACCENT, F_SMALL);
    } else ui_text(x + w->w - 20 - ui_width("UTF-8", F_SMALL), w->y + w->h - sb + 6, "UTF-8", MUTED, F_SMALL);
}

/* ================= Tiglio Disegno ================= */

#define PW 640
#define PH 400
enum { T_PENCIL, T_BRUSH, T_ERASER, T_LINE, T_RECT, T_ELLIPSE, T_FILL, TOOLS };
static u32 *pcanvas, *pundo;
static int ptool = T_BRUSH, psize = 6, pdown, plx, ply, psx, psy, pcx, pcy, pdirty;
static u32 pcolor = 0x1b1f24;
static char ppath[FS_NAME];
static char pstatus[80];
static u64 pstatus_at;
static const u32 pal16[16] = {0x1b1f24, 0x6b7280, 0xd1d5db, 0xffffff, 0xdc2626, 0xf97316, 0xfacc15, 0x84cc16,
                              0x16a34a, 0x14b8a6, 0x0ea5e9, 0x2563eb, 0x7c3aed, 0xc026d3, 0xdb2777, 0x92400e};
static const int psizes[4] = {2, 6, 12, 24};

static void paint_flash(const char *t) { str_copy(pstatus, t, sizeof(pstatus)); pstatus_at = ticks ? ticks : 1; }

static int paint_ready(void)
{
    int i;
    if (pcanvas) return 1;
    pcanvas = kmalloc(PW * PH * 4);
    pundo = kmalloc(PW * PH * 4);
    if (!pcanvas || !pundo) return 0;
    for (i = 0; i < PW * PH; i++) pcanvas[i] = 0xffffff;
    memcpy(pundo, pcanvas, PW * PH * 4);
    return 1;
}

static void p_disk(int cx, int cy, int r, u32 c)
{
    int i, j;
    if (r < 1) r = 1;
    for (j = -r; j <= r; j++)
        for (i = -r; i <= r; i++)
            if (i * i + j * j <= r * r + r / 2) {
                int px = cx + i, py = cy + j;
                if (px >= 0 && py >= 0 && px < PW && py < PH) pcanvas[py * PW + px] = c;
            }
}

static void p_line(int x0, int y0, int x1, int y1, int r, u32 c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0, sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        p_disk(x0, y0, r, c);
        if (x0 == x1 && y0 == y1) break;
        {
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }
}

static void p_ellipse(int x0, int y0, int x1, int y1, int r, u32 c)
{
    int cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, rx = (x1 > x0 ? x1 - x0 : x0 - x1) / 2, ry = (y1 > y0 ? y1 - y0 : y0 - y1) / 2, k;
    int lx = cx + rx, ly = cy;
    static const short sn[64] = {0,100,199,296,389,477,556,627,688,738,777,804,819,820,809,786,750,703,645,577,500,415,323,226,
        125,23,-79,-180,-278,-372,-460,-540,-612,-675,-727,-768,-797,-813,-817,-807,-786,-752,-707,-651,-585,-510,-427,-337,
        -241,-142,-41,61,162,261,356,445,527,600,664,717,760,791,810,817};
    (void)sn;
    for (k = 1; k <= 96; k++) {                     /* 96 lati: abbastanza tondo */
        /* coseno e seno con i numeri interi: angolo k * 2pi / 96 */
        static const int cs[25] = {1000,998,991,980,966,947,924,897,866,831,793,752,707,659,609,556,500,442,383,321,259,195,131,65,0};
        int q = k % 96, a = q % 24, quad = q / 24, co, si;
        co = cs[a]; si = cs[24 - a];
        if (quad == 1) { int t = co; co = -si; si = t; }
        else if (quad == 2) { co = -co; si = -si; }
        else if (quad == 3) { int t = co; co = si; si = -t; }
        {
            int nx = cx + rx * co / 1000, ny = cy + ry * si / 1000;
            p_line(lx, ly, nx, ny, r, c);
            lx = nx; ly = ny;
        }
    }
}

static void p_rect(int x0, int y0, int x1, int y1, int r, u32 c)
{
    p_line(x0, y0, x1, y0, r, c); p_line(x1, y0, x1, y1, r, c);
    p_line(x1, y1, x0, y1, r, c); p_line(x0, y1, x0, y0, r, c);
}

static void p_fill(int x, int y, u32 c)
{
    int *stack, top = 0;
    u32 from;
    if (x < 0 || y < 0 || x >= PW || y >= PH) return;
    from = pcanvas[y * PW + x];
    if (from == c) return;
    stack = kmalloc(PW * PH * 4);
    if (!stack) return;
    stack[top++] = y * PW + x;
    while (top) {
        int p = stack[--top], px = p % PW, py = p / PW, l = px, r = px, i;
        while (l > 0 && pcanvas[py * PW + l - 1] == from) l--;
        while (r < PW - 1 && pcanvas[py * PW + r + 1] == from) r++;
        for (i = l; i <= r; i++) {
            pcanvas[py * PW + i] = c;
            if (py > 0 && pcanvas[(py - 1) * PW + i] == from && top < PW * PH - 2 && (i == l || pcanvas[(py - 1) * PW + i - 1] != from)) stack[top++] = (py - 1) * PW + i;
            if (py < PH - 1 && pcanvas[(py + 1) * PW + i] == from && top < PW * PH - 2 && (i == l || pcanvas[(py + 1) * PW + i - 1] != from)) stack[top++] = (py + 1) * PW + i;
        }
    }
    kfree(stack);
}

static void paint_shape(int x0, int y0, int x1, int y1)
{
    int r = psize / 2;
    if (ptool == T_LINE) p_line(x0, y0, x1, y1, r, pcolor);
    else if (ptool == T_RECT) p_rect(x0, y0, x1, y1, r, pcolor);
    else if (ptool == T_ELLIPSE) p_ellipse(x0, y0, x1, y1, r, pcolor);
}

/* il mouse sulla tela: down = tasto premuto ora, was = premuto prima */
static void paint_mouse(int down, int was)
{
    int px = mouse_x - pcx, py = mouse_y - pcy, inside_canvas = px >= 0 && py >= 0 && px < PW && py < PH;
    if (!paint_ready()) return;
    if (down && !was) {
        if (!inside_canvas) return;
        memcpy(pundo, pcanvas, PW * PH * 4);
        pdown = 1;
        psx = plx = px; psy = ply = py;
        pdirty = 1;
        if (ptool == T_FILL) { p_fill(px, py, pcolor); pdown = 0; return; }
        if (ptool <= T_ERASER) p_disk(px, py, ptool == T_PENCIL ? 1 : psize / 2, ptool == T_ERASER ? 0xffffff : pcolor);
        return;
    }
    if (!pdown) return;
    if (px < 0) px = 0;
    if (py < 0) py = 0;
    if (px >= PW) px = PW - 1;
    if (py >= PH) py = PH - 1;
    if (down) {
        if (ptool <= T_ERASER) p_line(plx, ply, px, py, ptool == T_PENCIL ? 0 : psize / 2, ptool == T_ERASER ? 0xffffff : pcolor);
        plx = px; ply = py;
        app_dirty = 1;
        return;
    }
    if (ptool >= T_LINE && ptool <= T_ELLIPSE) paint_shape(psx, psy, px, py);
    pdown = 0;
    app_dirty = 1;
}

static void put32(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }

static void paint_saved_as(const char *path)
{
    int size = 54 + PW * PH * 3, x, y;
    u8 *bmp;
    char name[FS_NAME];
    str_copy(name, path, FS_NAME);
    if (!ends_with(name, ".bmp")) {                       /* si salva sempre in BMP */
        int k = str_len(name);
        while (k > 0 && name[k - 1] != '.' && name[k - 1] != '/') k--;
        if (k > 0 && name[k - 1] == '.') name[k - 1] = 0;
        str_copy(name + str_len(name), ".bmp", 5);
    }
    if (!fs_v2) { paint_flash(T("Serve il disco con le cartelle (0.14)", "Needs the 0.14 disk with folders")); return; }
    bmp = kmalloc((u64)size);
    if (!bmp) return;
    memset(bmp, 0, 54);
    bmp[0] = 'B'; bmp[1] = 'M';
    put32(bmp + 2, (u32)size); put32(bmp + 10, 54); put32(bmp + 14, 40);
    put32(bmp + 18, PW); put32(bmp + 22, PH);
    bmp[26] = 1; bmp[28] = 24;
    put32(bmp + 34, PW * PH * 3); put32(bmp + 38, 2835); put32(bmp + 42, 2835);
    for (y = 0; y < PH; y++)
        for (x = 0; x < PW; x++) {
            u32 c = pcanvas[(PH - 1 - y) * PW + x];
            u8 *o = bmp + 54 + (y * PW + x) * 3;
            o[0] = (u8)c; o[1] = (u8)(c >> 8); o[2] = (u8)(c >> 16);
        }
    if (fs_save_file(name, bmp, size)) { str_copy(ppath, name, FS_NAME); pdirty = 0; save(); paint_flash(T("Immagine salvata", "Image saved")); }
    else paint_flash(T("Non salvato: spazio esaurito", "Not saved: no room"));
    kfree(bmp);
}

static void paint_open(const char *path)
{
    File *f = fs_find(path);
    u32 *img;
    int w = 0, h = 0, x, y, ox, oy;
    if (!f || !paint_ready()) return;
    img = img_load((const u8 *)f->data, f->len, PW, PH, &w, &h);
    if (!img) { paint_flash(T("Immagine non leggibile", "Unreadable image")); bring_front(PAINT); return; }
    memcpy(pundo, pcanvas, PW * PH * 4);
    for (x = 0; x < PW * PH; x++) pcanvas[x] = 0xffffff;
    ox = (PW - w) / 2; oy = (PH - h) / 2;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            u32 c = img[y * w + x], a = c >> 24, d = 0xffffff;
            u32 r = ((c >> 16 & 255) * a + (d >> 16 & 255) * (255 - a)) / 255;
            u32 g = ((c >> 8 & 255) * a + (d >> 8 & 255) * (255 - a)) / 255;
            u32 b = ((c & 255) * a + (d & 255) * (255 - a)) / 255;
            pcanvas[(oy + y) * PW + ox + x] = r << 16 | g << 8 | b;
        }
    kfree(img);
    str_copy(ppath, ends_with(path, ".bmp") ? path : "", FS_NAME);
    pdirty = 0;
    bring_front(PAINT);
}

static void paint_command(int code)
{
    if (!paint_ready()) return;
    if (code >= HIT_P_TOOL && code < HIT_P_TOOL + TOOLS) ptool = code - HIT_P_TOOL;
    else if (code >= HIT_P_COLOR && code < HIT_P_COLOR + 16) { pcolor = pal16[code - HIT_P_COLOR]; if (ptool == T_ERASER) ptool = T_BRUSH; }
    else if (code >= HIT_P_SIZE && code < HIT_P_SIZE + 4) psize = psizes[code - HIT_P_SIZE];
    else if (code == HIT_P_NEW) { int i; memcpy(pundo, pcanvas, PW * PH * 4); for (i = 0; i < PW * PH; i++) pcanvas[i] = 0xffffff; ppath[0] = 0; pdirty = 0; }
    else if (code == HIT_P_OPEN) dlg_show(PAINT, 0, "Immagini", 0, "image", paint_open);
    else if (code == HIT_P_SAVE) {
        if (ppath[0]) paint_saved_as(ppath);
        else dlg_show(PAINT, 1, "Immagini", T("disegno.bmp", "drawing.bmp"), ".bmp", paint_saved_as);
    } else if (code == HIT_P_UNDO) { u32 *t = pcanvas; pcanvas = pundo; pundo = t; }
}

static void paint_key(int type, char c)
{
    if (type == EV_SAVE) paint_command(HIT_P_SAVE);
    else if (type == EV_OPEN) paint_command(HIT_P_OPEN);
    else if (type == EV_NEW) paint_command(HIT_P_NEW);
    else if (type == EV_UNDO) paint_command(HIT_P_UNDO);
    else if (type == EV_KEY) {
        static const char keys[TOOLS] = {'p', 'b', 'e', 'l', 'r', 'o', 'f'};
        int i;
        for (i = 0; i < TOOLS; i++) if (c == keys[i]) ptool = i;
        if (c >= '1' && c <= '4') psize = psizes[c - '1'];
    }
}

static void draw_paint(Window *w, int x, int y)
{
    static const int glyphs[TOOLS] = {G_PENCIL, G_BRUSH, G_ERASER, G_LINE, G_RECT, G_ELLIPSE, G_FILL};
    static const char *const names_it[TOOLS] = {"Matita (P)", "Pennello (B)", "Gomma (E)", "Linea (L)", "Rettangolo (R)", "Ellisse (O)", "Riempi (F)"};
    static const char *const names_en[TOOLS] = {"Pencil (P)", "Brush (B)", "Eraser (E)", "Line (L)", "Rectangle (R)", "Ellipse (O)", "Fill (F)"};
    int i, tb = 52, side = 60, area_w = w->w - side, area_h = w->h - HEAD - tb - 30, hover_tool = -1;
    if (!paint_ready()) { ui_text(x + 20, y + 20, T("Memoria esaurita", "Out of memory"), INK, F_BODY); return; }
    /* barra in alto: file, colori, spessore */
    gfx_rect(x, y, w->w, tb, PANEL);
    gfx_rect(x, y + tb - 1, w->w, 1, RULE);
    tool_button(x + 12, y + 10, 36, G_PLUS, "", HIT_P_NEW, 0);
    tool_button(x + 54, y + 10, 36, G_FOLDER, "", HIT_P_OPEN, 0);
    tool_button(x + 96, y + 10, 92, G_SAVE, T("Salva", "Save"), HIT_P_SAVE, 1);
    tool_button(x + 194, y + 10, 36, G_BACK, "", HIT_P_UNDO, 0);
    {
        int cx = x + 250;
        gfx_round(cx, y + 9, 34, 34, 10, RULE, 255);
        gfx_round(cx + 2, y + 11, 30, 30, 9, pcolor, 255);
        cx += 44;
        for (i = 0; i < 16; i++) {
            int sx = cx + (i % 8) * 22, sy = y + 6 + (i / 8) * 21;
            if (pal16[i] == pcolor) gfx_round(sx - 2, sy - 2, 22, 22, 11, ACCENT, 255);
            gfx_round(sx, sy, 18, 18, 9, pal16[i] == 0xffffff ? 0xd1d5db : pal16[i], 255);
            if (pal16[i] == 0xffffff) gfx_round(sx + 1, sy + 1, 16, 16, 8, 0xffffff, 255);
            ui_hit(sx, sy, 18, 18, HIT_P_COLOR + i);
        }
        cx += 8 * 22 + 16;
        for (i = 0; i < 4; i++) {
            int bx = cx + i * 34, on = psizes[i] == psize, d = psizes[i] < 4 ? 4 : psizes[i] > 20 ? 20 : psizes[i];
            gfx_round(bx, y + 10, 30, 32, 8, on ? PICK : ui_hover(bx, y + 10, 30, 32) ? SOFT : PANEL, 255);
            gfx_round(bx + 15 - d / 2, y + 26 - d / 2, d, d, d / 2, on ? PICKFG : INK, 255);
            ui_hit(bx, y + 10, 30, 32, HIT_P_SIZE + i);
        }
    }
    /* strumenti a sinistra */
    gfx_rect(x, y + tb, side, w->h - HEAD - tb, SIDE);
    gfx_rect(x + side - 1, y + tb, 1, w->h - HEAD - tb, RULE);
    for (i = 0; i < TOOLS; i++) {
        int bx = x + 10, by = y + tb + 10 + i * 46, on = i == ptool;
        if (ui_hover(bx, by, 40, 40)) hover_tool = i;
        gfx_round(bx, by, 40, 40, 10, on ? ACCENT : ui_hover(bx, by, 40, 40) ? SOFT : SIDE, 255);
        gfx_glyph(glyphs[i], bx + 12, by + 12, on ? 0xffffff : INK);
        ui_hit(bx, by, 40, 40, HIT_P_TOOL + i);
    }
    /* tela */
    gfx_rect(x + side, y + tb, area_w, area_h, dark_mode ? 0x15181c : 0xe9ecef);
    pcx = x + side + (area_w - PW) / 2;
    pcy = y + tb + (area_h - PH) / 2;
    if (pcx < x + side + 4) pcx = x + side + 4;
    if (pcy < y + tb + 4) pcy = y + tb + 4;
    gfx_shadow(pcx, pcy + 2, PW, PH, 2, 10, 50);
    gfx_clip(x + side, y + tb, area_w, area_h);
    gfx_copy(pcx, pcy, PW, PH, pcanvas);
    if (pdown && ptool >= T_LINE && ptool <= T_ELLIPSE) {      /* anteprima della forma */
        int px = mouse_x - pcx, py = mouse_y - pcy;
        u32 *keep = kmalloc(PW * PH * 4);
        if (keep) {
            memcpy(keep, pcanvas, PW * PH * 4);
            paint_shape(psx, psy, px, py);
            gfx_copy(pcx, pcy, PW, PH, pcanvas);
            memcpy(pcanvas, keep, PW * PH * 4);
            kfree(keep);
        }
    }
    gfx_clip_off();
    ui_hit(pcx, pcy, PW, PH, HIT_P_CANVAS);
    /* stato */
    {
        int sy = w->y + w->h - 30;
        char t[96];
        gfx_rect(x + side, sy, area_w, 30 - RADIUS, PANEL);
        gfx_round(x + side, sy, area_w, 30, RADIUS, PANEL, 255);
        gfx_rect(x + side - RADIUS, sy, RADIUS * 2, 30 - RADIUS, PANEL);
        gfx_rect(x + side, sy, area_w, 1, RULE);
        str_copy(t, ppath[0] ? fs_base(ppath) : T("Senza titolo", "Untitled"), 60);
        if (pdirty) str_copy(t + str_len(t), T(" \267 modificato", " \267 edited"), 20);
        str_copy(t + str_len(t), "   \267   640 \327 400", 24);
        ui_text(x + side + 14, sy + 6, t, MUTED, F_SMALL);
        if (pstatus_at && ticks - pstatus_at < 300) ui_text(x + w->w - 20 - ui_width(pstatus, F_SMALL), sy + 6, pstatus, ACCENT, F_SMALL);
    }
    if (hover_tool >= 0) {
        const char *n = T(names_it[hover_tool], names_en[hover_tool]);
        int tw = ui_width(n, F_SMALL) + 20, ty = y + tb + 18 + hover_tool * 46;
        gfx_round(x + side + 4, ty, tw, 26, 8, 0x111318, 230);
        ui_text(x + side + 14, ty + 4, n, 0xffffff, F_SMALL);
    }
}

/* ================= Tiglio File ================= */

static char fdir[FS_NAME], fsearch[40], fback[8][FS_NAME], fclip[FS_NAME], fren[FS_NAME];
static int fback_n, fsel, fscroll, frows[FS_FILES], fcount, fconfirm, frenaming, fclip_cut, fsearching;
static char fstatus[80];
static u64 fstatus_at;

static void files_flash(const char *t) { str_copy(fstatus, t, sizeof(fstatus)); fstatus_at = ticks ? ticks : 1; }

static int contains_ci(const char *s, const char *needle)
{
    int i, j;
    if (!needle[0]) return 1;
    for (i = 0; s[i]; i++) {
        for (j = 0; needle[j] && lower(s[i + j]) == lower(needle[j]); j++) ;
        if (!needle[j]) return 1;
    }
    return 0;
}

static void files_refresh(void)
{
    static int all[FS_FILES];
    int n, i;
    if (fsearch[0]) {                                       /* ricerca: in tutte le cartelle */
        fcount = 0;
        for (i = 0; i < FS_FILES; i++)
            if (fs[i].used && contains_ci(fs_base(fs[i].name), fsearch)) frows[fcount++] = i;
    } else {
        n = fs_list(fdir, all, FS_FILES);
        fcount = 0;
        for (i = 0; i < n; i++) frows[fcount++] = all[i];
    }
    if (fsel >= fcount) fsel = fcount - 1;
    if (fsel < 0) fsel = 0;
}

static void files_go(const char *dir)
{
    if (str_eq(dir, fdir)) return;
    if (fback_n == 8) { memmove(fback[0], fback[1], sizeof(fback[0]) * 7); fback_n--; }
    str_copy(fback[fback_n++], fdir, FS_NAME);
    str_copy(fdir, dir, FS_NAME);
    fsel = fscroll = 0;
    fsearch[0] = 0;
    fsearching = 0;
    fconfirm = 0;
    frenaming = 0;
    files_refresh();
}

static File *files_current(void) { return fsel >= 0 && fsel < fcount ? &fs[frows[fsel]] : 0; }

static void code_open_file(const char *path);

/* apre un file con l'app giusta */
static void open_path(const char *path)
{
    File *f = fs_find(path);
    if (!f) return;
    if (f->dir) { bring_front(FILES); files_go(f->name); return; }
    if (ends_with(path, ".tig")) run_file(path);
    else if (ends_with(path, ".semi")) code_open_file(path);
    else if (is_image(path)) paint_open(path);
    else notes_open(path);
}

static void files_paste(void)
{
    char to[FS_NAME];
    File *f = fs_find(fclip);
    if (!fclip[0] || !f) { files_flash(T("Niente da incollare", "Nothing to paste")); return; }
    join_path(to, fdir, fs_base(fclip));
    if (fclip_cut) {
        if (str_eq(to, fclip)) return;
        free_name(to);
        if (fs_rename(fclip, to)) { fclip[0] = 0; data_dirty = 1; files_flash(T("Spostato", "Moved")); }
        else files_flash(T("Non si puo' spostare qui", "Cannot move here"));
    } else {
        if (f->dir) { files_flash(T("Le cartelle si spostano, non si copiano", "Folders can be moved, not copied")); return; }
        free_name(to);
        if (fs_copy(fclip, to)) { data_dirty = 1; files_flash(T("Copiato", "Copied")); }
        else files_flash(T("Spazio esaurito", "No room left"));
    }
    files_refresh();
}

static void files_new(int dir)
{
    char path[FS_NAME];
    join_path(path, fdir, dir ? T("Nuova cartella", "New folder") : T("Nuovo documento.txt", "New document.txt"));
    free_name(path);
    if (dir ? fs_mkdir(path) : fs_create(path) != 0) {
        int i;
        data_dirty = 1;
        files_refresh();
        for (i = 0; i < fcount; i++) if (str_eq(fs[frows[i]].name, path)) fsel = i;
        frenaming = 1;                                      /* subito il nome */
        str_copy(fren, fs_base(path), FS_NAME);
    } else files_flash(dir ? T("Le cartelle servono il disco 0.14", "Folders need the 0.14 disk") : T("Disco pieno", "Disk full"));
}

static void files_rename_done(void)
{
    File *f = files_current();
    char to[FS_NAME], dir[FS_NAME];
    frenaming = 0;
    if (!f || !fren[0]) return;
    str_copy(dir, f->name, FS_NAME);
    parent_of(dir);
    if (!str_eq(fs_base(f->name), f->name)) join_path(to, dir, fren);
    else str_copy(to, fren, FS_NAME);
    if (str_eq(to, f->name)) return;
    if (fs_rename(f->name, to)) { data_dirty = 1; files_refresh(); }
    else files_flash(T("Nome gia' usato o non valido", "Name taken or not valid"));
}

static void files_command(int code)
{
    File *f = files_current();
    if (code != HIT_F_DELETE) fconfirm = 0;
    if (code == HIT_F_BACK) {
        if (fback_n) { str_copy(fdir, fback[--fback_n], FS_NAME); fsel = fscroll = 0; fsearch[0] = 0; files_refresh(); }
    } else if (code == HIT_F_UP) {
        if (fdir[0]) { char up[FS_NAME]; str_copy(up, fdir, FS_NAME); parent_of(up); files_go(up); }
    } else if (code == HIT_F_NEWDIR) files_new(1);
    else if (code == HIT_F_NEWFILE) files_new(0);
    else if (code == HIT_F_PASTE) files_paste();
    else if (code == HIT_F_SEARCH) { fsearching = 1; frenaming = 0; }
    else if (code >= HIT_F_CRUMB && code < HIT_F_CRUMB + 8) {
        char d[FS_NAME];
        int k = code - HIT_F_CRUMB, i, n = 0;
        str_copy(d, fdir, FS_NAME);
        for (i = 0; d[i]; i++) if (d[i] == '/' && n++ == k - 1) { d[i] = 0; break; }
        if (k == 0) d[0] = 0;
        files_go(d);
    } else if (!f) return;
    else if (code == HIT_F_OPEN) open_path(f->name);
    else if (code == HIT_F_RUN) { if (ends_with(f->name, ".semi") || ends_with(f->name, ".tig")) run_file(f->name); }
    else if (code == HIT_F_RENAME) { frenaming = 1; fsearching = 0; str_copy(fren, fs_base(f->name), FS_NAME); }
    else if (code == HIT_F_COPY || code == HIT_F_CUT) {
        str_copy(fclip, f->name, FS_NAME);
        fclip_cut = code == HIT_F_CUT;
        files_flash(fclip_cut ? T("Tagliato: scegli dove incollarlo", "Cut: choose where to paste") : T("Copiato negli appunti", "Copied"));
    } else if (code == HIT_F_DELETE) {
        if (!fconfirm) { fconfirm = 1; return; }
        fconfirm = 0;
        if (f->dir && fs_v2 && (str_eq(f->name, "Sistema"))) { files_flash(T("La cartella Sistema serve al sistema", "The System folder is needed")); return; }
        fs_remove(f->name);
        data_dirty = 1;
        files_refresh();
        files_flash(T("Eliminato", "Deleted"));
    }
}

static void files_key(int type, char c)
{
    File *f;
    files_refresh();
    f = files_current();
    if (frenaming) {
        if (type == EV_ESC) frenaming = 0;
        else if (type == EV_KEY && c == '\n') files_rename_done();
        else line_edit(fren, FS_NAME - 2 - str_len(fdir), type, c);
        return;
    }
    if (type == EV_COPY) { files_command(HIT_F_COPY); return; }
    if (type == EV_CUT) { files_command(HIT_F_CUT); return; }
    if (type == EV_PASTE) { files_command(HIT_F_PASTE); return; }
    if (type == EV_DEL) { files_command(HIT_F_DELETE); return; }
    if (type == EV_NEW) { files_command(HIT_F_NEWFILE); return; }
    if (type == EV_FIND) { fsearching = 1; return; }
    if (type == EV_F12) { files_command(HIT_F_RENAME); return; }
    if (type == EV_UP) { if (fsel > 0) fsel--; fconfirm = 0; }
    else if (type == EV_DOWN) { if (fsel < fcount - 1) fsel++; fconfirm = 0; }
    else if (type == EV_HOME) fsel = 0;
    else if (type == EV_END) fsel = fcount - 1;
    else if (type == EV_LEFT) files_command(HIT_F_BACK);
    else if (type == EV_KEY && c == '\n') { if (f) open_path(f->name); }
    else if (type == EV_KEY && c == '\b') {
        if (fsearch[0]) { fsearch[str_len(fsearch) - 1] = 0; files_refresh(); }
        else files_command(HIT_F_UP);
    } else if (type == EV_KEY && (u8)c > ' ') {               /* scrivere cerca */
        fsearching = 1;
        line_edit(fsearch, sizeof(fsearch), type, c);
        fsel = 0;
        files_refresh();
    } else if (type == EV_ESC && fsearch[0]) { fsearch[0] = 0; files_refresh(); }
}

static void files_click(int code)
{
    static u64 last_at;
    static int last_row = -1;
    if (code >= HIT_F_ROW && code < HIT_F_ROW + 1000) {
        int row = code - HIT_F_ROW;
        if (frenaming && row != fsel) files_rename_done();
        if (row == last_row && ticks - last_at < 40) { files_refresh(); if (row < fcount) open_path(fs[frows[row]].name); last_row = -1; return; }
        fsel = row;
        fconfirm = 0;
        last_row = row;
        last_at = ticks;
    } else if (code >= HIT_F_PLACE && code < HIT_F_PLACE + 7) {
        static const char *const places[7] = {"", "Documenti", "Immagini", "Musica", "Progetti", "Download", "Sistema"};
        files_go(places[code - HIT_F_PLACE]);
    } else files_command(code);
}

static void draw_files(Window *w, int x, int y)
{
    static const char *const places[7] = {"", "Documenti", "Immagini", "Musica", "Progetti", "Download", "Sistema"};
    int tb = 56, side = 200, sb = 34, i, lx = x + side, lw = w->w - side, list_y = y + tb, list_h = w->h - HEAD - tb - sb, shown;
    int cname = lx + 24, ckind = lx + lw - 430, csize = lx + lw - 290, cdate = lx + lw - 170;
    char text[FS_NAME + 32];
    File *cur;

    files_refresh();
    cur = files_current();
    /* barra degli strumenti */
    gfx_rect(x, y, w->w, tb, PANEL);
    gfx_rect(x, y + tb - 1, w->w, 1, RULE);
    tool_button(x + 14, y + 12, 34, G_BACK, "", HIT_F_BACK, 0);
    tool_button(x + 54, y + 12, 34, G_UP, "", HIT_F_UP, 0);
    {   /* percorso a briciole */
        int bx = x + 102, k = 0, j = 0;
        char part[FS_NAME];
        const char *p = fdir;
        bx += ui_text(bx, y + 18, "Home", fdir[0] ? MUTED : INK, F_BOLD) + 4;
        ui_hit(x + 98, y + 12, 60, 32, HIT_F_CRUMB);
        while (*p && bx < x + w->w - 420) {
            int start = bx;
            j = 0;
            while (*p && *p != '/' && j < FS_NAME - 1) part[j++] = *p++;
            part[j] = 0;
            if (*p == '/') p++;
            k++;
            ui_text(bx + 4, y + 18, "\342\200\272", MUTED, F_BOLD);
            bx += 18;
            bx += ui_text(bx, y + 18, folder_label(part), *p ? MUTED : INK, F_BOLD) + 4;
            ui_hit(start, y + 12, bx - start, 32, HIT_F_CRUMB + k);
        }
    }
    text_field(x + w->w - 404, y + 12, 200, 32, fsearch, T("Cerca nei file", "Search files"), fsearching, HIT_F_SEARCH);
    gfx_glyph(G_SEARCH, x + w->w - 230, y + 20, MUTED);
    tool_button(x + w->w - 196, y + 12, 182, G_PLUS, T("Nuova cartella", "New folder"), HIT_F_NEWDIR, 1);

    /* luoghi */
    gfx_rect(x, list_y, side, w->h - HEAD - tb, SIDE);
    gfx_rect(x + side - 1, list_y, 1, w->h - HEAD - tb, RULE);
    ui_text(x + 20, list_y + 14, T("LUOGHI", "PLACES"), MUTED, F_SMALL);
    for (i = 0; i < (fs_v2 ? 7 : 1); i++) {
        int ry = list_y + 38 + i * 36, on = !fsearch[0] && str_eq(fdir, places[i]);
        if (on || ui_hover(x + 10, ry, side - 20, 32)) gfx_round(x + 10, ry, side - 20, 32, 9, on ? PICK : SOFT, 255);
        gfx_glyph(i ? G_FOLDER : G_HOME, x + 22, ry + 8, on ? PICKFG : (i ? 0xe0a526 : MUTED));
        ui_text(x + 48, ry + 6, i ? folder_label(places[i]) : "Home", on ? PICKFG : INK, on ? F_BOLD : F_BODY);
        ui_hit(x + 10, ry, side - 20, 32, HIT_F_PLACE + i);
    }
    {   /* spazio sul disco */
        u64 used = fs_used_bytes(), total = fs_total_bytes();
        int by = w->y + w->h - 92;
        char a[24], b[24];
        ui_text(x + 20, by, T("Disco dati", "Data disk"), INK, F_BOLD);
        ui_progress(x + 20, by + 26, side - 40, 6, total ? (int)(used * 1000 / total) : 0, RULE);
        size_text(a, used);
        size_text(b, total);
        str_copy(text, a, 24);
        str_copy(text + str_len(text), T(" di ", " of "), 6);
        str_copy(text + str_len(text), b, 24);
        ui_fit(x + 20, by + 40, disk_state == DISK_OK ? text : T("Solo in memoria", "Memory only"), MUTED, F_SMALL, side - 30);
    }

    /* intestazione colonne */
    ui_text(cname + 34, list_y + 10, T("Nome", "Name"), MUTED, F_SMALL);
    ui_text(ckind, list_y + 10, T("Tipo", "Kind"), MUTED, F_SMALL);
    ui_text(csize, list_y + 10, T("Dimensione", "Size"), MUTED, F_SMALL);
    ui_text(cdate, list_y + 10, T("Modificato", "Modified"), MUTED, F_SMALL);
    gfx_rect(lx + 12, list_y + 34, lw - 24, 1, RULE);
    list_y += 38;
    list_h -= 38;
    shown = list_h / 40;
    if (fsel < fscroll) fscroll = fsel;
    if (fsel >= fscroll + shown) fscroll = fsel - shown + 1;
    if (fscroll > fcount - shown) fscroll = fcount - shown;
    if (fscroll < 0) fscroll = 0;
    gfx_clip(lx, list_y, lw, list_h);
    for (i = 0; i < shown + 1 && fscroll + i < fcount; i++) {
        int k = fscroll + i, ry = list_y + i * 40;
        File *f = &fs[frows[k]];
        const char *shown_name = f->dir ? folder_label(fs_base(f->name)) : fs_base(f->name);
        if (k == fsel) gfx_round(lx + 10, ry + 2, lw - 20, 36, 9, ROWSEL, 255);
        else if (ui_hover(lx + 10, ry + 2, lw - 20, 36)) gfx_round(lx + 10, ry + 2, lw - 20, 36, 9, SOFT, 255);
        file_icon(f, cname, ry + 8, 24);
        if (k == fsel && frenaming) text_field(cname + 32, ry + 4, ckind - cname - 44, 32, fren, "", 1, 0);
        else {
            ui_fit(cname + 34, ry + 10, shown_name, INK, k == fsel ? F_BOLD : F_BODY, ckind - cname - 46);
            if (fsearch[0] && fs_base(f->name) != f->name) {          /* dove sta */
                char where[FS_NAME];
                str_copy(where, f->name, FS_NAME);
                parent_of(where);
                ui_fit(cname + 34 + ui_width(shown_name, F_BODY) + 10, ry + 12, folder_label(where), MUTED, F_SMALL, 160);
            }
        }
        ui_fit(ckind, ry + 10, file_kind(f), MUTED, F_BODY, csize - ckind - 10);
        if (!f->dir) { size_text(text, (u64)f->len); ui_text(csize, ry + 10, text, MUTED, F_BODY); }
        else ui_text(csize, ry + 10, "\342\200\224", MUTED, F_BODY);
        date_text(text, f->mtime);
        ui_fit(cdate, ry + 10, text, MUTED, F_BODY, lx + lw - cdate - 12);
        ui_hit(lx + 10, ry + 2, lw - 20, 36, HIT_F_ROW + k);
    }
    if (!fcount) {
        ui_center(lx, list_y + list_h / 2 - 30, lw, fsearch[0] ? T("Nessun file trovato", "No files found") : T("Questa cartella e' vuota", "This folder is empty"), INK, F_BOLD);
        ui_center(lx, list_y + list_h / 2 - 6, lw, T("Trascina qui le tue idee: crea un file o una cartella.", "Create a file or a folder to get started."), MUTED, F_SMALL);
    }
    gfx_clip_off();

    /* barra di stato con le azioni */
    {
        int sy = w->y + w->h - sb, bx;
        gfx_rect(lx, sy, lw, sb - RADIUS, PANEL);
        gfx_round(lx, sy, lw, sb, RADIUS, PANEL, 255);
        gfx_rect(lx, sy, RADIUS, sb, PANEL);
        gfx_rect(lx, sy, lw, 1, RULE);
        str_num(text, (u64)fcount, 1);
        str_copy(text + str_len(text), fcount == 1 ? T(" elemento", " item") : T(" elementi", " items"), 12);
        if (cur) str_copy(text + str_len(text), T(" \267 1 selezionato", " \267 1 selected"), 20);
        if (fstatus_at && ticks - fstatus_at < 300) { str_copy(text + str_len(text), "   ", 4); str_copy(text + str_len(text), fstatus, 80); }
        ui_fit(lx + 16, sy + 8, text, fstatus_at && ticks - fstatus_at < 300 ? ACCENT : MUTED, F_SMALL, lw - 470);
        bx = x + w->w - 12;
        if (fconfirm) {
            bx -= 220;
            gfx_round(bx, sy + 4, 210, 26, 13, 0xe5484d, 255);
            ui_center(bx, sy + 8, 210, T("Premi ancora per eliminare", "Press again to delete"), 0xffffff, F_SMALL);
            ui_hit(bx, sy + 4, 210, 26, HIT_F_DELETE);
        } else if (cur) {
            static const int codes[6] = {HIT_F_DELETE, HIT_F_PASTE, HIT_F_CUT, HIT_F_COPY, HIT_F_RENAME, HIT_F_OPEN};
            static const char *const it[6] = {"Elimina", "Incolla", "Taglia", "Copia", "Rinomina", "Apri"};
            static const char *const en[6] = {"Delete", "Paste", "Cut", "Copy", "Rename", "Open"};
            for (i = 0; i < 6; i++) {
                const char *l = T(it[i], en[i]);
                int bw = ui_width(l, F_SMALL) + 18;
                if (i == 1 && !fclip[0]) continue;
                bx -= bw + 4;
                if (ui_hover(bx, sy + 5, bw, 24)) gfx_round(bx, sy + 5, bw, 24, 12, i == 0 ? 0xfdecec : SOFT, 255);
                ui_text(bx + 9, sy + 8, l, i == 0 ? 0xc53030 : i == 5 ? ACCENT : INK, F_SMALL);
                ui_hit(bx, sy + 5, bw, 24, codes[i]);
            }
        } else if (fclip[0]) {
            bx -= 90;
            ui_button(bx, sy + 5, 82, 24, T("Incolla", "Paste"), 1, HIT_F_PASTE);
        }
    }
}

/* ================= Tiglio Info ================= */

static void info_card(int x, int y, int w, const char *label, const char *value)
{
    gfx_round(x, y, w, 64, 12, SOFT, 255);
    ui_text(x + 14, y + 10, label, MUTED, F_SMALL);
    ui_fit(x + 14, y + 30, value, INK, F_BOLD, w - 24);
}

static void draw_about(Window *w, int x, int y)
{
    char a[40], b[40], c[64];
    int cw = (w->w - 60) / 2;
    gfx_grad(x, y, w->w, 150, 0, dark_mode ? 0x123a2d : 0xe3f5ec, CARD);
    gfx_glow(x + 90, y + 76, 90, 0x2bb583, 50);
    gfx_logo(x + 34, y + 20, 112);
    ui_text(x + 168, y + 34, "Tiglio OS", INK, F_HERO);
    ui_text(x + 170, y + 84, T("Versione " TIGLIO_VERSION " \267 open source, licenza MIT", "Version " TIGLIO_VERSION " \267 open source, MIT license"), MUTED, F_BODY);
    ui_text(x + 170, y + 108, T("Scritto da zero. Nessun account, nessun dato raccolto.", "Written from scratch. No accounts, no data collected."), MUTED, F_SMALL);
    str_num(a, boot->ram_bytes / (1024 * 1024), 1);
    str_copy(a + str_len(a), " MB", 4);
    info_card(x + 20, y + 168, cw, T("Memoria", "Memory"), a);
    str_num(b, (u64)screen_w, 1);
    str_copy(b + str_len(b), " \327 ", 4);
    str_num(b + str_len(b), (u64)screen_h, 1);
    info_card(x + 40 + cw, y + 168, cw, T("Schermo", "Display"), b);
    if (disk_state == DISK_OK) {
        char u[24], t[24];
        size_text(u, fs_used_bytes());
        size_text(t, fs_total_bytes());
        str_copy(c, u, 24);
        str_copy(c + str_len(c), T(" usati di ", " used of "), 12);
        str_copy(c + str_len(c), t, 24);
    } else str_copy(c, T("Nessun disco dati", "No data disk"), 40);
    info_card(x + 20, y + 244, cw, T("Disco dati", "Data disk"), c);
    if (net_ip()) { str_copy(a, T("Collegato \267 ", "Online \267 "), 20); net_format_ip(a + str_len(a), net_ip()); }
    else str_copy(a, T("Non collegato", "Offline"), 20);
    info_card(x + 40 + cw, y + 244, cw, T("Rete", "Network"), a);
    ui_text(x + 22, y + 326, "github.com/lemon101-ctrl/tiglio-os", ACCENT, F_SMALL);
}
