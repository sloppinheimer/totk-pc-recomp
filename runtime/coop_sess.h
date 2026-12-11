// Co-op: session state the syncs share (coop_sess.c).
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void coop_sess_phase0(void);              // once a frame, first thing at GameDataMgr::calc: the frame stamp
uint64_t coop_sess_frame_ns(void);        // the performance counter as read at this frame's phase 0
uint64_t coop_sess_frame_pc_ns(void);     // the same on this PC's counter, without TOTK_COOP_TEST_CLOCK's skew (the record, the flip test)
uint32_t coop_sess_frame_no(void);
uint32_t coop_sess_run_no(void);          // the frames phase 0 ran while this game's world ran (not in a menu or a load): a clock that stands with it
int coop_debug(void);                     // TOTK_COOP_DEBUG=1: the records and periodic measurements tests read
int coop_sess_paused(void);               // phase 0 has not run for 0.3 s
int coop_sess_loading(void);              // the game's teardown flag, or no Link yet
void coop_sess_net(void);                 // the net tick
uint32_t coop_sess_saves_loaded(void);    // how many saves this game has loaded: the world is another time's when it changes

enum { COOP_SESS_RUNS, COOP_SESS_PAUSED, COOP_SESS_LOADING, COOP_SESS_SILENT, COOP_SESS_GONE };
int coop_sess_peer(int id);               // a peer by relay id, from its heartbeat: silent 1 s is paused, 3 s gone
double coop_sess_hold_s(void);            // how long a claim waits for a rival's

// The clock estimate of a peer: a sample is a stamp that peer put on a state this game took in this frame.
void coop_sess_clock_sample(int id, int64_t peer_stamp_ns);
// Once a frame per peer: the time on that peer's clock at which its states are shown now, the delay in it, and how
// often the estimate was set at once (a change of that count is a teleport for every copy). 0: no estimate yet.
int coop_sess_clock(int id, uint64_t interval_ns, int64_t *t_ns, int64_t *delay_ns, uint32_t *teleports);

// ---- declared here by their owner, coop_sess.c
int64_t coop_test_script_us(int64_t w);
uint32_t coop_sess_caps(void);
uint32_t coop_sess_state_flags(void);   // the heartbeat's PAUSED and LOADING

#ifdef __cplusplus
}
#endif
