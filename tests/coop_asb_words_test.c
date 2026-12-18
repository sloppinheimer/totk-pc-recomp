// A host test of runtime/coop_enemy_fx.c's owner's step-back words on a copy's AS slot (tests/coop_units_check.py),
// taken out of it by name: each word is kept with its name's CRC and used only by a step back under that name, so a late
// word of command A does not let command B's own wrap through as its owner's fall; words of two commands stay two; each
// ages out ASB_WIN frames after it was taken.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define EN_MAP_N 4
static _Atomic uint32_t n_asb_unused;
#ifndef OLD
#include SRC
#else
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
    return bad;
}
