// The co-op parts of the in-game menu's overlay (ui/coop_menu.h): what ui/menu.cpp calls each frame, gathered here so
// upstream's menu.cpp carries a few lines of co-op code.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "imgui.h"

extern "C" {
#include "cfg.h"
#include "coop_net.h"
#include "ui/coop_menu.h"
#include "vk_tags.h"
#include "coop_notices.h"
}

extern "C" bool coop_overlay_wanted(void) {
    bool notices = coop_notices_wanted();   // first: each frame, it also finds the joins and leaves
    return coop_tags_wanted() || coop_markers_wanted() || notices;
}

extern "C" void coop_overlay_draw(float w, float h, float scale, bool menu_open) {
    coop_markers_draw(w, h, scale, menu_open);
    coop_tags_draw(w, h, scale, menu_open);
    coop_notices_draw(w, h, scale, menu_open);
}

extern "C" const char *coop_overlay_shot(uint64_t frame) {
    const char *shot = coop_markers_shot(frame);   // TOTK_COOP_TEST_MARKSHOTS (tests)
    if (!shot) shot = coop_notices_shot();   // (after the markers': it overwrote their shot, merge 53e62d1)
    return shot;
}

// The names of this session's players, for the menu's font: it draws Latin, Cyrillic and some signs (menu.cpp kRanges), and a letter
// of another script needs to be in the atlas. A name is kept once told, so the atlas is made anew once for each new one.
#define NAMES_N 24
static char g_names[NAMES_N][COOP_NAME_SIZE];
static int g_names_n, g_names_built;
static bool other_script(const char *s) {   // a letter outside the ranges that are always there
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        unsigned c = *p, n = c < 0x80 ? 1 : c >> 5 == 6 ? 2 : c >> 4 == 14 ? 3 : c >> 3 == 30 ? 4 : 1;
        unsigned cp = n == 1 ? c : n == 2 ? c & 31 : n == 3 ? c & 15 : c & 7;
        for (unsigned k = 1; k < n && p[k]; k++) cp = cp << 6 | (p[k] & 63);
        for (unsigned k = 0; k < n && *p; k++) p++;
        if (cp > 0xff && !(cp >= 0x400 && cp <= 0x52f) && !(cp >= 0x2010 && cp <= 0x2027)) return true;
    }
    return false;
}
static void names_take(const char *s) {
    if (!s || !s[0] || !other_script(s)) return;
    for (int i = 0; i < g_names_n; i++) if (!strncmp(g_names[i], s, 16)) return;
    if (g_names_n >= NAMES_N) return;
    strncpy(g_names[g_names_n], s, 16), g_names[g_names_n++][16] = 0;
}
extern "C" void coop_names_glyphs(void (*visit)(void *ctx, const char *text), void *ctx) {
    for (int i = 0; i < g_names_n; i++) visit(ctx, g_names[i]);
}
extern "C" bool coop_names_rebuild(void) {
    int ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][COOP_NAME_SIZE];
    names_take(cfg_get("TOTK_COOP_NAME"));
    int n = coop_net_players(ids, names, COOP_MAX_PLAYERS);
    for (int i = 0; i < n; i++) names_take(names[i]);
    if (g_names_n <= g_names_built) return false;
    g_names_built = g_names_n;   // (asked for once each: a game with no system font for it does not make the atlas anew each frame)
    return true;
}

static uint32_t g_font_gen;   // vk_tags_font's generation of the menu's atlas
extern "C" uint32_t menu_font_gen(void) { return g_font_gen; }
extern "C" void coop_menu_font(void *atlas) {
    unsigned char *px = nullptr;
    int fw = 0, fh = 0;
    ((ImFontAtlas *)atlas)->GetTexDataAsRGBA32(&px, &fw, &fh);
    g_font_gen = vk_tags_font(px, fw, fh);
}
