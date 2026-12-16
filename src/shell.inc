/* Notifiche, accensione e blocco, finestre ingrandite e ridotte, download dal
   terminale (get), Tiglio Defender e Impostazioni. Incluso da ui.inc.
   SPDX-License-Identifier: MIT */

enum { HIT_MAX = 2, HIT_MIN = 3, HIT_BELL = 91, HIT_CLEAR = 92, HIT_DND = 93, HIT_POWER = 94, HIT_PMENU = 95,
       HIT_SEC = 900, HIT_ROW = 950, HIT_LOCKED = 99 };

/* ---------- notifiche ---------- */

#define NOTICES 12
typedef struct { char title[40], text[100]; u64 at; } Notice;
static Notice notices[NOTICES];
static int notice_count, notice_panel, unread;

void notify(const char *title, const char *text)
{
    int i;
    if (notice_count == NOTICES) {
        for (i = 1; i < NOTICES; i++) notices[i - 1] = notices[i];
        notice_count--;
    }
    str_copy(notices[notice_count].title, title, sizeof(notices[0].title));
    str_copy(notices[notice_count].text, text, sizeof(notices[0].text));
    notices[notice_count].at = ticks ? ticks : 1;
    notice_count++;
    if (!dnd) audio_chime();
    unread++;
}

static void draw_bell(int x, int y, u32 color)
{
    gfx_round(x + 2, y, 12, 12, 6, color, 255);
    gfx_rect(x + 2, y + 6, 12, 6, color);
    gfx_rect(x, y + 11, 16, 2, color);
    gfx_round(x + 6, y + 14, 4, 3, 1, color, 255);
}

static void draw_toasts(void)
{
    int i, shown = 0;
    if (dnd || notice_panel) return;
    for (i = notice_count - 1; i >= 0 && shown < 3; i--) {
        int x = screen_w - 372, y = TOPBAR + 12 + shown * 80;
        if (ticks - notices[i].at > 600) continue;
        gfx_shadow(x, y, 356, 70, 16, 18, 70);
        gfx_round(x, y, 356, 70, 16, 0x1b1f24, 238);
        gfx_round(x + 14, y + 16, 38, 38, 12, ACCENT, 255);
        draw_bell(x + 25, y + 26, 0xffffff);
        ui_fit(x + 64, y + 12, notices[i].title, 0xffffff, F_BOLD, 280);
        ui_fit(x + 64, y + 36, notices[i].text, 0xc9d1d9, F_SMALL, 280);
        ui_hit(x, y, 356, 70, HIT_BELL);
        shown++;
    }
}

static void draw_notice_panel(void)
{
    int i, x = screen_w - 392, y = TOPBAR + 8, h = 420;
    gfx_shadow(x, y, 380, h, 20, 26, 90);
    gfx_round(x, y, 380, h, 20, dark_mode ? 0x22262c : 0xffffff, 250);
    ui_text(x + 20, y + 16, T("Notifiche", "Notifications"), INK, F_TITLE);
    ui_button(x + 252, y + 16, 108, 30, T("Cancella", "Clear all"), 1, HIT_CLEAR);
    if (!notice_count) ui_text(x + 20, y + 74, T("Nessuna notifica", "No notifications"), MUTED, F_BODY);
    for (i = 0; i < notice_count && i < 6; i++) {
        Notice *n = &notices[notice_count - 1 - i];
        int ry = y + 64 + i * 54;
        gfx_round(x + 12, ry, 356, 48, 12, SOFT, 255);
        ui_fit(x + 26, ry + 5, n->title, INK, F_BOLD, 330);
        ui_fit(x + 26, ry + 26, n->text, MUTED, F_SMALL, 330);
    }
    gfx_rect(x + 20, y + h - 58, 340, 1, RULE);
    ui_text(x + 20, y + h - 44, T("Non disturbare", "Do not disturb"), INK, F_BODY);
    gfx_round(x + 306, y + h - 44, 48, 26, 13, dnd ? ACCENT : RULE, 255);
    gfx_round(x + (dnd ? 330 : 309), y + h - 41, 20, 20, 10, 0xffffff, 255);
    ui_hit(x + 300, y + h - 48, 60, 34, HIT_DND);
    ui_hit(x, y, 380, h, HIT_BELL + 1000);           /* il pannello non lascia passare i clic */
}

/* ---------- accensione e blocco ---------- */

static int locked, power_menu;

static void draw_power_menu(void)
{
    static const char *const it[3] = {"Blocca lo schermo", "Riavvia", "Spegni"};
    static const char *const en[3] = {"Lock screen", "Restart", "Shut down"};
    int i, x = 8, y = TOPBAR + 6;
    gfx_shadow(x, y, 240, 3 * 44 + 16, 16, 22, 90);
    gfx_round(x, y, 240, 3 * 44 + 16, 16, dark_mode ? 0x22262c : 0xffffff, 250);
    for (i = 0; i < 3; i++) {
        int ry = y + 8 + i * 44;
        if (ui_hover(x + 8, ry, 224, 40)) gfx_round(x + 8, ry, 224, 40, 10, i == 2 ? 0xfdecec : SOFT, 255);
        ui_text(x + 24, ry + 9, T(it[i], en[i]), i == 2 ? 0xc53030 : INK, F_BODY);
        ui_hit(x + 8, ry, 224, 40, HIT_PMENU + i);
    }
}

static void draw_lock(void)
{
    char t[16];
    clock_text(t);
    gfx_round(0, 0, screen_w, screen_h, 0, 0x000000, 110);
    ui_center(0, screen_h / 2 - 90, screen_w, t, 0xffffff, F_HERO);
    ui_center(0, screen_h / 2 - 30, screen_w, "Tiglio OS", 0xdbe4ee, F_TITLE);
    ui_center(0, screen_h / 2 + 40, screen_w, T("Premi un tasto o fai clic per entrare", "Press a key or click to enter"), 0xc9d1d9, F_BODY);
}

static void power_action(int i)
{
    power_menu = 0;
    if (i == 0) locked = 1;
    else if (i == 1) reset(0);
    else reset(2);
}

/* ---------- finestre: ingrandisci e riduci ---------- */

static int resizable(int id) { return id == WEB || id == STORE || id == FILES || id == NOTES || id == SETTINGS || id == TERM || id == CODE; }

static void toggle_max(int id)
{
    Window *w = &win[id];
    if (!resizable(id)) return;
    if (w->max) { w->x = w->sx; w->y = w->sy; w->w = w->sw; w->h = w->sh; w->max = 0; return; }
    w->sx = w->x; w->sy = w->y; w->sw = w->w; w->sh = w->h;
    w->x = 0;
    w->y = TOPBAR;
    w->w = screen_w;
    w->h = screen_h - TOPBAR - 76;
    w->max = 1;
}

static void minimize(int id)
{
    int i;
    win[id].min = 1;
    for (i = 0; i < APPS - 1 && order[i] != id; i++) ;
    for (; i > 0; i--) order[i] = order[i - 1];
    order[0] = id;
}

/* ---------- download dal terminale ---------- */

static int get_state;              /* 0 niente, 1 scarica, 2 chiede se convertire, 3 chiede se aprire */
static char get_entry[24];

static void get_name(const char *url, char *out)
{
    const char *u = url, *last = url;
    int n = 0;
    for (; *u && *u != '?' && *u != '#'; u++)
        if (*u == '/') last = u + 1;
    while (last < u && n < 60) {
        char c = *last++;
        out[n++] = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ? c : '_';
    }
    out[n] = 0;
    if (!n) str_copy(out, "download", 16);
    if (n > 16) { char tail[8]; memcpy(tail, out + n - 6, 7); out[9] = '~'; memcpy(out + 10, tail, 7); }
}

static int is_program(const u8 *d, int len, char kind)
{
    if (kind == 'w') return len > 2 && d[0] == 'M' && d[1] == 'Z';
    return len > 4 && d[0] == 'T' && d[1] == 'I' && d[2] == 'G';
}

static void get_done(int ok, u8 *data, int len)
{
    char why[80], line[COLS + 1], num[16];
    if (!ok) { get_state = 0; print(T("Download non riuscito", "Download failed")); return; }
    if (len > APP_MAX) { get_state = 0; print(T("File troppo grande: massimo 255 KB per ora", "File too big: 255 KB at most for now")); return; }
    if (defender_on && defender_check(data, len, why, sizeof(why))) {
        get_state = 0;
        print(T("Tiglio Defender ha bloccato il file:", "Tiglio Defender blocked the file:"));
        print(why);
        notify("Tiglio Defender", why);
        return;
    }
    if (!apps_install(get_entry, "dl", data, len)) { get_state = 0; print(T("Spazio esaurito", "No space left")); return; }
    str_copy(line, T("Salvato ", "Saved "), 12);
    str_copy(line + str_len(line), get_entry, 24);
    str_copy(line + str_len(line), " (", 3);
    str_num(num, (len + 1023) / 1024, 1);
    str_copy(line + str_len(line), num, 12);
    str_copy(line + str_len(line), " KB)", 5);
    print(line);
    notify(T("Download completato", "Download complete"), get_entry);
    if (is_program(data, len, 'w')) {
        get_state = 2;
        print(T("E' un programma Windows (.exe). Lo converto in .tig? (s/n)", "It is a Windows program (.exe). Convert it to .tig? (y/n)"));
    } else if (is_program(data, len, 't')) {
        get_state = 3;
        print(T("E' un programma .tig. Lo apro? (s/n)", "It is a .tig program. Open it? (y/n)"));
    } else get_state = 0;
}

static void get_start(const char *arg)
{
    char url[URL_LEN], name[64];
    if (!*arg) { print(T("Uso: get INDIRIZZO (scarica un file)", "Usage: get ADDRESS (downloads a file)")); return; }
    if (web_fetch_busy()) { print(T("La rete e' occupata, riprova tra poco", "The network is busy, try again shortly")); return; }
    url[0] = 0;
    if (!url_starts(arg, "http://") && !url_starts(arg, "https://")) str_copy(url, "https://", 9);
    str_copy(url + str_len(url), arg, URL_LEN - str_len(url));
    get_name(url, name);
    str_copy(get_entry, "dl:", 4);
    str_copy(get_entry + 3, name, 20);
    if (!web_fetch(url, get_done)) { print(T("La rete e' occupata", "The network is busy")); return; }
    get_state = 1;
    print(T("Scarico...", "Downloading..."));
}

static void convert_download(void)
{
    static char report[120];
    char target[24], why[80];
    u8 *tig;
    int slot = apps_find(get_entry), len, n, k;
    const u8 *data = slot >= 0 ? apps_data(slot, &len) : 0;
    if (!data) { print(T("File non trovato", "File not found")); return; }
    n = pe_convert(data, len, &tig, report, sizeof(report));
    if (!n) {
        print(T("Conversione non possibile:", "Cannot convert:"));
        print(report);
        print(T("Funzionano solo i piccoli programmi da console.", "Only small console programs work."));
        return;
    }
    if (defender_on && defender_check(tig, n, why, sizeof(why))) {
        print(why);
        kfree(tig);
        return;
    }
    str_copy(target, get_entry, 24);
    k = str_len(target);
    if (k > 4 && (target[k - 4] == '.')) target[k - 4] = 0;
    if (str_len(target) > 15) target[15] = 0;
    str_copy(target + str_len(target), ".tig", 5);
    if (!apps_install(target, "dl", tig, n)) { print(T("Spazio esaurito", "No space left")); kfree(tig); return; }
    kfree(tig);
    str_copy(get_entry, target, 24);
    {
        char line[COLS + 1];
        str_copy(line, T("Convertito in ", "Converted to "), 20);
        str_copy(line + str_len(line), target, 24);
        print(line);
    }
    print(T("Lo apro? (s/n)", "Open it? (y/n)"));
    get_state = 3;
}

/* Le risposte s/n alle domande di get. 1 se il comando era una risposta. */
static int get_answer(const char *cmd)
{
    int yes = cmd[0] == 's' || cmd[0] == 'y' || cmd[0] == 'S' || cmd[0] == 'Y';
    int state = get_state;
    if (state < 2) return 0;
    get_state = 0;
    if (!yes) { print(T("Va bene, il file resta nei download", "OK, the file stays in your downloads")); return 1; }
    if (state == 2) convert_download();
    else {
        int slot = apps_find(get_entry);
        if (slot >= 0) { open_installed(slot); bring_front(TERM); }
    }
    return 1;
}

/* ---------- Tiglio Defender ---------- */

static char defender_last[80];

static void defender_scan_all(void)
{
    char why[80], num[12];
    int i, checked = 0, found = 0, len;
    for (i = 0; i < FS_FILES; i++)
        if (fs[i].used && !fs[i].dir) {
            File *f = fs_find(fs[i].name);
            checked++;
            if (f && defender_check((const u8 *)f->data, f->len, why, sizeof(why))) { found++; notify(f->name, why); }
        }
    for (i = 0; i < APP_SLOTS; i++) {
        const AppEntry *e = apps_entry(i);
        const u8 *d;
        if (!e || str_eq(e->name, "catalog") || !(d = apps_data(i, &len))) continue;
        checked++;
        if (defender_check(d, len, why, sizeof(why))) { found++; notify(e->name, why); }
    }
    str_num(num, checked, 1);
    str_copy(defender_last, num, 12);
    str_copy(defender_last + str_len(defender_last), T(" file controllati, minacce: ", " files checked, threats: "), 40);
    str_num(num, found, 1);
    str_copy(defender_last + str_len(defender_last), num, 12);
    notify("Tiglio Defender", defender_last);
}

/* ---------- Impostazioni ---------- */

static int settings_section, settings_sel;
static const u32 accents[6] = {0x178a5e, 0x2563eb, 0x7c3aed, 0xea580c, 0xdb2777, 0x0d9488};

static const char *settings_title(int s)
{
    static const char *const it[5] = {"Personalizza", "Sistema", "Sicurezza", "Rete e dispositivi", "Accensione"};
    static const char *const en[5] = {"Personalize", "System", "Security", "Network and devices", "Power"};
    return T(it[s], en[s]);
}

/* Riga i della sezione: etichetta e valore. Ritorna quante righe ha la sezione. */
static int settings_row(int s, int i, const char **label, const char **value)
{
    static char text[4][COLS + 1];
    static const char *const color_it[6] = {"Verde", "Blu", "Viola", "Arancio", "Rosa", "Turchese"};
    static const char *const color_en[6] = {"Green", "Blue", "Purple", "Orange", "Pink", "Teal"};
    static const char *const paper_it[4] = {"Bosco", "Oceano", "Tramonto", "Grafite"};
    static const char *const paper_en[4] = {"Forest", "Ocean", "Sunset", "Graphite"};
    static const char *const pointer_it[4] = {"Bianco", "Nero", "Giallo", "Grande"};
    static const char *const pointer_en[4] = {"White", "Black", "Yellow", "Large"};
    *label = *value = "";
    if (s == 0) {
        switch (i) {
        case 0: *label = T("Tema", "Theme"); *value = dark_mode ? T("Scuro", "Dark") : T("Chiaro", "Light"); break;
        case 1: *label = T("Colore", "Accent color"); *value = T(color_it[accent], color_en[accent]); break;
        case 2: *label = T("Sfondo", "Wallpaper"); *value = T(paper_it[wallpaper], paper_en[wallpaper]); break;
        case 3: *label = T("Puntatore", "Pointer"); *value = T(pointer_it[cursor_style], pointer_en[cursor_style]); break;
        case 4: *label = T("Orologio", "Clock"); *value = clock24 ? T("24 ore", "24 hours") : T("12 ore", "12 hours"); break;
        case 5: *label = T("Icone sul desktop", "Desktop icons"); *value = show_icons ? T("Visibili", "Shown") : T("Nascoste", "Hidden"); break;
        }
        return 6;
    }
    if (s == 1) {
        switch (i) {
        case 0: *label = T("Lingua", "Language"); *value = T("Italiano", "English"); break;
        case 1: *label = T("Tastiera", "Keyboard"); *value = layout_it ? T("Italiana", "Italian") : T("Americana", "US"); break;
        case 2: *label = T("Notifiche", "Notifications"); *value = dnd ? T("Non disturbare", "Do not disturb") : T("Attive", "On"); break;
        case 3: {
            int used = 0, k;
            for (k = 0; k < APP_SLOTS; k++) if (apps_entry(k)) used++;
            str_num(text[0], used, 1);
            str_copy(text[0] + str_len(text[0]), T(" posti su 28", " of 28 slots"), 16);
            *label = T("App e download", "Apps and downloads"); *value = text[0];
            break;
        }
        case 4:
            str_num(text[1], boot->ram_bytes / (1024 * 1024), 1);
            str_copy(text[1] + str_len(text[1]), " MB", 4);
            *label = "RAM"; *value = text[1];
            break;
        case 5: *label = T("Versione", "Version"); *value = "Tiglio OS " TIGLIO_VERSION; break;
        case 6:
            str_num(text[2], audio_volume, 1);
            str_copy(text[2] + str_len(text[2]), "%", 2);
            *label = T("Volume", "Volume"); *value = audio_ready() ? text[2] : T("nessun audio", "no audio");
            break;
        case 7: *label = T("Suono di prova", "Test sound"); *value = T("Suona", "Play"); break;
        case 8: *label = T("Aggiornamenti automatici", "Automatic updates"); *value = auto_update ? T("Attivi", "On") : T("Spenti", "Off"); break;
        case 9: *label = update_status_line(); *value = T("Controlla ora", "Check now"); break;
        }
        return 10;
    }
    if (s == 2) {
        switch (i) {
        case 0: *label = T("Protezione in tempo reale", "Real-time protection"); *value = defender_on ? T("Attiva", "On") : T("Disattivata", "Off"); break;
        case 1: *label = T("Scansiona tutti i file", "Scan all files"); *value = T("Avvia", "Start"); break;
        case 2: *label = T("Ultima scansione", "Last scan"); *value = defender_last[0] ? defender_last : T("mai", "never"); break;
        }
        return 3;
    }
    if (s == 3) {
        switch (i) {
        case 0: cable_text(text[2]); *label = text[2]; break;
        case 1: wifi_text(text[3]); *label = text[3]; break;
        case 2: bluetooth_text(text[0]); *label = text[0]; break;
        case 3: *label = disk_text(); break;
        case 4: audio_text(text[1]); *label = text[1]; break;
        }
        return 5;
    }
    switch (i) {
    case 0: *label = T("Blocca lo schermo", "Lock screen"); break;
    case 1: *label = T("Riavvia", "Restart"); break;
    case 2: *label = T("Spegni", "Shut down"); break;
    }
    return 3;
}

static void settings_click(int s, int i)
{
    if (s == 0) {
        if (i == 0) dark_mode = !dark_mode;
        else if (i == 1) accent = (accent + 1) % 6;
        else if (i == 2) wallpaper = (wallpaper + 1) % 4;
        else if (i == 3) cursor_style = (cursor_style + 1) % 4;
        else if (i == 4) clock24 = !clock24;
        else if (i == 5) show_icons = !show_icons;
        ui_accent = accents[accent];
    } else if (s == 1) {
        if (i == 0) { lang_it = !lang_it; create_guide(); }
        else if (i == 1) layout_it = !layout_it;
        else if (i == 2) dnd = !dnd;
        else if (i == 6) { audio_volume = audio_volume >= 100 ? 0 : audio_volume + 10; audio_chime(); }
        else if (i == 7) { audio_chime(); return; }
        else if (i == 8) auto_update = !auto_update;
        else if (i == 9) { update_check_now(); return; }
        else return;
    } else if (s == 2) {
        if (i == 0) {
            defender_on = !defender_on;
            notify("Tiglio Defender", defender_on ? T("Protezione attivata", "Protection turned on")
                                                  : T("Protezione disattivata", "Protection turned off"));
        } else if (i == 1) { defender_scan_all(); return; }
        else return;
    } else if (s == 4) { power_action(i); return; }
    else return;
    save_settings();
}

/* Frecce su e giu' scelgono la riga, sinistra e destra la sezione, Invio la cambia. */
static void settings_key(int type)
{
    const char *label, *value;
    int n = settings_row(settings_section, 0, &label, &value);
    if (type == EV_UP && settings_sel > 0) settings_sel--;
    else if (type == EV_DOWN && settings_sel < n - 1) settings_sel++;
    else if (type == EV_LEFT && settings_section > 0) { settings_section--; settings_sel = 0; }
    else if (type == EV_RIGHT && settings_section < 4) { settings_section++; settings_sel = 0; }
    else if (type == -1) settings_click(settings_section, settings_sel);
}

static void settings_draw(Window *w, int x, int y)
{
    int i, n, h = w->h - HEAD, cx = x + 210, cw = w->w - 230;
    const char *label, *value;
    gfx_rect(x, y, 190, h - RADIUS, SOFT);
    gfx_round(x, y + h - 2 * RADIUS, 190, 2 * RADIUS, RADIUS, SOFT, 255);
    gfx_rect(x + RADIUS, y + h - 2 * RADIUS, 190 - RADIUS, 2 * RADIUS, SOFT);
    for (i = 0; i < 5; i++) {
        int by = y + 16 + i * 42, on = i == settings_section;
        if (on || ui_hover(x + 10, by, 170, 36)) gfx_round(x + 10, by, 170, 36, 10, on ? ACCENT : RULE, 255);
        ui_fit(x + 24, by + 8, settings_title(i), on ? 0xffffff : INK, on ? F_BOLD : F_BODY, 150);
        ui_hit(x + 10, by, 170, 36, HIT_SEC + i);
    }
    ui_text(cx, y + 16, settings_title(settings_section), INK, F_TITLE);
    n = settings_row(settings_section, 0, &label, &value);
    gfx_round(cx - 4, y + 62, cw, n * 50 + 8, 14, SOFT, 255);
    for (i = 0; i < n; i++) {
        int ry = y + 66 + i * 50, action = settings_section != 3 && !(settings_section == 1 && i >= 3 && i <= 5) &&
                                           !(settings_section == 2 && i == 2);
        settings_row(settings_section, i, &label, &value);
        if (action && settings_sel == i) gfx_round(cx, ry, cw - 8, 46, 10, RULE, 255);
        if (action && ui_hover(cx, ry, cw - 8, 46)) gfx_round(cx, ry, cw - 8, 46, 10, RULE, 255);
        ui_fit(cx + 14, ry + 12, label, settings_section == 4 && i == 2 ? 0xc53030 : INK, F_BODY, cw - 200);
        if (settings_section == 0 && i == 1) gfx_round(cx + cw - 70 - ui_width(value, F_BOLD) - 26, ry + 15, 16, 16, 8, ACCENT, 255);
        ui_text(cx + cw - 50 - ui_width(value, F_BOLD), ry + 12, value, ACCENT, F_BOLD);
        if (action) {
            gfx_glyph(G_FORWARD, cx + cw - 40, ry + 15, 0x9ca3af);
            ui_hit(cx, ry, cw - 8, 46, HIT_ROW + i);
        }
    }
    if (settings_section == 2)
        ui_fit(cx, y + 66 + n * 50 + 24, T("Controlla i file scaricati e i programmi prima di avviarli.",
                                           "Checks downloaded files and programs before they run."), MUTED, F_SMALL, cw);
}
