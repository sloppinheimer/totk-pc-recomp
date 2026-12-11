// A host test of parts of runtime/coop_dragon.c (tests/coop_units_check.py): a hold of a dragon's next part is put on again after a
// reload for what is left of it, and a back item another player took is hidden until their game no longer states it.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define COOP_MAX_PLAYERS 8   // (as coop_net.h)
typedef struct { uint64_t inc; uint16_t drops, hold_min, bind; uint8_t bind_ok; } MDragon;
typedef struct { uint16_t seen_drops[COOP_MAX_PLAYERS + 1]; uint8_t seen_have[COOP_MAX_PLAYERS + 1]; uint64_t seen_inc[COOP_MAX_PLAYERS + 1]; uint16_t seen_bind[COOP_MAX_PLAYERS + 1], kept_bind; _Atomic uint32_t taken_there, want_hold, want_hold_sn; } Dr;
static Dr dr[1];
static _Atomic uint32_t peer_drop_frame, n_part_held;
uint32_t coop_sess_frame_no(void) { return 5; }
#ifdef OLD
static uint32_t dr_hold_left(uint32_t to, uint32_t len, uint32_t now) { return 0; }
#endif
#include SRC
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
int main(void) {
    MDragon m[COOP_MAX_PLAYERS + 1];
    uint8_t ok[COOP_MAX_PLAYERS + 1] = {0, 0, 1, 1};
    memset(m, 0, sizeof m);
    want(dr_hold_left(130, 60, 100) == 30, "half an hour left after a reload: half an hour");
    want(dr_hold_left(130, 60, 10) == 60, "an earlier save loaded: the hold's length at most");
    want(dr_hold_left(130, 60, 130) == 0, "over: none");
    m[2].inc = 7, m[2].bind_ok = 1, m[2].bind = 5, m[3].inc = 8, m[3].bind_ok = 1, m[3].bind = 4;
    dr_items_decide(0, m, ok);
    want(dr[0].taken_there == 5, "what two players took");
    m[2].bind = 0;
    dr_items_decide(0, m, ok);
    want(dr[0].taken_there == 4, "one has its points again: the other's stays");
    ok[3] = 0;
    dr_items_decide(0, m, ok);
    want(dr[0].taken_there == 4, "that player left: kept");
    ok[3] = 1, m[3].inc = 9, m[3].bind = 0;
    dr_items_decide(0, m, ok);
    dr_items_decide(0, m, ok);
    want(dr[0].taken_there == 4, "back with a game that knows nothing of it: kept");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
