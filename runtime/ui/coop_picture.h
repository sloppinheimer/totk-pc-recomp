// Where the game's picture is in the window, for what is drawn over it by the window's own pixels: with black bars beside or above and
// below it the picture is not the window (gfx_present.c gfx_fit_rect). In pixels of a window w by h.
#pragma once
extern "C" int gfx_picture_rect(float out[4]);
struct CoopPicture { float x, y, w, h; };
static inline CoopPicture coop_picture(float w, float h) {
    float r[4];
    if (gfx_picture_rect(r) && r[2] > 0 && r[3] > 0) return {r[0] * w, r[1] * h, r[2] * w, r[3] * h};
    return {0, 0, w, h};
}
