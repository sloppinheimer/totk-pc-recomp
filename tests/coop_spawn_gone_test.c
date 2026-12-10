// A host test of runtime/coop_spawn_sync.c gone_sender_ok (tests/coop_units_check.py): another game's GONE never
// deletes an enemy this game made and announced, and a copy made here goes only at the word of the player whose SPAWN
// made it.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static struct { int state; uint32_t key; int from; } made[32];
#include SRC
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what), bad |= !ok; }
int main(void) {
    want(gone_sender_ok(0x1234, 2), "a key nothing here names: taken");
    spawned_mine[3].key = 0x1234;
    want(!gone_sender_ok(0x1234, 2), "an enemy this game made and announced: refused, whoever says it went");
    spawned_mine[3].key = 0;
    made_held[5].key = 0x77, made_held[5].from = 2, atomic_store(&made_held[5].used, 1);
    want(gone_sender_ok(0x77, 3), "an entry taken and not yet published (no actor): not counted");
    atomic_store(&made_held[5].actor, 0x1000);
    want(gone_sender_ok(0x77, 2), "a copy made here for player 2: player 2's GONE taken");
    want(!gone_sender_ok(0x77, 3), "... player 3's refused");
    made[1].state = 1, made[1].key = 0x88, made[1].from = 4;
    want(gone_sender_ok(0x88, 4) && !gone_sender_ok(0x88, 2), "a copy still being made: its maker's word only");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
