// coop_markers.c: what it gives other files.
#pragma once
#include <stdint.h>

#include "coop_net.h"

typedef struct { float x, y; int id, edge, away; char name[COOP_NAME_SIZE]; } CoopMarker;   // x, y: pixels; edge: held at the map's edge; away: on another layer than the view's, 1 above it, -1 below, 0 on it

typedef struct { int mode; float x0, y0, x1, y1, alpha; } CoopMarkView;   // mode 0 nothing shown, 1 map, 2 minimap

#ifdef __cplusplus
extern "C" {
#endif

int coop_markers(CoopMarker *out, int max, float w, float h, CoopMarkView *v);
void coop_markers_screen(uint64_t screen);
int coop_markers_on(void);
int coop_markers_my_layer(void);
int coop_markers_map_open(void);

#ifdef __cplusplus
}
#endif
