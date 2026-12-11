// The co-op parts of the in-game menu (ui/coop_menu.cpp, ui/coop_tab.cpp, ui/coop_notices.cpp), as ui/menu.cpp calls
// them: menu.cpp includes this file in its extern "C" block. Kept out of menu.cpp so a merge of upstream's menu.cpp
// meets a few lines of co-op code.
#pragma once
#include <stdbool.h>
#include <stdint.h>

void tab_coop(float scale);   // ui/coop_tab.cpp (sets the page modal itself)
// The co-op overlay drawn over the game with the menu closed or open: the name tags, the map markers and the notices.
// coop_overlay_wanted runs each frame (it also finds the joins and leaves).
bool coop_overlay_wanted(void);
void coop_overlay_draw(float w, float h, float scale, bool menu_open);
const char *coop_overlay_shot(uint64_t frame);   // a test's screenshot file for this frame, or NULL
// ... and its parts, each in its own file: the name tags (ui/coop_tags.cpp), the map markers (ui/coop_markers.cpp), the
// notices (ui/coop_notices.cpp)
bool coop_tags_wanted(void);
void coop_tags_draw(float w, float h, float scale, bool menu_open);
bool coop_markers_wanted(void);
void coop_markers_draw(float w, float h, float scale, bool menu_open);
const char *coop_markers_shot(uint64_t frame);
void coop_notices_draw(float w, float h, float scale, bool menu_open);
const char *coop_notices_shot(void);   // TOTK_COOP_TEST_NOTICESHOT's file for this frame, or NULL
// The place names the co-op notices show, for the font of lang (coop_notices.c).
void coop_notices_glyphs(const char *lang, void (*visit)(void *ctx, const char *text), void *ctx);
void coop_names_glyphs(void (*visit)(void *ctx, const char *text), void *ctx);   // every name told of so far (ui/coop_menu.cpp)
bool coop_names_rebuild(void);                                                    // 1: one came with letters the menu's font does not draw
// The menu's font atlas (an ImFontAtlas *), built: the name tags the replay draws into the frame take a copy (vk_tags.c).
void coop_menu_font(void *atlas);
uint32_t menu_font_gen(void);   // that copy's generation
