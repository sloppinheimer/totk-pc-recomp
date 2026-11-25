// Story moments (docs/coop/story-moments.md). Each player follows their own story, and the other games are told only
// what kind of event this Link is in, so its stand-in looks right there: hidden through a cutscene, which the viewer
// does not see and which may move the Link anywhere.
//
// The event manager E = [main+0x3ada558] (the same singleton as [[main+0x395dff8]]) [read]:
// - E+0x58 is the playing event's context P, 0 when no event plays. QueryIsPlayingMainEvent (vtable main+0x388ea38,
//   calc main+0x2686e10) answers [E+0x58] != 0 [read, the lifted C].
// - The playing entry is [[P+0xeb8] + 8 * [P+0xf18]], valid while [P+0xeb0] > [P+0xf18]. main+0x2b3b15c returns its
//   name, a string object at entry+8 (char * at +0, length at +8) [read]. The AI node at main+0x2015e8c (vtable
//   main+0x37044a8, parameters IsIncludeRequest, IsIncludePrepare, IsPlayingMainEvent, EventType) reads its EventType
//   from entry+0x254 [read]; what those numbers mean is not read.
// - The kind is taken from the name, as the event flows are named in Event/EventFlow (1,883 files of 1.4.3): "Dm",
//   "DmT", "DmF" (513) are the cutscenes (DmF_SY_WarpOut and DmF_SY_WarpIn, a travel's, among them), "Npc" and "NPC"
//   (763) the talks, the rest the other events (objects, shops, mini-games). That the playing entry's name is its
//   flow's name is inferred from main+0x2b3b15c's use; the log line names each one, so a play shows it.
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "coop_game.h"
#include "coop_net.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

enum { EV_NONE, EV_TALK, EV_DEMO, EV_OTHER };
static const char *const ev_kinds[] = {"none", "a talk", "a cutscene", "another event"};

static int event_now(char *name, int n) {   // this game's playing event: its kind, and its name in name
    if (n > 0) name[0] = 0;
    uint64_t E = coop_rd_ptr(MOD_MAIN_BASE + 0x3ada558), P = E ? coop_rd_ptr(E + 0x58) : 0;
    if (!P) return EV_NONE;
    uint64_t arr = coop_rd_ptr(P + 0xeb8), ent = 0, s = 0;
    int32_t cnt = 0, len = 0;
    uint32_t idx = 0;
    if (arr && coop_rd(P + 0xeb0, &cnt, 4) && cnt > 0 && coop_rd(P + 0xf18, &idx, 4) && idx < (uint32_t)cnt) ent = coop_rd_ptr(arr + 8ull * idx);
    if (ent && (s = coop_rd_ptr(ent + 8)) != 0 && coop_rd(ent + 0x10, &len, 4) && len > 0 && n > 1) {
        int k = len < n - 1 ? len : n - 1;
        if (!coop_rd(s, name, (size_t)k)) k = 0;
        name[k] = 0;
        for (char *q = name; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
    }
    if (!strncmp(name, "Dm", 2)) return EV_DEMO;
    if (!strncmp(name, "Npc", 3) || !strncmp(name, "NPC", 3)) return EV_TALK;
    return EV_OTHER;
}

// The owner's side, once a state: the kind for NetState flags bits 17..18. While in an event it also counts the
// states whose sent clips did not move for a second (every weighted slot's clip and frame as a second before): if
// the talks' clips do not go through the model's animation player (coop_standin_anim.c coop_anim_pack), this count
// grows through them, and the stand-in shows a held pose there (story-moments.md, "What to read next" 2).
static _Atomic uint32_t n_states, n_held, n_changes, n_kind[4];
int coop_story_owner(const CoopAnim *anim) {
    static char name[64], last[64];
    static int last_kind = -1;
    int kind = event_now(name, sizeof name);
    if (kind != last_kind || strcmp(name, last)) {
        uint32_t k = atomic_fetch_add(&n_changes, 1);
        if (k < 200) rt_log("coop: story: this Link's event: %s%s%s%s (%u changes; states in an event %u, with clips held a second %u)", ev_kinds[kind], name[0] ? " '" : "", name, name[0] ? "'" : "",
                            k + 1, atomic_load(&n_states), atomic_load(&n_held));
        last_kind = kind, snprintf(last, sizeof last, "%s", name);
    }
    atomic_fetch_add(&n_kind[kind], 1);
    static uint16_t ref_idx[COOP_ANIM_SLOTS];
    static float ref_f[COOP_ANIM_SLOTS];
    static uint64_t ref_ns;
    uint64_t now = plat_now_ns();
    if (kind != EV_NONE) {
        atomic_fetch_add(&n_states, 1);
        int same = 1;
        for (int i = 0; i < COOP_ANIM_SLOTS && same; i++)
            if (anim[i].idx != 0xffff && anim[i].weight) same = anim[i].idx == ref_idx[i] && anim[i].frame == ref_f[i];
        if (!same || !ref_ns) {
            for (int i = 0; i < COOP_ANIM_SLOTS; i++) ref_idx[i] = anim[i].idx, ref_f[i] = anim[i].frame;
            ref_ns = now;
        } else if (now - ref_ns > 1000000000ull) atomic_fetch_add(&n_held, 1);
    } else ref_ns = 0;
    return kind;
}

// The viewer's side: a stand-in whose owner is in a cutscene is hidden (coop_players.c standin_eaten_hide). Counted.
static _Atomic uint32_t n_hide_changes;
void coop_story_hidden(int slot, int was, int now) {
    if (was == now) return;
    uint32_t k = atomic_fetch_add(&n_hide_changes, 1);
    if (k < 100) rt_log("coop: story: slot %d's stand-in %s (%u changes)", slot, now ? "hidden: its owner is in a cutscene" : "shown: its owner's cutscene ended", k + 1);
}
