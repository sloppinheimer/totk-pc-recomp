// A host test of runtime/coop_enemy_fx.c's owner's step-back words on a copy's AS slot (tests/coop_units_check.py),
// taken out of it by name: each word is kept with its name's CRC and used only by a step back under that name, so a late
// word of command A does not let command B's own wrap through as its owner's fall; words of two commands stay two; each
// ages out ASB_WIN frames after it was taken. And the ring the words wait in between the net thread and the copy: each
// word is kept with the owner and epoch it was received under, so at a change of owner the earlier owner's words are
// dropped and the new owner's, queued before the copy saw the change, are kept.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define EN_MAP_N 4
static _Atomic uint32_t n_asb_unused, n_asb_other, n_asb_used, n_asb_stale;
typedef struct { int32_t fr, was; uint32_t crc; } AsbWord;
#ifndef OLD
#include SRC
#else
#define ASB_Q 8
#define ASB_WIN 12
static int asb_push(int c, int k, int32_t fr, int32_t was, uint32_t crc, uint64_t ida, uint32_t idb, uint64_t owner, uint32_t epoch, uint32_t at) { (void)c, (void)k, (void)fr, (void)was, (void)crc, (void)ida, (void)idb, (void)owner, (void)epoch, (void)at; return 0; }
static void asb_take_ring(int c, int ok, uint64_t ida, uint32_t idb, uint64_t owner, uint32_t epoch, uint32_t fno, AsbWord w[4][ASB_Q], uint8_t n[4]) { (void)c, (void)ok, (void)ida, (void)idb, (void)owner, (void)epoch, (void)fno, (void)w; if (n) memset(n, 0, 4); }
static int asbw_find(int cell, int k, uint32_t crc) { (void)cell, (void)k, (void)crc; return 0; }
static void asbw_use(int cell, int k, int i, int32_t *fr, int32_t *was) { (void)cell, (void)k, (void)i, *fr = *was = 0; }
static void asbw_age(int cell, int k, uint32_t fno) { (void)cell, (void)k, (void)fno; }
static void asbw_add(int cell, int k, int32_t fr, int32_t was, uint32_t crc, uint32_t at) { (void)cell, (void)k, (void)fr, (void)was, (void)crc, (void)at; }
#endif
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
enum { A = 0x1111, B = 0x2222 };
int main(void) {
    int32_t fr = -1, was = -1;
    // (A's word, late: the slot has gone on to B, and B wraps within ASB_WIN)
    asbw_add(1, 0, 0, 44, A, 100);
    want(asbw_find(1, 0, B) < 0, "a word of command A is not a word for command B's wrap");
    want(asbw_find(1, 0, A) == 0, "it is still there for A's own fall (a name the slot left)");
    // (B's own word comes next: each kept, B's used by B)
    asbw_add(1, 0, 2, 30, B, 103);
    int i = asbw_find(1, 0, B);
    want(i == 1, "two words of two commands stay two");
    if (i >= 0) asbw_use(1, 0, i, &fr, &was);
    want(fr == 2 && was == 30, "B's step back takes B's word and its frames, not A's");
    want(asbw_find(1, 0, B) < 0 && asbw_find(1, 0, A) == 0, "A's word is left, B's gone");
    // (A's word, never used, ages out ASB_WIN frames after it was taken, counted)
    asbw_age(1, 0, 100 + 12);
    want(asbw_find(1, 0, A) == 0 && n_asb_unused == 0, "not before ASB_WIN frames");
    asbw_age(1, 0, 100 + 13);
    want(asbw_find(1, 0, A) < 0 && n_asb_unused == 1, "aged out after them, counted as no step back of its own");
    // (a full slot drops its oldest, counted)
    for (int j = 0; j < 5; j++) asbw_add(2, 1, j, j + 10, A + (uint32_t)j, 200);
    want(asbw_find(2, 1, A) < 0 && asbw_find(2, 1, A + 4) == 3 && n_asb_unused == 2, "a fifth word drops the oldest");
    // (another slot and cell untouched)
    want(asbw_find(1, 1, A) < 0 && asbw_find(2, 0, A) < 0, "words are per cell and slot");
    // The ring. Enemy E on cell 3; its owner was game 10 at epoch 1, and game 20 took it at epoch 2.
    enum { E = 0x77, O1 = 10, O2 = 20 };
    AsbWord w[4][ASB_Q];
    uint8_t n[4];
    // (the old owner's word, then the new owner's, both queued before the copy's pre-calc saw the change)
    asb_push(3, 0, 1, 40, A, E, 1, O1, 1, 500);
    asb_push(3, 0, 2, 41, B, E, 1, O2, 2, 501);
    asb_take_ring(3, 1, E, 1, O2, 2, 502, w, n);
    want(n[0] == 1 && w[0][0].crc == B && w[0][0].fr == 2, "at a change of owner the new owner's word queued before the copy saw it is kept");
    want(n_asb_stale == 1, "the old owner's word is dropped, counted");
    asb_take_ring(3, 1, E, 1, O2, 2, 503, w, n);
    want(n[0] == 0, "each word is given once");
    // (the change lands between the copy's read of its owner and its take: the new owner's word waits for the next take)
    asb_push(3, 1, 5, 9, A, E, 1, O1, 1, 600);
    asb_push(3, 1, 6, 9, B, E, 1, O2, 2, 600);
    asb_push(3, 1, 7, 9, B, E, 1, O2, 2, 601);
    asb_take_ring(3, 1, E, 1, O1, 1, 602, w, n);
    want(n[1] == 1 && w[1][0].crc == A, "a take under the old owner gives the old owner's word only");
    asb_take_ring(3, 1, E, 1, O2, 2, 603, w, n);
    want(n[1] == 2 && w[1][0].fr == 6 && w[1][1].fr == 7, "the new owner's words are left for the next take, in order");
    // (at one epoch the greater owner is the later ownership, as en_apply_owner takes a pair)
    asb_push(3, 2, 1, 9, A, E, 1, O2, 2, 700);
    asb_take_ring(3, 2, E, 1, O1, 2, 700, w, n);
    want(n[2] == 0, "at one epoch the greater owner's word waits");
    // (a word of a later ownership that never comes is dropped ASB_WIN frames after it came)
    asb_take_ring(3, 2, E, 1, O1, 2, 700 + ASB_WIN + 1, w, n);
    asb_take_ring(3, 1, E, 1, O2, 2, 800, w, n);
    want(n[2] == 0, "a later ownership's word is not held past ASB_WIN");
    // (a word left once, and taken under its own ownership only after ASB_WIN, is not given as new; one never left is)
    asb_push(3, 2, 3, 9, B, E, 1, O2, 3, 1600);
    asb_take_ring(3, 1, E, 1, O2, 2, 1601, w, n);
    asb_take_ring(3, 1, E, 1, O2, 3, 1620, w, n);
    want(n[2] == 0, "a word left for a later ownership and taken past ASB_WIN is dropped");
    asb_push(3, 2, 4, 9, B, E, 1, O2, 3, 1700);
    asb_take_ring(3, 1, E, 1, O2, 3, 1750, w, n);
    want(n[2] == 1 && w[2][0].fr == 4, "a word never left is given whenever it is taken, as before");
    // (the owner's drop, no words given: the earlier ownerships' go, the next owner's stay for its copy)
    asb_push(3, 3, 1, 9, A, E, 1, O1, 1, 900);
    asb_push(3, 3, 2, 9, B, E, 1, O2, 3, 900);
    asb_take_ring(3, 1, E, 1, O1, 2, 901, NULL, NULL);
    asb_take_ring(3, 1, E, 1, O2, 3, 902, w, n);
    want(n[3] == 1 && w[3][0].crc == B, "the owner's drop keeps a word of the owner that took it from this game");
    // (another enemy's word on this cell, and a full ring)
    asb_push(3, 0, 1, 9, A, E + 1, 1, O2, 2, 1000);
    asb_take_ring(3, 1, E, 1, O2, 2, 1000, w, n);
    want(n[0] == 0 && n_asb_other == 1, "another enemy's word on the cell is dropped, counted");
    int full = 1;
    for (int j = 0; j < ASB_Q; j++) full &= asb_push(2, 0, j, 9, A, E, 1, O2, 2, 1100);
    want(full && !asb_push(2, 0, 9, 9, A, E, 1, O2, 2, 1100), "a full ring refuses the next word");
    return bad;
}
