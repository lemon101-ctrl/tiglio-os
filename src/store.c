/* Tiglio Store: catalogo online, scaricamento, controllo SHA-256,
   installazione e aggiornamenti. SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define STORE_URL "https://raw.githubusercontent.com/lemon101-ctrl/tiglio-store/main/"

CatApp cat_apps[CAT_MAX];
int cat_count;
int store_state;                    /* STORE_* */
static int active = -1;             /* app in scaricamento */
static int wanted[CAT_MAX];         /* in coda */
static int catalog_wanted, updated;

static int field(const char **p, char *out, int max)
{
    int n = 0;
    while (**p && **p != '|' && **p != '\n' && **p != '\r') {
        if (n < max - 1) out[n++] = **p;
        (*p)++;
    }
    out[n] = 0;
    if (**p == '|') { (*p)++; return 1; }
    return 0;
}

/* Il nome di un'app finisce in percorsi e sul disco: solo caratteri innocui. */
static int safe_id(const char *s)
{
    int n;
    for (n = 0; s[n]; n++)
        if (!((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= '0' && s[n] <= '9') || s[n] == '-')) return 0;
    return n > 0 && n < 16 && !str_eq(s, "catalog");
}

/* Righe: id|versione|categoria|tipo|byte|sha256|autore|nome it|nome en|descr it|descr en */
static void parse(const char *p)
{
    cat_count = 0;
    while (*p && cat_count < CAT_MAX) {
        CatApp *a = &cat_apps[cat_count];
        char category[8], type[8], size[12];
        int ok = *p != '#';
        ok = ok && field(&p, a->id, sizeof(a->id)) && field(&p, a->version, sizeof(a->version)) &&
             field(&p, category, sizeof(category)) && field(&p, type, sizeof(type)) &&
             field(&p, size, sizeof(size)) && field(&p, a->sha, sizeof(a->sha)) &&
             field(&p, a->author, sizeof(a->author)) && field(&p, a->name_it, sizeof(a->name_it)) &&
             field(&p, a->name_en, sizeof(a->name_en)) && field(&p, a->desc_it, sizeof(a->desc_it));
        if (ok) {
            const char *s;
            field(&p, a->desc_en, sizeof(a->desc_en));
            a->game = str_eq(category, "game");
            a->semi = str_eq(type, "semi");
            for (a->size = 0, s = size; *s >= '0' && *s <= '9'; s++) a->size = a->size * 10 + *s - '0';
            if (safe_id(a->id) && (a->semi || str_eq(type, "tig")) && a->size > 0 && a->size <= APP_MAX) cat_count++;
        }
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
}

void store_init(void)
{
    int slot = apps_find("catalog"), len;
    const u8 *text;
    if (slot >= 0 && (text = apps_data(slot, &len)) != 0) parse((const char *)text);
}

int store_find(const char *id)
{
    int i;
    for (i = 0; i < cat_count; i++)
        if (str_eq(cat_apps[i].id, id)) return i;
    return -1;
}

void store_refresh(void)
{
    catalog_wanted = 1;
    store_state = STORE_LOADING;
}

void store_install(int i)
{
    if (i >= 0 && i < cat_count && i != active) wanted[i] = 1;
}

/* -1 non in scaricamento, altrimenti percentuale (0 = in coda) */
int store_progress(int i)
{
    int done;
    if (i == active) {
        done = web_fetch_bytes() * 100 / cat_apps[i].size;
        return done > 99 ? 99 : done;
    }
    return i >= 0 && wanted[i] ? 0 : -1;
}

static void catalog_done(int ok, u8 *data, int len)
{
    int i;
    if (!ok || len <= 0) { store_state = STORE_OFFLINE; return; }
    data[len] = 0;
    apps_install("catalog", "1", data, len);
    for (i = 0; i < CAT_MAX; i++) wanted[i] = 0;
    parse((const char *)data);
    store_state = STORE_READY;
    if (!updated) {                 /* aggiornamenti automatici */
        updated = 1;
        for (i = 0; i < cat_count; i++) {
            int slot = apps_find(cat_apps[i].id);
            if (slot >= 0 && !str_eq(apps_entry(slot)->version, cat_apps[i].version)) wanted[i] = 1;
        }
    }
}

static void app_done(int ok, u8 *data, int len)
{
    static char built[FS_SIZE];
    const CatApp *a;
    char sum[65];
    int i = active;
    active = -1;
    if (i < 0) return;
    a = &cat_apps[i];
    if (!ok) { store_state = STORE_FAILED; return; }
    sha256_hex(data, len, sum);
    if (len != a->size || !str_eq(sum, a->sha)) { store_state = STORE_DAMAGED; return; }
    if (a->semi) {                  /* sorgente: si compila sul tuo PC */
        data[len] = 0;
        len = tig_build((const char *)data, built);
        if (!len) { store_state = STORE_FAILED; return; }
        data = (u8 *)built;
    }
    if (!apps_install(a->id, a->version, data, len)) { store_state = STORE_FULL; return; }
    store_state = STORE_READY;
}

void store_poll(void)
{
    char url[160];
    int i;
    if (web_fetch_busy() || !net_ip()) return;
    str_copy(url, STORE_URL, sizeof(url));
    if (catalog_wanted) {
        str_copy(url + str_len(url), "catalog.txt", 16);
        if (web_fetch(url, catalog_done)) catalog_wanted = 0;
        return;
    }
    for (i = 0; i < cat_count && !wanted[i]; i++) ;
    if (i == cat_count) return;
    str_copy(url + str_len(url), "apps/", 8);
    str_copy(url + str_len(url), cat_apps[i].id, 20);
    str_copy(url + str_len(url), cat_apps[i].semi ? ".semi" : ".tig", 8);
    if (web_fetch(url, app_done)) { active = i; wanted[i] = 0; }
}

int store_busy(void) { return active >= 0 || catalog_wanted || store_state == STORE_LOADING; }

/* Il browser ha interrotto uno scaricamento (o la rete manca). */
void store_cancelled(void)
{
    if (active >= 0) { wanted[active] = 1; active = -1; }
}
