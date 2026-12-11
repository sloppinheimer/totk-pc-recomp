// An actor's blackboard (its named values: bools, floats, ints and more, each section a hash table by name) and the
// lookup of a key in one of its sections (coop_bb.c). Read from the game: research notes sync-v3/m2/p5/engine-access.
#pragma once
#include <stdint.h>

// An actor's blackboard: [[[actor+0x228]+0]+0x10]; 0 none.
uint64_t coop_actor_bb(uint64_t actor);
// A blackboard section holds its count at +0, its values at +8, and an open-addressed hash table of {u32 hash, s32 index}
// at +0x30 of the size at +0x3c; a key is looked up from hash % size on, an empty slot (hash 0) ends the search. Keys
// are murmur3_32 of the name. The sections: COOP_BB_BOOLS a byte each; others by their readers.
#define COOP_BB_BOOLS 0x198
#define COOP_BB_S32 0xa8
#define COOP_BB_F32 0x120
#define COOP_BB_VEC3 0x210
#define COOP_BB_NO_KEY (-2)
// A key's index in section sec; -1 none (or not readable).
int coop_bb_index(uint64_t bb, uint32_t sec, uint32_t hash);
// ... the same, telling apart a table read without the key (COOP_BB_NO_KEY) from one not readable (-1).
int coop_bb_find(uint64_t bb, uint32_t sec, uint32_t hash);
// One key's cell: its value, its lock byte and its change count. A section holds a lock byte per key at [+0x48] (bit 0:
// the game holds the key) and a change count byte per key at [+0x58], which the game's setters add one to (as
// ExecuteBlackboardSetBool, main+0x740b68, writes a bool: a locked key is left, the count goes up by one).
typedef struct { uint64_t val, lock, count; } CoopBbCell;   // (0: none)
// The cell of key hash in section sec of size-byte values; 0 when the key is not there or not readable.
int coop_bb_cell(uint64_t bb, uint32_t sec, uint32_t hash, int size, CoopBbCell *out);
int coop_bb_locked(const CoopBbCell *c);
// A store as the game's setter makes it, without its side calls: the value written and its change count up one. The
// caller tests coop_bb_locked first.
void coop_bb_store(const CoopBbCell *c, const void *v, int size);
