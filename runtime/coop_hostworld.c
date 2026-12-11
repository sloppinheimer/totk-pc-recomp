// Co-op: the host's world here: its time of day and its weather followed by the other games, and this game's own
// sent to them (moved from coop_players.c).

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "coop_math.h"
#include "cfg.h"
#include "coop_sess.h"
#include "coop_chars.h"
#include "coop_ctn.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_far.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_notices.h"
#include "host.h"
#include "input.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_check.h"
#include "coop_chest.h"
#include "coop_disguise.h"
#include "coop_dragon.h"
#include "coop_elem.h"
#include "coop_enemy_carry.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_fx.h"
#include "coop_enemy_loot.h"
#include "coop_enemy_rel.h"
#include "coop_enemy_shot.h"
#include "coop_enemy_swarm.h"
#include "coop_enemy_zstuck.h"
#include "coop_ent.h"
#include "coop_ent_bench.h"
#include "coop_ent_fuse.h"
#include "coop_ent_id.h"
#include "coop_ent_log.h"
#include "coop_follow.h"
#include "coop_korok.h"
#include "coop_markers.h"
#include "coop_mount.h"
#include "coop_plates.h"
#include "coop_players.h"
#include "coop_standin_fx.h"
#include "coop_blast.h"
#include "coop_relay.h"
#include "coop_sage.h"
#include "coop_spawn.h"
#include "coop_standin_anim.h"
#include "coop_standin_pose.h"
#include "coop_star.h"
#include "coop_story.h"
#include "coop_watch_win.h"
#include "coop_world.h"
#include "coop_hostworld.h"

// ---- the host's world. Time of day: the world manager [main+0x3a83968] +0x98 is the time object; +0x28 the second
// of the day now (float, 0..86400), +0x48 the last time asked for. main+0x21cd794 (world manager, s0 = second of the
// day) asks for a new time, as AI node ExecuteWmSetTime does (hour * 3600 + minute * 60); the game applies it later
// (2026-11-04).
#define WM_TIME 0x98
#define TIME_NOW 0x28
#define WM_SET_TIME 0x21cd794
#define TIME_FOLLOW_S 60.0f        // game seconds off the host before this game is set to its time (60 a real second)

float day_seconds(void) {
    uint64_t tm = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + COOP_WM_SLOT) + WM_TIME);
    float t = -1;
    return tm && coop_rd(tm + TIME_NOW, &t, 4) && t >= 0 && t <= 86400.0f ? t : -1;
}

// Weather: the world manager wm = [[main+0x395dc20]]. AI query QueryWorldInfoCheckCurrentWeather reads the weather at
// an actor as main+0x1c2fd1c (main+0x4f8d60 (actor)), once main+0x21cd370 (wm) says it is ready (2026-11-04). That
// reading is the type one climate object fades TO, not what is on screen: while a force holds it gives the force back.
// Flowchart node OneShotWmSetWeatherForFlowchart forces a type with main+0x21d0798 (wm, type, flag): it writes the
// request buffer's +0xcd8, and flag bit 0 makes the change instant instead of a fade. OneShotWmResetWeatherForFlowchart
// gives the weather back to the forecast with main+0x21d0814 (wm, flag): +0xcd8 = -1. (main+0x21d0c18, called here as
// the release until 2026-11-18, is OneShotWmSetUsePlayerPosForEvent: it sets the request's bit 25, which the buffer
// flip keeps, and leaves the force on. Research weather/W1 sections 1 and 2.5.)
#define WX_SLOT 0x395dc20
#define WX_READY 0x21cd370
#define WX_CONTEXT 0x4f8d60
#define WX_AT 0x1c2fd1c
#define WX_FORCE 0x21d0798
#define WX_RELEASE 0x21d0814
static int32_t weather_now = -1;   // the weather at this PC's Link, read once a second
static int32_t weather_forced = -1;   // the host's weather this game was told to show (-1: the forecast's own)
static double weather_forced_at = -1;   // the world second weather_forced last changed (a force or a let-go), -1 never
static int weather_unsure = 1;         // weather_now is not to be sent: no read since this Link last jumped (weather_to_send)
static uint64_t weather_read_ns;   // when weather_now was last read (read_weather, from the player state's send while this game has a Link)
// (coop_elem.c: whether this game's storm rolls, for its heartbeat's COOP_CTR_HB_STORM) The weather at this Link, or -1
// while it is not known: from a jump of this Link until a read made after it (weather_unsure, as weather_to_send), and
// once the last read is over 3 s old, as read_weather runs only from the player state's send, every 30 ticks while this
// game has a Link, and keeps its last value through a load or any stretch it does not run (the lead's review of
// dea171818).
int coop_weather_now(void) { return weather_unsure || !weather_read_ns || plat_now_ns() - weather_read_ns > 3000000000ull ? -1 : weather_now; }
// ---- The weather's state (the tester's Talus play, 2026-11-20: the rocks gray in the guest's full rain, brown in the
// host's sun). The host's world was still fading into rain, its forecast climate object [W+0x248] 0>2 at 0.625 with
// no rain falling, while the guest showed full rain: it was forced to the host's type 2 with a fade (flag 0), and its
// time of day set to the host's a moment later ended that fade at once, 0.002 to 1.000 and the rain 0 to 1 between
// two probe lines, as facts/engine.md 11.2 has it [seen: the guest's log]. Sending the type alone, the guest can only
// be forced to the end of a change. So each game reads where its weather stands, the forecast climate object's from
// and to types (+0x2c, +0x30) and the fade (+0x34) [read: weather/W1 section 1; a forecast change fades [W+0x248]
// alone, measured 2026-11-18] and the rainfall (W's virtual +0x1f0, 0x15) [read], sends them, and the guest is pinned
// to the host's: main+0x21d08ac(s0 fade, x0 wm, x1 from, x2 type) writes the request's from (+0xce0), type (+0xcd8)
// and fade (+0xcdc) and its bit 33 [read: its code], and a force with a from and a fade both 0 or more sets the
// climate objects to them straight away (main+0x22f840, weather/W1 section 2.6) [read]. Pinned again each read (a
// second), so a time-of-day set or the game's own fade cannot run the guest ahead. Only the first pin goes through the
// setter: its request bit 33 ("instant") also sets the rainfall at its end at once (main+0x231420, the rain's ramp, takes
// the instant flag from bit 33 at main+0x22f1e8), and pinned each second with it the guest's rain stood at 1.7 and 2.0
// while the host's rose from 0.05 to 0.9 (the lead's fort play, build\overnight\fort-play-1) [read: research
// enemy/moves parts-and-rain.md section 3; seen: both logs]. The pinned branch applies from, type and fade without bit
// 33 (main+0x22f840 to main+0x22e5e0, every update while R+0xcdc and R+0xce0 are 0 or more) [read], so each pin after the
// first writes those three fields of the request the setter would write, R = wm+0x940 + idx * 0xd20 (idx [wm+0x2380],
// buffer 0 when it is 2 or more; the fields are carried across the buffer flip) [read], and the rain ramps at its own
// rate, from fade 0.65 on as the host's. (Written without the manager's lock, wm+0x20, that the setter takes: a torn
// write can give one update an old field with two new ones.) Let go with main+0x21d0954(wm),
// which clears the type, the from and the fade, so no pin is left behind for a later force [read: its code]; that
// release is instant (bit 33). The rainfall is not pinned: the game makes it from the climate objects [guess], and
// the sync audit compares it. And the rainfall is the host's own value, not the guest's derivation of it (cause A of
// PLAN.md "The hand play's shared causes": a copy deciding again what the owner decided): the rain's ramp,
// main+0x231420, rewrites the forecast climate object's +0x2b8 on every update from its own clock, and no setter or
// override of it exists [read: research enemy/moves parts-and-rain.md round 3], so the guest writes the host's +0x2b8
// into its own each tick while pinned; the next update moves it one ramp step at most before the next write. (The
// host's value comes once a second; between, the guest's own ramp steps from it.)
#define WX_PIN 0x21d08ac
#define WX_UNPIN 0x21d0954
// guest beside it was set to 2 and showed 9, CaveRain, with rain 0.09 against the host's 0). What the getter shows is
// one of W's climate objects, by the place's blends (research weather/W1 section 1): [W+0x258], the cave's, when W+0xfc
// is over 0.1; else [W+0x250], the below-height one, when W+0xf8 is over 0.5 (the Depths: 1.000 there in both games);
// else [W+0x240], an area's, when W+0xf4 is over 0.5; else [W+0x248], the forecast's. Each is updated from a cell of
// its own (main+0x229080 passes W+0x1f4 for the forecast's and W+0x208 for the below-height one), so in the Depths the
// host's [W+0x250] stood 0>0 while its forecast object faded 0>2 [read: main+0x229c3c to 0x229dac; seen: both games'
// probe lines]. But the request's force and pin reach all three (main+0x22d964 puts R+0xcd8 over each one's cell
// type), so the guest pinned to the host's forecast state had its own Depths object forced 0>2 too. So each game reads
// all three, and which one its own place shows (wx_k), the host sends them, and the guest is pinned to the host's
// state of the object its own place shows: the Depths' in the Depths, the forecast's on open ground. The cave's is not
// forced (main+0x233954 updates it) and is each game's own. The rainfall written each tick is the forecast's, and only
// while that is the one pinned. (At a blend between two objects, the guest is pinned to the one over the threshold.)
typedef struct { int8_t from, to; float fade; } WxObj;
// ---- The weather's fields (the coverage builder's Depths runs, 2026-11-22: the host in the Depths showed weather 0, its
static WxObj wx_obj[3] = {{-1, -1, -1}, {-1, -1, -1}, {-1, -1, -1}};   // [W+0x240] area, [W+0x248] forecast, [W+0x250] below height
static int wx_k = -1;     // the object this game's place shows: 0 area, 1 forecast, 2 below height (the Depths), 3 cave; -1 not read
static int wx_pin_k = -1; // the host's object this game is pinned to (by its own wx_k when it was pinned)
static float wx_k_at[3];  // where this Link stood when wx_k was read
static int wx_k_have;
static int wx_obj_read(uint64_t o, WxObj *x) {
    int32_t from = -1, to = -1;
    float fade = -1;
    x->from = x->to = -1, x->fade = -1;
    if (!o || !coop_rd(o + 0x2c, &from, 4) || !coop_rd(o + 0x30, &to, 4) || !coop_rd(o + 0x34, &fade, 4)) return 0;
    if (from < -1 || from > 100 || to < -1 || to > 100 || !(fade >= 0 && fade <= 1)) return 0;
    x->from = (int8_t)from, x->to = (int8_t)to, x->fade = fade;
    return 1;
}
static int8_t wx_from = -1, wx_to = -1;
static float wx_fade = -1, wx_rain = -1;
static int wx_have;
static int wx_pinned;   // this game's weather is pinned to the host's state (WX_PIN), not only forced to its type
// ---- The object the pin writes the host's rainfall into (the tester's play, 2026-11-22, build/sessions/20261122-200830:
// the guest, pinned to the host's forecast, ended a load, and the next tick [W+0x248] held 0x1400000000, no object;
// the pin wrote the rain to its +0x2b8 and the game crashed). The write goes only to the forecast climate object the
// last state read found whole: W's own vtable (main+0x3737b08, research weather/W1), the object's types and fade in
// range, its rainfall 0 to 4; and only while [W+0x248] still names it with the same first word. A load or a state read
// that does not find it whole forgets it, so after a load nothing is written until a read of the new world finds it.
#define WX_W_VT 0x3737b08
static uint64_t wx_rain_obj, wx_rain_vt;
// The weather manager's ready test, main+0x21cd370 (WX_READY) read in place: +0x60 bit 6 set and +0x64 bits 2 and 3
// clear [read: its code]. In place so the pin can test it every tick without a guest call.
static int wx_ready_now(uint64_t wx) {
    uint8_t b = 0;
    uint32_t f = 0;
    return wx && coop_rd(wx + 0x60, &b, 1) && (b >> 6 & 1) && coop_rd(wx + 0x64, &f, 4) && !(f & 0xc);
}
static void weather_state_read(Cpu *c, uint64_t wm) {
    uint64_t W = coop_rd_ptr(wm + 0xd0), vt = W ? coop_rd_ptr(W) : 0, o = W ? coop_rd_ptr(W + 0x248) : 0;
    int32_t from = -1, to = -1;
    float fade = -1, rain = -1;
    wx_have = 0, wx_rain_obj = 0;
    {   // (the fields: "The weather's fields" above)
        float bl[3] = {-1, -1, -1};
        wx_obj_read(W ? coop_rd_ptr(W + 0x240) : 0, &wx_obj[0]), wx_obj_read(o, &wx_obj[1]), wx_obj_read(W ? coop_rd_ptr(W + 0x250) : 0, &wx_obj[2]);
        wx_k = W && coop_rd(W + 0xf4, bl, 12) ? bl[2] > 0.1f ? 3 : bl[1] > 0.5f ? 2 : bl[0] > 0.5f ? 0 : 1 : -1;
        uint64_t me = coop_player_actor();
        wx_k_have = me && coop_rd(me + COOP_ACTOR_POS, wx_k_at, 12);
    }
    if (!vt || !o || !coop_rd(o + 0x2c, &from, 4) || !coop_rd(o + 0x30, &to, 4) || !coop_rd(o + 0x34, &fade, 4)) return;
    // (the rainfall itself: the forecast climate object's +0x2b8, which W's virtual +0x1f0 gives for 0x15 when no area
    // or height blend is on, below; not the blended reading, so the guest's own blends of its place still apply)
    (void)c;
    if (!coop_rd(o + 0x2b8, &rain, 4) || !(rain >= 0 && rain <= 4)) rain = -1;
    if (from < -1 || from > 100 || to < -1 || to > 100 || !(fade >= 0 && fade <= 1)) return;
    wx_from = (int8_t)from, wx_to = (int8_t)to, wx_fade = fade, wx_rain = rain, wx_have = 1;
    if (rain >= 0 && vt == MOD_MAIN_BASE + WX_W_VT && (wx_rain_vt = coop_rd_ptr(o))) wx_rain_obj = o;   // (the pin's object: above)
    static int said_vt;
    if (vt != MOD_MAIN_BASE + WX_W_VT && !said_vt++)
        rt_log("coop: weather: W's vtable is main+%#llx, not main+%#x: the host's rainfall is not written here", (unsigned long long)(vt - MOD_MAIN_BASE), WX_W_VT);
}

// (record, TOTK_COOP_DEBUG=1) What the weather is made of here, once a second from the first ready read, so the
// cause of the guest's rain while it read 0 can be told (research weather/W1 section 5, what each value settles is in
// its table). It reads and calls getters only; nothing is written. W = [wm+0xd0], the weather system:
// - getter: what read_weather read, and which of W's virtuals +0x180 / +0x188 gave it: main+0x1c2fd1c calls the
//   virtual +0xc8 of the object at ctx+0x20 and takes +0x188 when its bit 0 is set (+0x188 skips the cave climate);
// - cell: the forecast cell's own type, main+0x21c0710 ([W+0x220], u32 [W+0x1f0]), whatever the force;
// - blend: f32 W+0xf4 (area), W+0xf8 (below a height), W+0xfc (cave), which pick the climate object the getter reads;
// - the climate objects [W+0x240], [W+0x248], [W+0x250], [W+0x258] (the last is the cave's, which the force does not
//   reach): s32 +0x2c from type, +0x30 to type, f32 +0x34 the fade between them, s32 +0x44 what the getter returns;
// - rain: W's virtual +0x1f0 (W, 0x15, 0) and (W, 0x16, 0), f32, the blended rainfall the game's own wetting uses;
// - req: the request buffer R = wm+0x940 + idx * 0xd20, idx = [wm+0x2380] (buffer 0 when idx is 2 or more, as the
//   setters pick it): s32 +0xcd8 the forced type (-1 none), f32 +0xcdc and s32 +0xce0 (a pinned fade and from type
//   when both are 0 or more), the request word at +0 with bits 6 (cave), 25 (use player pos) and 33 (instant);
//   "other req" the same of the other buffer;
// - override: s32 [wm+0x2c10+0x44], a type that skips the force when 0 or more;
// - forced: the type this game was told to show (-1 none), so an unforced 0 can be told from an echoed one.
static void weather_probe(Cpu *c, uint64_t wm, uint64_t ctx, int32_t got) {
    uint64_t W = coop_rd_ptr(wm + 0xd0), vt = W ? coop_rd_ptr(W) : 0;
    if (!vt) return;
    int via = -1;
    uint64_t cfn = ctx ? coop_rd_ptr(coop_rd_ptr(ctx + 0x20) + 0xc8) : 0;
    if (cfn) via = (int)(coop_guest_call(c, cfn, ctx + 0x20, 0, 0, 0) & 1);
    uint32_t cell_idx = 0;
    coop_rd(W + 0x1f0, &cell_idx, 4);
    // The getter's first argument is the table pointer held at W+0x220: each caller of main+0x21c0710 loads
    // [W+0x220] into x0 (main+0x4a5744 among them). It reads [[table + idx*0x178]+0x150] (entry 0 when idx is over
    // 0x33) and that node's +0x8c with no check. This probe first passed W+0x220 itself, and on 2026-11-18 both games
    // died on the load screen reading through it. The same reads are made here first, and the call is skipped
    // (cell -9) unless they succeed (while a save loads the table may not be there yet).
    int32_t cell = -9;
    uint64_t table = coop_rd_ptr(W + 0x220);
    uint64_t entry = table ? coop_rd_ptr(table + (cell_idx > 0x33 ? 0 : cell_idx * 0x178ull)) : 0;
    uint64_t node = entry ? coop_rd_ptr(entry + 0x150) : 0;
    uint8_t flags = 0;
    int ok = node && coop_rd(node + 0x8c, &flags, 1) && coop_rd(node + 0x60, &(uint32_t){0}, 4);
    // (with +0x8c bit 0 clear the getter goes on: p = [node+0x18] when [node+0x10] is set, and when [p+0xc] equals
    // [node+0x20] it calls the virtual at [[[p]]] on [p] and starts again from the node that answers. That first step's
    // reads are made here too; the nodes after it are not)
    if (ok && !(flags & 1) && coop_rd_ptr(node + 0x10)) {
        uint64_t p = coop_rd_ptr(node + 0x18), o = 0;
        uint32_t pc = 0, n20 = 0;
        if (p && (!coop_rd(p + 0xc, &pc, 4) || !coop_rd(node + 0x20, &n20, 4))) ok = 0;
        else if (p && pc == n20 && (o = coop_rd_ptr(p)) && !coop_rd_ptr(coop_rd_ptr(o))) ok = 0;
    }
    if (ok) cell = (int32_t)(uint32_t)coop_guest_call(c, MOD_MAIN_BASE + 0x21c0710, table, cell_idx, 0, 0);
    float blend[3] = {-1, -1, -1};
    coop_rd(W + 0xf4, blend, 12);
    float rain[2] = {-1, -1};
    uint64_t rfn = coop_rd_ptr(vt + 0x1f0);
    if (rfn) {   // (a float result, read from s0; the vector register is put back as coop_mount.c call_fv does)
        __uint128_t v0 = c->v[0];
        for (int k = 0; k < 2; k++) {
            coop_guest_call(c, rfn, W, 0x15 + k, 0, 0);
            uint32_t bits = (uint32_t)c->v[0];
            memcpy(&rain[k], &bits, 4);
        }
        c->v[0] = v0;
    }
    char objs[4][64];
    for (int k = 0; k < 4; k++) {
        uint64_t o = coop_rd_ptr(W + 0x240 + 8ull * k);
        int32_t from = -9, to = -9, out = -9;
        float fade = -1;
        if (o) coop_rd(o + 0x2c, &from, 4), coop_rd(o + 0x30, &to, 4), coop_rd(o + 0x34, &fade, 4), coop_rd(o + 0x44, &out, 4);
        if (o) snprintf(objs[k], sizeof objs[k], "%d>%d %.3f out %d", from, to, fade, out);
        else snprintf(objs[k], sizeof objs[k], "none");
    }
    // (both buffers: the wm update flips them and hands the old one to the weather update, and the flip clears bits 6
    // and 33 in the new one, so where this tick falls in the frame decides which holds them; research weather/W1 2.4)
    uint32_t idx = 0;
    coop_rd(wm + 0x2380, &idx, 4);
    char req[2][96];
    for (int k = 0; k < 2; k++) {
        uint32_t b = k == 0 ? (idx < 2 ? idx : 0) : (idx < 2 ? 1 - idx : 1);
        uint64_t R = wm + 0x940 + b * 0xd20ull, word = 0;
        int32_t r_type = -9, r_from = -9;
        float r_fade = -9;
        coop_rd(R, &word, 8), coop_rd(R + 0xcd8, &r_type, 4), coop_rd(R + 0xcdc, &r_fade, 4), coop_rd(R + 0xce0, &r_from, 4);
        snprintf(req[k], sizeof req[k], "%u type %d fade %.3f from %d word %016llx (b6 %d b25 %d b33 %d)", b, r_type, r_fade,
                 r_from, (unsigned long long)word, (int)(word >> 6 & 1), (int)(word >> 25 & 1), (int)(word >> 33 & 1));
    }
    int32_t over = -9;
    coop_rd(wm + 0x2c10 + 0x44, &over, 4);
    rt_log("coop: weather: probe: getter %d via %s; cell %d; blend %.3f %.3f %.3f; obj240 %s; obj248 %s; obj250 %s; "
           "obj258 %s; rain 0x15 %.4f 0x16 %.4f; req %s; other req %s; override %d; forced %d",
           got, via < 0 ? "?" : via ? "+0x188" : "+0x180", cell, blend[0], blend[1], blend[2], objs[0], objs[1], objs[2],
           objs[3], rain[0], rain[1], req[0], req[1], over, weather_forced);
}

static void read_weather(Cpu *c, uint64_t me) {
    static int t, jumped_at = -1000;
    static float last_p[3];
    static int have_p;
    float p[3];
    ++t;
    if (coop_rd(me + COOP_ACTOR_POS, p, 12)) {   // (a jump of 50 m in a tick: a travel, or a test put and its undo)
        float dx = p[0] - last_p[0], dy = p[1] - last_p[1], dz = p[2] - last_p[2];
        if (have_p && dx * dx + dy * dy + dz * dz > 50.0f * 50.0f) jumped_at = t, weather_unsure = 1;
        memcpy(last_p, p, 12), have_p = 1;
    }
    if (t % 30) return;
    uint64_t wx = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + WX_SLOT));
    if (!wx || !(coop_guest_call(c, MOD_MAIN_BASE + WX_READY, wx, 0, 0, 0) & 1)) { weather_now = -1; return; }
    uint64_t ctx = coop_guest_call(c, MOD_MAIN_BASE + WX_CONTEXT, me, 0, 0, 0);
    int32_t w = ctx ? (int32_t)(uint32_t)coop_guest_call(c, MOD_MAIN_BASE + WX_AT, ctx, 0, 0, 0) : -1;
    if (w != weather_now) rt_log("coop: weather here is now %d", w);
    weather_now = w, weather_read_ns = plat_now_ns();
    weather_state_read(c, wx);
    weather_unsure = t - jumped_at <= 30;   // (a read within 30 ticks of a jump may still give the place left: below)
    if (coop_debug()) weather_probe(c, wx, ctx, w);
}

// The weather this game sends: the last read, or -1 (unknown) from a jump of this Link (50 m in a tick) until a read
// made more than 30 ticks after it. A read is made every 30 ticks, and in the third step 4a runs the host sent the far
// place's weather (0) from its own camp both ways:
// - the -Broken run's last read before the travel back was made far away, and was sent from the camp until the next;
// - in the plain run the test put was undone the next frame, and the read 3 ticks later, at the camp, still gave the
//   far place's 0; the read 30 ticks after gave 3.
// The guest was set to 0 and then to the host's 3 again, and showed 0 for 16 s of that fade. A guest given -1 while
// near keeps what it was set to (coop_players_tick, the weather follow).
static int32_t weather_to_send(void) { return weather_unsure ? -1 : weather_now; }
// The guest pinned to the host's weather state (above), once a second as the host's state comes: 1 pinned.
// Test (TOTK_COOP_TEST_WEATHER=<world s>,<type>): at that world second the host, a game with no host above it, forces
// its own weather to that type with a fade (WX_FORCE, flag 0: the game's own request, as the flowchart node makes it),
// so a scripted run has a weather change for the guest's pin to follow and the sync audit's weather-state to judge.
static void weather_test(Cpu *c, int have_host) {
    static int done;
    static double at = -1;
    static int type = -1;
    if (done) return;
    if (at < 0) {
        const char *v = cfg_get("TOTK_COOP_TEST_WEATHER");
        if (!v || !*v) { done = 1; return; }
        at = atof(v);
        const char *cm = strchr(v, ',');
        type = cm ? atoi(cm + 1) : 2;
    }
    if (have_host || frame_step_world_us() / 1e6 < at) return;
    uint64_t wx = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + WX_SLOT));
    if (!wx || !(coop_guest_call(c, MOD_MAIN_BASE + WX_READY, wx, 0, 0, 0) & 1)) return;
    done = 1;
    coop_guest_call(c, MOD_MAIN_BASE + WX_FORCE, wx, (uint64_t)(uint32_t)type, 0, 0);
    rt_log("coop: test: weather: this game (the host) asks for weather %d with a fade at world %.1f s", type, frame_step_world_us() / 1e6);
}
static int pin_host_weather(Cpu *c, const NetState *h) {
    uint64_t wx = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + WX_SLOT));
    if (!wx || !h->wx_have) return 0;
    // (this game in a load, or its weather manager not ready: the pin is held as it is, with no guest call and no write
    // to the manager or its objects, and the rain's object is forgotten until a state read finds the new one. 1, not 0:
    // 0 would send the tick to follow_host_weather, whose calls act on the same manager)
    if (coop_sess_loading() || !wx_ready_now(wx)) { wx_rain_obj = 0; return 1; }
    {   // (this Link 50 m or more from where its place's field was read: the pin is kept as it is until the next read.
        // It does not cover a test put: in both split runs the guest, put into the Depths, was pinned in the put's own
        // tick, whose place is the old one, and its own game's below-height blend read 0 for two more reads while the
        // Depths loaded; its getter read 9 once, with no rain falling. PLAN.md "The survey's forced moves" 3)
        uint64_t me = coop_player_actor();
        float p[3];
        if (me && coop_rd(me + COOP_ACTOR_POS, p, 12) && (!wx_k_have || (p[0] - wx_k_at[0]) * (p[0] - wx_k_at[0]) + (p[1] - wx_k_at[1]) * (p[1] - wx_k_at[1]) +
                                                          (p[2] - wx_k_at[2]) * (p[2] - wx_k_at[2]) > 50.0f * 50.0f))
            return 1;
    }
    // (the host's state of the climate object this game's own place shows: "The weather's fields" above; the forecast's
    // when this place's is not read or is the cave's, which no force reaches)
    int k = wx_k == 0 || wx_k == 2 ? wx_k : 1;
    int8_t hf = k == 0 ? h->wx_a_from : k == 2 ? h->wx_l_from : h->wx_from, ht = k == 0 ? h->wx_a_to : k == 2 ? h->wx_l_to : h->wx_to;
    float hd = k == 0 ? h->wx_a_fade : k == 2 ? h->wx_l_fade : h->wx_fade;
    if (k != 1 && (ht < 0 || hf < 0 || !(hd >= 0 && hd <= 1))) k = 1, hf = h->wx_from, ht = h->wx_to, hd = h->wx_fade;   // (a host that sent no such field)
    if (ht < 0 || hf < 0 || ht > 100 || hf > 100 || !(hd >= 0 && hd <= 1)) return 0;
    static int8_t f0 = -9, t0 = -9;
    static float d0 = -9;
    static uint64_t last_ms;
    uint64_t now_ms = plat_now_ns() / 1000000;
    if (wx_pinned && k == 1 && h->wx_rain >= 0 && h->wx_rain <= 4) {   // (the host's rainfall, each tick, while its forecast is the one pinned: above)
        uint64_t W = coop_rd_ptr(wx + 0xd0), o = W && coop_rd_ptr(W) == MOD_MAIN_BASE + WX_W_VT ? coop_rd_ptr(W + 0x248) : 0;
        float r = h->wx_rain, now = -1;
        // (only the object the last state read found whole, still named and still the same kind, its rain still read
        // as rain: "The object the pin writes the host's rainfall into" above)
        if (o && o == wx_rain_obj && coop_rd_ptr(o) == wx_rain_vt && coop_rd(o + 0x2b8, &now, 4) && now >= 0 && now <= 4)
            memcpy((void *)(uintptr_t)(o + 0x2b8), &r, 4);
    }
    if (wx_pinned && k == wx_pin_k && hf == f0 && ht == t0 && fabsf(hd - d0) < 0.001f && now_ms - last_ms < 1000) return 1;
    if (!wx_pinned) coop_guest_call6f(c, MOD_MAIN_BASE + WX_PIN, hd, 0, wx, (uint64_t)(uint32_t)(int32_t)hf, (uint64_t)(uint32_t)(int32_t)ht, 0, 0, 0);
    else {   // (the request's pinned fields, without bit 33: above)
        uint32_t idx = 0;
        coop_rd(wx + 0x2380, &idx, 4);
        uint64_t R = wx + 0x940 + (idx < 2 ? idx : 0) * 0xd20ull;
        int32_t from = hf, to = ht;
        float fade = hd;
        memcpy((void *)(uintptr_t)(R + 0xcdc), &fade, 4), memcpy((void *)(uintptr_t)(R + 0xce0), &from, 4), memcpy((void *)(uintptr_t)(R + 0xcd8), &to, 4);
    }
    static int said;
    static const char *const kn[3] = {"an area's", "the forecast's", "the below-height (the Depths')"};
    if (said < 40 && (ht != t0 || hf != f0 || !wx_pinned || k != wx_pin_k || (hd < 1 && fabsf(hd - d0) >= 0.1f)))
        said++, rt_log("coop: weather: pinned to the host's %s: %d>%d at %.3f (its rain %.2f; here %d>%d at %.3f, rain %.2f)", kn[k], hf, ht,
                       hd, h->wx_rain, wx_from, wx_to, wx_fade, wx_rain);
    if (!wx_pinned || weather_forced != ht) weather_forced_at = frame_step_world_us() / 1e6;   // (the sync audit's allowance)
    f0 = hf, t0 = ht, d0 = hd, last_ms = now_ms, wx_pinned = 1, weather_forced = ht, wx_pin_k = k;
    return 1;
}
// Set again every 2 s while the weather here is not the host's: set once, it went back to this game's forecast (it
// read 0, 3, 1, 0 and 2 while the host's stayed 7).
static void follow_host_weather(Cpu *c, int32_t host) {   // host -1: no host (alone, or it left)
    uint64_t wx = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + WX_SLOT));
    static uint64_t last_ms;
    uint64_t now_ms = plat_now_ns() / 1000000;
    if (coop_sess_loading()) return;   // (no calls on the weather manager in a load: pin_host_weather's hold above)
    if (wx && host < 0 && wx_pinned) {   // (a pin is let go of with the from and fade too: none left for a later force)
        rt_log("coop: weather back to this game's forecast (the pin let go of, at once)");
        coop_guest_call(c, MOD_MAIN_BASE + WX_UNPIN, wx, 0, 0, 0);
        wx_pinned = 0, weather_forced = -1, weather_forced_at = frame_step_world_us() / 1e6;
        return;
    }
    if (wx && host >= 0 && wx_pinned) {   // (pinned before, the host's state not sent now: the type alone from here)
        coop_guest_call(c, MOD_MAIN_BASE + WX_UNPIN, wx, 0, 0, 0);
        wx_pinned = 0, weather_forced = -1;
    }
    int again = host >= 0 && host == weather_forced && weather_now >= 0 && weather_now != host && now_ms - last_ms > 2000;
    if (!wx || (host == weather_forced && !again)) return;
    last_ms = now_ms;
    if (host < 0) {
        rt_log("coop: weather back to this game's forecast");
        coop_guest_call(c, MOD_MAIN_BASE + WX_RELEASE, wx, 0, 0, 0);   // (flag 0: back over a fade, as it was forced)
    } else {
        static int said;
        if (said++ < 40) rt_log("coop: weather %d, the host's %d: set to the host's%s", weather_now, host, again ? " (again)" : "");
        // (flag 0, a fade: in the second and third camp plays the forced climate objects faded at the rate of the
        // host's own fade, which began within a second of this force, and nothing pinned them; the instant flag would
        // put full rain here while the host's still came on. weather_probe's lines, research weather/W1 section 6)
        coop_guest_call(c, MOD_MAIN_BASE + WX_FORCE, wx, (uint64_t)(uint32_t)host, 0, 0);
    }
    if (host != weather_forced) weather_forced_at = frame_step_world_us() / 1e6;   // (the sync audit's fade allowance)
    weather_forced = host;
}

static int set_day_seconds(Cpu *c, float t) {
    uint64_t wm = coop_rd_ptr(MOD_MAIN_BASE + COOP_WM_SLOT);
    if (!wm) return 0;
    // (fmodf, not subtraction loops: at +Inf or a float of about 2^41 and more, subtracting a day gave the same value
    // back and the loop never ended; the host's time is also checked as it comes in, coop_net.c state_clean)
    if (!isfinite(t)) return 0;
    t = fmodf(t, 86400.0f);
    if (t < 0) t += 86400.0f;
    if (t >= 86400.0f) t = 0;
    __uint128_t v0 = c->v[0];
    uint32_t bits;
    memcpy(&bits, &t, 4);
    c->v[0] = bits;
    coop_guest_call(c, MOD_MAIN_BASE + WM_SET_TIME, wm, 0, 0, 0);
    c->v[0] = v0;
    return 1;
}

// The guest's own clock: how far it was from the host's when the session began, given back when it ends, so the
// guest's world (and save) keeps its own time of day.
static int time_following;
static float own_offset;

static void follow_host_time(Cpu *c, float host) {
    static uint64_t last_ns, mine_at;
    static float last_mine = -1;
    float mine = day_seconds();
    if (mine < 0 || host < 0) return;
    // Not while this game's clock stands (a fast travel's load, a menu): set every second all through a load, the
    // load hung, and the game came back only once it stopped (a play session, 2026-11-06: "this Link is paused"
    // and "set to the host's" every second). The clock has to have moved since the last look, 0.5 s or more ago.
    uint64_t t = plat_now_ns();
    if (t - mine_at < 500000000ull) return;
    int clock_runs = last_mine >= 0 && mine != last_mine;
    last_mine = mine, mine_at = t;
    if (!clock_runs) return;
    // ... nor while the host's stands (its map or a menu open): this game's clock ran a minute ahead each second and
    // was set back, and the sky, light and weather jumped with it, the frame rate dropping at each (a play session,
    // 2026-11-08: the map open in both games, then closed in one). Its time unchanged for 2 s: it stands. (0.9 s was
    // too short: in the Depths at a low frame rate the clock moved in steps about a second apart, the host's clock read
    // as standing most of the time, and this game fell 5 game minutes behind it.)
    static float last_host = -1;
    static uint64_t host_at;
    if (host != last_host) last_host = host, host_at = t;
    if (t - host_at > 2000000000ull) return;
    float d = host - mine;
    if (d > 43200.0f) d -= 86400.0f;
    if (d < -43200.0f) d += 86400.0f;
    if (!time_following) time_following = 1, own_offset = -d;
    uint64_t now = plat_now_ns();
    // (checked once a second: every 5 s, with the host's clock stopped in a menu, this game ran up to 3 game minutes
    // ahead and jumped back; the sync audit, fuse test, 2026-11-06)
    if (fabsf(d) < TIME_FOLLOW_S || now - last_ns < 1000000000ull) return;
    last_ns = now;
    static int said;
    if (said++ < 40) rt_log("coop: time of day %.0f s, the host's %.0f s: set to the host's", mine, host);
    set_day_seconds(c, host);
}

static void own_time_back(Cpu *c) {   // the session ended here: this game's own clock again
    float mine = day_seconds();
    if (!time_following || mine < 0) return;
    time_following = 0;
    rt_log("coop: time of day back to this game's own (%.0f s from the host's)", own_offset);
    if (fabsf(own_offset) >= TIME_FOLLOW_S) set_day_seconds(c, mine + own_offset);
}

// Test (TOTK_COOP_TEST_TIME=<world s>,<day s>): at that world second the host, a game with no host above it, asks for
// that time of day (set_day_seconds, the game's own request), and the guest follows it as it follows any host's clock
// (follow_host_time). The enemy survey's night-only forms (tools/coop/survey_places.ps1, the stal-night case): the camp
// save starts at about 7:03 (its audit's tod 25400 s), when a night-only Stalnox is not made.
static void time_test(Cpu *c, int have_host) {
    static int done;
    static double at = -1;
    static float day = -1;
    if (done) return;
    if (at < 0) {
        const char *v = cfg_get("TOTK_COOP_TEST_TIME");
        const char *cm = v ? strchr(v, ',') : NULL;
        if (!cm) { done = 1; return; }
        at = atof(v), day = (float)atof(cm + 1);
    }
    if (have_host || frame_step_world_us() / 1e6 < at || day_seconds() < 0) return;
    done = 1;
    float was = day_seconds();
    int ok = set_day_seconds(c, day);
    rt_log("coop: test: time: this game (the host) asks for day second %.0f at world %.1f s (it was %.0f): %s", day, frame_step_world_us() / 1e6, was, ok ? "asked" : "no world manager");
}

// ---- What coop_players.c asks of the host's world ---------------------------------------------------------------------
// This Link's weather into its state (each tick): read, then what is sent of it. TOTK_COOP_FAKEWEATHER (a test):
// report that weather type instead.
void coop_hostworld_put(Cpu *c, uint64_t me, NetState *st) {
    read_weather(c, me);
    st->weather = weather_to_send();
    st->wx_have = (uint8_t)(wx_have && !weather_unsure), st->wx_from = wx_from, st->wx_to = wx_to, st->wx_fade = wx_fade, st->wx_rain = wx_rain;
    st->wx_a_from = wx_obj[0].from, st->wx_a_to = wx_obj[0].to, st->wx_a_fade = wx_obj[0].fade;   // (the fields: "The weather's fields")
    st->wx_l_from = wx_obj[2].from, st->wx_l_to = wx_obj[2].to, st->wx_l_fade = wx_obj[2].fade;
    const char *fw = cfg_get("TOTK_COOP_FAKEWEATHER");
    if (fw && *fw) st->weather = atoi(fw);
}
// The host's time and weather followed (each tick, after the players' states are read).
// host_st: the host's latest state (NULL: no host, or this game is the host); me: this game's Link.
// The weather is the place's: the host's only within 300 m of the host's Link. Followed from afar, a Link warped away
// kept the cold of where the host stood and lost life to it. Measured level, in x and z: a Link in the Depths straight
// below the host is 400 to 900 m from it in y, and the guest is then pinned to the host's state of its own field ("The
// weather's fields"). [read for the area blend's grid, by x and z (research weather/W1 section 1); guess: that the
// forecast's and the below-height cells are by x and z too.] Not run: a Link in the sky above the host, and an area's
// object (wx_k 0).
void coop_hostworld_follow(Cpu *c, const NetState *host_st, uint64_t me) {
    int have_host = host_st != NULL, host_far = 0;
    float host_time = have_host ? host_st->day_seconds : -1;
    int32_t host_weather = have_host ? host_st->weather : -1;
    float mp[3];
    if (have_host && coop_rd(me + COOP_ACTOR_POS, mp, 12) &&
        (mp[0] - host_st->pos[0]) * (mp[0] - host_st->pos[0]) + (mp[2] - host_st->pos[2]) * (mp[2] - host_st->pos[2]) > 300.0f * 300.0f)
        host_weather = -1, host_far = 1;
    if (host_time >= 0) follow_host_time(c, host_time);
    else if (!have_host) own_time_back(c);
    weather_test(c, have_host);   // (test: the host's weather changed at a set second)
    time_test(c, have_host);   // (test: the host's time of day set at a set second)
    if (have_host && host_weather >= 0 && !pin_host_weather(c, host_st)) follow_host_weather(c, host_weather);
    // (let go when the host left, is far, or this game is the host; not for a moment the host's weather is unknown,
    // its load or a menu: let go then, this game went back to its forecast and changed again a few seconds later,
    // the sync audit, 2026-11-06)
    else if (weather_forced >= 0 && (!have_host || host_far)) follow_host_weather(c, -1);
}
// The audit line's weather fields (coop_players.c audit_tick).
void coop_hostworld_audit(FILE *f) {
    // (what this game was told to show and since when: the audit judges a guest's weather only once a force has had
    // its fade, tools/coop/sync_audit.py)
    fprintf(f, ",\"wx_forced\":%d,\"wx_forced_at\":%.2f", weather_forced, weather_forced_at);
    // (the weather's state here, as sent: the forecast climate object's from, to and fade, and the rainfall; whether this
    // game is pinned to the host's: tools/coop/sync_audit.py "weather-state")
    if (wx_have) fprintf(f, ",\"wx\":[%d,%d,%.3f,%.3f],\"wx_pinned\":%d", wx_from, wx_to, wx_fade, wx_rain, wx_pinned);
    // (the fields: the area's and the below-height climate objects, which one this place shows, and which of the host's
    // this game is pinned to; "The weather's fields")
    if (wx_have) fprintf(f, ",\"wxa\":[%d,%d,%.3f],\"wxl\":[%d,%d,%.3f],\"wxk\":%d,\"wx_pin_k\":%d", wx_obj[0].from, wx_obj[0].to, wx_obj[0].fade,
                         wx_obj[2].from, wx_obj[2].to, wx_obj[2].fade, wx_k, wx_pinned ? wx_pin_k : -1);
}
int coop_weather_raw(void) { return weather_now; }
