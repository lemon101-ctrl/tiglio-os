/* Accensione e spegnimento: la foglia che si accende nel buio, il nome che
   appare una lettera alla volta, la barra che segue i passi veri dell'avvio.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define BG      0x05090a
#define GREEN   0x2bb583

static int progress;                    /* 0-1000, dai passi veri */
static const char *step_label = "";

static u32 blend(u32 a, u32 b, int k)   /* k = 0 tutto a, 255 tutto b */
{
    u32 r = ((a >> 16 & 255) * (u32)(255 - k) + (b >> 16 & 255) * (u32)k) / 255;
    u32 g = ((a >> 8 & 255) * (u32)(255 - k) + (b >> 8 & 255) * (u32)k) / 255;
    u32 c = ((a & 255) * (u32)(255 - k) + (b & 255) * (u32)k) / 255;
    return r << 16 | g << 8 | c;
}

static int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

static void background(void)
{
    gfx_rect(0, 0, screen_w, screen_h, BG);
    gfx_grad(0, screen_h - 240, screen_w, 240, 0, BG, blend(BG, 0xe8c872, 18));
}

/* t in centesimi di secondo dall'inizio dell'animazione; bar < 0: niente barra */
static void scene(int t, int bar, const char *label, int fade)
{
    static const char name[] = "TIGLIO";
    int cx = screen_w / 2, ly = screen_h * 31 / 100, size, k, x, tw = 0, title_y, a;
    char one[2] = {0, 0};

    background();
    a = clamp255(t * 255 / 90);
    gfx_glow(cx, ly + 56, 330, GREEN, 70 * a / 255 + (t > 90 ? (int)((t / 4) % 20 < 10 ? (t / 4) % 10 : 10 - (t / 4) % 10) : 0));
    size = 96 + 16 * (t < 70 ? t : 70) / 70;
    gfx_alpha(clamp255((t - 10) * 255 / 60));
    gfx_logo(cx - size / 2, ly + 56 - size / 2, size);
    gfx_alpha(255);

    title_y = ly + 56 + 56 + 30;
    for (k = 0; name[k]; k++) { one[0] = name[k]; tw += ui_width(one, F_HERO) + 14; }
    tw -= 14;
    x = cx - tw / 2;
    for (k = 0; name[k]; k++) {                         /* una lettera alla volta */
        int la = clamp255((t - 60 - k * 9) * 255 / 30);
        one[0] = name[k];
        ui_text(x, title_y + (255 - la) / 40, one, blend(BG, 0xf4f8f2, la), F_HERO);
        x += ui_width(one, F_HERO) + 14;
    }
    {
        const char *sub = T("SISTEMA OPERATIVO", "OPERATING SYSTEM");
        int sa = clamp255((t - 120) * 255 / 40), sw = 0;
        for (k = 0; sub[k]; k++) { one[0] = sub[k]; sw += ui_width(one, F_SMALL) + 5; }
        ui_text_spaced(cx - (sw - 5) / 2, title_y + 52, sub, blend(BG, 0x9fb3aa, sa), F_SMALL, 5);
    }
    if (bar >= 0) {
        int ba = clamp255((t - 100) * 255 / 40);
        ui_progress(cx - 150, screen_h * 70 / 100, 300, 6, bar, blend(BG, 0x2a3331, ba));
        if (ba > 0 && label[0]) ui_center(0, screen_h * 70 / 100 + 18, screen_w, label, blend(BG, 0xb8c7c0, ba), F_SMALL);
    }
    ui_center(0, screen_h - 46, screen_w, T("Versione " TIGLIO_VERSION " \267 open source \267 nessun dato raccolto",
                                            "Version " TIGLIO_VERSION " \267 open source \267 no data collected"),
              blend(BG, 0x7f948b, clamp255((t - 140) * 255 / 40)), F_SMALL);
    if (fade > 0) gfx_round(0, 0, screen_w, screen_h, 0, BG, fade);
}

/* Un fotogramma durante i passi dell'avvio, prima che ci sia l'orologio. */
void splash_frame(int done, int total, const char *label)
{
    progress = total ? done * 800 / total : 0;          /* l'ultimo 20% e' la rete */
    step_label = label;
    background();
    gfx_flip();
}

static void wait_frame(u64 from)
{
    while (ticks < from + 3) __halt();
}

void splash_play(int (*ready)(void))
{
    u64 start = ticks, frame;
    int shown = 0, t = 0, done = 0, end_at = -1;
    for (;;) {
        int target, ok;
        frame = ticks;
        t = (int)(frame - start);
        ok = ready ? ready() : 1;
        target = ok ? 1000 : progress + (t > 120 ? (t - 120) / 4 : 0);
        if (!ok && target > 960) target = 960;
        shown += (target - shown) / 5 + (target > shown ? 1 : 0);
        if (shown > 1000) shown = 1000;
        if (!done && ((ok && t >= 230 && shown >= 990) || t >= 450)) { done = 1; end_at = t; }
        scene(t, shown, ok ? T("Pronto", "Ready") : t < 120 ? step_label : T("Connessione alla rete\342\200\246", "Connecting to the network\342\200\246"),
              done ? clamp255((t - end_at) * 255 / 30) : 0);
        gfx_flip();
        if (done && t - end_at >= 32) break;
        wait_frame(frame);
    }
}

void splash_goodbye(int restart)
{
    u64 start = ticks, frame;
    int cx = screen_w / 2, cy = screen_h * 45 / 100, t;
    for (;;) {
        frame = ticks;
        t = (int)(frame - start);
        if (t > 110) break;
        background();
        gfx_glow(cx, cy, 260, GREEN, 60 * clamp255(255 - t * 2) / 255 + 10);
        gfx_alpha(clamp255(255 - (t - 60) * 6));
        gfx_logo(cx - 48, cy - 48, 96);
        gfx_alpha(255);
        ui_center(0, cy + 70, screen_w, restart ? T("Riavvio\342\200\246", "Restarting\342\200\246") : T("Arrivederci", "Goodbye"),
                  blend(BG, 0xdfe8e3, clamp255(255 - (t - 60) * 6)), F_TITLE);
        if (t < 20) gfx_round(0, 0, screen_w, screen_h, 0, BG, 255 - t * 12);
        gfx_flip();
        wait_frame(frame);
    }
    gfx_rect(0, 0, screen_w, screen_h, 0);
    gfx_flip();
}
