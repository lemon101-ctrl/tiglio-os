/* Icone 12x12 delle applicazioni, disegnate per Tiglio.
   . trasparente  w bianco  k scuro  g verde  r rosso  b blu  y giallo  s grigio
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

static const char *icons[8][12] = {
    {"kkkkkkkkkkkk", "kssssssssssk", "kkkkkkkkkkkk", "kkkkkkkkkkkk", "kkgkkkkkkkkk", "kkkgkkkkkkkk",
     "kkkkgkkkkkkk", "kkkgkkkkkkkk", "kkgkkggggkkk", "kkkkkkkkkkkk", "kkkkkkkkkkkk", "kkkkkkkkkkkk"},
    {"..wwwwwwww..", "..wwwwwwwww.", "..wkkkkkwww.", "..wwwwwwwww.", "..wkkkkkkkw.", "..wwwwwwwww.",
     "..wkkkkkkkw.", "..wwwwwwwww.", "..wkkkkkwww.", "..wwwwwwwww.", "..wwwwwwwww.", "..sssssssss."},
    {"....wwww....", "..wwrrwwww..", ".wwwrrwbbww.", ".wwwwwwbbww.", "wyywwwwwwwww", "wyywwwwwwggw",
     "wwwwwwwwwggw", "wwwwwww..www", ".wkkwww..ww.", ".wkkwwwwwww.", "..wwwwwwww..", "....wwww...."},
    {"....bbbb....", "..bbbbbbbb..", ".bbbbwwbbbb.", ".bbbbwwbbbb.", "bbbbbbbbbbbb", "bbbbwwwbbbbb",
     "bbbbbwwbbbbb", "bbbbbwwbbbbb", ".bbbbwwbbbb.", ".bbbwwwwbbb.", "..bbbbbbbb..", "....bbbb...."},
    {"............", ".yyyy.......", "yyyyyy......", "yyyyyyyyyyyy", "ywwwwwwwwwwy", "yyyyyyyyyyyy",
     "yyyyyyyyyyyy", "yyyyyyyyyyyy", "yyyyyyyyyyyy", "yyyyyyyyyyyy", "yyyyyyyyyyyy", "............"},
    {".....ss.....", ".ss..ss..ss.", ".sssssssssss", "..ssssssss..", "..sss..sss..", "sss......sss",
     "sss......sss", "..sss..sss..", "..ssssssss..", ".sssssssssss", ".ss..ss..ss.", ".....ss....."},
    {"....bbbb....", "..bbgbbbbb..", ".bgggbbwbbb.", ".ggggbbwbbb.", "bwgggwwwwwww", "bbbggbbwbbbb",
     "bbbbgbbwgbbb", "wwwwwwwwgggw", ".bbbbbbwggb.", ".bbbbbbwgbb.", "..bbbbbbbb..", "....bbbb...."},
    {"....ssss....", "...s....s...", "...s....s...", ".gggggggggg.", ".gggggggggg.", ".ggwwggwwgg.",
     ".ggwwggwwgg.", ".gggggggggg.", ".ggwwggwwgg.", ".ggwwggwwgg.", ".gggggggggg.", ".gggggggggg."}
};

void icon_draw(int id, int x, int y, int scale)
{
    int i, j;
    for (j = 0; j < 12; j++)
        for (i = 0; i < 12; i++) {
            u32 c;
            switch (icons[id][j][i]) {
            case 'w': c = 0xf4f1ea; break;
            case 'k': c = 0x161a20; break;
            case 'g': c = 0x7fd99a; break;
            case 'r': c = 0xd9483b; break;
            case 'b': c = 0x2f6fd0; break;
            case 'y': c = 0xf0b429; break;
            case 's': c = 0xaab4ae; break;
            default: continue;
            }
            gfx_rect(x + i * scale, y + j * scale, scale, scale, c);
        }
}
