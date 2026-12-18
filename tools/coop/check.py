"""The mismatch checker (docs/coop/history/PLAN.md step 1): what two co-op games on this PC show of the enemies near the Links.

    python tools/coop/check.py build/v143 build/v143b [--all] [--animals]

--animals judges the horses and animals (the section "Horses and animals", history/PLAN.md "Animals: one world") though
neither game logged "coop: mount: on": a control run of the animal gates.

Reads each game's logs/check.jsonl (runtime/coop_check.c) and logs/totk.log. Both games stamp with the PC's
performance counter, so their lines pair by time.

Once a second, every actor either game shows within 120 m of a Link, paired by identity (placement hash, or the spawn
sync's key for one made at run time). A difference counts when it holds in two paired seconds in a row:
  missing     shown in one game only, within 60 m of the other game's own Link (farther, the other game may not
              have that part of the world loaded: listed as "far", not counted). Not in a second the other game sat
              in a load or in the menu stand a load began (its sync audit's "loading", then "menu"): it lets its copies
              go there, and its Link reads where it stood before the load; the count left out is printed
  unpaired    an actor neither placed nor synced (named by its address): each game has its own, nothing pairs them
  owner       not run for all by exactly one game ("o" in one game), except an enemy no game runs: "r" in both, its
              own and resting in each (parked by the game's battle LOD manager, or both Links far); the other checks
              of that pair still run (research R30 2). A record from before the "r" role ("v" under 2) cannot tell
              "l" from "r": a pair "l" "l" there is counted apart and not listed.
  dup         two actors of one game with one identity
  pos         place: more than 0.75 m plus a quarter second of the owner's speed apart
  rot         rotation: more than 25 degrees apart
  life        life points
  dead        actor state alive / going away, or the death word
  ragdoll     ragdoll state. Of an owner and its copy, only a copy in a ragdoll state while its owner is in none, and
              that from one second: a copy's own ragdoll starts are turned away and its owner's ragdoll comes to it as
              bones (judged by place), so a copy reads 0 while its owner lies, by design, and any other state on a copy
              is a flinch or fall that game alone plays (research R34 5a, 5b). Of a pair with no single owner, any
              difference.
  drawn       the model's hidden mask, or the actor's drawn bit for an enemy within 20 m of both Links
  anim        a slot's command; not in a second where either game's clock of that slot is below the copy's nominal
              delay in clip units: a command that changed that recently may be one the copy has not reached yet
              (research R34 2)
  equip       a slot's held thing, or drawn / put away
  shown       whether a slot's held thing is shown (the slot's visible byte, B.34), of a slot holding the same thing in
              both games (a record from 2026-11-18 on: "sh")
Nothing is compared in the first 10 s after both games are in the world.

An enemy's parts made at run time (PARTS: a Talus's four arms, a Stal enemy's head, a Stalnox's eye), once a second, per enemy shown in
both games:
  parts-shown what an enemy's own model shows of its parts (the record's "mats", "mat" before 2026-11-22: a Talus's
              arm materials Mt_Rock_R/L, a Stal body's Mt_Head, Mt_Eye and Mt_Horn, a Stalnox's Mt_Eye and the bones it
              tears off to throw, Mt_Rib_1 to 4, Mt_Chin and Mt_Arm_L), of the materials both games found, differing: a
              Talus bare of its arms in one game and armed in the other, a head off in one and on in the other, a
              Stalnox's rib torn off in one and on its body in the other
  texture     the ground's texture a Talus's body, its arm or a Pebblit shows, read from each game's model (the record's "tx",
              since 2026-11-30), differing: a brown Talus in one game and a gray one in the other. NOT JUDGED for one
              shown in both games with none in a record: neither a pass nor a fail
  mat-phase   a copy's looping material animation (the record's "mph", since 2026-11-26: the Zonai constructs' glow)
              over 0.3 s from its owner's phase, the median over its pairs of lines (mph_judged)
  part-owner  a part run by another game than its enemy (the tester's Stalkoblin play, 2026-11-20: a head knocked off
              was handed over by distance on its own, and the two games showed it on and off its body); not while the part
              is dying in either game (a thrown arm's death is the thrower's)
  parts-count the parts of an enemy (within PART_NEAR of it, asleep or awake) number differently in the two games
  parts-double more than one part of one name about one enemy in a game: a second set (the tester's Talus play,
              2026-11-20: after a regrow each game had its own four arms and the other's four)
  part-stuck  a copy of a part standing within 0.5 m of where its game first showed it while its owner's is more than
              3 m from it and moved over 1 m in that second (that play: the copies of game 1's arms lay at the Talus's
              spawn spot in game 2)
  part-place  a part out of its enemy (awake, not hidden: a Stal head knocked off, a Stalnox's eye popped out) in the
              game that runs it and not out in the other, or out in both and its copy more than PART_PLACE_M (plus a
              quarter second of the owner's speed) from the owner's; or a copy out while the game that runs it has it
              asleep or not shown (the tester's Stalnox play, 2026-11-22: the eye on the ground in one game, in the head
              in the other)
  part-sits   a relation-keyed part (a Talus's ore, a Gleeok's head marks, any holder or Shooter child the enemy sync
              does not list) awake in both games, the copy's over PART_PLACE_M plus a quarter second of its owner's speed
              from its owner's, two seconds running
Held two seconds in a row, as the differences above.

What is drawn (records from 2026-11-20 on: "b0", "bn"; history/PLAN.md "The hand play's shared causes", cause E), per enemy
shown in both games:
  drawn-pose  of an enemy one game runs and the other shows as its copy (an enemy no game runs, "r", or not
              yet synced, "l", is drawn by each game's own idle), in a second the frame rows do not judge with
              the pose probe in both games (those compare it at the copy's lag: "drawn pose" below): of the three bones the record has (5, 20 and 40, each from bone 0 in its own game), one more than
              DRAWN_BONE_M apart between the games; or bone 0 drawn more than DRAWN_ROOT_M from where the other
              game draws it. The record's "b0" is bone 0's final translation, which reads as its world place less a
              10 m step (an enemy at y 431.15 reads 1.15, every listed actor of two survey records within 0.5 m), so
              the two are compared on those steps, and a gap over 5 m reads as its remainder. (Not against each
              game's own actor: a Talus's thrown arm was drawn at the same place in both games while its actors' places
              stood 2 to 3 m apart in flight.) Not in a second either game had the enemy in a ragdoll (its pose is sent, and judged as
              "pos" and "ragdoll"), nor in one either game's world stood (a menu or a load: its copies' bones stand
              with it), nor while either game does not draw it (asleep, or hidden: not posed). Held two seconds in a
              row.

Every frame, for actors within 40 m of a Link, the copy against its owner (the game that runs it; "r" in the record):
  lag         the delay that best lines the copy's path up with the owner's (only while the owner moves 2 s or more;
              otherwise the measures below take a nominal 70 ms, the copy's usual delay)
  error       the copy's distance from the owner at that delay: p50, p95, max. Judged (p95 over 0.3 m) is its distance
              from the owner's path within one frame (1/60 s) either side of that moment: a copy on the path a few
              milliseconds early or late is not off it, one beside the path is. "allowed" is what one frame of the
              owner's own speed came to, p95. The stand-ins' place error is judged the same way
  stutter     the copy's frame-to-frame acceleration (RMS) over the owner's
  command     the share of the copy's frames playing the owner's command (first slot) at that delay
  phase       how far the copy's clock of that command is from the owner's, in seconds (each command's clock rate
              and loop length are taken from the owner's own frames)
  armed       attacks armed (main+0x1bf20cc, by the clip or an AI node): of the owner's armed moments, the share the
              copy had one within 50 ms; of the copy's armed frames, the share the owner had none. A copy's clip that
              began before its game last stood (its audit's "menu", a menu or a load) is left out: that game moved
              no clip then, and a clock caught up after does not move the clip's events (facts/enemies.md 5.3). So
              is a copy's frame while its owner's game stood: the owner's clip stood and armed nothing, and the
              copy, its states stopped in a load, may play its own on
The owner is taken per second, so an enemy handed over is compared the right way round on each side of the change;
the copy's frames of the second in which the owner changed are left out, since the new owner's first frames there
would be judged as the old owner's copy (research R34 1).

Events, each game's own, matched with the other game's within 0.3 s before to 0.8 s after:
  draws       draws and put-aways of what a slot holds (main+0x4f59ec modes 1 and 2; records from 2026-11-18 on), as
              effects, keyed by the slot: by AI nodes in the owner's game; on a copy by its own action or the sync's
              replay. One within APPEAR_S of a game's first second's line of that enemy (within 120 m of a Link)
              is the actor's own at its load, made by each game for itself, and is left out (counted), with the
              other game's event it matches
  made        every effect and sound made on an enemy's user by any path (main+0x340b94; records from 2026-11-22 on), by
              the effect's name: of the owner's, the share the copy's game made too, and the copy's the owner had not
              (an effect each game makes by its own camera, OWN_VIEW, is left out of both and counted)
  ends        a held effect's or a trail's end (main+0x3aab38, the "q" lines; records from the stop events on), paired
              with its own start by its event's "ev" (records from the event numbers on; older ones by key) and each
              owner's spell with its copy's: the copy's end STOP_S or more after its owner's, or STOP_S or more
              before it while the owner's ran on
  effects     effects and sounds an enemy starts by key (ELink main+0xa98cf8, SLink main+0xa98d00): of the owner's, the
              share the copy's game made too (while it showed the enemy near a Link), and the copy's the owner had not
  census     every actor each game made within 150 m of a Link (the record's "mk" lines, from 2026-11-24 on), paired
              with the other game's by name, place within CENSUS_PAIR_M and time within CENSUS_PAIR_S: each name made
              in one game with no match in the other, where the other game had a Link near, with what made it; a name
              unpaired once in one game is a finding in a record that names the co-op code's makers ("mkby": the
              object mirror's copies, the equipment sync's makes, the stand-ins' gear, left out by that maker), and
              CENSUS_MIN times in one from before it (CENSUS_OWN lists what each game makes for itself; animals count
              only where the record syncs them).
              The effects made by one game only (above) are listed in the same report
  shot-aim    an enemy's shot on its copy against its owner's (the record's "j" samples, records from 2026-11-22 on: its
              projectile's place and aim point 1, 3, 10, 30, 60 and 90 frames after the shoot, in each game): a copy's
              projectile more than SHOT_START_M from its owner's at the first sample, or its direction to its aim
              point more than SHOT_AIM_DEG off its owner's at any where both are SHOT_AIM_MIN_M or more from it (the
              tester's King Gleeok fight, 2026-11-22: the copy's held beams went up while its owner's went down at the
              Links). For a thrown or fired shot the "aim point" is its launch place, not a target (a Drake's at its
              first sample is that sample's place, a rock's 0.3 m behind it), so early samples are short vectors whose
              angle is the start's lag: those are left to the start test. Nor the angle of a sample after both games'
              shots struck something, where at frame 90 the two lie SHOT_END_M or less apart (shot_rests: struck is told
              against the shot's first sample that flies, as a Like Like's flame lies at rest at its root at frame 1)
  blows       blows between an enemy and a Link, from the contacts the game builds hits from. An enemy copy's blow on
              a Link must come while its owner had an attack armed, unless a shot struck it (an arrow, a thrown
              thing: the record's "shot", or for an older record the same game's log line of the contact): shots
              are counted on a line of their own. A Link's blow on an enemy is judged in its
              player's own game, the only one where it counts (coop_contact.c contacts_filter takes every stand-in's
              contact on an enemy out); the other game's stand-in contact is listed, found or not and with its
              outcome, as information (research R31 1). Life, compared once a second, shows whether each blow
              reached both games. Where the record has the stand-ins' per-frame line, a missing contact is listed
              with whether that stand-in's attack was on and how near its weapon came to the enemy.

A copy standing while its owner's game stands (a menu or a load), which the checks above cannot see since the owner
stands too: its place, turn, command and clock held for over 1 s in its own game's frames (beyond 40 m of every
Link, its seconds' lines), beginning in a stand of the owner's game. It counts (a FAIL) within 40 m of its own game's Link,
when that game did not sit in a menu then and did not leave the owner's offer of it untaken (an enemy that game does
not run); the others are listed. history/PLAN.md step 4a item 8 has the limit.

An enemy that moves with its clip standing, in the game that runs it, which the compare cannot see either, since its
copy shows the same clip standing: its slot-0 command and clock held over 1 s while it moves faster than 0.5 m/s
(horizontal, over each last quarter second of its frames). Each owner change splits the frames at its logged moment,
so the frames just after a take-over count as the new owner's. A FAIL, except in a ragdoll state or not alive (listed).
The count of take-overs of an enemy moving in its new owner's first 3 s is printed: a run with none judged nothing
here. history/PLAN.md step 4a item 9.

Deaths: every death of an enemy one game ran and the other showed, from the owner's last second alive to the removal,
each copy frame drawn there against its owner's at the moment it shows: the three probe bones in world places (each
frame from its own actor place and turn), p95 over DEATH_POSE_P95 or a stretch over DEATH_RUN_M longer than DEATH_RUN_S
a FAIL, and the copy's last frame within DEATH_VANISH_S of its owner's (history/PLAN.md "The tester's construct deaths").

Held projectiles and the model's enabled flag: every second both games list an enemy one runs and the other shows, the
copy's model enabled flag against its owner's, and every projectile its owner's Shooter holds held in the copy's game by
name, within HELD_M and equally hidden (the Mucktorok's shark); under HELD_SHARE of the seconds or HELD_RUN_S running a
FAIL (history/PLAN.md "The tester's Mucktorok").

A planted desync (TOTK_COOP_TEST_NUDGE, in either game's log) must show as "pos" on its enemy during its window;
--expect-nudge (run_pair.ps1 -Nudge) fails the run when no game logged one.

Targets (history/PLAN.md step 1) are checked and printed. Exit 1 when any is missed, a FATAL line is in a log, a record has
lines that cannot be read (beyond a last one cut short), or nothing was compared; exit 2 (not judged) when nothing
failed but no copy moved enough to measure lag and stutter, or when fewer than JUDGED_SHARE of the enemies whose copy
had frames paired with its owner's had them measured ("judged N of M enemies", printed under "Every frame").
--all prints every occurrence of each difference.
"""
import bisect
import json
import record
import math
import os
import re
import sys
from collections import Counter, defaultdict

TELEPORT_M = 1.5   # a step this long in one frame is a teleport (coop_enemy_copy.c: an owner's jump of 1.5 m in a frame)
TELEPORT_FIRST_S = 0.5   # a copy's teleport is its first frames' snap to its owner's place only this soon
TELEPORT_CATCH_M = TELEPORT_M / 4   # a copy's step over this within 0.6 s after its owner's teleport is its catch-up of it (22 m/s at 60 fps)
TARGET = dict(lag_ms=200, err_p95=0.3, stutter=1.5, cmd_share=0.95, phase_p95=0.1, arm_found=0.95, arm_extra=0.05,
              fx_found=0.95, fx_extra=0.05)
JITTER_S = 1 / 60   # a copy may show its owner's path this much early or late before its place error counts (off_path)
MATCH_S = 0.8   # an event of the other game counts as the same one when it comes this long after (or 0.3 s before)
NODE_DP = 0x25260ac   # where OneShotEquipmentUserRequestChangeState's draw or put-away call returns (its lifted call)
DP_GONE_S = 1.5   # a put-away whose slot reads empty within this long after, in that game, went with its thing (a drop)
CARRY_S = 0.1   # a copy's armed frames this soon after an armed frame left out for a stand belong to that window
TAKE_S = 1.0    # a new owner's put-away this soon after its logged take-over (stamped by the owned "pos" line before it)
APPEAR_S = (1.05, 0.5)   # a draw or put-away from this long before to this long after a game's first second's line
RT_WAIT_S = 5            # a run-time enemy the spawn sync made waits this long for its maker's claim (coop_enemy.c cell_resolve)
UNKEYED_S = 3            # an actor listed by its address is not counted unpaired in its first seconds: the spawn sync's key comes then
# of the enemy (every enemy within 120 m) is its own at the actor's load, not judged (PLAN step 6.1): the second's
# line comes up to a second after the actor appears, and an enemy that walks in is first listed 120 m off, too far for
# a draw to be judged
MISS_NEAR = 60.0
GAIT_STX = 0.05   # a quadruped's StickX alike within this (history/PLAN.md "Animals: one world", gate 1)
gait_n = {}       # id -> (seconds its gait was alike, seconds both games read it)
GAIT_FRAMED = set()   # ids the record's every-frame "g" lines give in both games: judged there, at the copy's lag
FITTED_LAG = {}       # id -> the copy's fitted lag in seconds (motion(): the least place error, refined between 10 ms steps)


def gait_lines(args):
    """[A, B] of {id: [(t, [RequestGear, StickX])]} from the record's every-frame "g" lines (runtime/coop_check.c
    gait_frame, since 2026-11-23)"""
    gl = [defaultdict(list), defaultdict(list)]
    for k, d in enumerate(args[:2]):
        path = logf(d, 'check.jsonl')
        if not os.path.exists(path):
            continue
        for r in record.rows(path, keep=lambda line: '"gt"' in line and '"a"' not in line):
            if r.get('k') != 'g':
                continue
            for i, v in r.get('gt', {}).items():
                gl[k][i].append((r['t'], v))
    return gl


def gait_alike(gl, i, owner_of, judged=None):
    """(seconds alike, seconds compared) of one quadruped: each copy frame's RequestGear and StickX against its owner's
    frame nearest it less the usual lag, a second alike when RequestGear is the same and the median StickX gap is under
    GAIT_STX. owner_of(i, sec) gives 0, 1 or None; judged: the (id, sec) to count, None every one"""
    # (at the copy's own fitted lag where motion() fitted one: compared at the fixed usual lag, a fleeing deer's fast-turning
    # StickX read off in 17 % of its copy's frames in r8 and 24 % in r9b while the copies ran about 86 and 88 ms behind,
    # build/survey-animals-r8/r9b-Animals_Deer; the gait read 96.5 % and then 86 % of seconds for that alone)
    lag = FITTED_LAG.get(i, NOMINAL_LAG + NET_ADDED_S)
    tss = [[t for t, _ in gl[k][i]] for k in (0, 1)]
    per_sec = defaultdict(list)
    for k in (0, 1):
        o = 1 - k
        for t, v in gl[k][i]:
            sec = int(t)
            if owner_of(i, sec) != o or (judged is not None and (i, sec) not in judged):
                continue
            j = bisect.bisect_left(tss[o], t - lag)
            cand = [x for x in (j - 1, j) if 0 <= x < len(tss[o])]
            if not cand:
                continue
            jj = min(cand, key=lambda x: abs(tss[o][x] - (t - lag)))
            if abs(tss[o][jj] - (t - lag)) > 0.05:
                continue
            w = gl[o][i][jj][1]
            per_sec[sec].append((v[0] == w[0], abs(v[1] - w[1])))
    ok = sum(1 for rows in per_sec.values()
             if pct([1.0 if same else 0.0 for same, _ in rows], 0.5) >= 1.0 and pct([dx for _, dx in rows], 0.5) <= GAIT_STX)
    return ok, len(per_sec)
DRAWN_NEAR = 20.0   # the actor's drawn bit is compared only for an enemy this near both games' Links (horizontal)
OWN_NEAR = 120.0   # a copy's frames are judged within this of its own game's Link (horizontal), as far as its seconds' lines list
TRAVEL_M = 250.0        # a move of this game's own Link between two seconds' lines that is a travel (coop_notices.c TRAVEL_JUMP_M)
TRAVEL_LOAD_S = 10.0    # ... after which the seconds its line lists no enemy are its load, at most this long
SETTLE = 10.0
JUDGED_SHARE = 0.5   # of the enemies whose copy had frames paired with its owner's near the copy's game's Link, at least
                     # this share must have their lag, place error at that lag and stutter measured, or the record is NOT
                     # JUDGED: one calm copy fitted with every other enemy unmeasured passed before (research enemy R77 12).
                     # The kept PASS records judged 75 to 100 % of theirs (build\gate3 to gate8, rerun3, perf-camp4, throw-test6)
NOMINAL_LAG = 0.07   # a copy's usual delay behind its owner, seconds (60 to 80 ms measured, research R34 1)
# The simulated internet link's one-way delay plus its jitter, seconds (TOTK_COOP_TEST_NET, runtime/coop_net.c), the
# largest either game logged; 0 without it. Every figure above was set with both games on one PC, where a packet takes
# under a millisecond. Over the link a copy shows its owner that much later as well (and its clock's buffer grows with
# the jitter), which is the network's, not the sync's: the lag target, the usual lag and the drawn-pose lag fit's
# range move by it. Set by main from the logs.
NET_ADDED_S = 0.0
# TOTK_COOP_TEST_CLOCK in each game ((offset ms, ppm), A then B; runtime/coop_sess.c clock_skew): that game's stamp
# reads offset + t * ppm / 1e6 ahead of the PC's counter at the PC's time t. The record is on the PC's counter, but the
# probe's root and drawn moments (its 21st and 22nd values) are the copy's stamp minus its owner's, so the two games'
# skews are taken out of them. COPY_GAME: the game whose copy motion() is judging (set by main).
CLOCK_SKEW = [(0.0, 0.0), (0.0, 0.0)]
COPY_GAME = 0
SKEW_LINE = re.compile(r'coop: test: clock: TOTK_COOP_TEST_CLOCK=([\d.]+)(?:,([-\d.]+))?: this game.s stamp skewed')
def skew_ms(g, t):
    off, ppm = CLOCK_SKEW[g]
    return off + t * ppm * 1e-3
NET_LINE = re.compile(r'coop net: test link: every datagram sent ([\d.]+) ms late, \+-([\d.]+) ms|coop net: test: simulated link on this game.s sends: delay ([\d.]+) ms, jitter \+-([\d.]+) ms')
CLIP_RATE = 60.0     # clip clock units a second, when the record has no frames to measure it from
CLIP_JUMP = 2.5          # a clip's frame step this many times its stretch's median is a jump
SHAPE_GAP = 0.01         # a streamed copy's shapes' bone targets against its drawn bones, p95, metres (R69: the same finals, so 0 but float noise)
STEP_OVER, STEP_OVER_M = 1.1, 0.05   # a streamed copy's bones' step p99 over its owner's between the same moments (times, and metres)
POSE_P95 = 0.15          # the drawn pose's p95 bone distance, owner against copy, metres (set from the first repro runs)
POSE_CLOCK_APART = 1.0   # clip clock units (a frame is about 0.5 at 30 a second): the tail's frames are split by it
CLIP_UNEVEN = 0.05       # a copy's held or jumped steps over its owner's share by this much fail
CLIP_UNEVEN_OWN = 0.10   # an owner's own held or jumped steps over this share fail


logf = record.logf


def load(d):
    path = logf(d, 'check.jsonl')
    snaps, frames, events, bad, lost = [], [], [], 0, 0
    if not os.path.exists(path):
        return snaps, frames, path, 0, events, 0
    with open(path, encoding='utf-8', errors='replace') as f:
        lines = f.readlines()
    for k, line in enumerate(lines):
        try:
            r = json.loads(line)
        except json.JSONDecodeError:
            bad += k != len(lines) - 1   # (the last one may be cut short when the game was closed)
            continue
        kind = r.get('k')
        if kind == 's':
            snaps.append(r)
        elif kind == 'f':
            frames.append(r)
        elif kind == 'e':
            events.append(r)
        elif kind == 'lost':
            lost = r['n']
    return snaps, frames, path, bad, events, lost


def log_lines(d):
    p = logf(d, 'totk.log')
    if not os.path.exists(p):
        return []
    with open(p, encoding='utf-8', errors='replace') as f:
        return f.readlines()


def stood_of(d):
    """when that game's world stood: (t0, t1) PC seconds about each second of its sync audit's record
    (logs/audit.jsonl) that says it sat in a menu or a load ("menu" 1, coop_runs_for_ms below 0), a second either side,
    as the record is taken once a second; [] with no such record"""
    path = logf(d, 'audit.jsonl')
    out = []
    if not os.path.exists(path):
        return out
    for r in record.rows(path):
        if r.get('menu') == 1 and 't' in r:
            if out and r['t'] - 1 <= out[-1][1]:
                out[-1] = (out[-1][0], r['t'] + 1)
            else:
                out.append((r['t'] - 1, r['t'] + 1))
    # (and its log's pause lines, from the second's clock line before "this Link is paused" to a second past the one
    # before "this Link runs": a survey's pause menu, which the audit's once-a-second record can miss)
    t = start = None
    for line in log_lines(d):
        if 'coop: clock:' in line:
            m = re.search(r' t (\d+\.\d+) ', line)
            if m:
                t = float(m.group(1))
        elif 'coop: this Link is paused' in line and t is not None:
            start = t
        elif 'coop: this Link runs' in line and start is not None and t is not None:
            out.append((start, t + 1.0))
            start = None
    return sorted(out)


HITCH_S = 0.25   # (a gap between a game's frame rows over this is a hitch)


def hitches_of(F):
    """a game's hitches: (t0, t1) about each gap over HITCH_S between its frame rows, the frames either side. Taken as
    stands for the arming alone: a game whose frame takes a second moves no clip in it, as in a menu, and its clips'
    events come late by as much after it (facts/enemies.md 5.3). In the survey's Zombie rerun (build/rerun4) both
    games hitched about a second at 25680.3: A, the copy's game, had no frame row from 25680.264 to 25681.253, and B's
    owner armed 13 frames over 1.35 s; every armed frame the copy missed, and every one it had alone, was in that
    window, while its five other windows matched frame for frame, 70 to 80 ms late"""
    ts = sorted(r['t'] for r in F if 't' in r)
    return [(ts[k - 1], ts[k]) for k in range(1, len(ts)) if ts[k] - ts[k - 1] > HITCH_S]


# (coop_elem.c writes the conditions in hex, and may add ", shock written" or ", shock taken off" after the role; the
# enemy's key, 16 hex, follows its name since the condition lines named no enemy apart from its name)
ELEM_COND = re.compile(r'coop: elem: enemy (\S+)(?: ([0-9a-f]{16}))? condition ([0-9a-f]+) -> ([0-9a-f]+) \(.*?; (mine|a copy)(?:, [^)]*)?\), at (\d+) ms')


def frozen_of(d):
    """when an enemy in this game was frozen by an element (coop_elem.c's condition lines, bit 8):
    {(name, key): [(t0, t1)]} on the session clock, the frame lines' own, key the enemy's 16 hex (the record's enemy id
    less its first letter) or None for a line of an older build that named the enemy by name alone (frozen_for judges
    those); a freeze still on at the record's end runs to its end. Lines of either role, "mine" or "a copy": a freeze can
    span a change of owner, begun in one role and ended in the other. The survey of 2026-12-18, Chuchu: game A froze a
    Zonau_Golem_Dark as its owner at 6954.4 and thawed it at 6984.5 as a copy, B the other way round; read by "mine"
    alone, A's freeze ran to the record's end and B had none. The callers keep to the frames of one role. A frozen
    enemy's clip stands, the game's own freeze: a Lizalfos_Middle frozen 18 s was 19 % "held" (survey-builder's
    build/gate2/Lizalfos, 2026-11-22)"""
    out, on = defaultdict(list), {}
    for l in log_lines(d):
        m = ELEM_COND.search(l)
        if not m:
            continue
        k = (m.group(1), m.group(2))
        a, b, t = int(m.group(3), 16), int(m.group(4), 16), int(m.group(6)) / 1000.0
        if b & 8 and not a & 8:
            on[k] = t
        elif a & 8 and not b & 8 and k in on:
            out[k].append((on.pop(k), t))
    for k, t in on.items():
        out[k].append((t, 1e12))
    return out


def present_of(S):
    """the seconds each enemy is listed in a game's record (its "a" rows with an id): {name: {id: [seconds, sorted]}}"""
    out = defaultdict(lambda: defaultdict(set))
    for r in S:
        for e in r.get('a', []):
            if isinstance(e, dict) and 'id' in e:
                out[e.get('n', '?')][e['id']].add(int(r['t']))
    return {n: {i: sorted(v) for i, v in ids.items()} for n, ids in out.items()}


def frozen_for(fz, i, nm, present):
    """the freezes (frozen_of's fz, one game's) of the enemy with record id i and name nm, in that game whose enemies'
    seconds are `present` (present_of): those its key names, and a freeze of a line with no key (an older build) only
    when no other enemy of that name is listed in that game's record over it. By name alone a freeze of one enemy left
    another of that name out: with two Enemy_Bokoblin_Junior, the one a game had just taken over stood 3 s, and a
    freeze line of the other, still a copy there, exempted 179 of its 180 frames (Codex's review of 8ad50f45 and
    b5cb2d05, 2026-12-18, on made-up records). An ambiguous freeze is so left unused: the enemy stays judged"""
    out = list(fz.get((nm, i[1:] if i else ''), []))
    others = [v for j, v in present.get(nm, {}).items() if j != i]
    for t0, t1 in fz.get((nm, None), []):
        if not any(bisect.bisect_left(v, math.floor(t0)) < bisect.bisect_right(v, t1) for v in others):
            out.append((t0, t1))
    return sorted(out)


NUDGE = re.compile(r'coop: check: test: nudge: (\S+) ([0-9a-f]{16}) put ([\d.]+) m east from ([\d.]+) s for ([\d.]+) s')


POS_OWN = re.compile(r'coop: en: pos: (\d+) [0-9a-f]{16} o ')
TAKE = re.compile(r"coop: en: own: \S+ ([0-9a-f]{16})/\d+ epoch \d+ (?:taken over by this game|another game's now: "
                  r"this game's is a copy)")


def through_stand(rows, stood, t):
    """whether the slot-0 clip that actor ran at t, in a game whose stands are `stood` (stood_of), began before a stand
    that reached into it: rows are that game's frames of the actor (series), any owner. Such a clip's events lag
    behind its owner's by about how long the game stood (facts/enemies.md 5.3)"""
    if not stood or not rows:
        return False
    ts = [r[0] for r in rows]
    j = bisect.bisect_right(ts, t) - 1
    if j < 0:
        return False
    k = j   # (back to the frame its command began: a change of command, or a gap of a quarter second)
    while k > 0 and rows[k - 1][3] == rows[k][3] and rows[k][0] - rows[k - 1][0] <= 0.25:
        k -= 1
    t0 = rows[k][0]
    return any(a <= t and b >= t0 for a, b in stood)


def stood_late(rows, t):
    """a blow at t of a copy whose clip ran through its own game's stand, against its owner's frames of the enemy (series):
    0 its owner had an attack armed from 0.4 s before it to 0.1 s after, as a copy's blow must have; else how long after
    the last armed frame it landed; None with no frames, or no arm record, of it then, or none armed in the 5 s before"""
    ts = [r[0] for r in rows]
    j0, j1 = bisect.bisect_left(ts, t - 0.4), bisect.bisect_right(ts, t + 0.1)
    if j0 >= j1 or rows[j0][5] is None:
        return None
    if any(rows[j][5] for j in range(j0, j1)):
        return 0
    for j in range(j0 - 1, -1, -1):
        if rows[j][0] < t - 5:
            break
        if rows[j][5]:
            return t - rows[j][0]
    return None


def takeovers_of(lines, out):
    """when each owner change was logged in one game's log, into out[key]: the stamp of that game's last "en: pos:" line
    of an enemy it ran (stamped with the PC clock, in ns) before the change's line, so never later than the change. (A
    copy's "en: pos:" line is stamped with its owner's moment, about 70 ms earlier, so it is not used.)"""
    last = None
    for l in lines:
        m = POS_OWN.search(l)
        if m:
            last = int(m.group(1)) / 1e9
            continue
        m = TAKE.search(l)
        if m and last is not None:
            out[m.group(1)].append(last)


OFFER_ALL = re.compile(r'coop: en: own: \S+ ([0-9a-f]{16})/\d+ epoch \d+ offered \(')


def offers_of(lines):
    """when that game offered each enemy to every game (key -> [PC seconds]), stamped as takeovers_of stamps"""
    out, last = defaultdict(list), None
    for l in lines:
        m = POS_OWN.search(l)
        if m:
            last = int(m.group(1)) / 1e9
            continue
        m = OFFER_ALL.search(l)
        if m and last is not None:
            out[m.group(1)].append(last)
    return out


POS_STAMP = re.compile(r'coop: en: pos: (\d+) ')
NUM = r'(-?[\d.]+)'
CONTACT = re.compile(r'coop: contact: this Link struck by the enemy \S+ ([0-9a-f]{16}) \([^)]*\): attacker (\S+) at '
                     + NUM + ' ' + NUM + ' ' + NUM + r', -?[\d.]+ m from this Link; striking object (\S+) at '
                     + NUM + ' ' + NUM + ' ' + NUM + r', -?[\d.]+ m, held by (\S+);.* attack id (\d+)')
CONTACT_B92 = re.compile(r'type \d+ level \d+, (\d+) \d+, power')
HAND_M = 5.0   # a thing in an enemy's hand is this near it (the first camp play: swords 1.9 to 3.0 m, arrows 20 m on)


def contact_lines(lines):
    """the "this Link struck by the enemy" lines of one game's log (coop_contact.c enemy_blow_log), for a record from
    before the blow event's "shot" field: each with the enemy's key, the attack id, the striking object's name, whether
    it was a shot, and when it was logged. The log lines carry no time: each is placed between the stamps (PC clock, ns)
    of the "en: pos:" lines before and after it.
    A shot here: the striking object is not a body (no object, an Enemy_ actor, the Player) and either nothing holds it
    or it was more than HAND_M from the attacker. The runtime's own test (coop_check.c coop_check_hits) asks the enemy's
    equipment slots instead; this one misses a shot that struck within HAND_M of the enemy that made it. The log has
    60 such lines a run: a blow past them is judged as any other."""
    out, prev, open_ = [], None, []
    for l in lines:
        m = POS_STAMP.search(l)
        if m:
            prev = int(m.group(1)) / 1e9
            for c in open_:
                c['t1'] = prev
            open_ = []
            continue
        m = CONTACT.search(l)
        if not m:
            continue
        att, w, holder = m.group(2), m.group(6), m.group(10)
        ap = [float(m.group(k)) for k in (3, 4, 5)]
        wp = [float(m.group(k)) for k in (7, 8, 9)]
        body = w in ('-', 'Player') or w.startswith('Enemy_')
        if holder == 'nothing':
            shot = not body
        elif att == '-':
            shot = False
        else:
            shot = not body and dist(ap, wp) > HAND_M
        b = CONTACT_B92.search(l)
        c = dict(key=m.group(1), att=att, aid=int(m.group(11)), what=w, shot=shot, t0=prev, t1=None,
                 b92=int(b.group(1)) if b else None, holder=holder)
        out.append(c)
        open_.append(c)
    return out


DEVON = re.compile(r'coop: en: device: \S+ ([0-9a-f]{16}) \(run here\): its device (on|off|none)')


def devon_lines(lines):
    """when a captain construct this game ran switched the Zonai device fused to its weapon (coop_enemy_copy.c, the owner's
    "its device" lines, 60 a run): {enemy key: [(t, 1 on, 0 off or none)]}, each placed at the stamp of the "en: pos:" line
    before it (the log lines carry no time). A line is written when the state changes, and at a take-over (the state the
    new owner found)"""
    out, prev = defaultdict(list), None
    for l in lines:
        m = POS_STAMP.search(l)
        if m:
            prev = int(m.group(1)) / 1e9
            continue
        m = DEVON.search(l)
        if m and prev is not None:
            out[m.group(1)].append((prev, 1 if m.group(2) == 'on' else 0))
    return out


DEVON_LAG_S = 1.0   # (a copy's device may stay on this long after its owner's went off: the state's send, its try every 15 frames)


def dist(a, b):
    return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))


def hdist(a, b):
    return math.hypot(a[0] - b[0], a[2] - b[2])


# ---- The reach rule (the lead, 2026-11-25): the effects found, the uses, the shots and the census judge an owner's
# event only while its maker stood within MISS_NEAR (horizontal) of the other game's own Link. A copy farther off may be
# a reduced body or no actor at all, and its game makes nothing for it: survey's beh-e1c-shield-only Moriblin, whose
# camp's Bokoblins stood 80 to 176 m from B's Link (within 40 m of A's stand-in there, which the frame lines and the
# census's 120 m counted) and failed four rules. The maker's place is its own game's (its frame lines or its seconds'
# listing), the Link's the other game's audit.jsonl second nearest it, both on the PC's counter. An event whose maker's
# place is not known is judged, and a rule that judged none of its events for this is NOT JUDGED. tools/coop/
# shot_replay.py takes its Links from here
REACH_WITHIN_S = 1.5   # an audit second (or a seconds' listing) this near the event's time places it
REACH = {'L': [[], []], 'n': {}, 'owner': {}, 'subj': [], 'copy': {}}   # (each game's own Link [(t, x, z)]; rule -> [judged, beyond reach, place not
# known, and the same three of the record's subject]; main's owner map; the subject's name prefixes)
# (the record's subject: the move tour's enemy, by the prefix its tour line names, or the test spawn's first name. A rule
# all of whose events of the subject were beyond reach is NOT JUDGED, as the run's purpose went unjudged; one whose
# events beyond reach were only of other enemies says how many and changes no exit: the lead's ruling on bf012fc98)
SUBJ_TOUR = re.compile(r'coop: test: moves: \d+ moves from .*?, (\S+?)\* this game runs')
SUBJ_SPAWN = re.compile(r'coop: test spawn (?:\d+|again \(\d+\) for the move tour): (\S+)')


def record_subject(args):
    """the record's subject's name prefixes: each game's move tour's prefix, and every test spawn's name (a spawn of
    several kinds is all the subject)"""
    out = []
    for d in args[:2]:
        for l in log_lines(d):
            m = SUBJ_TOUR.search(l) or SUBJ_SPAWN.search(l)
            if m and m.group(1) not in out:
                out.append(m.group(1))
    return out


def is_subject(nm):
    """of the record's subject; with none named (a hand play, an older tour), every enemy is (bf012fc98's rule: a rule
    that judged none of its events is NOT JUDGED)"""
    return not REACH['subj'] or (bool(nm) and any(nm.startswith(x) for x in REACH['subj']))


def reach_pair(rule, nm, k=1):
    """k events of a rule judged by a pair (a use's, a make's), counted once a pair: the subject's with its own; a pair
    whose maker neither side names is judged with its maker not known, the subject's too (it may be the subject's: a
    subject paired by place in the first pass and one far make of it gave a false NOT JUDGED, the lead's review of
    82fc1c9e7)"""
    n = REACH['n'].setdefault(rule, [0] * 6)
    if nm is None:
        n[2] += k
        n[5] += k
        return
    n[0] += k
    if is_subject(nm):
        n[3] += k


def copy_game(g, i, t):
    """the game that shows enemy i as a copy at t: the one its owner map does not name then; 1 - g (the other game) when
    it is not known. A make or a use in the copy's own game is judged against that game's Link: the camp's Bokoblins A
    ran made Rock_Weapon in B, 125 to 152 m from B's Link and 45 to 71 m from A's"""
    ow = REACH['owner'].get(i, {})
    # (the nearest second's entry within a second: the map has a gap at a hand-over, where the other game's Link was used)
    w = next((ow[x] for x in sorted((int(t), int(t) + 1, int(t) - 1, int(t) + 2), key=lambda x: abs(x + 0.5 - t))
              if abs(x + 0.5 - t) <= 1.5 and ow.get(x) in (0, 1)), None)
    return 1 - w if w in (0, 1) else 1 - g


def audit_links(d):
    """the game's own Link by its audit's seconds (logs/audit.jsonl "me", the PC's counter): [(t, x, z)], by time"""
    path = logf(d, 'audit.jsonl')
    out = []
    if not os.path.exists(path):
        return out
    for r in record.rows(path, encoding='utf-8-sig'):
        q = (r.get('me') or {}).get('p')
        if 't' in r and q and len(q) == 3:
            out.append((r['t'], q[0], q[2]))
    out.sort()
    return out


def enm_names():
    """the enemy reader's message numbers by name (runtime/coop_enm.h, its enum and its #defines), for the net rates' kinds"""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'runtime', 'coop_enm.h')
    try:
        txt = open(path, encoding='utf-8', errors='replace').read()
    except OSError:
        print(f'  (the enemy messages\' names not read: no {path}; the net rates name them by number)')
        return {}
    return {int(n): k for k, n in re.findall(r'\bENM_([A-Z0-9_]+)(?: = | +)(\d+)\b', txt)}


def net_rates(args):
    """each game's send and receive rate, from its audit's "net" (runtime/coop_net.c coop_net_rate_audit, records from
    the net rate line on): the run's mean and p95 KB/s each way (the UDP payload; 28 bytes a datagram more on the wire),
    and the kinds that sent the most bytes over the run. A line under half a second (a mark's extra line) is left out
    of the mean and p95 and counted in the kinds. Returns [(game, tx mean, tx p95, rx mean, rx p95, datagrams/s sent,
    [(kind, KB/s)])], empty without "net"."""
    names = enm_names()
    out = []
    for g, d in zip('AB', args[:2]):
        path = logf(d, 'audit.jsonl')
        if not os.path.exists(path):
            continue
        tx, rx, txn, span, kinds = [], [], 0, 0.0, defaultdict(int)
        with open(path, encoding='utf-8-sig', errors='replace') as f:
            for line in f:
                if '"net":' not in line:
                    continue
                try:
                    r = json.loads(line).get('net') or {}
                except json.JSONDecodeError:
                    continue
                dt = r.get('dt') or 0
                if dt <= 0:
                    continue   # (the first line: since the start)
                for k, n, b in r.get('txk', []):
                    kinds[k] += b
                if dt < 0.5:
                    continue
                tx.append(r['tx'][0] / dt / 1024), rx.append(r['rx'][0] / dt / 1024)
                txn += r['tx'][1]
                span += dt
        if not tx:
            continue
        def nm(k):
            return f"{k} ({names[int(k[3:])]})" if k.startswith('ctr') and k[3:].isdigit() and int(k[3:]) in names else k
        top = [(nm(k), b / span / 1024) for k, b in sorted(kinds.items(), key=lambda x: -x[1])[:4]]
        out.append((g, sum(tx) / len(tx), pct(tx, 0.95), sum(rx) / len(rx), pct(rx, 0.95), txn / span, top))
    return out


def link_near(rows, t, within=REACH_WITHIN_S):
    """of rows [(t, ...)] by time, the one nearest t, if within that long"""
    import bisect
    k = bisect.bisect_left(rows, (t,))
    best = min((rows[j] for j in (k - 1, k) if 0 <= j < len(rows)), key=lambda r: abs(r[0] - t), default=None)
    return best if best is not None and abs(best[0] - t) <= within else None


def reach(rule, o, p, t, nm=None):
    """the reach rule for one event of a rule: False (judged) when its maker's place p is not known or within
    MISS_NEAR of game o's own Link at t (or that Link is not known), True (not judged) beyond; counted per rule"""
    n = REACH['n'].setdefault(rule, [0] * 6)
    far = beyond_reach(o, p, t)
    k = 2 if far is None else 1 if far else 0
    n[k] += 1
    if is_subject(nm):
        n[3 + k] += 1
    return bool(far)


def beyond_reach(o, p, t):
    """None when p or game o's own Link at t is not known, else whether p is beyond MISS_NEAR of it (not counted)"""
    k = link_near(REACH['L'][o], t) if p is not None else None
    return None if k is None else math.hypot(p[0] - k[1], p[2] - k[2]) > MISS_NEAR


def place_at(rows, t, within=REACH_WITHIN_S):
    """a place [x, y, z] from rows [(t, place)] by time nearest t, if within that long; None else"""
    r = link_near(rows, t, within)
    return r[1] if r is not None else None


def reach_note(rule, o_name='the other game'):
    """the rule's line of what the reach rule left out"""
    j, far, unk = REACH['n'].get(rule, (0,) * 6)[:3]
    return (f"{far} beyond {MISS_NEAR:.0f} m of {o_name}'s own Link, not judged" if far else '') + \
           ((', ' if far else '') + f"{unk} judged with the maker's place not known" if unk else '')


def qangle(a, b):
    d = abs(sum(x * y for x, y in zip(a, b)))
    return math.degrees(2 * math.acos(min(1.0, d)))


def alive(st):
    return 2 <= st <= 6


def pct(xs, p):
    if not xs:
        return float('nan')
    xs = sorted(xs)
    return xs[min(len(xs) - 1, int(p * (len(xs) - 1) + 0.5))]


# ---- once a second ---------------------------------------------------------------------------------------------------

def load_stands(d):
    """the whole PC seconds that game sat in a load, or in the menu stand that a load began: from a sync audit sample
    (logs/audit.jsonl) with "loading" 1 to the last "menu" 1 sample after it. The game lets its copies go in a load
    (coop_enemy.c: "this game is in a load"), and its Link's place stays the one before the load until the stand ends"""
    path = logf(d, 'audit.jsonl')
    out, on = set(), False
    if not os.path.exists(path):
        return out
    for r in record.rows(path):
        if 't' not in r:
            continue
        on = r.get('loading') == 1 or (on and r.get('menu') == 1)
        if on:
            out.add(int(r['t']))
    return out


def travel_loads(S):
    """the whole PC seconds after that game's own Link moved over TRAVEL_M between two of its seconds' lines (a fast
    travel, a test put or travel, a respawn) in which its line lists no enemy at all, up to TRAVEL_LOAD_S: its world is
    loading the place while its Link already stands there. Not a load to the game's own flag: in PLAN step 6.1's second
    west run A's Link stood at the camp two seconds before A listed any of its ten enemies, while B's listed them all,
    and the checker took the ten for missing in A (the sync audit's sample said menu 1 for one of the seconds only).
    Only a placed enemy (a placement hash, "p") ends it: in the fifth survey's Golem run A's first line at the place
    listed only the Talus's four arms, which the spawn sync had made at the place B announced them, its own Talus not
    loaded yet; the next line listed nothing and the one after the Talus, which the checker had taken for missing in A
    for 2 s"""
    out, prev, since = set(), None, None
    for r in S:
        lk = r['links'][0] if r.get('links') else None
        if lk and prev and hdist(lk, prev) > TRAVEL_M:
            since = r['t']
        if since is not None:
            if any(a['id'].startswith('p') for a in r.get('a') or ()) or r['t'] - since > TRAVEL_LOAD_S:
                since = None
            else:
                out.add(int(r['t']))
        if lk:
            prev = lk
    return out


SNAP_KEYS = ('p', 'q', 'r', 'st', 'hp', 'ds', 'rag')   # (what compare_snaps reads of each enemy row)
SHORT_ROWS = [0]   # (row pairs left out of compare_snaps for want of one of those: a part's)
PART_ASLEEP = [0]   # (part row pairs left out of compare_snaps: asleep in both games)


def compare_snaps(SA, SB, names, clip_rate=CLIP_RATE, loads=(set(), set()), stood=((), ()), ser=({}, {})):
    """{(kind, id): [(t, detail)]} of differences that held two paired seconds in a row (or count from one second:
    `single`); plus 'far' notes and counts. clip_rate: clip clock units a second, for the 'anim' rule. loads: per
    game, the seconds it sat in a load or the stand after one (load_stands): an actor missing there is not judged, and
    the count is returned"""
    fresh = (NOMINAL_LAG + NET_ADDED_S) * clip_rate   # (a slot clock under this: its command began within the copy's usual delay)
    single = set()                    # (kind, id, sec): a difference that counts from that one second
    bysec = [{int(s['t']): s for s in S} for S in (SA, SB)]
    secs = sorted(set(bysec[0]) & set(bysec[1]))
    start = None
    for s in secs:
        if bysec[0][s].get('me') and bysec[1][s].get('me'):
            start = s + SETTLE
            break
    seen = defaultdict(list)     # (kind, id) -> [(sec, detail)] every second it differed
    first_a = {}                 # (an actor listed by its address: the first second it was)
    far = defaultdict(list)
    rest_old = []                # (id, sec): an older record's "l" in both games
    in_load = []                 # (id, sec): missing in a game that sat in a load (not judged)
    in_stand = []                # (id, sec): a copy in a game that stood (a menu or a load): its place and the rest not judged
    dying_kept = []              # (id, sec): missing in the game whose copy's death ran on while the one with it stood

    def newrec(snap):            # both seconds' lines have the "r" role (record version 2)
        return all(x.get('v', 1) >= 2 for x in snap)
    compared = 0
    gait_n.clear()
    prev, prev_s = [{}, {}], None
    first_in = [{}, {}]   # per game: the second each actor is first listed
    for s in secs:
        if start is None or s < start:
            continue
        snap = [bysec[0][s], bysec[1][s]]
        acts = [{}, {}]
        for k in (0, 1):
            for a in snap[k]['a']:
                if a.get('part'):   # (a relation-keyed part's short entry, place and state only: the part-sits test's)
                    continue
                if a['id'] in acts[k]:
                    seen[('dup', a['id'])].append((s, f"two in {'AB'[k]}"))
                acts[k][a['id']] = a
                first_in[k].setdefault(a['id'], s)
        own_link = [sn['links'][0] if sn['links'] else None for sn in snap]
        for k in (0, 1):
            for i, a in acts[k].items():
                names[i] = a['n']
        for i in sorted(set(acts[0]) | set(acts[1])):
            a, b = acts[0].get(i), acts[1].get(i)
            if i.startswith('a'):
                x = a or b
                # (not in its first UNKEYED_S: an enemy made at run time is listed by its address until the spawn sync
                # gives it a key, which its scan does after four scans 0.5 s apart (coop_spawn_sync.c spawn_scan,
                # SCAN_SETTLE). The survey's Treant run: three Evermeans woken in B were listed by address for 2 s,
                # then carried their keys in both games)
                first_a.setdefault(i, s)
                if s - first_a[i] < UNKEYED_S:
                    continue
                seen[('unpaired', i)].append((s, f"{'A' if a else 'B'} only, {x['n']}"))
                continue
            if not a or not b:
                x, other = (a, 1) if a else (b, 0)
                lk = own_link[other]
                # (a dying enemy left in the one game whose world stood, its death standing with it, while the other's
                # copy ran its own death on to its end: history/PLAN.md step 6.2's moblin run, a Middle dying in A from
                # 57807.6, its copy in B given the signal at its owner's phase 4 (57809.96) and gone, A paused from
                # 57810 and its actor gone at 57812.4, when A ran again. A world that stands keeps its actors)
                if x.get('r') == 'o' and (x.get('ds') or 0) & 1 and any(t0 <= s <= t1 for t0, t1 in stood[1 - other]):
                    dying_kept.append((i, s))
                elif any(t0 <= s <= t1 for t0, t1 in stood[other]):
                    # (an actor its owner's game woke or made while the other's world stood, in a menu: that game has no
                    # copy of it until it runs again, as its own actor is a cell only from its first calc awake. Survey's
                    # beh-t2b-arm-bomb-far: game A in its menu from about 120083.5 to 85.1 while its owner's Talus threw
                    # both right arms; A's copies of them bound at 85.23. Its stands pad a second either side, so a miss
                    # that lasts past the stand is still one)
                    in_stand.append((i, s))
                elif s in loads[other]:
                    # (in a load the game lets its copies go and its Link reads where it was before the load: in the
                    # tester's replay, build/play5, B travelled to a travel point 590 m off, and its seven Bokoblins
                    # read "missing" for the 4 s of the load at the camp's place)
                    in_load.append((i, s))
                elif lk and hdist(x['p'], lk) <= animal_reach(x.get('n')):
                    seen[('missing', i)].append((s, f"in {'A' if a else 'B'} only, {hdist(x['p'], lk):.0f} m from {'B' if a else 'A'}'s Link"))
                else:
                    far[i].append(s)
                continue
            # (a row without an enemy's whole set, a part's: the Gloom Hands' MiasmaTentacle rows carry id, name, place,
            # role, state and "part" alone, no rotation or life. Not judged here, counted and said; the check of the parts'
            # "part" rows judges them. One such row raised KeyError 'q' and sank the whole run's judgement:
            # pose-pack's build/phx-b5 and the tseq-gloom run)
            if any(k not in x for x in (a, b) for k in SNAP_KEYS):
                SHORT_ROWS[0] += 1
                continue
            # (a part asleep in both games, state 3 or 6: a Talus's thrown arm that died on landing (Death_Disappear in
            # both) and went back to sleep for its next prepare, which wakes and places it again in each game. It lies
            # where each game's own landing or the copy's sleep left it, and its death word is its own game's: the
            # sleep follow puts a copy's part to sleep without its death (coop_enemy_copy.c part_sleep_follow). In
            # build/moves-r2 Golem_Fort the four arms asleep in both read 2 to 15 m apart for 60 to 70 s as "pos",
            # "rot", "drawn" and "dead", and 0.3 m apart again once the next prepare woke them (Golem_Fort_D at 89351).
            # Its place, turn, life and death are left out; whether it is drawn is still compared (drawn_cmp below), as
            # an arm shown in one game and hidden in the other is seen, asleep or not. One asleep and one awake is
            # judged whole: that is the replayed prepare's wake lost)
            # (a part by its row's "part", or by its name, PARTS: an awake or dying part's row is a whole one, with no "part")
            asleep_both = (bool(a.get('part') or b.get('part') or any(pt.match(a.get('n', '')) for _, pt in PARTS))
                           and a.get('st') in (3, 6) and b.get('st') in (3, 6))
            compared += 1
            roles = a['r'] + b['r']
            # (an enemy made at run time, "r" key, new ("n") in a game within RT_WAIT_S of its first line there: the spawn
            # sync made it for its maker's game, and it waits that long for the maker's claim before it is this game's
            # (coop_enemy.c cell_resolve, B.37). In the eighth survey's Lizalfos run B's own spawner made an Ice Lizalfos
            # 120 m off, A made it by the spawn sync and held it new 2 s, and B, which did not run it either, claimed
            # nothing; then both listed it resting [read: both records and logs]. Counted once the wait is over)
            def maker_wait(i, a, b, s):
                return i.startswith('r') and any(x['r'] == 'n' and s - first_in[k].get(i, s) < RT_WAIT_S for k, x in ((0, a), (1, b)))
            if not newrec(snap) and roles == 'll':
                rest_old.append((i, s))   # (an older record: resting or both running it unsynced, not told apart)
            elif roles.count('o') != 1 and roles not in ('rr', 'uu') and not maker_wait(i, a, b, s):
                seen[('owner', i)].append((s, f"roles A {a['r']} B {b['r']}"))
            # (The checks below hold for every pair, an owner or not. With no owner ("rr", resting in both; "rl", one game
            # running it unsynced) neither game's place, rotation, command or holding is the reference, but both are
            # what that game's player sees: a difference there is a desync players see, whatever caused it, and a
            # resting enemy shows none (research R30 2). Only the speed that widens the place tolerance is taken from
            # whichever game is read as "own" below; resting, it is about 0 in both.)
            own, cop = (a, b) if a['r'] == 'o' else (b, a)
            pv = prev[0 if own is a else 1].get(i) if prev_s == s - 1 else None
            # (a copy whose own game stood that second, in a menu or a load, stands with its world: not judged for
            # place, turn, life, command or holding, as the frames are not (motion); history/PLAN.md step 6.1's cliff run)
            kc = 0 if cop is a else 1
            if roles.count('o') == 1 and roles.count('c') == 1 and any(x <= snap[kc]['t'] <= y for x, y in stood[kc]):
                in_stand.append((i, s))
                continue
            def drawn_cmp(a, b, roles):
                lka, lkb = own_link
                near_both = lka is not None and lkb is not None and hdist(a['p'], lka) <= DRAWN_NEAR and hdist(b['p'], lkb) <= DRAWN_NEAR
                # (an AI's hide clears the drawn bit in both games since 2026-11-29 (coop_enemy_copy.c "The AI's hide"), and
                # both games' "hide" has bit 0 for it. In older records the copy was given it as its model controller's
                # +0x9d with its own drawn bit left set: the Gloom swarm in build/s34-hold read A mask 0x1 bit 1, B mask
                # 0x1 bit 0 for 240 s. So for a pair, what is compared is hidden by either route)
                pair = roles.count('o') == 1 and roles.count('c') == 1
                hid_a, hid_b = a['hide'] != 0 or a['vis'] == 0, b['hide'] != 0 or b['vis'] == 0
                vis_differs = (hid_a != hid_b) if pair and (a['hide'] or b['hide']) else a['vis'] != b['vis']
                if a['hide'] != b['hide'] or (vis_differs and near_both):
                    seen[('drawn', i)].append((s, f"A mask {a['hide']:#x} bit {a['vis']}, B mask {b['hide']:#x} bit {b['vis']}"))
            if asleep_both:
                PART_ASLEEP[0] += 1
                if all(k in x for x in (a, b) for k in ('hide', 'vis')):
                    drawn_cmp(a, b, roles)
                continue
            sp = dist(own['p'], pv['p']) if pv else 0.0   # (metres in the last second: the owner's speed, roughly)
            # (a quadruped's gait, history/PLAN.md "Animals: one world": its animation blackboard's RequestGear and StickX, which
            # choose the clip inside a command, alike within GAIT_STX in both games; coop_check.c "gq")
            if 'gq' in a and 'gq' in b:
                ga, gb = a['gq'], b['gq']
                same = ga[1] == gb[1] and abs(ga[2] - gb[2]) <= GAIT_STX
                gait_n[i] = gait_n.get(i, (0, 0))
                gait_n[i] = (gait_n[i][0] + same, gait_n[i][1] + 1)
                # (a finding only where the record has no every-frame "g" lines for it: the seconds' "gq" are each
                # game's own moment, and a Lynel turning in a fight read StickX -0.24 against 0.19 for 3 s there while
                # its frames at the copy's lag agreed, build/survey-animals-lynel; gait_judged judges those)
                if not same and i not in GAIT_FRAMED:
                    seen[('gait', i)].append((s, f"A RequestGear {ga[1]} StickX {ga[2]:.2f}, B {gb[1]} {gb[2]:.2f}"))
            d = dist(a['p'], b['p'])
            if d > 0.75 + 0.25 * sp:
                seen[('pos', i)].append((s, f'{d:.2f} m apart (owner moving {sp:.1f} m/s)'))
            # (a part, "part": 1, is recorded with its place alone, no turn, life or clip: a Talus's arms and weak point,
            # which follow their body. Judged for place only; build/moves-b8-Octarock crashed on them past here)
            if a.get('part') or b.get('part'):
                continue
            ang = qangle(a['q'], b['q'])
            if ang > 25 and roles.count('o') == 1 and roles.count('c') == 1:
                # (the copy shows its owner about 70 ms late, and a Turn clip spins several hundred degrees a second: a
                # copy whose turn is its owner's of a moment within the lag target before (the owner's own frames) is
                # not apart. history/PLAN.md step 6.1's tower run at the defaults: the Armor_Senior's Turn read 35 and 27
                # degrees apart in two seconds, the copy's clock 2.3 units (75 ms) behind, the places within 0.2 m)
                ko = 0 if own is a else 1
                rows = ser[ko].get(i, [])
                tt = snap[1 - ko]['t']
                j0 = bisect.bisect_left([r[0] for r in rows], tt - TARGET['lag_ms'] / 1000) if rows else 0
                near_q = [r[2] for r in rows[j0:] if r[0] <= tt + 0.02]
                if near_q:
                    ang = min(ang, min(qangle(q, cop['q']) for q in near_q))
            if ang > 25:
                seen[('rot', i)].append((s, f'{ang:.0f} degrees apart'))
            # (life as the place: the copy shows its owner's about 70 ms late and each game samples on its own frame, so
            # while the owner loses life fast a copy trails by part of a second's loss. A Dark Bokoblin losing 30 a
            # second, burning, read 5 apart in each of three seconds in the second step 4a run, and was a FAIL)
            hp_tol = 0.3 * abs(pv['hp'] - own['hp']) if pv else 0.0
            if abs(a['hp'] - b['hp']) > hp_tol:
                seen[('life', i)].append((s, f"A {a['hp']} B {b['hp']}"))
            if alive(a['st']) != alive(b['st']) or a['ds'] != b['ds']:
                seen[('dead', i)].append((s, f"A state {a['st']} death {a['ds']:#x}, B state {b['st']} death {b['ds']:#x}"))
            if roles.count('o') == 1 and roles.count('c') == 1:
                # (an owner and its copy: the copy reads 0 while its owner lies, by design, since its ragdoll starts
                # are turned away and the owner's pose comes as bones; a copy in a ragdoll state of its own is a flinch
                # or fall played in that game alone, never expected, so one second is enough; research R34 5a, 5b)
                if cop['rag'] != 0 and own['rag'] == 0:
                    seen[('ragdoll', i)].append((s, f"A {a['rag']} B {b['rag']} (the copy's, its owner in none)"))
                    single.add(('ragdoll', i, s))
            elif a['rag'] != b['rag']:
                seen[('ragdoll', i)].append((s, f"A {a['rag']} B {b['rag']}"))
            # (the actor's drawn bit (+0x444 bit 23) is compared only for an enemy within DRAWN_NEAR of both games'
            # Links. Each game sets it itself, the sync neither states nor writes it, and it follows the game, not the
            # owner nor the AI: in the fifth survey's Chuchu run three Ice Chuchus 64 to 85 m from the Links read 0 in A
            # and 1 in B whichever game ran them, as owner and as copy (roles changed between two seconds and the bits
            # did not), and A's own line turned it 1 then 0 while slot 0 played the same command; every Chuchu within 10
            # m of a Link read 1 in both games [guess: it is that game's own draw or LOD state, by its camera; its writer
            # is not read]. Compared at any distance, it gave the fifth and sixth Chuchu runs' "drawn" findings. The
            # hidden mask, which AI nodes set and the copy is given, is still compared everywhere)
            drawn_cmp(a, b, roles)
            # (an enemy no game runs, "rr", whose clip stands in both games, its clock moving under a tenth of the clip
            # rate since the second before in each: each game's battle LOD manager parked it with a clip of its own, and
            # the sync, which runs only what a game runs, carries nothing of it (R30 2, history/PLAN.md step 3). In the eighth
            # survey's Bokoblin run the camp's three Juniors at the start spot, 93 m from both Links before the puts and
            # run by neither game, stood in A at Squat 3.593 and in B at WaitBattleLODMgr_WaitAtCamp, its clock moving
            # 0 to 1 unit a second; the fourth survey's run had them turn from one to the other in each game at its own
            # moment, the third and sixth matched [read: those records]. Its command is not compared then)
            pa, pb = (prev[0].get(i), prev[1].get(i)) if prev_s == s - 1 else (None, None)
            def parked(cur, pr, k):
                return (pr is not None and k < len(cur['anim']) and k < len(pr['anim']) and cur['anim'][k][0] == pr['anim'][k][0]
                        and abs(cur['anim'][k][1] - pr['anim'][k][1]) < clip_rate / 10)
            for k in range(max(len(a['anim']), len(b['anim']))):
                x = a['anim'][k][0] if k < len(a['anim']) else ''
                y = b['anim'][k][0] if k < len(b['anim']) else ''
                if roles == 'rr' and parked(a, pa, k) and parked(b, pb, k):
                    continue
                # (each game samples on its own first frame of the second and the copy plays its owner's commands
                # about 70 ms late, so a command begun within that delay on either side is one the other game may not
                # have reached yet: that second is not judged; research R34 2)
                cx = a['anim'][k][1] if x else None
                cy = b['anim'][k][1] if y else None
                # (a clock held at 0 is no command just begun: one that read under 0.01 in the second before too, with
                # the same command, stands where its play never took. A wolf's copy stood in Wait at 0.000 for 15 s while
                # its owner played Roar, BattleTurn and Hit_BackStep, and this rule's "begun within the delay" hid all of
                # it: build/survey-animals-w2, 2026-11-23)
                def stuck(g, c, cmd):
                    pa_ = (pa, pb)[g]
                    if c is None or c >= 0.01 or not pa_:
                        return False
                    return bool(k < len(pa_['anim']) and pa_['anim'][k][0] == cmd and pa_['anim'][k][1] < 0.01)
                young = [c is not None and c < fresh and not stuck(g, c, cmd) for g, (c, cmd) in enumerate(((cx, x), (cy, y)))]
                # (a command begun within twice that delay, while the other game still shows the very command this one
                # showed the second before: the other has not reached the change yet. The Construct Senior's blink in
                # build/moves-sp2 (slot 2, Mat_EyeOn and Mat_EyeOff in turn every 1 to 2 s) read A Mat_EyeOff 2.5 and
                # 2.0 against B's Mat_EyeOn 38.5 and 38.0 at 72944 and 72947, A's Mat_EyeOn the second before each, the
                # copy 2.5 units behind its owner throughout (its lag 70 to 73 ms, and each game samples on its own
                # first frame of the second), and was called out of step)
                # The other's clock must be that command's own, played on: this game's clock of it the second before plus
                # a second's units less the delay, within the delay (B's 38.5 against A's 11.0 + 30 - 2.1)
                def behind(g):
                    c, other, pr, oc = ((cx, y, pa, cy), (cy, x, pb, cx))[g]
                    if not (c is not None and c < 2 * fresh and pr and other and oc is not None and k < len(pr['anim']) and pr['anim'][k][0] == other):
                        return False
                    return abs(oc - (pr['anim'][k][1] + clip_rate - fresh)) <= fresh
                if x != y and not any(young) and not behind(0) and not behind(1):
                    seen[('anim', i)].append((s, f'slot {k}: A {x or "-"} B {y or "-"}'))
            for k in range(min(len(a['eq']), len(b['eq']))):
                if a['eq'][k] != b['eq'][k]:
                    seen[('equip', i)].append((s, f"slot {k}: A {a['eq'][k][0] or '-'} ({a['eq'][k][1]}) B {b['eq'][k][0] or '-'} ({b['eq'][k][1]})"))
            # (the slot's visible byte, history/PLAN.md step 5 removal 3: only where both games hold the same thing there, so a
            # missing or different thing is the 'equip' line's alone)
            sa, sb = a.get('sh'), b.get('sh')
            for k in range(min(len(sa or []), len(sb or []), len(a['eq']), len(b['eq']))):
                if sa[k] >= 0 and sb[k] >= 0 and a['eq'][k][0] == b['eq'][k][0] and sa[k] != sb[k]:
                    seen[('shown', i)].append((s, f"slot {k} ({a['eq'][k][0]}): A {'shown' if sa[k] else 'hidden'} B {'shown' if sb[k] else 'hidden'}"))
        prev, prev_s = acts, s
    held = {}
    for key, occ in seen.items():
        secs_set = {s for s, _ in occ}
        keep = [(s, d) for s, d in occ if s - 1 in secs_set or s + 1 in secs_set or (key[0], key[1], s) in single]
        if keep:
            held[key] = keep
    return held, far, compared, (secs[0] if secs else None), start, rest_old, in_load, in_stand, dying_kept


# ---- every frame -----------------------------------------------------------------------------------------------------

def menu_samples(d):
    """the PC seconds of that game's sync audit samples (logs/audit.jsonl, once a second) that say it sat in a menu or a
    load ("menu" 1), unpadded"""
    path = logf(d, 'audit.jsonl')
    out = []
    if not os.path.exists(path):
        return out
    for r in record.rows(path):
        if r.get('menu') == 1 and 't' in r:
            out.append(r['t'])
    return out


FREEZE_S = 1.0        # a copy that stands this long while its owner's game stands is listed
FREEZE_NEAR = 40.0    # and counted (a FAIL) when it stood this near its own game's Link, in a game that ran


HOLD_ON = re.compile(r"coop: en: own: \S+ ([0-9a-f]{16})/\d+ epoch \d+ held through this game's (stand|menu) \(([^)]*)\) at (\d+)")
HOLD_OFF = re.compile(r"coop: en: own: \S+ ([0-9a-f]{16})/\d+ epoch \d+ (stand|menu) hold ended \([^)]*\) at (\d+)")


def holds_of(lines):
    """when that game kept each enemy through its own stand on purpose (key -> [(start, end, why)], PC seconds; an
    unended one to the record's end): coop_enemy.c own_pass's "held through this game's stand" (a Gloom swarm and its
    hands while a hand holds someone, history/PLAN.md "The Gloom Hands" step 3, the lead's decision of 2026-11-23) and
    "held through this game's menu" (what that game's Link stands on or climbs); "stand hold ended" and "menu hold
    ended" close them"""
    out, on = defaultdict(list), {}
    for l in lines:
        m = HOLD_ON.search(l)
        if m:
            on[(m.group(1), m.group(2))] = (int(m.group(4)) / 1e9, m.group(3))
            continue
        m = HOLD_OFF.search(l)
        if m and (m.group(1), m.group(2)) in on:
            t0, why = on.pop((m.group(1), m.group(2)))
            out[m.group(1)].append((t0, int(m.group(3)) / 1e9, why))
    for (k, _), (t0, why) in on.items():
        out[k].append((t0, float('inf'), why))
    return out


HOLD_SLACK_S = 1.0   # s: a copy's stand that begins this far from its owner's hold is that hold (the stand's own seconds are whole)


def hold_covers(hs, t0, t1):
    """the reason of the hold of hs (holds_of's list of one enemy) a copy's stand from t0 to t1 lies in, else None: begun
    in it (HOLD_SLACK_S before its start at most, the seconds' lines being whole) and over within HOLD_SLACK_S of its
    end. A stand that runs on past it is judged as any (Codex's review of the change)"""
    return next((w for h0, h1, w in hs if h0 - HOLD_SLACK_S <= t0 <= h1 and t1 <= h1 + HOLD_SLACK_S), None)


def freezes(ser, S, owner, stood, menus, takeovers, offers, names, fail, crate=CLIP_RATE, holds=({}, {})):
    """A copy standing in a game that runs because its owner's game stood (a menu or a load): the owner's states then
    hold the same place, turn and clip clock, and the copy shows them until its game takes the enemy over or the owner
    runs again. The checks above compare a copy with its owner, and both stood, so they cannot see it.

    A stretch is the copy's frames (or, beyond 40 m of every Link, its seconds' lines) with the same place (5 mm), turn
    and command, its slot-0 clock moving at under a tenth of the record's clip rate (a copy's clock eases toward its
    owner's, which stands, in steps of a few tenths of a unit: in play4 a copy's crept on 0.7 units in 4 s, where it
    had played 30 a second), taken a quarter second apart (up to a second where frames are missing), while the other
    game ran it. It is listed when it lasts more than FREEZE_S and overlaps a stand of the owner's game (stood_of: its
    audit's menu seconds, a second either side). It counts when the copy was within FREEZE_NEAR of its own game's Link,
    no audit sample of its own game inside the stretch says that game sat in a menu too, and its game did not leave an
    offer of it to every game untaken (a game takes such an offer when it runs the enemy, coop_enemy.c own_pass: one
    left untaken is an enemy that game does not run, parked by its battle LOD manager): there its player saw an enemy
    stand that its game could have taken over. Nor when the owner's game kept the enemy through that stand on purpose
    (holds: holds_of of each game; a Gloom swarm and its hands while a hand holds someone, the hold pausing with its world
    as a ridden mount does, history/PLAN.md "The Gloom Hands" step 3): its copy stands by design. The Gloom tour of
    2026-12-18 counted one so, a hand in B for the 2.5 s of A's stand at 9075.0 that A's log held it through. Returns the
    count."""
    snap_at = [{} for _ in (0, 1)]   # per game: id -> [(t, entry)]
    snap_link = [[] for _ in (0, 1)]   # per game: [(t, own Link place)]
    for g in (0, 1):
        for s in S[g]:
            if s.get('links'):
                snap_link[g].append((s['t'], s['links'][0]))
            for a in s['a']:
                snap_at[g].setdefault(a['id'], []).append((s['t'], a))

    def own_link(g, t):
        ls = snap_link[g]
        if not ls:
            return None
        j = bisect.bisect_left([x[0] for x in ls], t)
        cands = [ls[k] for k in (j - 1, j) if 0 <= k < len(ls)]
        return min(cands, key=lambda x: abs(x[0] - t))[1]

    def snap_alive(g, i, t):
        xs = snap_at[g].get(i, [])
        prev = [a for ts, a in xs if ts <= t + 0.5]
        return alive(prev[-1]['st']) if prev else True

    def owner_dying(g, i, t):   # its owner's seconds' line about t says its death has begun (the death word's valid bit)
        xs = snap_at[g].get(i, [])
        prev = [a for ts, a in xs if ts <= t + 0.5]
        if prev and prev[-1].get('r') == 'o' and (prev[-1].get('ds') or 0) & 1:
            return True
        # (or the owner's next line: its death began within the second the copy came to stand in, a Talus's thrown arm
        # that went to sleep in its reserve in both games, 59004.3 of build/play-20261130-talus)
        nxt = next((a for ts, a in xs if t + 0.5 < ts <= t + 1.2), None)
        return bool(nxt and nxt.get('r') == 'o' and (nxt.get('ds') or 0) & 1)

    def still(a, b, dt):   # two samples (place, turn, command, clock) of one actor dt apart that show it standing
        return (dist(a[0], b[0]) < 0.005 and qangle(a[1], b[1]) < 0.2 and a[2] == b[2] and b[3] - a[3] < 1e-3 + crate * dt / 10)

    found = []
    for g in (0, 1):   # g: the copy's game
        other = 1 - g
        for i, secs in owner.items():
            if other not in secs.values():
                continue
            runs = []   # (start, end, source)
            fr = sorted((r for r in ser[g].get(i, []) if secs.get(int(r[0])) == other), key=lambda r: r[0])
            # (taken every quarter second: a copy's clock catches up in steps of a few tenths of a unit within a frame)
            qi = []   # (indices into fr)
            for x, r in enumerate(fr):
                if not qi or r[0] - fr[qi[-1]][0] >= 0.25:
                    qi.append(x)

            def smp(r):
                return (r[1], r[2], r[3], r[4])
            k = 0
            while k < len(qi):
                j = k
                while (j + 1 < len(qi) and fr[qi[j + 1]][0] - fr[qi[j]][0] <= 1.0 and
                       still(smp(fr[qi[j]]), smp(fr[qi[j + 1]]), fr[qi[j + 1]][0] - fr[qi[j]][0])):
                    j += 1
                # (the ends then followed frame by frame, against the stretch's first and last sample, so the length
                # is not short by up to a quarter second at each end)
                a, b = qi[k], qi[j]
                while a > 0 and fr[a][0] - fr[a - 1][0] <= 1.0 and still(smp(fr[a - 1]), smp(fr[qi[k]]), fr[qi[k]][0] - fr[a - 1][0]):
                    a -= 1
                while b + 1 < len(fr) and fr[b + 1][0] - fr[b][0] <= 1.0 and still(smp(fr[qi[j]]), smp(fr[b + 1]), fr[b + 1][0] - fr[qi[j]][0]):
                    b += 1
                if fr[b][0] - fr[a][0] > FREEZE_S:
                    runs.append((fr[a][0], fr[b][0], 'frames'))
                k = j + 1
            # (beyond 40 m of every Link the record has only the seconds' lines: equal ones a second apart)
            sn = [(t, a) for t, a in snap_at[g].get(i, []) if secs.get(int(t)) == other and a.get('r') == 'c' and 'q' in a and 'anim' in a]   # (not a part's row: compare_snaps)
            k = 0
            while k < len(sn):
                j = k
                # (a part has no turn or clip in the record: never judged frozen here)
                while (j + 1 < len(sn) and sn[j + 1][0] - sn[j][0] <= 1.5 and sn[j][1].get('anim') and sn[j + 1][1].get('anim') and
                       'q' in sn[j][1] and 'q' in sn[j + 1][1] and
                       still((sn[j][1]['p'], sn[j][1]['q'], sn[j][1]['anim'][0][0], sn[j][1]['anim'][0][1]),
                             (sn[j + 1][1]['p'], sn[j + 1][1]['q'], sn[j + 1][1]['anim'][0][0], sn[j + 1][1]['anim'][0][1]),
                             sn[j + 1][0] - sn[j][0])):
                    j += 1
                t0, t1 = sn[k][0], sn[j][0]
                if t1 - t0 > FREEZE_S and not any(a <= t1 and b >= t0 for a, b, _ in runs):
                    runs.append((t0, t1, 'seconds'))
                k = j + 1
            for t0, t1, src in runs:
                # (it must begin in a stand of the owner's game: a copy that stood since before, as the owner's own
                # parked enemy does, WaitBattleLODMgr_Wait at a held clock, stands for a reason of its own; the step 4a
                # run on 2db7642d had two lookouts parked so from 5 s before the pause)
                if not any(a <= t0 <= b for a, b in stood[other]) or not snap_alive(g, i, t0):
                    continue
                both = any(t0 <= t <= t1 for t in menus[g])
                lk = own_link(g, t0)
                xs = snap_at[g].get(i, [])
                near = min(xs, key=lambda x: abs(x[0] - t0))[1]['p'] if xs else None
                d = hdist(near, lk) if near is not None and lk is not None else None
                # (a take-over inside the stretch too: a far enemy may stand on a moment in the game that took it)
                tk = [x for x in takeovers.get(i[1:], []) if t0 <= x <= t1 + 0.5]
                end = 'taken over' if tk else 'its owner ran again or the record ends'
                of = [x for x in offers[other].get(i[1:], []) if t0 - 0.5 <= x <= t1]
                # (a dying enemy is never offered at a stand, coop_enemy.c own_pass, "e->life != EN_LIVE": its death
                # is its owner's, so its copy stands with its owner's world. history/PLAN.md step 6.2's moblin run: four
                # Middles struck down at 57807.6 in A, their death words set from 57808, stood in B through A's pause
                # at 57810 and went when A's actors did, at 57812.4 to 57812.7)
                dying = owner_dying(other, i, t0)
                kept = hold_covers(holds[other].get(i[1:], []), t0, t1)
                found.append((t0, g, i, t1 - t0, src, both, d, end, of[0] if of and not tk else None, dying, kept))
    n, of_n = 0, []
    print(f'Copies standing while their owner\'s game stood (over {FREEZE_S:.0f} s; counted within {FREEZE_NEAR:.0f} m of '
          'the copy\'s game\'s own Link, while that game ran and ran the enemy):')
    for t0, g, i, ln, src, both, d, end, untaken, dying, kept in sorted(found):
        counted = not both and not dying and untaken is None and kept is None and d is not None and d <= FREEZE_NEAR
        n += counted
        if counted:
            of_n.append(f'{names.get(i, "?")} {i}')
        why = ('its own game sat in a menu too' if both else
               f'{d:.0f} m from its game\'s Link' if d is not None else 'no Link place')
        if untaken is not None:
            why += f'; its game did not run it: the offer at {untaken:.1f} was not taken'
        if dying:
            why += "; dying in its owner's game, which offers no dying enemy at a stand"
        if kept is not None:
            why += f"; its owner's game held it through its stand on purpose ({kept})"
        if src == 'seconds':
            why += "; from the seconds' lines"
        print(f'  {"stood " if counted else "(stood"} {names.get(i, "?")} {i} in {"AB"[g]}: {ln:.1f} s from {t0:.1f} '
              f'({end}; {why}){"" if counted else ")"}')
    if not found:
        print('  none')
    if n:
        fail.append(f'{n} copies stood over {FREEZE_S:.0f} s while their owner\'s game stood' + of_actors(of_n))
    return n


STUCK_S = 1.0       # an enemy whose clip stands this long while it moves, in the game that runs it, counts
STUCK_SPEED = 0.5   # moving: over this many metres a second (horizontal), over the last quarter second
TAKEN = re.compile(r"coop: en: own: \S+ ([0-9a-f]{16})/\d+ epoch \d+ taken over by this game")


POS_ANY = re.compile(r'coop: en: pos: (\d+) [0-9a-f]{16} [oc] ')


def takes_of(lines, any_pos=False):
    """when that game took each enemy over (key -> [PC seconds]), stamped as takeovers_of stamps; any_pos: by the
    last position line of any enemy, owned or a copy (a game that ran no enemy before the take-over has no owned
    line near it: in PLAN step 6.2's west run B's last owned line before its take-overs at 55648.0 was from 55641.9)"""
    out, last = defaultdict(list), None
    for l in lines:
        m = (POS_ANY if any_pos else POS_OWN).search(l)
        if m:
            last = int(m.group(1)) / 1e9
            continue
        m = TAKEN.search(l)
        if m and last is not None:
            out[m.group(1)].append(last)
    return out


BECAME_COPY = re.compile(r"coop: en: own: \S+ ([0-9a-f]{16})/\d+ epoch \d+ another game's now: this game's is a copy")
COPY_AT = [{}, {}]   # game -> enemy id ('p'/'r' + key) -> [PC seconds it became a copy there] (main fills it: copies_of)


def copies_of(lines):
    """when that game's actor of each enemy became a copy (key -> [PC seconds]), by the last position line before the
    log's line, as takes_of stamps a take-over: the seconds' owner map names the old owner for the rest of that second"""
    out, last = defaultdict(list), None
    for l in lines:
        m = POS_ANY.search(l)
        if m:
            last = int(m.group(1)) / 1e9
            continue
        m = BECAME_COPY.search(l)
        if m and last is not None:
            out[m.group(1)].append(last)
    return out


def fnv(s):
    h = 2166136261
    for ch in s.encode():
        h = ((h ^ ch) * 16777619) & 0xffffffff
    return f'{h:08x}'


def stuck_clips(ser, S, owner, takeovers, takes, names, fail):
    """An enemy that moves with its clip standing, in the game that runs it: its slot-0 command and clock held over
    STUCK_S while it moves faster than STUCK_SPEED. The compare above sets a copy against its owner, and a copy shows
    its owner's clip, standing as it stands, so it cannot see this. It is what a copy taken over kept of its copy days
    (history/PLAN.md step 4a item 9: slots_apply's rate 0 left in the slot; the tester's replay, build/play5). Frames are the
    owner's from the logged moment of each owner change (takeovers_of), so the second of a take-over is judged on
    both sides of it; with no moment logged for a second that changed, that second is left out. Not counted (listed): a
    stretch in a ragdoll state or with the enemy not alive in that game's seconds' lines about then. Also prints how
    many take-overs of an enemy moving in its first 3 s were judged, so a run whose take-overs were all of standing
    enemies says so. Returns the count."""
    cmd_name = {}
    rag = [{}, {}]   # per game: id -> [(t, ragdoll state, alive)]
    for g in (0, 1):
        for s in S[g]:
            for a in s['a']:
                for x in a.get('anim', []):
                    if x and x[0]:
                        cmd_name[fnv(x[0])] = x[0]
                rag[g].setdefault(a['id'], []).append((s['t'], a.get('rag', 0), alive(a['st'])))

    def owner_at(secs, i, t):
        s = int(t)
        a = secs.get(s)
        b = secs.get(s + 1, a)
        if a == b:
            return a
        tk = [x for x in takeovers.get(i[1:], []) if s <= x < s + 1]
        if not tk:
            return None
        return a if t < min(tk) else b

    def odd_state(g, i, t0, t1):
        return any(t0 - 1 <= t <= t1 + 1 and (r or not al) for t, r, al in rag[g].get(i, []))

    found, judged, logged = [], 0, 0
    for g in (0, 1):
        for i, secs in owner.items():
            mine = takes[g].get(i[1:], [])
            logged += len(mine)   # (counted before the frames: a take-over with none of them is one not judged)
            fr = [r for r in ser[g].get(i, []) if owner_at(secs, i, r[0]) == g]
            if not fr:
                continue
            ts = [r[0] for r in fr]

            def speed(j):   # horizontal, over the last quarter second of this game's frames of it
                k = bisect.bisect_left(ts, ts[j] - 0.25)
                if k >= j or ts[j] - ts[k] < 0.1 or ts[j] - ts[k] > 0.4:
                    return 0.0
                return hdist(fr[j][1], fr[k][1]) / (ts[j] - ts[k])
            for x in mine:   # (a take-over judged: the enemy moved in the new owner's first 3 s)
                js = [j for j in range(bisect.bisect_left(ts, x), bisect.bisect_right(ts, x + 3))]
                judged += any(speed(j) > STUCK_SPEED for j in js)
            j = 1
            while j < len(fr):
                k = j - 1   # (a stretch from frame k: one command, its clock held, moving at each frame)
                while (j < len(fr) and fr[j][3] == fr[k][3] and fr[j][3] != '00000000' and ts[j] - ts[j - 1] <= 0.25 and
                       abs(fr[j][4] - fr[k][4]) < 0.25 and speed(j) > STUCK_SPEED):
                    j += 1
                if ts[j - 1] - ts[k] > STUCK_S:
                    t0, t1 = ts[k], ts[j - 1]
                    v = hdist(fr[j - 1][1], fr[k][1]) / (t1 - t0)
                    tk = [x for x in mine if t0 - 3 <= x <= t1]
                    found.append((t0, g, i, t1 - t0, v, cmd_name.get(fr[k][3], fr[k][3]), fr[k][4], tk[-1] if tk else None,
                                  odd_state(g, i, t0, t1)))
                j += 1
    n = 0
    print(f'Clips standing while their enemy moves, in the game that runs it (command and clock held over {STUCK_S:.0f} s '
          f'at over {STUCK_SPEED} m/s):')
    of_n = []
    for t0, g, i, ln, v, cmd, clk, tk, odd in sorted(found):
        n += not odd
        if not odd:
            of_n.append(f'{names.get(i, "?")} {i}')
        when = f'; {t0 - tk:.1f} s after {"AB"[g]} took it over' if tk is not None else ''
        print(f'  {"stuck " if not odd else "(stuck"} {names.get(i, "?")} {i} in {"AB"[g]}: {ln:.1f} s from {t0:.1f} at '
              f'{v:.1f} m/s, {cmd} held at clock {clk:.2f}{when}'
              f'{"; in a ragdoll or not alive then, not counted)" if odd else ""}')
    if not found:
        print('  none')
    print(f'  take-overs of an enemy moving in its new owner\'s first 3 s: {judged} judged (of {logged} take-overs logged)')
    if n:
        fail.append(f'{n} enemies moved over {STUCK_S:.0f} s with their clip standing, in the game that runs them' + of_actors(of_n))
    return n


IN_PLACE_S = 1.0       # an owner whose moving clip runs this long while it stands counts
IN_PLACE_SPEED = 0.1   # standing: under this many metres a second (horizontal), over the last quarter second
MOVE_CLIPS = ('Move', 'Run', 'Walk', 'Dash', 'Rush')   # the commands whose clip moves its enemy (a prefix of the name)
# (not a move's start or end, which play where the enemy stands: the Lynel's charge is RushAttackStart, RushAttackLoop,
# RushAttackEnd, and in tonight's smoke run (build/tonight-smoke2, main 28001f9d) its owner in B stood 2.4 s from
# 31477.4 in RushAttackEnd's recovery, its copy in A the same to the centimetre: the in-place FAIL. The names the
# prefixes take in the kept records: Move_Normal, Run, RunCreep, Walk and the three RushAttack ones.)
MOVE_NOT = ('Start', 'End')


def is_move_cmd(name):
    return name.startswith(MOVE_CLIPS) and not name.endswith(MOVE_NOT)


def running_in_place(ser, S, owner, takeovers, stood, names, fail, crate=CLIP_RATE):
    """An enemy that stands with a moving clip running, in the game that runs it: a command of MOVE_CLIPS whose slot-0
    clock runs on (at least a quarter of the record's clip rate) while the enemy moves under IN_PLACE_SPEED, over
    IN_PLACE_S. The compare sets a copy against its owner, and a copy shows its owner as it is, so both standing that
    way passed it: the tester's Lynel play on 0c71f55f, where the game that had taken the Lynel over ran its Move_Normal
    clock on for seconds at 0.00 m/s ("runs in place") and the other game showed it so. stuck_clips is the reverse
    (moving with its clip standing). Frames are the owner's as stuck_clips takes them. Not counted (listed): a stretch in
    a ragdoll state or with the enemy not alive in half its seconds' lines or more, or outside that game's stands (a menu
    or a load) for no more than IN_PLACE_S. Returns the count."""
    cmd_name = {}
    rag = [{}, {}]   # per game: id -> [(t, ragdoll state, alive)]
    for g in (0, 1):
        for s in S[g]:
            for a in s['a']:
                for x in a.get('anim', []):
                    if x and x[0]:
                        cmd_name[fnv(x[0])] = x[0]
                rag[g].setdefault(a['id'], []).append((s['t'], a.get('rag', 0), alive(a['st'])))

    def owner_at(secs, i, t):
        s = int(t)
        a = secs.get(s)
        b = secs.get(s + 1, a)
        if a == b:
            return a
        tk = [x for x in takeovers.get(i[1:], []) if s <= x < s + 1]
        if not tk:
            return None
        return a if t < min(tk) else b

    found = []
    for g in (0, 1):
        for i, secs in owner.items():
            fr = [r for r in ser[g].get(i, []) if owner_at(secs, i, r[0]) == g]
            if not fr:
                continue
            ts = [r[0] for r in fr]

            def speed(j):
                k = bisect.bisect_left(ts, ts[j] - 0.25)
                if k >= j or ts[j] - ts[k] < 0.1 or ts[j] - ts[k] > 0.4:
                    return None
                return hdist(fr[j][1], fr[k][1]) / (ts[j] - ts[k])

            def moving_cmd(r):
                return is_move_cmd(cmd_name.get(r[3], ''))
            j = 1
            while j < len(fr):
                k = j - 1   # (a stretch from frame k: one moving command, standing at each frame)
                ran = 0.0   # (its clock's run: the sum of its forward steps, so a loop's wrap is not a step back)
                while (j < len(fr) and moving_cmd(fr[k]) and fr[j][3] == fr[k][3] and ts[j] - ts[j - 1] <= 0.25 and
                       (v := speed(j)) is not None and v < IN_PLACE_SPEED):
                    ran += max(0.0, fr[j][4] - fr[j - 1][4])
                    j += 1
                ln = ts[j - 1] - ts[k]
                if ln > IN_PLACE_S and ran >= 0.25 * crate * ln:
                    t0, t1 = ts[k], ts[j - 1]
                    # (a flinch, a partial ragdoll of half a second, does not excuse the seconds around it: only a
                    # stretch whose seconds' lines read a ragdoll or death in at least half of them; and only the part
                    # outside that game's stands counts)
                    secs_in = [(r or not al) for t, r, al in rag[g].get(i, []) if t0 <= t <= t1]
                    odd = bool(secs_in) and sum(secs_in) * 2 >= len(secs_in)
                    out = ln - sum(max(0.0, min(b, t1) - max(a, t0)) for a, b in stood[g])
                    menu = out <= IN_PLACE_S
                    tk = [x for x in takeovers.get(i[1:], []) if t0 - 30 <= x <= t1]
                    found.append((t0, g, i, ln, ran / ln, cmd_name.get(fr[k][3], fr[k][3]), tk[-1] if tk else None, odd, menu))
                j += 1
    n = 0
    print(f'Moving clips running while their enemy stands, in the game that runs it (a {"/".join(MOVE_CLIPS)} command, '
          f'its clock running on, over {IN_PLACE_S:.0f} s under {IN_PLACE_SPEED} m/s):')
    of_n = []
    for t0, g, i, ln, rate, cmd, tk, odd, menu in sorted(found):
        counted = not odd and not menu
        n += counted
        if counted:
            of_n.append(f'{names.get(i, "?")} {i}')
        when = f'; {t0 - tk:.1f} s after the last owner change' if tk is not None else ''
        why = '; in a ragdoll or not alive then' if odd else '; that game\'s world stood then' if menu else ''
        print(f'  {"in place " if counted else "(in place"} {names.get(i, "?")} {i} in {"AB"[g]}: {ln:.1f} s from {t0:.1f}, '
              f'{cmd} running at {rate:.0f} units a second{when}{why}{"" if counted else ", not counted)"}')
    if not found:
        print('  none')
    if n:
        fail.append(f"{n} stretches over {IN_PLACE_S:.0f} s of an enemy standing with a moving clip running, in the game that runs it" + of_actors(of_n))
    return n


CLIP_LINE = re.compile(r'coop: en: clip: ([0-9a-f]{16}) [0-9a-f]+( \(run here\))?: AS_update runs (\d+) \((?:\d+ of them ours\), '
                       r'.*?\(of (\d+) calc entries|of (\d+) calc entries[,)])')
CLOCK_LINE = re.compile(r'coop: clock: \S+ t ([\d.]+) ')
PAUSED = re.compile(r'coop: this Link is paused ')
RUNS = re.compile(r'coop: this Link runs ')
CLIP_IDLE_NEAR = 40.0   # an enemy this near (horizontal) a Link shown in its game must have its animation updated
CLIP_IDLE_CALLS = 30    # ... in a second its calc was entered this often (half the frames)


def clip_idle(args, S, stood, names, fail):
    """A second in which a game updated the animation of an enemy near a Link not once (its "en: clip:" line, once a
    second for each enemy it runs, "(run here)", and for each copy: "AS_update runs 0"), while the game's calc was
    entered for it. The game updates the animation of an enemy it runs or copies near a Link every frame; one it does
    not update stands with its clip, or (an owner) runs no AI node that waits on its clip. Not counted (listed): a second
    that game's world stood (its audit's menu seconds, or between its "this Link is paused" and "runs" lines), or with
    the enemy beyond CLIP_IDLE_NEAR of every Link listed in that game's second's line. Stamped by the game's "coop:
    clock:" lines (the PC clock the records use). Returns the count."""
    found, doubled = [], []
    for g, d in enumerate(args):
        snaps = {int(s['t']): s for s in S[g]}
        t = None
        paused = []   # [(t0, t1)] between "this Link is paused" and "runs"
        p0 = None
        rows = []
        for l in log_lines(d):
            m = CLOCK_LINE.search(l)
            if m:
                t = float(m.group(1))
                continue
            if PAUSED.search(l) and t is not None:
                p0 = t
                continue
            if RUNS.search(l) and p0 is not None and t is not None:
                paused.append((p0 - 1, t + 1)); p0 = None
                continue
            m = CLIP_LINE.search(l)
            if m and 'G+0x11c -1.0000' in l:
                continue   # (an actor with no animation player, a Talus's thrown arm: no AS_update in either role; builds since leave the line out)
            if m and t is not None:
                runs, calls = int(m.group(3)), int(m.group(4) or m.group(5) or 0)
                if runs == 0:
                    # (an owner its own game leaves still by its own LOD, the reduced body or the thinning mask on 90 % of
                    # its entries and no update of ours, so no stand-in near held it: what that game alone shows, listed
                    # and not counted, as a stand after a hand-over is (takeovers_judged, the lead's decision of
                    # 2026-11-25). A brain stalled with its body awake is still counted)
                    mo = OWN_CLIP_LINE.search(l)
                    lod = bool(mo) and int(mo.group(2)) >= CLIP_IDLE_CALLS and not int(mo.group(3)) and int(mo.group(4)) + int(mo.group(5)) >= 0.9 * int(mo.group(2))
                    rows.append((t, m.group(1), bool(m.group(2)), calls, lod))
                elif calls >= CLIP_IDLE_CALLS and runs > max(calls, 60) + 6:   # (an update made twice in a frame: ours on top of the game's, R47; a second whose calc was hardly entered counts from a stale mark)
                    doubled.append((t, g, m.group(1), bool(m.group(2)), runs, calls))
        if p0 is not None:
            paused.append((p0 - 1, float('inf')))
        for t, k, own, calls, lod in rows:
            if calls < CLIP_IDLE_CALLS:
                continue   # (the calc entered seldom or never: the game parked it, or the actor came or went in that second)
            s = snaps.get(int(t)) or snaps.get(int(t) - 1)
            ent = next((a for a in s['a'] if a['id'][1:] == k), None) if s else None
            near = ent is not None and any(hdist(ent['p'], lk) <= CLIP_IDLE_NEAR for lk in s.get('links', []))
            menu = any(a <= t <= b for a, b in stood[g]) or any(a <= t <= b for a, b in paused)
            found.append((t, g, k, own, calls, near, menu, names.get('p' + k, ent['n'] if ent else '?'), lod))
    n = 0
    print(f'Seconds with no animation update of an enemy its game runs or copies (its calc entered), within '
          f'{CLIP_IDLE_NEAR:.0f} m of a Link:')
    shown = 0
    for t, g, k, own, calls, near, menu, nm, lod in sorted(found):
        counted = near and not menu and not lod
        n += counted
        if counted or shown < 20:
            shown += 1
            why = ('' if counted else ' (that game\'s world stood, not counted)' if menu else ' (beyond the reach, not counted)' if not near
                   else ' (its own game\'s LOD: the reduced body or its thinning mask on its entries, no stand-in held it; not counted)')
            print(f'  {"no update" if counted else "(no update"} {nm} {k} in {"AB"[g]} ({"run here" if own else "a copy"}) at '
                  f'{t:.1f}, {calls} calc entries{why}{"" if counted else ")"}')
    if not found:
        print('  none')
    if n:
        fail.append(f'{n} seconds with no animation update of an enemy near a Link that its game runs or copies')
    for t, g, k, own, runs, calls in doubled[:10]:
        print(f'  twice: {names.get("p" + k, "?")} {k} in {"AB"[g]} ({"run here" if own else "a copy"}) at {t:.1f}: {runs} updates in {calls} calc entries')
    if doubled:
        fail.append(f'{len(doubled)} seconds of an enemy updated more often than its calc was entered (an update made twice in a frame)')
    return n


OWNER_CHANGES_MAX = 3   # an enemy handed to a nearer player more often than this within any OWNER_CHANGES_S counts
OWNER_CHANGES_S = 60.0


OFFER_TO = re.compile(r'coop: en: own: \S+ ([0-9a-f]{16})/\d+ epoch \d+ offered to player \d+ \(')


def offers_to_of(lines):
    """when that game offered each enemy to one nearer player (the distance or the struck hand-over: coop_enemy.c
    handover), key -> [PC seconds], stamped as takeovers_of stamps"""
    out, last = defaultdict(list), None
    for l in lines:
        m = POS_OWN.search(l)
        if m:
            last = int(m.group(1)) / 1e9
            continue
        m = OFFER_TO.search(l)
        if m and last is not None:
            out[m.group(1)].append(last)
    return out


def owner_changes(owner, names, fail, offers_to=({}, {})):
    """How often each enemy changed owner, from the seconds' lines (the game that lists it as its own each second), by
    family (the name's second part: Enemy_Lynel_Junior is a Lynel). The distance hand-over may move an enemy between
    two Links fighting it; the tester's Lynel play on 0c71f55f moved it 14 times in about five minutes, a churn the
    survey (hand-over off there) never ran. Counted are the changes a hand-over to one nearer player made (its old
    owner's "offered to player N" line in the 3 s before, offers_to_of): the pauses the survey scripts hand enemies
    over by design, two changes each. An enemy with more than OWNER_CHANGES_MAX such changes inside any OWNER_CHANGES_S
    counts. A second listed by neither game (a hand-over's passage, a rest) does not end a stretch: only a second listed
    by the other game is a change. Returns the count."""
    per, every = {}, {}
    for i, secs in owner.items():
        last, ch, allc = None, [], []
        for s in sorted(secs):
            if last is not None and secs[s] != last:
                allc.append(s)
                if any(s - 3 <= t <= s + 1 for t in offers_to[last].get(i[1:], [])):
                    ch.append(s)
            last = secs[s]
        per[i], every[i] = ch, allc
    fam = defaultdict(lambda: [0, 0])
    n, of_n = 0, []
    print(f'Owner changes (more than {OWNER_CHANGES_MAX} of one enemy inside {OWNER_CHANGES_S:.0f} s counts):')
    for i in sorted(per, key=lambda i: -len(per[i])):
        ch = per[i]
        nm = names.get(i, '?')
        f = nm.split('_')[1] if nm.startswith('Enemy_') and nm.count('_') >= 1 else nm
        fam[f][0] += len(every[i])
        fam[f][1] += 1
        worst = max((sum(1 for y in ch if x <= y < x + OWNER_CHANGES_S) for x in ch), default=0)
        if not every[i]:
            continue
        bad = worst > OWNER_CHANGES_MAX
        n += bad
        if bad:
            of_n.append(f'{nm} {i}')
        print(f'  {"churn " if bad else ""}{nm} {i}: {len(every[i])} changes, {len(ch)} of them by a hand-over to a '
              f'nearer player, at most {worst} of those inside {OWNER_CHANGES_S:.0f} s'
              + (f' (first at {ch[0]}, last at {ch[-1]})' if ch else ''))
    if fam:
        print('  by family: ' + ', '.join(f'{f} {c} changes of {e} enemies' for f, (c, e) in sorted(fam.items()) if c) or '  none')
    if n:
        fail.append(f'{n} enemies handed to a nearer player more than {OWNER_CHANGES_MAX} times inside {OWNER_CHANGES_S:.0f} s' + of_actors(of_n))
    return n


POSE_LINE = re.compile(r'coop: en: pose: (\d+) ragdoll (?:\(or streamed\) )?poses sent, (\d+) taken, (\d+) put on copies, (\d+) not put')
POSE_BIG = re.compile(r"coop: en: pose: (\S+)'s skeleton of (\d+) bones is not sent")


DYNB_LINE = re.compile(r'coop: en: dynbody: (\S+) [0-9a-f]+ \((run here|copy)\) .*?\(told (\d+), taken (\d+), put on copies (\d+), queue full (\d+), stale (\d+), no ragdoll component (\d+), refused: [^)]* (\d+)\)')


def dynbody_judged(args, S, fail):
    """A death's pieces made dynamic (coop_enemy_pose.c "A death's pieces made dynamic"): a Construct's death module
    asks its ragdoll component to make its pieces dynamic, with no ragdoll state (it stays 0), so poses_judged never
    sees such a death. The game that runs the enemy logs "(run here) tells", the copy's game "(copy) given", each line
    with the game's totals (told, taken, put on copies, and what was dropped). FAIL: a game told pieces of an enemy
    whose family the other game showed as a copy in its seconds' lines, and the other game put none; and any entry the
    copy's game refused (an entity not its copy's, a vector out of bounds). Returns the count."""
    told, put, bad, fams = [0, 0], [0, 0], [0, 0], [set(), set()]
    for g, d in enumerate(args):
        for l in log_lines(d):
            m = DYNB_LINE.search(l)
            if not m:
                continue
            told[g], put[g], bad[g] = max(told[g], int(m.group(3))), max(put[g], int(m.group(5))), max(bad[g], int(m.group(9)))
            if m.group(2) == 'run here':
                fams[g].add(m.group(1))
    if not any(told):
        return 0
    n = 0
    print('Death pieces made dynamic (an owner tells, the copy\'s game puts them on its copy):')
    for g in (0, 1):
        if not told[g]:
            continue
        shown = {e.get('n') for s in S[1 - g] for e in s.get('a', []) if e.get('r') == 'c'}
        seen = sorted(f for f in fams[g] if f in shown)
        print(f'  {"AB"[g]} told {told[g]} ({", ".join(sorted(fams[g]))}); {"AB"[1 - g]} put {put[1 - g]}, refused {bad[1 - g]}')
        if seen and not put[1 - g]:
            n += 1
            fail.append(f'{"AB"[g]} told the death pieces of {", ".join(seen)}, which {"AB"[1 - g]} showed as copies, and {"AB"[1 - g]} put none')
        if bad[1 - g]:
            n += 1
            fail.append(f'{"AB"[1 - g]} refused {bad[1 - g]} death-piece entries (an entity not its copy\'s, or a vector out of bounds)')
    return n


def poses_judged(args, S, names, fail):
    """A ragdoll the other game was shown: while an enemy a game runs is in any ragdoll state (its seconds' line "rag"
    above 0 with role "o"), that game sends its pose and the copy's game puts it (coop_enemy_pose.c, whose lines count
    both every 5 s). The per-second compare reads the copy's own ragdoll state, which a copy never enters, so a pose
    path that sent nothing passed: the tester's Hinox play on 0c71f55f, whose owner lay in its death ragdoll while the
    other game's copy knelt in its Die clip, with no "en: pose:" line in either game (a pose did not fit its message).
    FAIL: a game ran an enemy in a ragdoll state for a second or more and sent no pose, or the other game listed that
    enemy as its copy in those seconds and put none. Returns the count."""
    sent, put, miss, big = [0, 0], [0, 0], [0, 0], [[], []]
    for g, d in enumerate(args):
        for l in log_lines(d):
            m = POSE_LINE.search(l)
            if m:
                sent[g], put[g], miss[g] = max(sent[g], int(m.group(1))), max(put[g], int(m.group(3))), max(miss[g], int(m.group(4)))
            m = POSE_BIG.search(l)
            if m and (m.group(1), m.group(2)) not in big[g]:
                big[g].append((m.group(1), m.group(2)))
    rag = [defaultdict(int), defaultdict(int)]   # per game: id -> owner seconds in a ragdoll state
    shown = [defaultdict(int), defaultdict(int)]   # ... of those, the seconds the other game listed it as its copy
    for g in (0, 1):
        other = {int(s['t']): {a['id'] for a in s['a'] if a['r'] == 'c'} for s in S[1 - g]}
        for s in S[g]:
            for a in s['a']:
                if a['r'] == 'o' and a.get('rag', 0):
                    rag[g][a['id']] += 1
                    shown[g][a['id']] += a['id'] in other.get(int(s['t']), ()) or a['id'] in other.get(int(s['t']) + 1, ())
    n = 0
    print('Ragdoll poses (an owner in a ragdoll state sends its pose, the copy\'s game puts it):')
    for g in (0, 1):
        if not rag[g]:
            continue
        ids = ', '.join(f'{names.get(i, "?")} {i} {k} s' for i, k in sorted(rag[g].items()))
        print(f'  {"AB"[g]} ran enemies in a ragdoll state ({ids}): it sent {sent[g]} poses, {"AB"[1 - g]} put {put[1 - g]}')
        for nm, nb in big[g]:
            print(f'    {"AB"[g]}: {nm}\'s skeleton of {nb} bones was not sent')
        # (the totals are the game's, every enemy's: one that sent nothing beside one that sent is told by its own line)
        # (a skeleton of 0 bones is none read, a part such as a Hinox's rib or a Talus's arm: listed, not failed; the
        # play of 2026-11-22 failed on seven of them as "too large", and runtime now says "has no skeleton read")
        too = [x for x in big[g] if int(x[1])]
        if too:
            n += 1
            fail.append(f'{"AB"[g]} could not send the pose of {len(too)} enemies in a ragdoll (their skeletons too large)')
        if miss[1 - g]:
            n += 1
            fail.append(f'{"AB"[1 - g]} could not put {miss[1 - g]} poses (another number of bones)')
        if not sent[g]:
            n += 1
            fail.append(f'{"AB"[g]} ran enemies in a ragdoll state and sent no pose of them')
        elif any(shown[g].values()) and not put[1 - g]:
            n += 1
            fail.append(f'{"AB"[1 - g]} showed copies of enemies {"AB"[g]} ran in a ragdoll and put no pose on them')
    if not any(rag):
        print('  no enemy was run in a ragdoll state')
    return n


GEAR_LINE = re.compile(r'coop: en: gear: ([0-9a-f]{16}) \(copy\): RequestGear (\d+) \(its owner\'s (\d+)\), StickX (-?[\d.]+) \(its owner\'s (-?[\d.]+)\)')
GEAR_STICK = 0.05   # StickX within this of its owner's (the blend's ranges overlap by about 0.1, research R45)


def gear_judged(args, names, fail):
    """A quadruped copy's walk (research enemy/gaps/R45): its Move_Normal picks the walk or the run by the animation
    blackboard's RequestGear and its curve by StickX, which only its owner's AI writes; the copy's game writes its
    owner's before each calc, and once a second logs what the copy's blackboard holds after it ("en: gear:"). Two
    seconds running with another RequestGear, or StickX off by more than GEAR_STICK, is a FAIL (the tester's Hinox play on
    0c71f55f, the copy sliding as it walked). Returns the count."""
    n = 0
    print('Quadruped gear and turn (a copy\'s RequestGear and StickX after its calc, against its owner\'s):')
    seen = False
    for g, d in enumerate(args):
        run, worst = defaultdict(int), defaultdict(int)
        lines = 0
        for l in log_lines(d):
            m = GEAR_LINE.search(l)
            if not m:
                continue
            lines += 1
            k = m.group(1)
            off = m.group(2) != m.group(3) or abs(float(m.group(4)) - float(m.group(5))) > GEAR_STICK
            run[k] = run[k] + 1 if off else 0
            worst[k] = max(worst[k], run[k])
        for k in sorted(worst):
            seen = True
            bad = worst[k] >= 2
            n += bad
            print(f'  {"off " if bad else ""}{names.get("p" + k, "?")} {k} in {"AB"[g]}: at most {worst[k]} seconds running off its owner\'s')
            if bad:
                fail.append(f'{names.get("p" + k, "?")} {k} in {"AB"[g]}: the copy\'s RequestGear or StickX off its owner\'s {worst[k]} seconds running')
    if not seen:
        print('  no quadruped copy logged its gear')
    return n


ARROW_OWN = re.compile(r"coop: en: shot: arrow: (\S+) ([0-9a-f]{16}) \(run here\) shoots ([0-9a-f]{8})/(-?\d+) with (\S+) \(EU\+0x4600 bit 33 (-?\d)\)")
ARROW_COPY = re.compile(r"coop: en: shot: arrow: the copy (\S+) ([0-9a-f]{16}) shoots ([0-9a-f]{8})/(-?\d+) with (\S+)$")


def arrows_judged(args, names, fail):
    """An enemy arrow's attachment (research enemy/gaps/R46): the owner's prepare that had a fruit ready (and bit 33
    clear) gives its arrow that fruit; its copy's replayed prepare of the same record must give its arrow the same.
    Paired by enemy and record in order (each game's log; the copy's comes about 70 ms later), stamped by the "coop:
    clock:" lines. FAIL: an owner arrow with an attachment whose copy's was another or none, within 2 s; an owner arrow
    no copy line answers is listed (that game may not have shown it). Returns the count."""
    own, cop = [], []
    for g, d in enumerate(args):
        t = None
        for l in log_lines(d):
            m = CLOCK_LINE.search(l)
            if m:
                t = float(m.group(1))
                continue
            if t is None:
                continue
            m = ARROW_OWN.search(l)
            if m and m.group(5) != '-' and m.group(6) != '1':
                own.append((t, g, m.group(2), m.group(3), m.group(4), m.group(5), m.group(1)))
                continue
            m = ARROW_COPY.search(l)
            if m:
                cop.append((t, g, m.group(2), m.group(3), m.group(4), m.group(5)))
    n, unanswered = 0, 0
    used = set()
    bad = defaultdict(int)
    for t, g, k, key, idx, att, nm in own:
        j = next((j for j, c in enumerate(cop) if j not in used and c[1] != g and c[2] == k and c[3] == key and c[4] == idx and -0.5 <= c[0] - t <= 2.0), None)
        if j is None:
            unanswered += 1
            continue
        used.add(j)
        if cop[j][5] != att:
            bad[(nm, k, att, cop[j][5])] += 1
    print(f'Enemy arrows\' attachments (the owner\'s fruit against its copy\'s): {len(own)} owner arrows with one, {unanswered} with no copy line within 2 s')
    for (nm, k, att, ca), c in sorted(bad.items()):
        n += c
        print(f'  {nm} {k}: {c} arrows with {att} in its owner\'s game, {ca} on the copy')
    if n:
        fail.append(f'{n} enemy arrows carried their owner\'s attachment there and another or none on the copy')
    return n


CHARGE_PAIR_S = 2.0    # an arrow's fruit woken on the copy this near its owner's (the copy shows its owner about 0.1 s late)
CHARGE_LATE_S = 1.0    # the copy's sparks this far off its owner's are a miss: its arrow was shot by then


def charge_arrows(d):
    """One game's arrows with a fruit on them, from its record's "ac" lines (runtime/coop_enemy_shot.c charge_rec):
    [{a, rec, n, c, t, on, full, off}], on/full/off the times, c 1 a copy's; None with no such line at all"""
    path, out, last, any_ = logf(d, 'check.jsonl'), [], {}, False
    if not os.path.exists(path):
        return None
    for r in record.rows(path, keep=lambda line: not (not line.startswith('{"k":"ac"'))):
        any_ = True
        if r['ev'] == 'fruit':
            w = {'a': r['a'], 'rec': r['rec'], 'n': r['n'], 'c': r['c'], 't': r['t'], 'on': [], 'full': [], 'off': [], 'mixed': False}
            last[(r['a'], r['rec'])] = w
            out.append(w)
        elif (r['a'], r['rec']) in last:
            w = last[(r['a'], r['rec'])]
            w['mixed'] |= r['c'] != w['c']   # (it changed hands while this arrow lived)
            w[r['ev']].append(r['t'])
    return out if any_ else None


def charges_judged(args, SA, SB, names, fail):
    """The sparks of the fruit on an enemy's arrow as its bow is drawn (docs/coop/enemy-sync.md "An arrow's charge"): each
    arrow whose fruit sparked in its owner's game must spark on its copy, once, at the draw and at the draw's end alike,
    and stop. Read from what each game's own fruit emitted, not from what was told: in the fault of 2026-11-29 (the
    sparks in the owner's game only) the fruits, the shots and the fields all paired. FAIL by enemy; returns the count"""
    AR = [charge_arrows(d) for d in args[:2]]
    if AR[0] is None and AR[1] is None:
        print("Sparks of an arrow's fruit as its bow is drawn: no line of them in either record (no such arrow, or a build before them)")
        return 0
    bad, unj, good, late, whole = defaultdict(int), 0, 0, [], defaultdict(int)
    for g in (0, 1):
        own, cop, S = AR[g] or [], AR[1 - g] or [], (SA, SB)[1 - g]
        shown = {(a['id'], int(s['t'])) for s in S for a in s.get('a', []) if isinstance(a, dict) and a.get('r') == 'c'}
        end, used = max([s['t'] for s in S] or [0]), set()
        for w in own:
            if w['c']:
                continue
            j = min((k for k, x in enumerate(cop) if k not in used and x['c'] and x['a'] == w['a'] and x['rec'] == w['rec'] and abs(x['t'] - w['t']) <= CHARGE_PAIR_S),
                    key=lambda k: abs(cop[k]['t'] - w['t']), default=None)
            if j is not None:
                used.add(j)
            x = cop[j] if j is not None else None
            sparks = w['on'] + w['full']
            if not sparks and not (x and (x['on'] or x['full'])):
                continue   # (an arrow put away before its draw: nothing in either)
            first = min(sparks or x['on'] + x['full'])
            whole[w['a']] += 1
            # (one that changed hands near it, or near the record's end, has no copy to ask)
            if w['mixed'] or (x and x['mixed']) or any(y['a'] == w['a'] and not y['c'] and abs(y['t'] - w['t']) <= 5 for y in cop) or first > end - 3:
                unj += 1
                continue
            if x is None:
                if (w['a'], int(first)) in shown:
                    bad[(w['a'], w['n'], "no fruit was woken on the copy's arrow")] += 1
                else:
                    unj += 1
                continue
            why = []
            for ev, what in (('on', "the draw's sparks"), ('full', "the sparks at the draw's end")):
                if w[ev] and not x[ev]:
                    why.append(f"{what} in its owner's game only")
                elif x[ev] and not w[ev]:
                    why.append(f'{what} on the copy only')
                elif len(x[ev]) > len(w[ev]):
                    why.append(f"{what} begun {len(x[ev])} times on the copy, {len(w[ev])} in its owner's game")
                elif w[ev] and not -0.5 <= x[ev][0] - w[ev][0] <= CHARGE_LATE_S:
                    why.append(f"{what} over {CHARGE_LATE_S:.0f} s off its owner's")
            if w['off'] and x['on'] and not any(t - w['off'][-1] <= 2 * CHARGE_LATE_S for t in x['off'][-1:]):
                why.append('the sparks not ended on the copy')
            for y in why:
                bad[(w['a'], w['n'], y)] += 1
            if not why:
                good += 1
                late += [x[ev][0] - w[ev][0] for ev in ('on', 'full') if w[ev]]
    late.sort()
    print(f"Sparks of an arrow's fruit as its bow is drawn: {sum(whole.values())} arrows sparked in either game, {good} of them alike on the copy"
          + (f" (its sparks {late[len(late) // 2] * 1000:.0f} ms after its owner's, median)" if late else '')
          + f", {unj} not judged (no copy shown, a change of owner or the record's end)")
    for (a, n, y), c in sorted(bad.items()):
        print(f'  {names.get(a, a)} {a}: {c} of {whole[a]} arrows with {n}: {y}')
        fail.append(f'{names.get(a, a)} {a}: {n} on its arrow: {y} ({c} arrows)')
    return sum(bad.values())


LIFT_REFUSED = re.compile(r'coop: en: lift: the lift(?:ing)? of the copy (\S+) ([0-9a-f]+) by (Player) [0-9a-f]+ refused (?:at its request )?\(([^)]*)\)')


LIFT_LET = re.compile(r'coop: en: lift: the setup of the lift of the copy (\S+) ([0-9a-f]+) by Player ')
LIFT_GO = re.compile(r'coop: en: lift: the lifting of (\S+) ([0-9a-f]+) by Player [0-9a-f]+ goes on: the body (is this game\'s|is still a copy)')
LIFT_ASK = re.compile(r'coop: en: own: (\S+) ([0-9a-f]{16})/\d+ epoch \d+: a lifter of this game would lift it: player \d+ asked for it')
LIFT_KEPT = re.compile(r"coop: en: own: (\S+) ([0-9a-f]{16})/\d+ epoch \d+: player \d+'s lifter would lift it: kept \((.*)\)\s*$")
LIFT_TAKE = re.compile(r'coop: en: own: (\S+) ([0-9a-f]{16})/\d+ epoch \d+ taken over by this game \(its owner offered it')
LIFT_HELD = 'it is lifted, carried or thrown here'   # (the owner's lifter holds it: a refusal that is right)
LIFT_HOLD_END = re.compile(r"coop: en: lift: this Link's lift of (\S+) [0-9a-f]+ held (\d+) ms \((\d+) ms after its setup\): (.*)$")


BLAST_HERE = re.compile(r"went off in its owner's game: set off here|the death of kind 8 put on the copy|no copy of it here, one made here to go off|the copy of \S+ \(\d+\) went off \d+ ticks after|destroyed \S+ \(key [0-9a-f]+\): set off here too|the fused material of my arrow \d+, (\S+) .* ends here: death|\(key [0-9a-f]+\) was destroyed here; the others are told")
LOSS_SENT = re.compile(r"coop: en: hit: this player took (\d+) life from the copy of (\S+) ([0-9a-f]{16}) \(hit \d+\): sent to its owner \((.*)\)\s*$")
LOSS_BLAST = re.compile(r"coop: contact: a blast on the copy (\S+)(?:, a part of (\S+))?: taken out \(its owner's game has the same blast\); its source (\S+)")


def blasts_judged(args, fail):
    """A blast's loss on a copy is its owner's game's (coop_contact.c blasts_filter; history/PLAN.md "A blast is counted where
    its enemy runs"): an explosive or fused material goes off in every game, the owner's enemy takes it there, and a
    copy's game that sent its copy's loss to it counted it twice (the tester's King Gleeok fight, 2026-11-22: B sent the
    40 its copy of player 1's bomb arrow took, and A took it on top of its own). A copy's blast entries are taken out
    before the game applies them, so it loses nothing to a blast. Each copy loss sent names its cause (a contact of
    this Link's kept, this Link's blow on anything, or none); the blasts taken out are counted by source. A FAIL: a
    loss sent with no blow of this player's within 3 s after a blast went off in that game (by the clock lines: no
    place is compared here, so this can name a loss beside, not by, the blast). Returns the FAIL count."""
    n = 0
    causes, left = defaultdict(int), defaultdict(int)
    bad = []
    for g, d in enumerate(args):
        t, blasts = None, []
        for l in log_lines(d):
            mc = CLOCK_LINE.search(l)
            if mc:
                t = float(mc.group(1))
                continue
            if t is None:
                continue
            if BLAST_HERE.search(l):
                blasts.append(t)
                continue
            m = LOSS_BLAST.search(l)
            if m:
                left[("AB"[g], m.group(3))] += 1
                continue
            m = LOSS_SENT.search(l)
            if m:
                why = m.group(4)
                cause = 'a contact of this Link kept' if why.startswith('a contact kept') else 'this Link struck something' if why.startswith('this Link struck') else 'no blow of this player'
                causes[("AB"[g], cause)] += 1
                if cause == 'no blow of this player' and any(0 <= t - b <= 3.0 for b in blasts):
                    bad.append(f'{"AB"[g]}: {m.group(1)} life of the copy of {m.group(2)} {m.group(3)} sent within 3 s after a blast went off there')
    print('Copy losses by cause (a blast\'s loss is its owner\'s game\'s):')
    for (g, c), k in sorted(causes.items()):
        print(f'  {g}: {k} losses sent ({c})')
    for (g, w), k in sorted(left.items()):
        print(f'  {g}: {k} blasts on a copy taken out, source {w}')
    for b in bad[:20]:
        print(f'  FAIL {b}')
    n = len(bad)
    if not causes and not left:
        print('  none')
    if n:
        fail.append(f'{n} copy losses to a blast sent to the owner (counted twice)')
    return n


def lifts_judged(args, fail):
    """A Link's lift of an enemy that is a copy in its game (the tester at the Pebblits on main 19480123: "the player
    that does not own the Pebblit cannot pick it up"; again 2026-11-22, the owner keeping a put-down Pebblit for its
    interrupt action, and a second press that works not enough: the first must lift). Its game's lift check
    (coop_enemy_copy.c en_copy_hook) lets the setup through and asks the owner, and the Link's request is held until the
    body is this game's (lift_hold). Each refusal is judged by the owner's answer to that ask (coop_enemy.c, ENM_LIFT):
    kept because the owner's lifter holds it ("it is lifted, carried or thrown here") is right and counted apart.
    Every other refusal is a FAIL, the owner's reason given; so is a setup let through whose body neither became this
    game's nor was held by the owner within 2 s, and a lifting let run with the body still a copy. The holds are
    reported, the longest given. Returns the FAIL count."""
    ev = []   # per game: (refusals, asks, kept, takes, lets, holds), each a list
    for g, d in enumerate(args):
        t, last_let = None, None
        ref, asks, kept, takes, lets, holds = [], [], [], [], [], []
        for l in log_lines(d):
            mc = CLOCK_LINE.search(l)
            if mc:
                t = float(mc.group(1))
                continue
            if t is None:
                continue
            m = LIFT_REFUSED.search(l)
            if m:
                ref.append((t, m.group(1), m.group(2), m.group(4), 'refused'))
                continue
            m = LIFT_LET.search(l)
            if m:
                last_let = (t, m.group(1), m.group(2))
                lets.append(last_let)
                continue
            m = LIFT_ASK.search(l)
            if m:   # (the ask the owner is sent follows its setup's line in the same tick: the copy's actor -> its id)
                asks.append((t, m.group(2), last_let[2] if last_let and t - last_let[0] <= 1.0 else None))
                continue
            m = LIFT_KEPT.search(l)
            if m:
                kept.append((t, m.group(2), m.group(3)))
                continue
            m = LIFT_TAKE.search(l)
            if m:
                takes.append((t, m.group(2)))
                continue
            m = LIFT_HOLD_END.search(l)
            if m:
                holds.append((m.group(1), float(m.group(2)), float(m.group(3)), m.group(4)))
                continue
            m = LIFT_GO.search(l)
            if m and m.group(3) == 'is still a copy':
                ref.append((t, m.group(1), m.group(2), 'lifted while still a copy here (the lifter not in phase 1)', 'go'))
        ev.append((ref, asks, kept, takes, lets, holds))
    fails, right = defaultdict(int), defaultdict(int)
    for g in range(len(ev)):
        ref, asks, kept, takes, lets, holds = ev[g]
        other = [ev[h] for h in range(len(ev)) if h != g]

        def id_of(t, actor):   # (the id this game asked its owner for, for that copy's actor, at most 2 s before)
            c = [a for a in asks if a[2] == actor and 0 <= t - a[0] <= 2.0]
            return c[-1][1] if c else None

        def owner_said(t, eid):   # (the owner's "kept" for that id within 2 s of t: its reason, or None)
            c = [k for o in other for k in o[2] if k[1] == eid and abs(k[0] - t) <= 2.0]
            return c[-1][2] if c else None

        def taken(t, eid):
            return any(k[1] == eid and 0 <= k[0] - t <= 2.0 for k in takes)

        seen_lets = set()
        for (t, nm, actor, why, kind) in ref:
            eid = id_of(t, actor)
            said = owner_said(t, eid) if eid else None
            key = ("AB"[g], nm)
            if kind == 'go':
                fails[key + (why,)] += 1
            elif said == LIFT_HELD:
                right[key] += 1
            elif said:
                fails[key + (f'{why}; its owner kept it: {said}',)] += 1
            else:
                fails[key + (why,)] += 1
            seen_lets.add((actor, eid))
        for (t, nm, actor) in lets:   # (a let-through setup with no refusal: its body this game's, or held there, within 2 s)
            eid = id_of(t + 0.001, actor)
            if (actor, eid) in seen_lets or not eid:
                continue
            ok = taken(t, eid)
            said = owner_said(t, eid)
            if said == LIFT_HELD:
                right[("AB"[g], nm)] += 1
            elif not ok:
                fails[("AB"[g], nm, "its setup let through, the body not this game's within 2 s" + (f'; its owner kept it: {said}' if said else ''))] += 1
    n = sum(fails.values())
    print('Lifts of a copy enemy by a Link (a refusal is a FAIL unless the owner\'s lifter held it):')
    for (g, nm, why), c in sorted(fails.items()):
        print(f'  {g}: {c} lifts of the copy {nm} refused ({why})')
    for (g, nm), c in sorted(right.items()):
        print(f'  {g}: {c} lifts of the copy {nm} refused rightly (its owner\'s lifter held it)')
    for g in range(len(ev)):   # (the Link's lift held at its request for the take-over: lift_hold)
        hs = ev[g][5]
        if hs:
            top = max(hs, key=lambda h: h[1])
            print(f'  {"AB"[g]}: {len(hs)} lifts held at their request, the longest {top[1]:.0f} ms ({top[2]:.0f} ms after its setup: {top[3]})')
    if not fails and not right:
        print('  none refused')
    if n:
        fail.append(f'{n} lifts of a copy enemy by a Link refused')
    return n


RIDER_LINE = re.compile(r'coop: en: rider: (\S+) ([0-9a-f]{16}) \((copy|run here)\) on ([0-9a-f]{16}) body (\d+) at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+) in its frame')
RIDER_M = 0.15   # a rider's place in its platform's body frame within this of its owner's (research R48: p95 0.17 m in one game)


RAG_LINE = re.compile(r'coop: en: rag: \S+ ([0-9a-f]{16}) ragdoll state -?\d+ -> (-?\d+)')
RAG_GONE = re.compile(r"coop: en: own: \S+ ([0-9a-f]{16})/\d+ epoch \d+ another game's now")


BOARD_LINE = re.compile(r"coop: fixed: board: ([0-9a-f]{8}) side (\d) \(copy\) at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+) in its deck frame, its owner's (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)")
BOARD_M = 0.15


def boards_judged(args, fail):
    """A fort Talus's boards held on the copy's deck (research enemy/gaps/R48): each game with the copy logs once a
    second, for a board stated in the deck body's frame, where its board stands in its own copy's deck frame before that
    frame's hold, and its owner's place there. Two seconds running more than BOARD_M apart is a FAIL: the board is off
    the copy's deck. Returns the count."""
    per = defaultdict(list)   # (game, board, side) -> [m apart]
    for g, d in enumerate(args):
        for l in log_lines(d):
            m = BOARD_LINE.search(l)
            if m:
                v = [float(m.group(q)) for q in range(3, 9)]
                per[("AB"[g], m.group(1), m.group(2))].append(dist(v[:3], v[3:]))
    print(f"Boards on a fort Talus's deck (the copy's board in its deck body's frame, against its owner's, within {BOARD_M} m):")
    n = 0
    for (g, b, sd), ds in sorted(per.items()):
        run = worst = 0
        for x in ds:
            run = run + 1 if x > BOARD_M else 0
            worst = max(worst, run)
        bad = worst >= 2
        n += bad
        print(f'  {"off " if bad else ""}game {g} board {b} side {sd}: {len(ds)} seconds, median {sorted(ds)[len(ds) // 2]:.2f} m, at most {max(ds):.2f} m, {worst} seconds running over')
        if bad:
            fail.append(f'board {b} side {sd} in game {g}: off its copy deck by more than {BOARD_M} m, {worst} seconds running')
    if not per:
        print('  no board held in a deck frame')
    return n



TGT_WRITE = re.compile(r"coop: en: brain: (\S+) ([0-9a-f]+) (its target put back|the owner's choice): .*target slot 0 filled with ")
TGT_ANY_S = 3        # writes of one enemy's battle target by the owner's game in any one second: more is a tug
TGT_ANY_10S = 10     # and in any ten seconds
TGT_FLIPS_S = 6      # changes of the player an enemy's slot 0 names, in one game's frame record, in any one second


def most_within(ts, span):
    """the most of the sorted times ts within any stretch of span seconds, and when that stretch began"""
    best, at, j = 0, None, 0
    for k, t in enumerate(ts):
        while t - ts[j] >= span:
            j += 1
        if k - j + 1 > best:
            best, at = k - j + 1, ts[j]
    return best, at


def target_writes_of(d):
    """the owner's own writes of an enemy's battle target (slot 0) in one game's log: (name, actor) -> [PC seconds], each
    stamped with the latest stamped line before it (an "en: pos:" line, of any enemy, or the clock's once a second)"""
    out, last = defaultdict(list), None
    p = logf(d, 'totk.log')
    if not os.path.exists(p):
        return out
    with open(p, encoding='utf-8', errors='replace') as f:
        for l in f:
            if 'coop: en: pos: ' in l:
                m = POS_STAMP.search(l)
                if m:
                    last = max(last or 0.0, int(m.group(1)) / 1e9)
            elif 'coop: clock: ' in l:
                m = re.search(r'coop: clock: \S+ t ([\d.]+) ', l)
                if m:
                    last = max(last or 0.0, float(m.group(1)))
            elif 'coop: en: brain: ' in l and last is not None:
                m = TGT_WRITE.search(l)
                if m:
                    out[(m.group(1), m.group(2))].append(last)
    return out


def target_flips_of(frames):
    """how often the player an enemy's slot 0 names changed to another player, frame to frame, in one game's record (the
    "tg" block: [slot 0, slot 6], a player's net id, -1 no one, -2 some other actor): enemy -> [PC seconds]; and whether
    any frame has the block. A frame that names no one for it, or a gap over 0.25 s, starts afresh."""
    out, was, any_tg = defaultdict(list), {}, False
    for r in frames:
        tg = r.get('tg') or {}
        any_tg = any_tg or bool(tg)
        for e, v in tg.items():
            o = was.get(e)
            if v[0] >= 0 and o and o[0] >= 0 and v[0] != o[0] and r['t'] - o[1] < 0.25:
                out[e].append(r['t'])
            was[e] = (v[0], r['t'])
    return out, any_tg


def targets_judged(args, frames, names, fail):
    """An enemy's battle target is not pulled to and fro between two players. Two sides: what the game that runs it
    writes (its log: the owner's choice and the put-backs, over TGT_ANY_S in a second or TGT_ANY_10S in ten), and what
    slot 0 shows (the frame record: over TGT_FLIPS_S changes between players in a second, in either game). Known bad: the
    hand plays of 2026-11-29 (build/play-20261129-horriblin: a Horriblin's target written 20 times and changed 40 times in
    a second, while the game's battle switch took it back each time; docs/coop/two-player-fight.md section 12). Returns
    the count of enemies that fail."""
    print(f"Battle targets (the owner's writes of slot 0: at most {TGT_ANY_S} in a second and {TGT_ANY_10S} in ten; "
          f"slot 0's changes between players: at most {TGT_FLIPS_S} in a second):")
    bad = total = enemies = 0
    for g, d in enumerate(args[:2]):
        for (nm, a), ts in sorted(target_writes_of(d).items()):
            total, enemies = total + len(ts), enemies + 1
            ts = sorted(ts)
            (n1, t1), (n10, t10) = most_within(ts, 1.0), most_within(ts, 10.0)
            if n1 > TGT_ANY_S or n10 > TGT_ANY_10S:
                bad += 1
                w = (f'{n1} times in the second from {t1:.2f} s' if n1 > TGT_ANY_S else f'{n10} times in the ten seconds from {t10:.2f} s')
                print(f'  tug  game {"AB"[g]}: {nm} {a}: its target written {len(ts)} times, {w}')
                fail.append(f'target tug in game {"AB"[g]}: {nm} {a} written {w}')
        flips, any_tg = target_flips_of(frames[g])
        if not any_tg:
            print(f'  game {"AB"[g]}: no target in its frame record: the changes are not judged')
        for e, ts in sorted(flips.items()):
            n1, t1 = most_within(ts, 1.0)
            if n1 > TGT_FLIPS_S:
                bad += 1
                print(f'  tug  game {"AB"[g]}: {names.get(e, e)} {e}: slot 0 changed player {n1} times in the second from {t1:.2f} s ({len(ts)} in all)')
                fail.append(f'target tug in game {"AB"[g]}: {names.get(e, e)} {e} slot 0 changed player {n1} times in a second')
    print(f"  {total} writes of {enemies} enemies' targets by the owner's game, {bad} over a limit")
    return bad



FLOCK_M = 1.0        # a swarm member's place in its root's frame, copy against owner at the copy's lag: median, metres
FLOCK_TRAVEL = 0.5   # the copy's members travel at least this share of what its owner's travel
FLOCK_MIN = 60       # paired frames needed to judge
CARRY_M = 0.5        # a part an enemy drives, its place less the enemy's, copy against owner: median, metres
FLOCK_ANIM = 0.8     # the share of paired frames whose members play the owner's animation command (within 0.3 s)
CARRY_JITTER_M = 0.004   # a carried part's own travel allowed a member a paired frame, over twice its owner's (it shakes past it)
CARRY_JUMP_M = 0.3       # a carried part's one-frame step this far over its owner part's own step is a jump: it shakes



HITFX_S = 0.3      # the other game's post of a blow's hit reaction, within this many seconds of the striker's
HITFX_SHARE = 0.9  # the share of a game's own blows' reactions the other game must post
HITFX_MIN = 5      # reactions needed to judge one direction
HITFX_GONE_S = 0.5   # no frame row of the enemy in the other game within this long of the blow: that game has no actor of it
HITFX_FAR_M = 60.0   # ... and is left out when that game's Link is at least this far (the runtime's EN_SEEN_M)


def hitfx_gone(e, rows, mine, snaps):
    """the other game has no actor of the enemy of reaction e, and its Link is far from it: no frame row of it there within
    HITFX_GONE_S (rows: {id: its rows' times}; written within 40 m of any Link shown there, the stand-in of the Link it
    struck among them), nor is it in that game's seconds about the blow (snaps; within 120 m), and its own Link
    (links[0]) HITFX_FAR_M or more from where the striker's game has the enemy (mine: {id: [(t, place)]}). False when a place is not known. In
    the survey of 2026-12-18 (Bokoblin_Bone_D) B's Link had ridden 335 to 509 m off, B had unloaded the Bokoblins, and
    A's five blows there were counted as lost; B's log says "no actor of its enemy here" of each. One missing near the
    other Link is still judged"""
    t, ts = e['t'], rows.get(e['a'], [])
    i = bisect.bisect_left(ts, t - HITFX_GONE_S)
    if i < len(ts) and ts[i] <= t + HITFX_GONE_S:
        return False
    if any(abs(s['t'] - t) <= 1.5 and any(isinstance(x, dict) and x.get('id') == e['a'] for x in s.get('a') or ()) for s in snaps):
        return False
    at = min(mine.get(e['a'], ()), key=lambda r: abs(r[0] - t), default=None)
    s = min((s for s in snaps if s.get('links')), key=lambda s: abs(s['t'] - t), default=None)
    if at is None or s is None or abs(at[0] - t) > 1.0 or abs(s['t'] - t) > 2.0:
        return False
    return hdist(at[1], s['links'][0]) >= HITFX_FAR_M


def hitfx_judged(EA, EB, fail, stood=((), ()), FA=(), FB=(), me_ids=(None, None), SA=(), SB=()):
    """A blow's spark and hit sound in the other game (history/PLAN.md step 3 part 8): each game records an "r" event per "Hit"
    reaction request on an enemy of the sync, its key "G<kind>:<properties' hash>" for its own Link's blow (kind 0)
    or an enemy's blow on its Link (kind 1), "T<kind>" for one its own calc posted for a stand-in's blow (or an enemy's
    on a stand-in), "S<kind>" for one coop_enemy_hitfx.c posted. Each "G" needs one "T" or "S" of the same enemy and
    kind in the other game within HITFX_S. A FAIL: under HITFX_SHARE of them have one (the spark missing there), or any
    has two (the spark doubled), for a direction with HITFX_MIN or more. A "G" is left out while the other game's world
    stood (stood: stood_of of each game; a menu or a load shows no spark), or before the other game's first frame row of
    that enemy plus a second (FA, FB: its copy not made yet), or while the other game has no actor of it, its own Link
    HITFX_FAR_M or more away (hitfx_gone). Returns the count."""
    # (and a blow while the other game hid that enemy, "hm" in its second's line within 1 s: a Lynel in its teleport,
    # whose owner rightly took neither damage nor a reaction, build/survey-hitfx5's blow 1, research enemy/gaps/R77)
    hid = [{}, {}]
    for g, S in enumerate((SA, SB)):
        for r in S:
            for x in r.get('a') or ():
                if isinstance(x, dict) and x.get('hm'):
                    hid[g].setdefault(x.get('id'), []).append(r['t'])
    first = [{}, {}]
    rows, at = [{}, {}], [{}, {}]   # (each enemy's frame rows' times, and its places)
    for g, F in enumerate((FA, FB)):
        for r in F:
            for x in r.get('a') or ():
                if isinstance(x, list) and x:
                    first[g].setdefault(x[0], r['t'])
                    rows[g].setdefault(x[0], []).append(r['t'])
                    if len(x) > 3:
                        at[g].setdefault(x[0], []).append((r['t'], x[1:4]))
    E = [[dict(e) for e in X if e.get('w') == 'r' and isinstance(e.get('key'), str) and len(e['key']) > 2] for X in (EA, EB)]
    # (a "T" whose hit-stop ("h", within 50 ms, the same enemy) names this game's own Link as the striker is its own blow:
    # a shockwave's or a shot's request names the shot as its source, not the Link or its gear, so the hook took it for
    # a stand-in's. build/survey-hitfx5: three such "T0"s in A were A's own Link's Earthwake hits [seen: their "h" events].
    # Not by a hit-stop that has its own "G" of that enemy within 50 ms: both Links struck the Lynel within 40 ms in the
    # survey of 2026-12-18 (Lynel_D, 16391.55 and 16394.80), and B's post for A's blow was taken as B's own, A's blow lost)
    for g, X in enumerate((EA, EB)):
        if me_ids[g] is None:
            continue
        own = [(e['a'], e['t']) for e in E[g] if e['key'].startswith('G0')]
        hs = [e for e in X if e.get('w') == 'h' and not any(a == e.get('a') and abs(t - e['t']) <= 0.05 for a, t in own)]
        for e in E[g]:
            if e['key'][0] == 'T' and any(h.get('a') == e['a'] and h.get('by') == f'L{me_ids[g]}' and abs(h['t'] - e['t']) <= 0.05 for h in hs):
                e['key'] = 'G' + e['key'][1:]
    print(f"Hit reactions (each game's own blows' sparks and sounds posted once in the other game within {HITFX_S} s, at least {HITFX_SHARE:.0%}, none twice):")
    n = judged = 0
    for g in (0, 1):
        other = 1 - g
        left = [e for e in E[g] if e['key'][0] == 'G' and (any(t0 <= e['t'] <= t1 for t0, t1 in stood[other])
                                                         or (FA or FB) and e['t'] < first[other].get(e['a'], float('inf')) + 1.0
                                                         or any(abs(t - e['t']) <= 1.0 for t in hid[other].get(e['a'], ()))
                                                         or (FA or FB) and hitfx_gone(e, rows[other], at[g], (SA, SB)[other]))]
        mine = [e for e in E[g] if e['key'][0] == 'G' and e not in left]
        if left:
            print(f'  game {"AB"[g]}: {len(left)} of its reactions left out (game {"BA"[g]} stood, had no copy of that enemy, or hid it)')
        theirs = [e for e in E[1 - g] if e['key'][0] in 'TS']
        # (the other game's own blow on the same enemy in the same 50 ms shows a spark there too: its reaction manager
        # takes one hit reaction per target in a frame [guess: build/survey-hitfx5, B's blow at 70137.92 and A's own
        # 17 ms apart on the Lynel, A posting its own alone])
        theirs_own = [e for e in E[1 - g] if e['key'][0] == 'G']
        for kind, what in (('0', 'its Link on an enemy'), ('1', 'an enemy on its Link')):
            ms = [e for e in mine if e['key'][1] == kind]
            if not ms:
                continue
            used, found, doubled = set(), 0, 0
            for e in ms:
                hits = [j for j, x in enumerate(theirs) if j not in used and x['a'] == e['a'] and x['key'][1] == e['key'][1] and abs(x['t'] - e['t']) <= HITFX_S]
                found += bool(hits) or any(x['a'] == e['a'] and x['key'][1] == '0' and abs(x['t'] - e['t']) <= 0.05 for x in theirs_own)
                # (two for one blow, within 6 frames, only when the other game's burst there outnumbers this game's: a
                # Flux Construct's blocks are separate bodies, and one swing on several posts one reaction per block in each
                # game, build/survey-ds-bmd's 5 to 7 at once)
                burst = sum(1 for x in ms if abs(x['t'] - e['t']) < 0.1)
                their_burst = sum(1 for j, x in enumerate(theirs) if j not in used and x['a'] == e['a'] and x['key'][1] == e['key'][1] and abs(x['t'] - e['t']) < 0.1)
                two = len(hits) > 1 and abs(theirs[hits[1]]['t'] - theirs[hits[0]]['t']) < 0.1 and their_burst > burst
                doubled += two
                used.update(hits[:2] if two else hits[:1])
            share = found / len(ms)
            bad = len(ms) >= HITFX_MIN and (share < HITFX_SHARE or doubled > 0)
            judged += len(ms) >= HITFX_MIN
            n += bad
            print(f'  {"off " if bad else ""}game {"AB"[g]}, {what}: {len(ms)} reactions, {found} posted in game {"BA"[g]} ({share:.0%}), {doubled} twice')
            if bad:
                fail.append(f'hit reactions of game {"AB"[g]}, {what}: {found} of {len(ms)} posted in the other game, {doubled} twice')
    # (a blow struck by a shot, an arrow or a thrown rock, has its game's own "G1" 4 to 90 ms after its hit-stop, as a body's
    # does; none of the survey of 2026-12-18's 302 had, the hook not knowing the projectile. Told, not judged: the game's own
    # table gives some contacts no reaction, as a flame's touch, and which shots' is not read)
    for g, X in enumerate((EA, EB)):
        shots = [h for h in X if h.get('w') == 'h' and h.get('shot') and me_ids[g] is not None and h.get('a') == f'L{me_ids[g]}']
        by_type, own = {}, [e for e in E[g] if e['key'].startswith('G1')]
        for h in sorted(shots, key=lambda h: h['t']):
            c = by_type.setdefault(h.get('ty'), [0, 0])
            c[0] += 1
            k = next((k for k, e in enumerate(own) if e['a'] == h.get('by') and -0.02 <= e['t'] - h['t'] <= 0.1), None)
            if k is not None:   # (one reaction for one blow: a volley with one reaction is one of three)
                c[1] += 1
                own.pop(k)
        if shots:
            print(f"  game {'AB'[g]}, shots on its Link by contact type, with a reaction of its own: " + ', '.join(f'type {t}: {c[1]} of {c[0]}' for t, c in sorted(by_type.items(), key=str)))
    if not judged:
        print(f'  fewer than {HITFX_MIN} reactions in each direction: not judged')
    return n

KEY_LINE = re.compile(r"coop: en: key: (\S+) ([0-9a-f]{16}) \(copy\) (\S+): (\d+) frames, (\d+) its own value not its owner's \((\d+) after this game's write, its owner's unchanged\); its own (\S+), its owner's (\S+); (written|not written \(test\))")


BB_PLACE_M = 0.5   # the wake's base place and the sand offset, copy against owner, metres
BB_SHARE = 0.95    # the share of frames they must match in


RIDER_P95_M = 0.10   # a rider's stand-in on its mount against its owner's Link (history/PLAN.md "Animals: one world", gate 6)
RIDER_MAX_M = 0.25
RIDER_SEAT_FR = 6    # frames: a stand-in's first frames on a mount its own game runs, left out of the max (below)


def mount_riders_judged(SA, SB, FA, FB, fail, stood=((), ())):
    # A riding player's stand-in on this game's copy of its mount, against that player's Link on the mount in its own
    # game (the frame lines' "rd": [who, the mount's id, its place in the mount's root frame]): per frame of the stand-in,
    # the Link's place at the lag that fits best over that second (0 to 200 ms: the copy shows its owner late), the
    # error the distance between the two places in the mount's frame. Judged against RIDER_P95_M and RIDER_MAX_M when
    # there are 60 frames or more; fewer are said and not judged.
    # A mount the stand-in's own game runs (its seconds' line "r" "o" there) turns the lag round: a Gloom hand holds
    # the other game's stand-in in the game that runs the hand (coop_enemy_swarm.c), while that player's Link sits on
    # its own game's copy of the hand, which shows its owner late; so the stand-in leads its Link by the copy's lag, and
    # the lag is sought from -200 to 200 ms. The Gloom tour of 2026-12-18: the three stand-ins held by A's hands, best
    # lag 3 to 5 frames ahead in every second, p95 0.076, 0.052 and 0.014 m so against 0.202, 0.400 and 0.335 m at
    # 0 to 200 ms. There, too, the first frames of each hold are left out of the max (in the p95 still): the owner seats
    # the stand-in at once, and the held Link on its copy follows by the owner's word, 100 to 150 ms behind at first
    # (9067.6 in that record) before it settles at the copy's lag. Frames in either game's stand are left out of both:
    # a held Link in a menu stands while the hand runs on (B's stand at 9103 in that record, a 0.25 m step every 0.77 s).
    me = [next((s.get('me') for s in S if s.get('me') is not None), None) for S in (SA, SB)]
    role = [defaultdict(list), defaultdict(list)]   # game -> id -> [(t, 'o' or 'c')] from the seconds' lines
    for g, S in enumerate((SA, SB)):
        for s in S:
            for a in s.get('a', []):
                if isinstance(a, dict) and a.get('id') and a.get('r') in ('o', 'c'):
                    role[g][a['id']].append((s['t'], a['r']))

    def runs_it(g, mid, t):   # the stand-in's game ran the mount at t (its seconds' line before t, or the first after)
        xs = role[g].get(mid, [])
        k = bisect.bisect_right([x[0] for x in xs], t)
        x = xs[k - 1] if k else (xs[0] if xs else None)
        return bool(x and x[1] == 'o')
    own = [defaultdict(list), defaultdict(list)]   # game -> mount id -> [(t, xyz)] of its own Link
    sd = [defaultdict(list), defaultdict(list)]    # game -> (player, mount id) -> [(t, xyz)] of a stand-in
    for g, F in enumerate((FA, FB)):
        for r in F:
            for x in r.get('rd', []):
                if len(x) < 5:
                    continue
                if x[0] == 'me':
                    own[g][x[1]].append((r['t'], x[2:5]))
                elif x[0].startswith('L'):
                    sd[g][(int(x[0][1:]), x[1])].append((r['t'], x[2:5]))
    said = False
    for g in (0, 1):
        og = 1 - g
        for (pl, mid), cop in sd[g].items():
            if pl != me[og] or mid not in own[og]:
                continue
            ow = own[og][mid]
            ts = [x[0] for x in ow]
            def near(t):   # (the Link's place nearest t, and its time; None when none within 20 ms)
                k = bisect.bisect_left(ts, t)
                q = min((x for x in (k - 1, k) if 0 <= x < len(ow)), key=lambda x: abs(ts[x] - t), default=None)
                return ow[q] if q is not None and abs(ts[q] - t) <= 0.02 else None

            def in_stand(t, to):   # (either sample of a pair in its own game's stand)
                return any(a <= t <= b for a, b in stood[g]) or any(a <= to <= b for a, b in stood[og])
            # (each frame's place in its stretch on the mount: its first RIDER_SEAT_FR of a mount its own game runs)
            seat, prev, run = set(), None, 0
            for t, _ in cop:
                run = run + 1 if prev is not None and t - prev <= 0.1 else 0
                prev = t
                if run < RIDER_SEAT_FR and runs_it(g, mid, t):
                    seat.add(t)
            errs, maxed = [], []
            by_sec = defaultdict(list)
            for t, p in cop:
                by_sec[int(t)].append((t, p))
            lead_n = stand_n = 0
            for sec, xs in sorted(by_sec.items()):
                lo = -12 if runs_it(g, mid, xs[0][0]) else 0
                best = None
                best, cut = None, 0
                for step in range(lo, 13):
                    lg = step / 60.0
                    pairs = [(t, p, o) for t, p in xs for o in [near(t - lg)] if o is not None]
                    e = [(math.dist(p, o[1]), t) for t, p, o in pairs if not in_stand(t, o[0])]
                    if len(pairs) >= len(xs) // 2 and e and (best is None or sum(x[0] for x in e) / len(e) < sum(x[0] for x in best) / len(best)):
                        best, bstep, cut = e, step, len(pairs) - len(e)
                if best:
                    lead_n += bstep < 0
                    stand_n += cut
                    errs += [x[0] for x in best]
                    maxed += [x[0] for x in best if x[1] not in seat]
            if not said:
                print('  riders (a riding player\'s stand-in on its mount, against its Link on the mount in its own game):')
                said = True
            if len(errs) < 60:
                print(f"    player {pl} on {mid} in {'AB'[g]}: {len(errs)} frames, not judged (60 needed)")
                continue
            errs.sort()
            p95, mx = errs[int(len(errs) * 0.95)], max(maxed) if maxed else 0.0
            ok = p95 <= RIDER_P95_M and mx <= RIDER_MAX_M
            lead = f', the stand-in ahead in {lead_n} of its seconds (its own game runs the mount)' if lead_n else ''
            out = len(errs) - len(maxed)
            print(f"    player {pl} on {mid} in {'AB'[g]}: {len(errs)} frames, p50 {errs[len(errs) // 2]:.3f} p95 {p95:.3f} max {mx:.3f} m"
                  f"{f' ({out} first frames of a seat left out of the max)' if out else ''}{f' ({stand_n} in either game' + chr(39) + 's stand left out)' if stand_n else ''}{lead}: {'PASS' if ok else 'FAIL'}")
            if not ok:
                fail.append(f'player {pl}\'s stand-in on {mid} in {"AB"[g]}: p95 {p95:.3f} m, max {mx:.3f} m off its Link on the mount')


def flocks_judged(FA, FB, fail, field='fk', what='Flocks', gap_m=FLOCK_M, logs=None, jitter_m=None):
    """A swarm's members on its copy (history/PLAN.md "A copy's flock"): each frame line's "fk" gives, per swarm, whether this
    game runs it or shows a copy, its member count, the hash of its members' animation command and its first four
    members' places in its root's frame. Each copy frame is paired with its owner's (the other game's) at the copy's
    lag, the lag (0 to 300 ms) that fits best over the run. A FAIL: the median gap over members and frames is over
    FLOCK_M; or the copy's members travel less than FLOCK_TRAVEL of what its owner's do (a flock that stands still); or
    in less than FLOCK_ANIM of the frames do they play the command its owner's played within 0.3 s (a flock in its bind
    pose plays none); or they travel more than twice their owner's plus 5 m (it shakes about the right place). Returns
    the count. Judged only in a run whose games said the members' carry is on (coop_enemy_flock.c flock_on): with it
    off, the default, a copy's swarm is the game's own and no record is made."""
    if logs is not None and not any(any("the members' carry is on" in ln for ln in L) for L in logs):
        print(f"{what}: not judged, no log says the members' carry is on (an older build)")
        return 0
    rec = ({}, {})   # game -> id -> [(t, role, n, [4 x xyz])]
    for g, F in enumerate((FA, FB)):
        for r in F:
            for k, v in (r.get(field) or {}).items():
                rec[g].setdefault(k, []).append((r['t'], v[0], v[1], [v[3 + 3 * i:6 + 3 * i] for i in range(4)], v[2]))
    print(f"{what} (the first four in its enemy's frame, the copy against its owner at its lag; median within {gap_m} m, travel at least {FLOCK_TRAVEL:.0%}):")
    n = judged = 0
    for g in (0, 1):
        for k, cop in sorted(rec[g].items()):
            cop = [x for x in cop if x[1] == 0]
            own = [x for x in rec[1 - g].get(k, []) if x[1] == 1]
            if not cop or len(own) < 2:
                continue
            ts = [x[0] for x in own]

            def own_at(t):
                j = bisect.bisect_right(ts, t)
                if j == 0 or j >= len(own) or own[j][0] - own[j - 1][0] > 0.25:
                    return None
                a, b = own[j - 1], own[j]
                u = (t - a[0]) / (b[0] - a[0]) if b[0] > a[0] else 0
                return [[p + (q - p) * u for p, q in zip(ma, mb)] for ma, mb in zip(a[3], b[3])]

            best = None
            for lag_ms in range(0, 301, 10):
                gaps = []
                for t, _, nm, ms, _h in cop:
                    o = own_at(t - lag_ms / 1000)
                    if o is not None:
                        gaps.append(sum(dist(a, b) for a, b in zip(ms, o)) / 4)
                if len(gaps) >= FLOCK_MIN and (best is None or pct(gaps, 0.5) < best[1]):
                    best = (lag_ms, pct(gaps, 0.5), len(gaps))
            if best is None:
                print(f'  {k} (copy in game {"AB"[g]}): fewer than {FLOCK_MIN} frames paired with the owner game, not judged')
                continue
            lag = best[0] / 1000
            ct = ot = 0.0
            prev = None
            anim_ok = anim_n = 0
            steps = jumps = 0   # (member steps summed, and those a jump: CARRY_JUMP_M over its owner member's step)
            for t, _, nm, ms, h in cop:
                j0, j1 = bisect.bisect_left(ts, t - lag - 0.3), bisect.bisect_right(ts, t - lag + 0.3)
                hs = {own[j][4] for j in range(j0, j1)} - {0}
                if hs:
                    anim_n += 1
                    anim_ok += h in hs
                o = own_at(t - lag)
                if o is None:
                    prev = None
                    continue
                if prev is not None:
                    for a, b, oa, ob in zip(ms, prev[0], o, prev[1]):
                        cs, os_ = dist(a, b), dist(oa, ob)
                        ct += cs
                        ot += os_
                        steps += 1
                        jumps += cs - os_ >= CARRY_JUMP_M
                prev = (ms, o)
            share = ct / ot if ot > 0 else 1.0
            judged += 1
            anim = anim_ok / anim_n if anim_n else 1.0
            # (the copy's travel far over its owner's: it shakes about the right place. A flat 5 m over twice the owner's
            # flagged a still carried group's steady jitter once judged long: drop2 to drop6's Bone Bokoblin groups moved
            # 1.5 to 2.5 mm a member a frame, at 0.05 to 0.09 m median gap, and drop5's and drop6's 1250 frames summed it past
            # 5 m. With jitter_m, the allowance is jitter_m a member step, and any one member's step CARRY_JUMP_M over its
            # owner's is a shake whatever the sum)
            if jitter_m is None:
                shakes = ct > 2 * ot + 5.0
            else:
                shakes = ct > 2 * ot + jitter_m * steps or jumps > 0
            bad = best[1] > gap_m or (ot > 1.0 and share < FLOCK_TRAVEL) or (anim_n >= FLOCK_MIN and anim < FLOCK_ANIM) or shakes
            n += bad
            print(f'  {"off " if bad else ""}{k} (copy in game {"AB"[g]}): {best[2]} frames at lag {best[0]} ms, median gap {best[1]:.2f} m, '
                  f'members travelled {ct:.1f} m against {ot:.1f} m in the owner game ({share:.0%}); the owner game command played in {anim:.0%} of {anim_n} frames'
                  + (f'; {1000 * max(0.0, ct - 2 * ot) / steps if steps else 0:.1f} mm a member step past twice its owner\'s (allowed {1000 * jitter_m:.0f}), {jumps} jumps over {CARRY_JUMP_M} m' if jitter_m is not None else ''))
            if bad:
                fail.append(f'{what.lower()} {k} in game {"AB"[g]}: its members do not follow the owner game (median {best[1]:.2f} m, travel {share:.0%}, command {anim:.0%}{", it shakes" if shakes else ""}'
                            + (f', {jumps} jumps' if jitter_m is not None and jumps else '') + ')')
    if not judged:
        print('  no swarm copy with the owner game members in both records')
    return n




def bb_judged(SA, SB, FA, FB, fail):
    """the values an owner states for its kind's unit (coop_enemy_copy.c bb_kinds: the Molduga's sand offset and wake), copy
    against owner, every frame the copy's game runs it as a copy and the other game as its own: the frame line's "x"
    (runtime coop_check.c coop_check_frame; coop_enemy_copy.c coop_enemy_bb_peek): the current, target and speed of its
    sand offset, its speed flag, its wake's type and valid flag, and the wake's base place from the root. A copy shows
    its owner's moment of about one lag before, and the base place moves some metres a second against the root in a
    swim, so each copy frame is judged against its owner's frames at the instant it shows (the extras' fourth field,
    with TOTK_COOP_EN_TEST_POSE=1), else against the owner's frame its root fits best over that second (2 to 12 frames
    back, as the drawn pose's local_lag), not the owner's frame at the same time. The fitted lag, in whole frames, read
    the base place within 0.5 m in 90 % of a copy's frames where the instant read 99 % (build/mold-res, 2026-11-22).
    A Molduga one game ran and the other showed for BB_SEEN_S seconds with no such values in a frame record is a FAIL: the
    copy's game then keeps the wake and the 50 m of ground where it last put them (the tester's Molduga of 2026-11-30)"""
    role = []
    for S in (SA, SB):
        m = {}
        for r in S:
            for e in r.get('a', []):
                if 'id' in e:
                    m[(e['id'], int(r['t']))] = (e.get('r'), e.get('n', '?'))
        role.append(m)
    rows = []   # per game: id -> [(t, root, values)]
    for F in (FA, FB):
        m = defaultdict(list)
        for r in F:
            xs = {x[0]: x for x in r.get('x', []) if len(x) > 1 and len(x[1]) >= 9}
            if not xs:
                continue
            for a in r['a']:
                if a[0] in xs:
                    x = xs[a[0]]
                    m[a[0]].append((r['t'], a[1:4], x[1], x[3] if len(x) > 3 and isinstance(x[3], (int, float)) else -1))
        rows.append(m)
    pairs = defaultdict(list)
    for cg in (0, 1):
        og = 1 - cg
        for i, cop in rows[cg].items():
            own = [x for x in rows[og].get(i, []) if (role[og].get((i, int(x[0]))) or ('',))[0] == 'o']
            cop = [x for x in cop if (role[cg].get((i, int(x[0]))) or ('',))[0] == 'c']
            if not own or not cop:
                continue
            n = (role[cg].get((i, int(cop[0][0]))) or ('', '?'))[1]
            ts = [x[0] for x in own]
            def near(t):
                k = bisect.bisect_left(ts, t)
                q = min((x for x in (k - 1, k) if 0 <= x < len(own)), key=lambda x: abs(ts[x] - t), default=None)
                return own[q] if q is not None and abs(ts[q] - t) <= 0.02 else None
            lag_at = {}
            for t, root, v, T in cop:
                if T > 0:   # (the owner's instant the copy shows, TOTK_COOP_EN_TEST_POSE=1: its two frames around it, blended)
                    k = bisect.bisect_left(ts, T)
                    if 0 < k < len(own) and ts[k] - ts[k - 1] <= 0.05:
                        w = (T - ts[k - 1]) / (ts[k] - ts[k - 1])
                        a0, a1 = own[k - 1][2], own[k][2]
                        ov = [a0[j] + (a1[j] - a0[j]) * w for j in range(9)]
                        ov[4], ov[5] = (a0[4], a0[5]) if w < 0.5 else (a1[4], a1[5])
                        pairs[(i, n, 'AB'[cg])].append((v, ov, 1))
                    continue
                sec = int(t)
                if sec not in lag_at:
                    fs = [x for x in cop if sec - 0.5 <= x[0] < sec + 1.5]
                    fits = []
                    for step in range(2, 13):
                        lg = step / 60.0
                        d = [math.dist(x[1], o[1]) for x in fs for o in (near(x[0] - lg),) if o is not None]
                        if len(d) >= max(1, len(fs) // 2):
                            fits.append((sum(d) / len(d), lg))
                    lag_at[sec] = min(fits)[1] if fits else None
                lg = lag_at[sec]
                o = near(t - lg) if lg is not None else None
                if o is not None:
                    pairs[(i, n, 'AB'[cg])].append((v, o[2], 0))
    for cg in (0, 1):
        secs = Counter(i for (i, sec), (r, n) in role[cg].items() if r == 'c' and n.startswith('Enemy_Sandworm') and (role[1 - cg].get((i, sec)) or ('',))[0] == 'o')
        for i, k in sorted(secs.items()):
            if k >= BB_SEEN_S and not rows[cg].get(i):
                fail.append(f"Enemy_Sandworm {i} (a copy in {'AB'[cg]}): {k} s with no unit values of its owner's in its record: its sand's wake and ground are not its owner's")
    if not pairs:
        return
    print('The owner-stated unit values on copies, every frame, copy against its owner at the copy\'s lag:')
    for (i, n, g), ps in sorted(pairs.items()):
        k = len(ps)
        off = sum(1 for v, o, _ in ps if abs(v[0] - o[0]) <= BB_PLACE_M) / k
        typ = sum(1 for v, o, _ in ps if v[4] == o[4]) / k
        val = sum(1 for v, o, _ in ps if v[5] == o[5]) / k
        bd = sorted(math.dist(v[6:9], o[6:9]) for v, o, _ in ps)
        base = sum(1 for x in bd if x <= BB_PLACE_M) / k
        print(f'  {n} {i} (a copy in {g}): {k} frames; sand offset within {BB_PLACE_M} m {off:.0%}, the wake\'s type {typ:.0%}, '
              f'its valid flag {val:.0%}, its base place within {BB_PLACE_M} m {base:.0%} (p50 {bd[k // 2]:.2f}, p95 {bd[int(0.95 * (k - 1))]:.2f} m)')
        for how, name in ((1, 'at the instant the copy shows'), (0, 'by the fitted lag (no pose put on it in the last 2 frames, or no instant in the record)')):
            sub = [math.dist(v[6:9], o[6:9]) for v, o, h in ps if h == how]
            if sub and len(sub) < k:
                print(f'    {len(sub)} frames {name}: the base place within {BB_PLACE_M} m {sum(1 for x in sub if x <= BB_PLACE_M) / len(sub):.0%}')
        if k >= 1800 and min(off, typ, val, base) < BB_SHARE:
            fail.append(f'{n} {i} (a copy in {g}): its stated unit values off its owner\'s (sand offset {off:.0%}, wake type {typ:.0%}, valid {val:.0%}, base {base:.0%}, under {BB_SHARE:.0%})')


BB_SEEN_S = 10       # seconds
TAKE_WIN_S = 3.0     # the seconds after a change of owner judged
WARP_STEP_M = 10.0   # a step this long in one frame, in both games together, is a warp, not motion (the take-over step leaves it out)
TAKE_POSE_P95 = 0.3  # the copy's drawn pose in them, p95, metres (history/PLAN.md, the Molduga's c)
TAKE_BACK_M = 1.0    # the old owner's game: its largest step back against its own motion, metres
TAKE_FOLLOW_M = 0.5   # m: a jump of the old owner's view its new owner's own frames made too, from and to within this of its ends


OWN_CLIP_LINE = re.compile(r'coop: en: clip: ([0-9a-f]{16}) [0-9a-f]+ \(run here\): AS_update runs \d+ \(of (\d+) calc entries, (\d+) of the runs ours, '
                           r'(\d+) entries in the reduced body, (\d+) driven through the 0xc4 pause mask\)')


def own_masked_of(d):
    """the seconds a game left an enemy it ran still by its own LOD: its owner's clip line (coop_enemy_copy.c, once a
    second) with the calc entered 30 times or more, none of our updates, and the reduced body or the LOD's thinning mask
    on 90 % of the entries or more (an owner driven for a stand-in near counts its own updates, so a held owner is never
    so). key (16 hex) -> [(PC second, 1 so still or 0 not)] for every owner clip line, stamped by the "coop: clock:"
    lines"""
    out, t = defaultdict(list), None
    for l in log_lines(d):
        m = CLOCK_LINE.search(l)
        if m:
            t = float(m.group(1))
            continue
        m = OWN_CLIP_LINE.search(l)
        if m and t is not None:
            calls, ours, red, maskc = (int(m.group(k)) for k in (2, 3, 4, 5))
            out[m.group(1)].append((t, int(calls >= 30 and not ours and red + maskc >= 0.9 * calls)))
    return out


NODES_LINE = re.compile(r'coop: en: motion: ([0-9a-f]{16}) (\S+): .*?nodes (?:\d+ put on and \d+ back, )?(\d+) paired \((\d+) within half a unit\), .*?largest node error ([\d.]+) units')
NODES_OFF, NODES_SHARE, NODES_S = 5.0, 0.2, 2   # clip units; share of its paired nodes within half a unit; seconds running
NODES_NEAR = 60.0   # m, horizontal: the copy's clip is driven within this of a Link (coop_enemy_copy.c CLIP_NEAR_M, EN_SEEN_M)


def nodes_far(snaps, key, t):
    """where the copy `key` (the motion line's 16 hex) stood in its game's record of the second around t: 0 within
    NODES_NEAR of a Link listed there, 1 listed beyond it from every Link, 2 not in that record at all (past the record's
    120 m); None when the record has no such second. Ids compare as numbers: the record shortens a spawn key to 8 hex
    ("k4dde7269" for the motion line's 000000004dde7269).
    Beyond it each game's own LOD decides whether its clip runs, and the two decide alike only by chance (history/PLAN.md
    O16): the follow session of 2026-12-18 had eight runs of 16 to 100 units, every one 75 to 200 m from both Links, its
    copy in the reduced body and its owner updated each frame or the other way round"""
    s = snaps.get(int(t)) or snaps.get(int(t) - 1)
    if not s:
        return None
    k = int(key, 16)
    ent = next((a for a in s.get('a', []) if re.fullmatch(r'[0-9a-f]+', a['id'][1:]) and int(a['id'][1:], 16) == k), None)
    return 2 if ent is None else 0 if any(hdist(ent['p'], lk) <= NODES_NEAR for lk in s.get('links', [])) else 1


def nodes_off(lines, stood, snaps=None, far_out=None):
    """the enemy copies whose clip nodes stood NODES_OFF units or more off their owner's, at most NODES_SHARE of them within
    half a unit, in NODES_S motion lines running with the copy's game running: [(id, name, seconds, largest error, first at)].
    What a copy's clip arms comes at its nodes' times, whatever its clock says: the Treant_E of build/night-moves/Treant_D
    struck a Link in game B at 201307.33 with its clock its owner's and its nodes 44.5 units behind (history/PLAN.md O16).
    snaps: that game's records by second ({int t: record}); a line of a copy far from every Link then (nodes_far 1 or 2)
    is left out and ends its run, and when off, its id is added to far_out[1] (listed beyond) or far_out[2] (not in the
    record) when given"""
    runs, out, t = {}, {}, None
    for l in lines:
        m = CLOCK_LINE.search(l)
        if m:
            t = float(m.group(1))
            continue
        m = NODES_LINE.search(l)
        if not m or not m.group(2).startswith('Enemy_'):
            continue
        n, w, e = int(m.group(3)), int(m.group(4)), float(m.group(5))
        far = nodes_far(snaps, m.group(1), t) if snaps is not None and t is not None else None
        if far and far_out is not None and n >= 40 and w <= NODES_SHARE * n and e >= NODES_OFF:
            far_out[far].add(m.group(1))
        if far or n < 40 or w > NODES_SHARE * n or e < NODES_OFF or t is None or any(a - 2 <= t <= b + 2 for a, b in stood):
            runs.pop(m.group(1), None)
            continue
        r = runs.setdefault(m.group(1), [0, 0.0, t])
        r[0] += 1
        r[1] = max(r[1], e)
        if r[0] >= NODES_S:
            out[(m.group(1), r[2])] = (m.group(1), m.group(2), r[0], r[1], r[2])
    return list(out.values())


def nodes_judged(args, stood, fail, S=None):
    for g, d in enumerate(args[:2]):
        far = {1: set(), 2: set()}
        bad = nodes_off(log_lines(d), stood[g], {int(s['t']): s for s in S[g]} if S else None, far)
        print(f"Clip nodes in game {'AB'[g]}: {len(bad)} runs of {NODES_S} seconds or more in which an enemy copy's stood {NODES_OFF:.0f} units or more off its owner's"
              f" within {NODES_NEAR:.0f} m of a Link (not counted, off beyond it: {len(far[1])} copies listed farther from every Link, {len(far[2])} not in the record)")
        for i, n, k, e, t in bad:
            fail.append(f"{n} {i} (a copy in {'AB'[g]}): its clip nodes stood up to {e:.1f} units off its owner's for {k} s from {t:.0f}, so what its clip arms comes that far off (history/PLAN.md O16)")


def takeovers_judged(args, SA, SB, FA, FB, fail):
    """every change of owner of every enemy (the seconds' roles), its TAKE_WIN_S after (history/PLAN.md "The take-over resumes
    the owner's step", cause D; judged in every run, cause E):
    - the copy, now in the game that ran the enemy: its drawn pose (the frame rows' probe, TOTK_COOP_EN_TEST_POSE=1)
      against its owner's frames at the instant it shows (the frame line's "x", coop_enemy_pose_shown_at) or, without
      one, at NOMINAL_LAG, p95 over TAKE_POSE_P95 a FAIL;
    - that game's view: its root's largest step against the motion of its 5 frames before, from 1.2 s before the second
      the role changed to 1 s after (the old owner's ease), over TAKE_BACK_M a FAIL; and the
      frames it held (under a fifth of its median step while it had been moving), shown;
    - a stand in the new owner's game: its root moved under 0.2 m and its slot 0 command and clock took 3 values or
      fewer in the TAKE_WIN_S, where in the second before it had moved over 0.2 m or played more (R43): a FAIL, unless
      the new owner's own clip lines in the window (2 or more) all say its game left it still by its own LOD
      (own_masked_of): the game's own LOD after a hand-over, shown, not failed. Its copy moved before only by the copy's
      LOD hold near its own game's Link (coop_enemy_copy.c lod_hold), more than its game alone would; a brain that
      stalls (R43) still runs its clip and is judged (the lead's decision of 2026-11-25: Insect_H 378e9738 in
      build/beh-p4-unarmed-bokoblin, masked by B 27 to 31 m from B's Link, A's 58 m off);
    - the resume's log lines (coop_enemy_copy.c en_take_resume_hook, resume_arm, leap_write), counted; a first pick not
      given its owner's step a FAIL"""
    role = [defaultdict(dict), defaultdict(dict)]
    name = {}
    for g, S in enumerate((SA, SB)):
        for r in S:
            for e in r.get('a', []):
                if 'id' in e:
                    role[g][e['id']][int(r['t'])] = e.get('r')
                    name[e['id']] = e.get('n', '?')
    fr = [defaultdict(list), defaultdict(list)]
    for g, F in enumerate((FA, FB)):
        for r in F:
            xs = {x[0]: x for x in r.get('x', []) if len(x) > 3 and isinstance(x[3], (int, float))}
            for a in r['a']:
                p = a[12] if len(a) > 12 and isinstance(a[12], list) and len(a[12]) > 9 else None
                fr[g][a[0]].append((r['t'], a[1:4], a[8], a[9], p, xs[a[0]][3] if a[0] in xs else -1))
    rows_out, n_ch, bad, n_own_lod, n_frz = [], 0, defaultdict(int), 0, 0
    masked = [own_masked_of(d) for d in args]
    frozen = [frozen_of(d) for d in args]
    present = [present_of(S) for S in (SA, SB)]
    for i in sorted(role[0]):
        secs = sorted(role[0][i])
        chg = [s for p, s in zip(secs, secs[1:]) if role[0][i].get(p) and role[0][i].get(s) and role[0][i][p] != role[0][i][s] and 'o' in (role[0][i][p], role[0][i][s])]
        for n, s0 in enumerate(chg):
            ng = 0 if role[0][i][s0] == 'o' else 1   # (the new owner's game; the copy is now in the other)
            og = 1 - ng
            n_ch += 1
            # (to the next change of owner at most: after it the roles are the other way round; and only the seconds the
            # old owner's game states it a copy)
            end = min(s0 + TAKE_WIN_S, chg[n + 1] if n + 1 < len(chg) else 1e18)
            own = [r for r in fr[ng][i] if s0 - 1 <= r[0] < end]
            ts = [r[0] for r in own]
            dp = []
            for r in fr[og][i]:
                if not (s0 <= r[0] < end) or role[og][i].get(int(r[0])) != 'c' or not r[4] or r[4][9] != 3:
                    continue
                if len(r[4]) > 13 and r[4][13] != 1:   # (a frame of a copy by its own probe: a stream pose put on it this frame; the seconds' role is coarser)
                    continue
                at = r[5] if r[5] > 0 else r[0] - NOMINAL_LAG
                k = bisect.bisect_left(ts, at)
                if r[5] > 0 and 0 < k < len(own) and ts[k] - ts[k - 1] <= 0.05 and own[k][4] and own[k - 1][4]:
                    w = (at - ts[k - 1]) / (ts[k] - ts[k - 1])
                    ob = [own[k - 1][4][j] + (own[k][4][j] - own[k - 1][4][j]) * w for j in range(9)]
                else:
                    q = min((x for x in (k - 1, k) if 0 <= x < len(own)), key=lambda x: abs(ts[x] - at), default=None)
                    if q is None or abs(ts[q] - at) > 0.02 or not own[q][4]:
                        continue
                    ob = own[q][4]
                dp.append(max(math.dist(r[4][j:j + 3], ob[j:j + 3]) for j in (0, 3, 6)))
            dp.sort()
            p95 = pct(dp, 0.95) if len(dp) >= 30 else None
            view = [r for r in fr[og][i] if s0 - 1.2 <= r[0] < s0 + 1.0]
            # (a warp's frames left out: a step of WARP_STEP_M or more in one frame in both games, the old owner's view
            # and the new owner's own frames within 0.15 s of each other. A Yiga's warp stands the actor one frame each
            # at three or four spots 15 to 25 m apart before it lands, in the owner's game and its copy's alike, and
            # those hops read as "the old owner's view back 25-42 m" at each of its hand-overs in the tester's play of
            # 2026-11-22, session 20261122-175834; research notes coverage\play-1809-ambush-read.md, section 4)
            nw = fr[ng][i]
            big_new = [b[0] for a, b in zip(nw, nw[1:]) if s0 - 1.4 <= b[0] < s0 + 1.2 and math.dist(a[1], b[1]) >= WARP_STEP_M]
            warp = set(k for k in range(1, len(view)) if math.dist(view[k][1], view[k - 1][1]) >= WARP_STEP_M
                       and any(abs(view[k][0] - t) < 0.15 for t in big_new))
            # (the old owner's view's jumps: a frame's step over TAKE_BACK_M that its new owner's own enemy did not make.
            # A view that follows its new owner's motion, a copy's lag behind it, passes: the new owner's own frames hold
            # that move, from within TAKE_FOLLOW_M of where the view stepped from to within it of where it landed, from
            # 0.5 s before the step to 0.3 s after (a copy's lag either way). Anything else is a jump to a place the
            # enemy never went that way: to the new owner's stale start, the old owner's own run cut short (night-moves,
            # a Lynel at 13 m/s: B's view 1.30 m back onto A's start, 5 frames of its own motion behind), or a still
            # enemy put 1.2 m off. Against the step's heading before it, as this was until c1c53660c, a still view's
            # nudge made a following step read as back (beh-night-golem-arm-bomb, the arm's flight) and a move begun in
            # the last frames or a slow walker was never read: the lead's review of c1c53660c)
            back, held = 0.0, 0
            for k in range(1, len(view)):
                if k in warp:
                    continue
                st = [view[k][1][x] - view[k - 1][1][x] for x in range(3)]
                sn = math.sqrt(sum(x * x for x in st))
                if sn > TAKE_BACK_M:
                    t = view[k][0]
                    near = [r for r in nw if t - 0.5 <= r[0] <= t + 0.3]
                    follows = any(math.dist(near[a][1], view[k - 1][1]) <= TAKE_FOLLOW_M and any(math.dist(near[b][1], view[k][1]) <= TAKE_FOLLOW_M for b in range(a + 1, len(near)))
                                  for a in range(len(near)))
                    if not follows:
                        back = max(back, sn)
                if k >= 11:
                    med = sorted(math.dist(view[j][1], view[j - 1][1]) for j in range(k - 10, k))[5]
                    if med > 0.05 and sn < 0.2 * med:
                        held += 1
            before = [r for r in fr[ng][i] if s0 - 1 <= r[0] < s0]
            after = [r for r in fr[ng][i] if s0 <= r[0] < end]
            # (its frames frozen by an element in its new owner's game: a stand with 30 frames or fewer outside such a
            # freeze is the game's own freeze, shown, not counted. The survey of 2026-12-18, Chuchu: B took a
            # Zonau_Golem_Dark over at 6979.4 that ice had frozen in both games since 6954.4 and B thawed at 6984.4,
            # and it "stood" 3 s at one clip moment)
            fz = frozen_for(frozen[ng], i, name.get(i, '?'), present[ng])
            n_fz = sum(1 for r in after if any(t0 <= r[0] <= t1 for t0, t1 in fz))
            moved_b = math.dist(before[0][1], before[-1][1]) if len(before) > 1 else 0
            played_b = len(set((r[2], round(r[3], 1)) for r in before)) > 3
            moved_a = max((math.dist(after[0][1], r[1]) for r in after), default=0)
            clk_a = len(set((r[2], round(r[3], 1)) for r in after))
            stand = (moved_b > 0.2 or played_b) and moved_a < 0.2 and clk_a <= 3 and len(after) > 30 and end - s0 >= TAKE_WIN_S
            nm = f'{name.get(i, "?")} {i} at {s0 % 1000} (its new owner {"AB"[ng]})'
            rows_out.append(f'  {nm}: drawn pose p95 {p95:.3f} m over {len(dp)} frames' if p95 is not None else f'  {nm}: drawn pose not judged ({len(dp)} frames)')
            rows_out[-1] += f'; the old owner\'s view jumped {back:.2f} m off its new owner\'s motion, held {held} frames; {"STANDS" if stand else "goes on"} (moved {moved_a:.1f} m, {clk_a} clip moments)'
            if p95 is not None and p95 > TAKE_POSE_P95:
                bad['pose'] += 1
                fail.append(f'{nm}: the copy\'s drawn pose p95 {p95:.2f} m in the {TAKE_WIN_S:g} s after a change of owner, over {TAKE_POSE_P95}')
            if back > TAKE_BACK_M:
                bad['back'] += 1
                fail.append(f'{nm}: the old owner\'s view stepped back {back:.2f} m at a change of owner (a jump its new owner\'s enemy did not make), over {TAKE_BACK_M}')
            own_lod = None
            if stand:   # (its new owner's own LOD: its owner clip lines in the window, two or more, every one still)
                ln = [v for t, v in masked[ng].get(i[1:], []) if s0 <= t < end + 1]
                own_lod = len(ln) >= 2 and all(ln)
            if stand and own_lod:
                n_own_lod += 1
                rows_out[-1] += "; its new owner's game leaves it still by its own LOD (the copy's hold moved it before): not counted"
            elif stand and len(after) - n_fz <= 30:
                n_frz += 1
                rows_out[-1] += f"; frozen by an element in its new owner's game {n_fz} of its {len(after)} frames: not counted"
            elif stand:
                bad['stand'] += 1
                fail.append(f'{nm}: it stands after a change of owner (moved {moved_a:.2f} m, its clip at {clk_a} moments in {TAKE_WIN_S:g} s)')
    if not n_ch:
        return
    print(f'Changes of owner, each one\'s {TAKE_WIN_S:g} s after (the copy\'s drawn pose, the old owner\'s view, a stand): {n_ch}'
          + (f'; {n_own_lod} stands by the new owner\'s own LOD, not counted' if n_own_lod else '')
          + (f'; {n_frz} stands frozen by an element, not counted' if n_frz else ''))
    for ln in rows_out[:60]:
        print(ln)
    for g, d in enumerate(args):
        c = defaultdict(int)
        for ln in log_lines(d):
            if 'coop: en: resume:' not in ln:
                continue
            k = ('first pick given its owner\'s step' if 'first pick' in ln and "its owner's step" in ln and 'NOT' not in ln else
                 'first pick NOT given it' if 'NOT its owner' in ln else 'nothing to resume' if 'nothing to resume' in ln else
                 'expired, its brain on another verb' if 'resume expired' in ln else
                 'the controller written after the first tick' if 'after its first tick' in ln else 'other')
            c[k] += 1
        if c:
            print(f'  the resume in {"AB"[g]}: ' + ', '.join(f'{k} {v}' for k, v in sorted(c.items())))
            if c.get('first pick NOT given it'):
                fail.append(f'game {"AB"[g]}: {c["first pick NOT given it"]} first picks after a take-over not given the owner\'s step')


DEATH_POSE_P95 = 0.3     # the copy's drawn bones through a death, in world places, p95 metres (history/PLAN.md, the constructs' deaths)
DEATH_RUN_M = 1.0        # a stretch of frames over this far apart...
DEATH_RUN_S = 0.25       # ...longer than this is a FAIL
DEATH_VANISH_S = 0.5     # the copy's last frame this near its owner's


def rot_of_quat(q):
    """the rows of the rotation of a record's quaternion (x, y, z, w), as runtime/coop_math.h coop_rot_of_quat makes them"""
    x, y, z, w = q
    return ((1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)),
            (2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)),
            (2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)))


def probe_world(pos, quat, p):
    """the probe's three bones from the actor's place, turned into world axes: the probe holds each from bone 0 in the
    actor's root frame (coop_enemy_pose.c pose_probe_impl: R^T d, R the actor's rows), and bone 0 from its model's
    place at its 17th to 19th values; so a bone lies at the actor's place plus R times (bone 0's offset plus the
    bone's). pos None: the offsets alone, the actor's place left to the root's checks"""
    R = rot_of_quat(quat)
    b0 = p[16:19] if len(p) >= 19 else (0, 0, 0)
    out = []
    for k in (0, 3, 6):
        v = [b0[j] + p[k + j] for j in range(3)]
        out.append(tuple((pos[i] if pos else 0) + sum(R[i][j] * v[j] for j in range(3)) for i in range(3)))
    return out


def life_end(rows, t0):
    """the last frame row of one life of an actor from t0 on: the rows stop at a gap of over a second (its removal,
    or the range of the frame rows; an enemy back after a reload is another life)"""
    last = None
    for x in rows:
        if x[0] < t0:
            continue
        if last is not None and x[0] - last > 1.0:
            break
        last = x[0]
    return last


def deaths_judged(SA, SB, FA, FB, fail):
    """the copy's drawn pose through every death of an enemy one game ran and the other showed as its copy (history/PLAN.md "The
    tester's construct deaths"): from the owner's last second alive (its seconds' life over 0, then 0) to the last frame
    of either game, each copy frame drawn there (the probe's view 3) against its owner's at the moment the copy shows
    (the frame line's "x", or the copy's own delay before the death, or NOMINAL_LAG), its owner's two frames around that
    moment blended. The three probe bones from each game's own actor place, turned into world axes by each frame's own
    actor turn (a root-frame offset of a dying enemy's pieces swings metres as its actor turns while the pieces lie
    still), the largest of the three: p95 over DEATH_POSE_P95, or a stretch over DEATH_RUN_M longer than DEATH_RUN_S, a
    FAIL. The actors' places are left to "pos" and the frame rows' error; their gap at the same moments is printed. Not
    conditioned on a stream put: a death drawn by the copy's own clip is judged as one drawn by the stream. And the
    copy's last frame within DEATH_VANISH_S of its owner's (both games within 40 m of a Link, the frame rows' range)."""
    role = [defaultdict(dict), defaultdict(dict)]
    hp = [defaultdict(dict), defaultdict(dict)]
    name = {}
    for g, S in enumerate((SA, SB)):
        for r in S:
            for e in r.get('a', []):
                if 'id' in e:
                    role[g][e['id']][int(r['t'])] = e.get('r')
                    if isinstance(e.get('hp'), (int, float)):
                        hp[g][e['id']][int(r['t'])] = e['hp']
                    name[e['id']] = e.get('n', '?')
    fr = [defaultdict(list), defaultdict(list)]
    for g, F in enumerate((FA, FB)):
        for r in F:
            xs = {x[0]: x for x in r.get('x', []) if len(x) > 3 and isinstance(x[3], (int, float))}
            for a in r['a']:
                p = a[12] if len(a) > 12 and isinstance(a[12], list) and len(a[12]) >= 19 else None
                fr[g][a[0]].append((r['t'], a[1:4], a[4:8], a[8], a[9], p, xs[a[0]][3] if a[0] in xs else -1))
    rows, n = [], 0
    for og in (0, 1):
        cg = 1 - og
        for i, secs in hp[og].items():
            ss = sorted(secs)
            for s0, s1 in zip(ss, ss[1:]):
                if not (secs[s0] > 0 and secs[s1] <= 0 and role[og][i].get(s0) == 'o' and role[og][i].get(s1) == 'o'):
                    continue
                own = [x for x in fr[og][i] if x[0] >= s0 and x[5]]
                cop = [x for x in fr[cg][i] if x[0] >= s0 and x[5] and role[cg][i].get(int(x[0])) in ('c', None)]
                if len(own) < 10 or len(cop) < 10:
                    continue
                n += 1
                end_o, end_c = life_end(fr[og][i], s0), life_end(fr[cg][i], s0)
                if end_o is None or end_c is None:
                    continue
                ts = [x[0] for x in own]
                before = sorted(x[0] - x[6] for x in fr[cg][i] if s0 - 3 <= x[0] < s0 and 0 < x[6] < x[0])
                lag = before[len(before) // 2] if before else NOMINAL_LAG + NET_ADDED_S
                gaps, roots = [], []   # (t, gap, streamed) per copy frame judged; and the actors' places apart then
                for x in cop:
                    if x[5][9] != 3 or x[0] > min(end_o, end_c):
                        continue
                    at = x[6] if x[6] > 0 else x[0] - lag
                    k = bisect.bisect_left(ts, at)
                    if 0 < k < len(own) and ts[k] - ts[k - 1] <= 0.05:
                        o0, o1 = own[k - 1], own[k]
                        if o0[5][9] not in (1, 3) or o1[5][9] not in (1, 3):
                            continue
                        w = (at - ts[k - 1]) / (ts[k] - ts[k - 1])
                        w0, w1 = probe_world(None, o0[2], o0[5]), probe_world(None, o1[2], o1[5])
                        ob = [tuple(w0[b][j] + (w1[b][j] - w0[b][j]) * w for j in range(3)) for b in range(3)]
                        op = [o0[1][j] + (o1[1][j] - o0[1][j]) * w for j in range(3)]
                    else:
                        q = min((y for y in (k - 1, k) if 0 <= y < len(own)), key=lambda y: abs(ts[y] - at), default=None)
                        if q is None or abs(ts[q] - at) > 0.02 or own[q][5][9] not in (1, 3):
                            continue
                        ob, op = probe_world(None, own[q][2], own[q][5]), own[q][1]
                    cb = probe_world(None, x[2], x[5])
                    roots.append(math.dist(x[1], op))
                    gaps.append((x[0], max(math.dist(cb[b], ob[b]) for b in range(3)), len(x[5]) > 13 and 1 <= x[5][13] <= 2))
                run, longest, t_run = None, 0.0, None
                for t, d, _ in gaps:
                    if d > DEATH_RUN_M:
                        if run is None: run = t
                        if t - run > longest: longest, t_run = t - run, run
                    else:
                        run = None
                ds = sorted(d for _, d, _ in gaps)
                roots.sort()
                p95 = pct(ds, 0.95) if len(ds) >= 30 else None
                nm = f'{name.get(i, "?")} {i} (run by {"AB"[og]}), its death at {s1 % 1000}'
                vanish = end_c - end_o
                # (the owner's bones at its frame line against where they stood at the stream's sample after its own model
                # phase, the probe's 23rd value since 2026-11-22: a stage writing them after the sample; history/PLAN.md, the measure's b)
                aft = sorted(x[5][22] for x in own if len(x[5]) > 23 and x[5][22] >= 0)
                rows.append(f'  {nm}: {len(ds)} copy frames, {sum(1 for g in gaps if g[2])} of them streamed; '
                            + (f'bones p50 {pct(ds, 0.5):.3f} p95 {p95:.3f} max {ds[-1]:.2f} m, ' if p95 is not None else 'not judged (under 30 frames), ')
                            + f'longest stretch over {DEATH_RUN_M:g} m {longest:.2f} s' + (f' (from {t_run % 1000:.2f})' if t_run else '')
                            + (f"; the actors' places apart then p95 {pct(roots, 0.95):.2f} m" if roots else '')
                            + f'; the copy\'s last frame {vanish:+.2f} s after its owner\'s'
                            + (f'; the owner\'s bones from its sample to its frame line p95 {pct(aft, 0.95):.3f} max {aft[-1]:.3f} m over {len(aft)} frames' if aft else ''))
                if p95 is not None and p95 > DEATH_POSE_P95:
                    fail.append(f'{nm}: the copy\'s drawn bones through the death p95 {p95:.2f} m, over {DEATH_POSE_P95}')
                if longest > DEATH_RUN_S:
                    fail.append(f'{nm}: the copy\'s drawn bones over {DEATH_RUN_M:g} m from its owner\'s for {longest:.2f} s running, over {DEATH_RUN_S}')
                if abs(vanish) > DEATH_VANISH_S:
                    fail.append(f'{nm}: the copy gone {vanish:+.2f} s after its owner, over {DEATH_VANISH_S}')
    if n:
        print(f'Deaths, the copy\'s drawn bones in world places from its owner\'s last second alive to its removal: {n}')
        for ln in rows[:60]:
            print(ln)


HELD_M = 1.0        # a held projectile in the copy's game this near its owner's (the Mucktorok's shark at its Root)
HELD_SHARE = 0.95   # of the seconds the owner held one, the share the copy's game must match
HELD_RUN_S = 2      # seconds running without, a FAIL
HELD_MIN_S = 10     # the share is judged only over this many seconds or more: a rock held 1 or 2 s, sampled once a second at the copy's lag, cannot give one


NOCK_LATE_S = TARGET['lag_ms'] / 1000.0 + 0.1   # a copy's prepare at most this long after its owner's (docstring below)
NOCK_SLACK_S = 0.05   # a log line's stamp against a sample's: a prepare stamped 1 ms after the sample that shows its arrow, or 1 ms before one that does not yet (build/night-moves/Bokoblin_Bone 954, beh-night-bokoblin-swap-nearer 443 and 456)
LOG_PC = re.compile(r'en: pos: (\d{12,}) |\bpc (\d+\.\d+)')   # (a log line's PC time: an "en: pos:" line's nanoseconds, any "pc T")
PREP_OWN = re.compile(r'shot: \S+ ([0-9a-f]{16}) prepares its projectile ([0-9a-f]+)/\d+ \(shooter \d+, number (\d+), pc ([\d.]+)')
PREP_COPY = re.compile(r"shot: the copy \S+ prepares its projectile \S+ as its owner's did: made \(.*?enemy ([0-9a-f]{16}), number (\d+), pc ([\d.]+)\)")


def held_judged(SA, SB, fail, stood=None, logs=None):
    """the model's enabled flag ("me", +0x9c, OneShotSetOnlyModelVisible) and the projectiles an enemy's Shooter holds
    ("pj": name, record state 1 prepared or 2 shot, place, hidden mask), every second both games list an enemy one runs
    and the other shows (history/PLAN.md "The tester's Mucktorok": its shark is a projectile held at its Root). A second matches
    when the copy's flag is its owner's and every projectile its owner holds (state 1) is held in the copy's game by the
    same name, within HELD_M and with the same hidden mask. Of the seconds with something to compare, under HELD_SHARE
    matching, or HELD_RUN_S seconds running unmatched, a FAIL. Records before 2026-11-22 have neither field.
    A projectile's hidden mask in "pj" is its model's raw +0x9d byte, while a projectile is hidden by its mask or by its
    drawn bit: an AI hides it by the bit alone (OneShotModelSetVisible), and so does its copy (coop_enemy_copy.c "The AI's
    hide"; in records before 2026-11-29 by the mask). So where both games have the
    projectile's own row that second (by name, within HELD_M of the place "pj" gives), the two are compared by whether
    each is drawn, as the drawn rows judge it: its "hide" (coop_check.c snap_actor: the raw mask, with bit 0 for its
    owner's AI hide) 0 and its drawn bit "vis" 1. Without both rows, by the mask, the owner's with its AI's hide when its
    row is there. A Talus's held arms, not drawn in either game, read unmatched in 14 of 15 s before (build/beh-t2b-arm-
    bomb-far in the step2-refusals worktree: the owner's mask 00 with its drawn bit off, the copy's 01).
    A nock at the copy's lag: the two games' seconds are sampled at one PC moment, within 10 ms, and the copy runs its lag
    behind, so the owner can hold an arrow it has just prepared (its nock) while the copy, between its own shot and its
    nock, holds none of that name yet: every unmatched second of the Guard Bokoblins in build/beh-night-bokoblin-swap-
    nearer and build/night-moves/Bokoblin_Bone (86 to 94 %) was one, the copy's arrow 0.01 m from its owner's the next
    second. Each nock is in both logs with its PC time and the owner's shot number ("shot: ... prepares its projectile
    ... number N, pc T" by the owner, "shot: the copy ... prepares its projectile ... as its owner's did: made (... enemy
    E, number N, pc T)" by the copy: coop_enemy_shot.c), so such a second is the copy's lag, counted apart ("nocked at
    its lag"), only when the owner prepared one of that enemy since its sample the second before, the copy's prepare of
    that number came after the copy's own sample this second (NOCK_SLACK_S either way), and the copy's prepare was at most NOCK_LATE_S after its
    owner's (TARGET's lag and one state interval). One later than that, or with no copy prepare, is a miss; and the
    other projectiles held that second are still judged (the lead's review of 40fc3a7bc). The nock must be of p's own
    projectile: a prepare names its projectile by a hash, each hash's name taken from the owner's sample after it (the
    names newly held then, by vote), so an arrow's nock never excuses a bomb or a rock the copy never got; and the copy's
    prepare is the first of that number after its owner's, a number being its owner's shot count, which starts again with
    a new owner. Missing evidence of a nock never excuses a missing projectile (the lead's third review: a copy game that
    never prepares is the very failure under test, and 12 of build/night-moves' A logs have no prepare line at all): with
    no matching on-time prepare the second is a miss, as before the nock rule, a game's log absent included. The one
    second left unjudged is one past the end of a game's totk.log itself (cut short: its last timed line, an "en: pos:"
    line's PC nanoseconds or any line's "pc T", over a second before that game's sample), counted apart ("not judged:
    past the end of game X's log"), out of the share and neither a match nor a break in a run of misses.
    A second in which either game's world stood (stood: stood_of per game) is not judged, as the frame judges leave a
    copy out then: a copy in a game that sits in its menu shows nothing of its owner's newer states (that record's
    second 84, game A in its menu while its owner's Talus threw both right arms)."""
    stands = [iv for g in (stood or ()) for iv in g]
    prep_own, prep_copy = [defaultdict(list), defaultdict(list)], [defaultdict(lambda: defaultdict(list)), defaultdict(lambda: defaultdict(list))]
    log_end = [None, None]   # (game -> the PC time of its log's last timed line (LOG_PC), None with no log or none timed)
    for g, L in enumerate((logs or ())[:2]):   # (each game's nocks: an enemy's prepares, its own and its copies', docstring)
        for l in L:
            m = LOG_PC.search(l)
            if m:
                t = int(m.group(1)) / 1e9 if m.group(1) else float(m.group(2))
                log_end[g] = t if log_end[g] is None else max(log_end[g], t)
            m = PREP_OWN.search(l)
            if m:
                prep_own[g][m.group(1)].append((float(m.group(4)), int(m.group(3)), m.group(2)))
                continue
            m = PREP_COPY.search(l)
            if m:
                prep_copy[g][m.group(1)][int(m.group(2))].append(float(m.group(3)))
    snap_t = [defaultdict(dict), defaultdict(dict)]   # (game, id, second) -> the sample's PC time
    snap = [defaultdict(dict), defaultdict(dict)]
    rows_at = [defaultdict(list), defaultdict(list)]   # (game, second) -> (name, place, hide) of every actor row
    name = {}
    for g, S in enumerate((SA, SB)):
        for r in S:
            for e in r.get('a', []):
                if 'id' in e:
                    snap[g][e['id']][int(r['t'])] = e
                    snap_t[g][e['id']][int(r['t'])] = r['t']
                    name[e['id']] = e.get('n', '?')
                    if 'hide' in e and 'vis' in e and 'p' in e:
                        rows_at[g][int(r['t'])].append((e.get('n'), e['p'], e['hide'], e['vis']))

    def own_row(g, sec, p):
        """(hide, vis) of held projectile p's own row in game g that second (above), or None"""
        best = None
        for n, pl, h, v in rows_at[g].get(sec, ()):
            if n == p[0]:
                d = math.dist(pl[:3], p[2:5])
                if d <= HELD_M and (best is None or d < best[0]):
                    best = (d, h, v)
        return best[1:] if best else None

    def same_hide(og, sec, p, q):
        """whether the copy's held q is hidden as its owner's p is (above)"""
        ro, rc = own_row(og, sec, p), own_row(1 - og, sec, q)
        if ro and rc:
            return (ro[0] == 0 and ro[1] == 1) == (rc[0] == 0 and rc[1] == 1)
        return q[5] == p[5] or bool(ro) and q[5] == p[5] | (ro[0] & 1)   # (the second: a record before 2026-11-29)
    # (each prepared projectile's hash to its name: the names its owner holds newly (state 1) in its first sample after
    # the prepare, against the sample before, by vote over the record)
    votes = defaultdict(lambda: defaultdict(int))
    for g in (0, 1):
        for e16, L in prep_own[g].items():
            ids = [k for k in snap[g] if k[-16:] == e16]
            for t, n, h in L:
                for k in ids:
                    secs = sorted(x for x, tt in snap_t[g][k].items() if tt >= t - NOCK_SLACK_S)
                    if not secs or secs[0] - 1 not in snap[g][k]:
                        continue
                    now_, was = snap[g][k][secs[0]], snap[g][k][secs[0] - 1]
                    for q in now_.get('pj', []):
                        if q[1] == 1 and not any(r[0] == q[0] and r[1] == 1 for r in was.get('pj', [])):
                            votes[h][q[0]] += 1
    pname = {h: max(v, key=v.get) for h, v in votes.items() if v}
    rows = []
    for i in sorted(set(snap[0]) & set(snap[1])):
        n_me = bad_me = n_pj = bad_pj = off_pj = n_st = nocks = late = 0
        nolog = defaultdict(int)   # (game letter -> seconds not judged: past the end of its log, docstring)
        run = longest = prun = plong = 0
        ex = []

        eid = i[-16:]

        def nock_of(og, sec):
            """the owner's prepares of this enemy since its sample the second before, up to this one: [(pc, number, hash)]"""
            t1, t0 = snap_t[og][i].get(sec), snap_t[og][i].get(sec - 1, (snap_t[og][i].get(sec) or 0) - 1)
            return [x for x in prep_own[og].get(eid, ()) if t1 is not None and t0 + NOCK_SLACK_S < x[0] <= t1 + NOCK_SLACK_S]

        def nocked_late(og, sec, p, nk):
            """the docstring's nock at the copy's lag: a nock of p's own projectile, the copy holding none of p's name,
            its first prepare of that number after its owner's coming after its own sample and within NOCK_LATE_S"""
            if any(q[0] == p[0] and q[1] == 1 for q in snap[1 - og][i][sec].get('pj', [])):
                return False
            tc = snap_t[1 - og][i].get(sec)
            for t, n, h in nk:
                if pname.get(h) != p[0]:
                    continue
                cps = [x for x in prep_copy[1 - og].get(eid, {}).get(n, ()) if x >= t - NOCK_SLACK_S]
                cp = min(cps) if cps else None
                if cp is not None and tc is not None and cp > tc - NOCK_SLACK_S and cp - t <= NOCK_LATE_S:
                    return True
            return False

        def unlogged(og, sec):
            """the game letter whose totk.log ends over a second before its sample this second (cut short), None when
            both logs reach it; a game without a log, or with no timed line, is no excuse (docstring)"""
            for g in (og, 1 - og):
                if log_end[g] is not None and (snap_t[g][i].get(sec) or 0) > log_end[g] + 1:
                    return 'AB'[g]
            return None
        for sec in sorted(set(snap[0][i]) & set(snap[1][i])):
            a, b = snap[0][i][sec], snap[1][i][sec]
            if a.get('r') == 'o' and b.get('r') == 'c': o, c, og = a, b, 0
            elif b.get('r') == 'o' and a.get('r') == 'c': o, c, og = b, a, 1
            else: continue
            if any(a0 <= sec + 1 and a1 >= sec for a0, a1 in stands):
                n_st += 1
                continue
            bad = off = False
            if 'me' in o and 'me' in c:
                n_me += 1
                if o['me'] != c['me']:
                    bad_me += 1; bad = True
            held = [p for p in o.get('pj', []) if p[1] == 1]
            if held:
                n_pj += 1
                nk = nock_of(og, sec)
                nocks += bool(nk)
                was_late = unjudged = False
                for p in held:
                    same = [q for q in c.get('pj', []) if q[0] == p[0] and q[1] == 1 and same_hide(og, sec, p, q)]
                    if not same and nk and nocked_late(og, sec, p, nk):
                        was_late = True   # (and the second's other held projectiles still judged)
                        continue
                    ul = None if same else unlogged(og, sec)
                    if ul:   # (the logs cannot tell a nock here: docstring)
                        nolog[ul] += 1
                        unjudged = True
                        continue
                    if not same:
                        bad_pj += 1; bad = True
                        if len(ex) < 3: ex.append(f'{sec % 1000}: {p[0]}')
                        break
                    # (held by the same name, state and hidden mask but farther than HELD_M: the copy's hand 50 to 100 ms
                    # behind its owner's in a wind-up or throw, which a once-a-second record cannot pair at the copy's
                    # lag. Left out of the share; a FAIL only when it runs over HELD_RUN_S. The survey's camp Bokoblins'
                    # rocks, 1.2 m apart for 1 to 2 sampled seconds, never longer: perf-camp10, parts-builder's reading)
                    if not any(math.dist(q[2:5], p[2:5]) <= HELD_M for q in same):
                        off = True
                if unjudged and not bad:   # (out of the share, and no break in a run: docstring)
                    n_pj -= 1
                    continue
                if off and not bad: off_pj += 1
                if was_late and not bad: late += 1
            run = run + 1 if bad else 0
            longest = max(longest, run)
            prun = prun + 1 if (bad or off) else 0
            plong = max(plong, prun)
        if not n_me and not n_pj:
            continue
        nm = f'{name.get(i, "?")} {i}'
        rows.append(f'  {nm}: model enabled differed {bad_me} of {n_me} s; a held projectile missing or differently hidden {bad_pj} of {n_pj} s'
                    + (f' (e.g. {", ".join(ex)})' if ex else '')
                    + (f'; nocked at its lag {late} of {nocks} nock seconds (not counted: its prepare within {NOCK_LATE_S:.1f} s of its owner\'s, both logs)' if late else '')
                    + ''.join(f"; {v} s not judged: past the end of game {g}'s log" for g, v in sorted(nolog.items()))
                    + f'; held over {HELD_M} m off {off_pj} s (its lag, not counted); longest run {longest} s, with the off ones {plong} s'
                    + (f'; {n_st} s not judged (a game stood)' if n_st else '')
                    + ('' if not n_pj else f'; held share not judged (under {HELD_MIN_S} s held)' if n_pj < HELD_MIN_S else f'; held share {100 * (1 - bad_pj / n_pj):.0f} %'))
        for k, (nb, nn) in (('model enabled', (bad_me, n_me)), ('held projectiles', (bad_pj, n_pj))):
            if nn >= HELD_MIN_S and 1 - nb / nn < HELD_SHARE:
                fail.append(f'{nm}: its {k} matched in {100 * (1 - nb / nn):.0f} % of {nn} s, under {100 * HELD_SHARE:.0f} %')
        if longest > HELD_RUN_S:
            fail.append(f'{nm}: its model enabled flag or held projectiles unmatched {longest} s running, over {HELD_RUN_S}')
        elif plong > HELD_RUN_S:
            fail.append(f"{nm}: a held projectile over {HELD_M} m from its owner's {plong} s running, over {HELD_RUN_S}")
    if rows:
        print(f'Held projectiles and the model\'s enabled flag, the copy against its owner each second: {len(rows)} enemies')
        for ln in rows[:60]:
            print(ln)


def keys_judged(args):
    """A stated key's test (coop_enemy_copy.c kc_note: the bound keys and the animation floats): per game and key, the
    copy's own value before the write against its owner's stated one, summed over the run's once-a-second lines. With
    TOTK_COOP_EN_TEST_KEYS_NOWRITE=1 nothing is written: a key whose copy never differs has no fault. Written, a key
    that differs again after this game's write with its owner's unchanged is written back by something on the copy.
    Information, not a FAIL."""
    per = defaultdict(lambda: [0, 0, 0, None])
    for g, d in enumerate(args):
        for l in log_lines(d):
            m = KEY_LINE.search(l)
            if m:
                r = per[("AB"[g], m.group(1).rstrip('_0123456789'), m.group(3))]
                r[0] += int(m.group(4)); r[1] += int(m.group(5)); r[2] += int(m.group(6)); r[3] = m.group(9)
    if not per:
        return
    print('Stated keys on copies (the copy\'s own value before the write against its owner\'s, every frame):')
    for (g, nm, key), (n, dd, back, how) in sorted(per.items()):
        print(f'  game {g} {nm} {key} ({how}): {n} frames, {dd} not its owner\'s ({100.0 * dd / n if n else 0:.0f} %), {back} of them after this game\'s write with its owner\'s unchanged')


def riders_judged(args, names, fail):
    """An enemy standing on another enemy (a fort Talus's lookout Bokoblins; research enemy/gaps/R48): each game logs
    once a second the rider's place in the frame of the platform body it stands on, the owner's game from its contact,
    the copy's where its copy stands on its own copy of that body. Paired by rider and second (the "coop: clock:" lines),
    while the rider stands on its deck (its owner's place there within 0.2 m of the seconds either side, the same owner);
    two seconds running more than RIDER_M apart is a FAIL: the rider floats or sinks on the copy's deck. Returns the
    count."""
    rows = [defaultdict(dict), defaultdict(dict)]   # role 0 owner, 1 copy: id -> {second: (plat, k, xyz)}
    rag_s = defaultdict(set)   # rider id -> seconds either game's owner had it in a ragdoll (off its deck: not a rider's)
    for g, d in enumerate(args):
        t, in_rag = None, {}
        for l in log_lines(d):
            m = CLOCK_LINE.search(l)
            if m:
                t = float(m.group(1))
                for k_ in in_rag:
                    rag_s[k_].add(int(t))
                continue
            m = RAG_GONE.search(l)   # (a game logs its ragdoll changes only while it runs the enemy)
            if m:
                in_rag.pop(m.group(1), None)
                continue
            m = RAG_LINE.search(l)
            if m and t is not None:
                if m.group(2) != '0':
                    in_rag[m.group(1)] = 1
                    rag_s[m.group(1)].add(int(t))
                else:
                    in_rag.pop(m.group(1), None)
                    rag_s[m.group(1)].add(int(t))
                continue
            m = RIDER_LINE.search(l)
            if m and t is not None:
                rows[1 if m.group(3) == 'copy' else 0][m.group(2)][int(t)] = (m.group(4), m.group(5), tuple(float(m.group(q)) for q in (6, 7, 8)), m.group(1), "AB"[g])
    n = 0
    print(f'Riders on another enemy (the rider\'s place in its platform body\'s frame, the copy against its owner, within {RIDER_M} m):')
    seen = False
    for k in sorted(rows[0]):
        run = worst = 0
        dmax, pairs, last_s, over = 0.0, 0, None, []
        own_s = rows[0][k]
        for s, (plat, bk, p, nm, g) in sorted(own_s.items()):
            # (a rider standing on its deck only: each game logs its line once a second at its own moment, so a walking
            # rider's two lines are up to a second apart, and a second either side of an owner change is the hand-over's
            # own; in the first fort repro such pairs read up to 8.65 m while standing riders agreed within cm)
            pr, nx = own_s.get(s - 1), own_s.get(s + 1)
            if not pr or not nx or pr[4] != g or nx[4] != g or dist(pr[2], p) > 0.2 or dist(nx[2], p) > 0.2:
                continue
            if any(t_ in rag_s.get(k, ()) for t_ in (s - 1, s, s + 1, s + 2)):
                continue   # (in a ragdoll, or a second either side of one: off its deck, its place is its bones')
            c = rows[1][k].get(s) or rows[1][k].get(s + 1)
            if not c or c[0] != plat or c[1] != bk:
                continue
            pairs += 1
            # (against the nearest of the owner's three lines around it: the two games log at their own moments in the
            # second and the copy runs its owner's states late, so the copy's line may show what the owner's line of the
            # second before showed; a standing rider bobs up to 0.2 m, and in the fort repro of 2026-11-20 a 0.18 m bob
            # read one second late in the copy came as 0.20 m against the same second's owner line)
            dd = min(dist(q[2], c[2]) for q in (pr, own_s[s], nx))
            dmax = max(dmax, dd)
            run = (run if s - 1 == last_s else 0) + 1 if dd > RIDER_M else 0   # (seconds running: adjacent seconds only)
            last_s = s
            if dd > RIDER_M:
                over.append(f'{s % 1000}: {dd:.2f}')
            worst = max(worst, run)
        if not pairs:
            continue
        seen = True
        nm = next(iter(rows[0][k].values()))[3]
        bad = worst >= 2
        n += bad
        print(f'  {"off " if bad else ""}{nm} {k}: {pairs} seconds paired, at most {dmax:.2f} m apart, {worst} seconds running over'
              + (f' (second mod 1000: m apart: {", ".join(over[:8])})' if over else ''))
        if bad:
            fail.append(f'{nm} {k}: a rider off its owner\'s place on its platform by more than {RIDER_M} m, {worst} seconds running')
    if not seen:
        print('  no rider logged in both games')
    return n


MOUNT_RIDES = re.compile(r'coop: mount: (\S+) ([0-9a-f]{16}) \(copy\): its owner states rider \d+ at \S+ \S+ \S+; rides ([0-9a-f]{16})')
MOUNT_STATES = re.compile(r'coop: mount: (\S+) ([0-9a-f]{16}) \(copy\): its owner states rider (\d+) at')


MOUNTS_STATED = {}   # mount id -> [name, the riders its owner stated (0 none, 1.. a player's Link, 255 an enemy)], for rides_judged


def enemy_mounts(args):
    """What an enemy rode, from each game's "coop: mount: <name> <id> (copy): ... rides <id>" lines (runtime/coop_mount.c
    coop_mount_take: a copy logs its owner's statement when its rider or ride changes, so every ride its owner states
    shows in the copy's game). Printed as "  rides: <rider> <id> on <mount id>" for step6_run.ps1: a horse ridden by a
    toured enemy is that enemy's own, counted, not another family's (a Stal Bokoblin's horse missing in one game, the
    lead's review of d9e8e4a71). With the mount sync off in a game ("coop: mount: on" not logged) no ride is known there"""
    on, seen = [], {}
    MOUNTS_STATED.clear()
    for d in args[:2]:
        L = log_lines(d)
        on.append(any('coop: mount: on' in l for l in L))
        for l in L:
            m = MOUNT_RIDES.search(l)
            if m and m.group(3) != '0' * 16:
                seen.setdefault((m.group(2), m.group(3)), m.group(1))
            m = MOUNT_STATES.search(l)
            if m and not m.group(1).startswith('Enemy_'):
                r = MOUNTS_STATED.setdefault(m.group(2), [m.group(1), set()])
                r[1].add(int(m.group(3)))
    print(f'Enemies on a mount (each game\'s "coop: mount:" lines, what a copy\'s owner states it rides; the mount sync on in A: '
          f'{"yes" if on[0] else "no"}, in B: {"yes" if len(on) > 1 and on[1] else "no"}):')
    for (rid, mid), nm in sorted(seen.items()):
        print(f'  rides: {nm} {rid} on {mid}')
    if not seen:
        print('  none stated')
    return seen


# A ridden mount's copy plays its owner's clip, and its rider's copy rides it where its owner's does. The game seats a
# rider's copy on its mount's copy by the mount's seat bone, so a copy that plays no clip carries its rider on a seat
# that does not move: build/night-moves/Bokoblin_D (main 8df4c8518), four Stal horses ridden by Stal Bokoblins, their
# copies' slot 0 empty in 75 to 99 % of their frames, the riders' copies at error p95 0.33 to 0.70 m and stutter 1.45 to
# 21x over mounts at 0.04 to 0.13 m. Per mount (enemy_mounts' "rides:" pairs: the
# lines a copy of an ENEMY rider logs, so a player's ride is not among them; mount_riders_judged judges those) and copy
# game, over the ridden frames only: the frames of a second in which its owner's game has the rider within RIDE_NEAR_M
# of the mount (a "rides:" pair is never ended, so a mount ridden only a while would else be judged on its free time).
# There the share of its copy's frames whose slot 0 plays a command (the frame record's [8] not 00000000) against its
# owner's own share; under RIDE_CLIP_OF of that fails. Under RIDE_CLIP_MIN frames is said and not judged; a copy
# missing in a game is the census's to fail ("missing", above). A mount the frame record has under neither r nor p is
# said and counted, not judged. Its own and its rider's place error p95 and stutter, by owner, as "Every frame"
# measured them (report_motion), are listed beside it; they fail there against TARGET, not again here. A mount whose
# copy logs its owner's statements (a horse: an insect or a bird logs them too) but that is in no "rides:" pair is listed as "not judged: no rides pair", with the
# riders its owner stated and the frames of its owner's game in which an enemy stood within RIDE_NEAR_M of it, so a
# rider the mount log missed shows (build/night-moves/Bokoblin_Bone_D: two Stal horses whose owners state rider 0
# throughout, never within RIDE_NEAR_M of an enemy, and the four ridden ones rider 255).
RIDE_CLIP_OF = 0.90
RIDE_CLIP_MIN = 60
RIDE_NEAR_M = 2.5


def rides_judged(seen, SA, SB, FA, FB, names, fail):
    paired = {mid for (_, mid) in seen}
    unpaired = {mid: v for mid, v in MOUNTS_STATED.items() if mid not in paired and 'Horse' in v[0]}   # (an enemy rides a horse only)
    if not seen and not unpaired:
        return
    print(f'Ridden mounts (the clip on the mount\'s copy over the seconds its rider sat on it in its owner\'s game: its frames '
          f'playing a command against its owner\'s, at least {RIDE_CLIP_OF:.0%} of it; the mount\'s and the rider\'s place error '
          f'and stutter by owner):')
    ids = set()
    for F in (FA, FB):
        for r in F:
            for x in r.get('a', []):
                if x:
                    ids.add(x[0])
    pairs, skipped = [], []
    for (rid, mid), rn in sorted(seen.items()):
        mk = next((k for k in ('r' + mid, 'p' + mid) if k in ids), None)
        rk = next((k for k in ('p' + rid, 'r' + rid) if k in ids), None)
        if mk is None or rk is None:
            skipped.append(f'{rn} {rid} on {mid}' + (' (the mount not in the frame record)' if mk is None else ' (the rider not in the frame record)'))
            continue
        pairs.append((mk, rk, rn))
    lone = {next((k for k in ('r' + mid, 'p' + mid) if k in ids), 'r' + mid): mid for mid in unpaired}
    keys = {mk for mk, _, _ in pairs} | {rk for _, rk, _ in pairs} | set(lone)
    role = [defaultdict(dict), defaultdict(dict)]
    for g, S in enumerate((SA, SB)):
        for snap in S:
            for a in snap.get('a', []):
                if a.get('id') in keys:
                    role[g][a['id']][int(snap['t'])] = a.get('r')
    pos = [defaultdict(dict), defaultdict(dict)]   # game -> id -> frame time -> (place, slot 0 command)
    for g, F in enumerate((FA, FB)):
        for r in F:
            for x in r.get('a', []):
                if x and x[0] in keys and len(x) >= 9:
                    pos[g][x[0]][r['t']] = ((x[1], x[2], x[3]), x[8])
    def mot(i, w):
        m = MOTION_OF.get((i, w))
        if not m or m.get('err_p95') is None:
            return f'run by {"AB"[w]}: not measured'
        st = f"{m['stutter']:.2f}x" if m.get('stutter') is not None else 'not measured'
        return f'run by {"AB"[w]}: p95 {m["err_p95"]:.2f} m, stutter {st}'
    for mk, rk, rn in pairs:
        print(f'  {names.get(mk, "?")} {mk} ridden by {rn} {rk}:')
        for g in (0, 1):
            o = 1 - g
            # (the seconds its owner's game ran the mount and had the rider within RIDE_NEAR_M of it)
            ridden = set()
            for t, (p, _) in pos[o][mk].items():
                if role[o][mk].get(int(t)) != 'o':
                    continue
                rp = pos[o][rk].get(t)
                if rp and math.dist(p, rp[0]) <= RIDE_NEAR_M:
                    ridden.add(int(t))
            cf = [c for t, (_, c) in pos[g][mk].items() if int(t) in ridden and role[g][mk].get(int(t)) == 'c']
            of = [c for t, (_, c) in pos[o][mk].items() if int(t) in ridden]
            if not cf and not ridden:
                continue
            if len(cf) < RIDE_CLIP_MIN or len(of) < RIDE_CLIP_MIN:
                print(f'    copy in {"AB"[g]}: {len(cf)} copy and {len(of)} owner frames in its {len(ridden)} ridden seconds: not judged')
                continue
            cs = sum(c != '00000000' for c in cf) / len(cf)
            osh = sum(c != '00000000' for c in of) / len(of)
            bad = cs < RIDE_CLIP_OF * osh
            print(f'    copy in {"AB"[g]}: clip playing in {cs:.0%} of {len(cf)} frames, its owner in {osh:.0%} of {len(of)}, over {len(ridden)} ridden seconds'
                  + (' FAIL' if bad else ''))
            if bad:
                fail.append(f'ridden mount: {names.get(mk, "?")} {mk} (copy in {"AB"[g]}): clip playing in {cs:.0%} of its ridden frames, '
                            f'under {RIDE_CLIP_OF:.0%} of its owner\'s {osh:.0%}')
        print(f'    mount: {mot(mk, 0)}; {mot(mk, 1)}')
        print(f'    rider: {mot(rk, 0)}; {mot(rk, 1)}')
    if skipped:
        print(f'  {len(skipped)} ride(s) not judged: ' + '; '.join(skipped))
    if lone:
        # (each frame of its owner's game: an enemy within RIDE_NEAR_M of it, the mount in role o there)
        near, owned = defaultdict(int), defaultdict(int)
        for g, F in enumerate((FA, FB)):
            for r in F:
                xs = [x for x in r.get('a', []) if x and len(x) >= 4]
                ms = [x for x in xs if x[0] in lone and role[g][x[0]].get(int(r['t'])) == 'o']
                if not ms:
                    continue
                en = [(x[1], x[2], x[3]) for x in xs if names.get(x[0], '').startswith('Enemy_')]
                for x in ms:
                    owned[x[0]] += 1
                    near[x[0]] += any(math.dist((x[1], x[2], x[3]), e) <= RIDE_NEAR_M for e in en)
        out = []
        for k, mid in sorted(lone.items()):
            nm, rs = unpaired[mid]
            said = ', '.join('none' if v == 0 else 'an enemy' if v == 255 else f"player {v}'s Link" for v in sorted(rs))
            out.append(f'{nm} {k} (its owner stated rider: {said}; an enemy within {RIDE_NEAR_M} m of it in {near[k]} of its owner\'s '
                       f'{owned[k]} frames)')
        print(f'  not judged: no rides pair ({len(out)}): ' + '; '.join(out))


def of_actors(xs):
    """' (of: <name> <id>, ...)' for a count line's counted actors, so step6_run.ps1 can tell whose they are: an
    animal's alone go under other families there, as a heron walking in place did in build/night-moves/LikeLike
    ("1 stretches ... moving clip running", the lead, 2026-11-26); '' with none"""
    xs = list(dict.fromkeys(xs))
    return (' (of: ' + ', '.join(xs[:12]) + (', ...' if len(xs) > 12 else '') + ')') if xs else ''


def series(frames):
    out = defaultdict(list)   # id -> [(t, pos, quat, cmd, clock, armed, frame)]
    # (a record since history/PLAN.md step 6.2 writes its frame line once a game frame at actor phase 0, stamped with that
    # frame's time, and gives the frame's number, "fr" (runtime/coop_check.c coop_check_frame); an older one wrote it at
    # the input poll, about twice a frame, each line stamped when it read the places, and has no "fr": its rows carry
    # None and are judged as before. A second line of one frame is not taken)
    for r in frames:
        fr = r.get('fr')
        for a in r['a']:
            s = out[a[0]]
            if fr is not None and s and s[-1][6] == fr:
                continue
            s.append((r['t'], a[1:4], a[4:8], a[8], a[9], a[10] if len(a) > 10 else None, fr, a[11] if len(a) > 11 else None,
                      a[12] if len(a) > 12 else None,   # (the drawn pose, three bones in the root frame: TOTK_COOP_EN_TEST_POSE=1)
                      r.get('fo')))   # (an older record's flip test: its option on or off in this frame; None without it)
    return out


def clip_rate(ser):
    """clip clock units a second: the median rate of every slot-0 clock over frames that kept their command, both
    games (CLIP_RATE when the record has none)"""
    rates = []
    for g in ser:
        for s in g.values():
            for k in range(1, len(s)):
                dt = s[k][0] - s[k - 1][0]
                if s[k][3] == s[k - 1][3] and s[k][3] != '00000000' and 0 < dt < 0.1 and s[k][4] > s[k - 1][4]:
                    rates.append((s[k][4] - s[k - 1][4]) / dt)
    return pct(rates, 0.5) if rates else CLIP_RATE


def stand_ins(frames):
    """per stand-in id: [(t, its weapon's attack byte, its weapon's place or None)], from the per-frame lines' 'sl'"""
    out = defaultdict(list)
    for r in frames:
        for x in r.get('sl', []):
            out[x[0]].append((r['t'], x[1], x[2:5] if len(x) >= 5 else None))
    return out


def at(ser, ts, t):
    """the owner's place at t (linear between its frames), its command and clock (from the frame before), or None"""
    j = bisect.bisect_right(ts, t)
    if j == 0 or j >= len(ser):
        return None
    a, b = ser[j - 1], ser[j]
    if b[0] - a[0] > 0.25:
        return None   # a gap in its frames
    u = (t - a[0]) / (b[0] - a[0]) if b[0] > a[0] else 0
    p = [x + (y - x) * u for x, y in zip(a[1], b[1])]
    clock = a[4] + (b[4] - a[4]) * u if a[3] == b[3] else a[4]
    return p, a[3], clock


def off_path(own, ts, t, p):
    """(how far p is from the owner's path within JITTER_S either side of t, how far the owner goes in JITTER_S there),
    for a t at() answers. At 30 to 64 m/s a frame is 0.5 to 1 m, so a copy a few milliseconds off its lag reads that far
    from its owner while it stands on the path (build/survey-2026-12-18/Rito_Underground: 0.01 to 0.03 m off the path,
    66 to 86 ms behind, p95 0.36 and 0.40 m at a fixed 80 ms). Only the distance along the path is allowed, never one
    beside it. The path ends at a gap in the owner's frames and at a teleport, which no speed explains"""
    def broken(k):   # (no path from frame k-1 to k)
        dt, d = own[k][0] - own[k - 1][0], dist(own[k][1], own[k - 1][1])
        return dt > 0.25 or d > TELEPORT_M and d > TELEPORT_M / JITTER_S * dt
    here = at(own, ts, t)[0]
    j = bisect.bisect_right(ts, t)
    if broken(j):
        return dist(p, here), 0.0
    best, gone = dist(p, here), 0.0
    for step in (-1, 1):
        a, k, end = here, j, t + step * JITTER_S
        while 0 < k < len(own) and not broken(k):
            row = own[k - 1] if step < 0 else own[k]
            last = row[0] <= end if step < 0 else row[0] >= end
            if last:
                r0, r1 = own[k - 1], own[k]
                u = (end - r0[0]) / (r1[0] - r0[0]) if r1[0] > r0[0] else 0.0
                b = [x + (y - x) * u for x, y in zip(r0[1], r1[1])]
            else:
                b = row[1]
            ab = [y - x for x, y in zip(a, b)]
            n2 = sum(x * x for x in ab)
            u = min(1.0, max(0.0, sum((q - x) * d for q, x, d in zip(p, a, ab)) / n2)) if n2 > 0 else 0.0
            best = min(best, dist(p, [x + d * u for x, d in zip(a, ab)]))
            gone += math.sqrt(n2)
            if last:
                break
            a, k = b, k + step
    return best, gone / 2


def place_judged(r):
    """the judged place error of motion()'s result as its line says it, after the plain one's max"""
    return f"off its owner's path p95 {r['err_judged']:.2f} m (one frame along it allowed, {r['err_allow']:.2f} m)"


def motion(own, cop, skip, stalls=(), crate=None, stood=(), cop_all=None, own_stood=(), hitch=(), own_hitch=()):
    """the copy's motion against its owner's; skip: time windows (the planted desync) left out; stalls: the moments the
    copy's game's own Link struck an enemy (that game's hit-stop); crate: the record's clip clock rate; stood: when the
    copy's game stood (stood_of); cop_all: every frame of that game's actor, of any owner (when its clips began);
    hitch, own_hitch: the copy's and the owner's game's frame gaps (hitches_of), stands for the arming alone"""
    own.sort(key=lambda r: r[0])
    cop.sort(key=lambda r: r[0])
    ts = [r[0] for r in own]
    cop = [r for r in cop if not any(t0 <= r[0] <= t1 for t0, t1 in skip)]
    # (the copy's frames while its own game stood, in a menu or a load, are left out of place, command, phase and
    # stutter: that game's world, its copies with it, does not move, whatever their owners do (the arming below keeps
    # them and leaves its own out). history/PLAN.md step 6.1's cliff run at the defaults: B woke the Golem fort and it threw the
    # three lookouts while A still sat in the load after its travel; A's copies stood at their places for 2 s, up to
    # 7.8 m off their rising owners, and caught up as A ran again: the three's place, turn, stutter and command fails)
    # (nor while the owner's game stood: its states stopped at one clock and the copy played on, which the freezes
    # check judges on its own; the same cliff run, B's pause at 52085 with its lookout's clip at 40.0)
    cop_arm = cop
    cop = [r for r in cop if not any(a <= r[0] <= b for a, b in stood) and not any(a <= r[0] <= b for a, b in own_stood)]
    moving, moving_lag = set(), set()
    for k in range(1, len(own)):
        dt = own[k][0] - own[k - 1][0]
        if 0 < dt < 0.25 and dist(own[k][1], own[k - 1][1]) / dt > 0.5:
            moving.add(k)
    # (the frames the lag is fitted on: over 0.5 m/s across the last quarter second, not from one record line to the
    # next. The record is written about 120 times a second, and a centimetre between two lines 8 ms apart is over 1 m/s:
    # in the survey's Stal Moblin (Moriblin_Bone pb0f19aeac2c7bee6, run by B) an enemy that went 0.1 m in 8 s was fitted
    # a lag of 550 ms on that noise, against the 70 to 90 ms its copy followed its owner's every command and arming by,
    # and its command, phase and arming, judged at that lag, failed. Whether a copy moved enough to be judged at all is
    # still the line-by-line measure above, so the same copies are judged)
    for k in moving:
        j = bisect.bisect_left(ts, own[k][0] - 0.25)
        span = own[k][0] - own[j][0]
        if span >= 0.1 and dist(own[k][1], own[j][1]) / span > 0.5:
            moving_lag.add(k)
    moved_s = sum(own[k][0] - own[k - 1][0] for k in moving)
    res = dict(frames=len(cop), moved_s=moved_s, stand_left=len(cop_arm) - len(cop))
    if not cop or len(own) < 2:
        return res
    best, near, by_lag = None, 0, {}
    if moved_s >= 2.0:
        # (the lag is fitted only when the usual lag itself pairs over 20 of the copy's frames with its owner moving:
        # a lag is taken only where over 20 pair, and where few do the count grows with the lag, so the fit took the
        # first long lag that passed. The fifth survey's Moriblin_Middle pe2251e4b7545f750, run by A, moved only at its
        # take-overs: 3 of its copy's frames paired at 60 ms, 5 at 80 (mean place error 0.015 m, the least of all),
        # over 20 only from 350 ms, which was taken, and its command, phase and arming, its copy following every swing
        # by 75 ms, were judged at 350 ms and failed)
        for lag_ms in range(0, 601, 10):
            lag = lag_ms / 1000
            errs = []
            for r in cop:
                j = bisect.bisect_right(ts, r[0] - lag)   # the owner between frames j-1 and j, moving there
                if 0 < j < len(ts) and j in moving_lag:
                    o = at(own, ts, r[0] - lag)
                    if o:
                        errs.append(dist(r[1], o[0]))
            if lag_ms == round(NOMINAL_LAG * 1000):
                near = len(errs)
            if len(errs) > 20:
                by_lag[lag_ms] = sum(errs) / len(errs)
            if len(errs) > 20 and (best is None or sum(errs) / len(errs) < best[1]):
                best = (lag_ms, sum(errs) / len(errs))
        if near <= 20:
            best = None
    # (a copy that moved too little to measure its lag still plays its owner's commands its usual delay late: at lag 0
    # every command change of its owner would count that delay as a mismatch; research R34 1)
    lag = best[0] / 1000 if best else NOMINAL_LAG + NET_ADDED_S
    res['lag_ms'] = best[0] if best else None
    # (and the least error between the 10 ms steps: the parabola through the best step and its two neighbours. The
    # deer copies' least error lay at 84, 86 and 88 ms in three runs, which the steps read as 80, 80 or 90, and 90:
    # build/survey-animals-r7/r8/r9b-Animals_Deer)
    res['lag_fit_ms'] = None
    if best and best[0] - 10 in by_lag and best[0] + 10 in by_lag:
        e0, e1, e2 = by_lag[best[0] - 10], by_lag[best[0]], by_lag[best[0] + 10]
        den = e0 - 2 * e1 + e2
        if den > 0:
            res['lag_fit_ms'] = best[0] + 5.0 * (e0 - e2) / den
    errs, offs, same, both, phase = [], [], 0, 0, []
    for r in cop:
        o = at(own, ts, r[0] - lag)
        if not o:
            continue
        errs.append(dist(r[1], o[0]))
        offs.append(off_path(own, ts, r[0] - lag, r[1]))
        if r[3] != '00000000' or o[1] != '00000000':
            both += 1
            if r[3] == o[1]:
                same += 1
                phase.append((r[3], r[4] - o[2]))
    res.update(err_p50=pct(errs, 0.5), err_p95=pct(errs, 0.95), err_max=max(errs) if errs else float('nan'),
               err_judged=pct([x for x, _ in offs], 0.95), err_allow=pct([x for _, x in offs], 0.95),
               cmd_share=same / both if both else None, paired=len(errs), copy_frames=len(cop),
               own_gap=max((b[0] - a[0] for a, b in zip(own, own[1:])), default=0.0))
    # attacks armed: of the copy's frames whose moment the owner had an attack armed (at the lag), the share where the
    # copy had one within 50 ms; of the copy's armed frames, the share the owner had none within 50 ms of
    if cop_arm[0][5] is not None and own[0][5] is not None:
        cts = [r[0] for r in cop_arm]
        # (with no lag measured, a copy standing still: a nominal 100 ms and a window of 150 ms each way)
        alag, win = (lag, 0.05) if best else (0.1, 0.15)

        # (A blow of the copy's own game's Link on an enemy stalls every enemy's clip in that game about 0.1 s, the
        # game's hit-stop, which the other game does not have: a copy armed in that second may arm and end up to about
        # 0.1 s late. Each game has its own hit-stop, a known limit (research R37 1). Only the late side is widened, to
        # 150 ms, for the copy's frames from 0.05 s before to 1 s after such a blow: a stall cannot make a copy early,
        # and an early arm is a real fault, research R36 1 and R37 3.)
        st = sorted(stalls)

        def stalled(t):
            k = bisect.bisect_right(st, t + 0.05)
            return k > 0 and t - st[k - 1] <= 1.0

        def armed_near(ser, tss, t, early, late):
            j0, j1 = bisect.bisect_left(tss, t - early), bisect.bisect_right(tss, t + late)
            # (and the first row after a frame of over 50 ms that ends past the window: nothing can show between two rows.
            # The Zombie rerun's copy in A, its owner armed from 25680.016, had a frame of 147 ms from 25680.117 as its
            # game began to hitch, and showed the arming in the first row after it, at 25680.264)
            if 0 < j1 < len(tss) and tss[j1] - tss[j1 - 1] > 0.05:
                j1 += 1
            return any(ser[j][5] for j in range(j0, j1))
        # (A copy's clip that began before its game last stood, in a menu or a load, is not judged for its arming: the
        # game moved none of its clips then, and catching the copy's clock up to its owner's after does not move the
        # clip's events, facts/enemies.md 5.3, so that clip arms late by however long its game stood. In the second
        # step 4a run game A came out of its inventory and its copies' clips stood for 0.7 s more; a Bokoblin Junior's
        # attack begun then armed 6 clip frames late, and 22 of its owner's armed frames had none on the copy. A clip
        # begun after the stand is judged as any. In play3 game A sat in its pouch to the end: its copy, which no
        # longer ran, armed nothing while B's armed five times. A game standing in its menu shows nothing move.)
        st0 = sorted(list(stood) + list(hitch))   # (a hitch of the copy's game as its stands: hitches_of)
        own_st = list(own_stood) + list(own_hitch)

        def stood_since(t0, t1):
            k = bisect.bisect_right([a for a, _ in st0], t1)
            return any(a <= t1 and b >= t0 for a, b in st0[max(0, k - 2):k])
        # (when each of the actor's slot-0 commands began in that game, over all its frames: the clip may have begun in a
        # second the other game ran it, before this window)
        allf = sorted(cop_all if cop_all else cop, key=lambda r: r[0])
        starts, ends = [], []
        hl = sorted(hitch)
        for k, r in enumerate(allf):
            # (a gap in the actor's rows begins a clip again, unless it is its game's own hitch: the clip went on through)
            gap = k and r[0] - allf[k - 1][0] > 0.25 and not any(a <= allf[k - 1][0] + 0.001 and r[0] - 0.001 <= b for a, b in hl)
            if k == 0 or allf[k - 1][3] != r[3] or gap:
                starts.append(r[0])
            ends.append(starts[-1])
        allts = [r[0] for r in allf]

        def began(t):
            j = bisect.bisect_right(allts, t) - 1
            return ends[j] if j >= 0 else t
        need = found = carmed = extra = left = own_left = 0
        # (an older record's flip test: the owner's armed frames and those the copy armed too, split by the
        # option's state in the copy's frame, leaving out half a second either side of each turn, when the owner's moment
        # the copy shows may have been under the other state)
        flips = [cop_arm[k][0] for k in range(1, len(cop_arm)) if len(cop_arm[k]) > 9 and cop_arm[k][9] is not None
                 and cop_arm[k - 1][9] is not None and cop_arm[k][9] != cop_arm[k - 1][9]]
        fl_need, fl_found = [0, 0], [0, 0]
        # (an armed window left out so carries over the copy's next clip's first frames: the attack layer stays on a
        # few hundredths of a second past the command change. In PLAN step 6.1's fourth west run B's copy of a Junior
        # armed late in a clip begun before B stood, and its two first frames of the next clip, begun just after the
        # stand, read armed and were all of its "armed without the owner": 10 % of its few armed frames)
        carry = -1.0
        for r in cop_arm:
            if st0 and stood_since(began(r[0]), r[0]):
                j = bisect.bisect_right(ts, r[0] - alag)
                left += 0 < j < len(ts) and bool(own[j - 1][5])   # (an owner's armed moment not judged: said in the report)
                if r[5]:
                    carry = r[0] + CARRY_S
                continue
            # (nor while the owner's game stood, a menu or a load: its clip stood and armed nothing, and the copy, its
            # states stopped, may play its own on. In the step 4a run on 2db7642d game A stood in the far place's load
            # at 32127.6 with its Junior's clip at 26.5; B's copy, with no state taken from 32128.9, played on to 31.1
            # and armed twice: 18 % of its armed frames, all in that second.)
            if any(a <= r[0] - alag <= b for a, b in own_st):
                own_left += 1
                continue
            late = max(win, 0.15) if stalled(r[0]) else win
            j = bisect.bisect_right(ts, r[0] - alag)
            if 0 < j < len(ts) and own[j - 1][5]:
                need += 1
                got = armed_near(cop_arm, cts, r[0], win, late)   # (the copy may arm later than its lag)
                found += got
                if len(r) > 9 and r[9] is not None:
                    k = bisect.bisect_left(flips, r[0] - 0.5)
                    if not (k < len(flips) and flips[k] <= r[0] + 0.5):
                        fl_need[r[9]] += 1
                        fl_found[r[9]] += got
            if r[5] and r[0] <= carry:   # (the window left out above, carried into a new clip: not judged as an extra)
                pass
            elif r[5]:
                carmed += 1
                extra += not armed_near(own, ts, r[0] - alag, late, win)   # (or stay armed after its owner ended)
        res['arm_flip'] = (fl_need, fl_found) if flips else None
        res.update(arm_need=need, arm_found=found / need if need else None, arm_extra=extra / carmed if carmed else None,
                   arm_left=left, arm_own_left=own_left)
    rates, top = defaultdict(list), defaultdict(float)   # per command: the owner's clock per second, its highest clock
    for k in range(1, len(own)):
        dt = own[k][0] - own[k - 1][0]
        top[own[k][3]] = max(top[own[k][3]], own[k][4])
        if own[k][3] == own[k - 1][3] and own[k][3] != '00000000' and 0 < dt < 0.1 and own[k][4] > own[k - 1][4]:
            rates[own[k][3]].append((own[k][4] - own[k - 1][4]) / dt)
    ph = []
    for cmd, d in phase:
        rate = pct(rates[cmd], 0.5) if rates.get(cmd) else None
        if not rate:
            continue
        # (a command whose owner's clock crawls, a parked enemy's wait clip: a few hundredths of a second of clip time
        # off, divided by a near-zero rate, read as most of a second; the rate is taken at no less than half the
        # record's clip rate, research R37 2)
        if crate:
            rate = max(rate, crate / 2)
        if top[cmd] > 0 and abs(d) > top[cmd] / 2:   # one side has looped round already
            d -= math.copysign(top[cmd], d)
        ph.append(abs(d) / rate)
    res['clock_rate'] = pct([pct(v, 0.5) for v in rates.values()], 0.5) if rates else None
    res['phase_p95'] = pct(ph, 0.95) if ph else None

    def jerk(ser):
        # (a step over TELEPORT_M in one frame is a teleport, not motion: the sync takes an owner's such jump as one,
        # coop_enemy_copy.c en_copy_phase0, and a copy's first frame puts it at its owner's place from where its game
        # made it. history/PLAN.md step 6.2's moblin run: three copies in A, made as A's Link came, went 1.97, 4.20 and 4.91 m
        # in their first frame and nothing after it, and those two samples alone made them 2.6, 3.1 and 1.5 times
        # their owners'. A copy's is left out only in its first TELEPORT_FIRST_S: one later is a copy torn between
        # two places, a fault a player sees, as in 6.2's plateau run, a copy held by its game's own Moblin; or when it
        # follows its owner's own teleport, at most 0.6 s later: 6.1's cliff lookouts thrown by the Golem)
        first = ser[0][0] if ser else 0
        acc = []
        for k in range(2, len(ser)):
            t0, t1, t2 = ser[k - 2][0], ser[k - 1][0], ser[k][0]
            if not (0 < t1 - t0 < 0.1 and 0 < t2 - t1 < 0.1):
                continue
            # (a record with frame numbers: three frames running, each at its frame's own time)
            f0, f2 = ser[k - 2][6], ser[k][6]
            if f0 is not None and f2 is not None and f2 - f0 != 2:
                continue
            d01, d12 = dist(ser[k - 2][1], ser[k - 1][1]), dist(ser[k - 1][1], ser[k][1])
            after_tel = bisect.bisect_left(own_tel, t1 - 0.6) < bisect.bisect_right(own_tel, t1 + 0.1)
            if (d01 > TELEPORT_M or d12 > TELEPORT_M) and (ser is own or t1 - first <= TELEPORT_FIRST_S or after_tel):
                continue
            # (nor a copy's step over TELEPORT_CATCH_M after its owner's teleport: its catch-up taken in two frames, each
            # under TELEPORT_M, where its owner's one step over it was left out. A Link's 1.56 m one-frame move at a
            # GuardBreak's end, its stand-in's 1.41 then 0.15 m: those two samples carried 98 % of the stand-in's squared
            # sum and made its stutter 2.68x, 0.5x without them, build/beh-night-zonaurobot-shield-spring; the Link's
            # 1.57 m and its stand-in's 0.10 then 1.48 m, night-moves Bokoblin_D's 1.93x, 2026-11-26)
            # Only a step that closes on its owner's new place: at least half its length taken off its distance to where
            # the teleport put its owner. A copy's other large step in that window is still its own motion (the lead's
            # review of 03337d8c5: any step over 0.375 m in it was left out)
            def closes(p, q):
                lo = bisect.bisect_left(own_tel, t1 - 0.6)
                hi = bisect.bisect_right(own_tel, t1 + 0.1)
                s = dist(p, q)
                return any(dist(q, own_tel_p[i]) < dist(p, own_tel_p[i]) - 0.5 * s for i in range(lo, hi))
            if ser is not own and after_tel and (d01 > TELEPORT_CATCH_M or d12 > TELEPORT_CATCH_M):
                if (d01 <= TELEPORT_CATCH_M or closes(ser[k - 2][1], ser[k - 1][1])) and (d12 <= TELEPORT_CATCH_M or closes(ser[k - 1][1], ser[k][1])):
                    continue
            v1 = [(b - a) / (t1 - t0) for a, b in zip(ser[k - 2][1], ser[k - 1][1])]
            v2 = [(b - a) / (t2 - t1) for a, b in zip(ser[k - 1][1], ser[k][1])]
            acc.append(dist(v1, v2) / ((t2 - t0) / 2))
        return math.sqrt(sum(x * x for x in acc) / len(acc)) if acc else None
    own_tel = [own[k][0] for k in range(1, len(own)) if dist(own[k - 1][1], own[k][1]) > TELEPORT_M]
    own_tel_p = [own[k][1] for k in range(1, len(own)) if dist(own[k - 1][1], own[k][1]) > TELEPORT_M]   # (where each put it)
    jo, jc = jerk(own), jerk(cop)
    res['stutter'] = jc / jo if jo and jc is not None and moved_s >= 2.0 else None
    # The clip's own steadiness, owner and copy alike (the tester's Boss Bokoblin camp play on 0c71f55f: "stuttering
    # really badly" while the roots did not step and "stutter" read 0.1 to 0.97x, as it measures the root alone): of the
    # frame steps of a clip running on (one command, frames 8 to 25 ms apart, its stretch's median step above 0), the
    # share that holds (no step) or jumps (over CLIP_JUMP times the median, or back). A hit-stop holds an owner's clip
    # about 0.1 s, and a copy follows it, so the copy is judged against its owner: its share over the owner's by
    # CLIP_UNEVEN; the owner's own over CLIP_UNEVEN_OWN, the game thinning the update of an enemy it runs.
    cu_lag = (res.get('lag_fit_ms') or res.get('lag_ms') or NOMINAL_LAG * 1000) / 1000.0
    (res['clip_uneven'], res['clip_steps']), (res['own_uneven'], _) = clip_uneven(cop, sorted(own, key=lambda x: x[0]), cu_lag), clip_uneven(own)
    # The drawn pose (cause E of the hand play: the reports compared what is sent, not what is drawn): each copy frame's
    # three bones (from bone 0, in its root frame) against its owner's frame at the copy's lag, the largest of the three
    # distances; p95 over POSE_P95 is a FAIL. Only frames with the probe in both (TOTK_COOP_EN_TEST_POSE=1), and drawn in
    # both (its view class, the probe's 10th value, 3: a skeleton a game does not draw stands; an older probe of 9
    # values is taken as drawn). A streamed copy (its owner's pose put on it the frame before) is judged against its
    # owner's frames at view 1 too, outside the owner's cameras: there the owner still evaluates its pose, which is what
    # it sends. With the owner at view 1, its copies' bones stepped p50 70 to 102 mm a frame, as at view 3, none
    # standing, and matched their owner as closely as at view 3, at 2 to 20 m (history/PLAN.md, the owner's pose for every
    # family, "answered from the records"; build/fix-ragt, fix-hyst, pack-flip, pack-flip3). Leaving them out left a
    # Lynel's flinches unjudged whenever its owner's camera looked away. Those frames are split out in the report.
    lag0 = (res.get('lag_ms') or (NOMINAL_LAG + NET_ADDED_S) * 1000) / 1000.0
    # (the copy's delay where it stands: the lag its root fits best over each second, so a pose is judged against the
    # owner's moment the copy's root shows; the copy's delay moves with its game's clock, 63 ms in a stretch of a run
    # whose fit said 80, root and pose together [seen: the Sandworm repro build/survey-mold18, 2026-11-21]. The run's
    # lag where the owner's root moved under 0.5 m in that second, as a still root fits any lag.)
    cts = [x[0] for x in cop]
    def near_own(t):
        k = bisect.bisect_left(ts, t)
        q = min((x for x in (k - 1, k) if 0 <= x < len(own)), key=lambda x: abs(ts[x] - t), default=None)
        return own[q] if q is not None and abs(ts[q] - t) <= 0.02 else None
    lag_at = {}
    def local_lag(t):
        sec = int(t)
        if sec in lag_at:
            return lag_at[sec]
        frames = cop[bisect.bisect_left(cts, sec - 0.5):bisect.bisect_left(cts, sec + 1.5)]
        ow = own[bisect.bisect_left(ts, sec - 0.7):bisect.bisect_left(ts, sec + 1.5)]
        moved = sum(math.dist(ow[k][1], ow[k - 1][1]) for k in range(1, len(ow))) if len(ow) > 1 else 0
        best = lag0
        if moved >= 0.5 and len(frames) >= 10:
            fits = []
            for step in range(2, 13 + round(NET_ADDED_S * 60)):   # (33 to 200 ms a frame apart, and the simulated link's delay beyond)
                lg, err, n = step / 60.0, 0.0, 0
                for x in frames:
                    o = near_own(x[0] - lg)
                    if o is not None:
                        err += math.dist(x[1], o[1]); n += 1
                if n >= len(frames) // 2:
                    fits.append((err / n, lg))
            if fits:
                best = min(fits)[1]
        lag_at[sec] = best
        return best
    pd, pbone, pcmd, ptail, pd_s, pd_u, pb0, pd_fon, pd_foff = [], [[], [], []], defaultdict(list), [], [], [], [], [], []
    pd_fu = [[0, 0], [0, 0]]   # (the flip test, off and on: the copy's frames judged, and those not streamed)
    pd_ov = {3: [], 1: []}   # (streamed frames by the owner's view class: drawn there, or outside its cameras)
    # (a streamed frame whose probe carries its root's moment T, the probe's 21st value in ms before the line: judged
    # against its owner's bones blended between the owner's two frames around T, not the nearest frame at the fitted lag.
    # In whole frames at a lag fitted to the root, a Moblin whose bones move 160 mm a frame read p95 0.311 m where its
    # pose blended at that moment read 0.158 m (history/PLAN.md, the Moblin's FAIL). Kept beside it: the old pairing's numbers,
    # T's lag against the fitted one, and the drawn pose's own moment against T, where a stale pose shows)
    pd_old, pd_new, lag_dt, drawn_dt = [], [], [], []
    def own_blend(t):
        k = bisect.bisect_left(ts, t)
        if k <= 0 or k >= len(own): return None
        o0, o1 = own[k - 1], own[k]
        if o1[0] - o0[0] > 0.05 or len(o0) <= 8 or len(o1) <= 8 or not o0[8] or not o1[8] or len(o0[8]) < 10 or len(o1[8]) < 10: return None
        if o0[8][9] not in (1, 3) or o1[8][9] not in (1, 3): return None
        f = (t - o0[0]) / (o1[0] - o0[0])
        return [o0[8][q] + (o1[8][q] - o0[8][q]) * f for q in range(9)] + [o1[8][9]], o1
    for r in cop:
        if len(r) < 9 or not r[8] or (len(r[8]) > 9 and r[8][9] != 3):
            continue
        lag = local_lag(r[0])
        j = bisect.bisect_left(ts, r[0] - lag)
        best = None
        views = (1, 3) if len(r[8]) >= 14 and 1 <= r[8][13] <= 2 else (3,)   # (a streamed copy: the owner's view 1 as well)
        for q in (j - 1, j):
            if 0 <= q < len(own) and len(own[q]) > 8 and own[q][8] and (len(own[q][8]) < 10 or own[q][8][9] in views) and abs(own[q][0] - (r[0] - lag)) <= 0.02:
                if best is None or abs(own[q][0] - (r[0] - lag)) < abs(best[0] - (r[0] - lag)):
                    best = own[q]
        a = r[8]
        ex = None
        if len(a) >= 22 and 1 <= a[13] <= 2 and a[20] != -1 and (CLOCK_SKEW[0] != (0.0, 0.0) or CLOCK_SKEW[1] != (0.0, 0.0)):
            dk = skew_ms(COPY_GAME, r[0]) - skew_ms(1 - COPY_GAME, r[0])   # (the copy's stamp ahead of its owner's)
            a = list(a)
            a[20] -= dk
            if a[21] != -1: a[21] -= dk
        if len(a) >= 22 and 1 <= a[13] <= 2 and a[20] >= 0:
            ex = own_blend(r[0] - a[20] / 1000.0)
        if best is None and ex is None:
            continue
        if best is not None and ex is not None:
            pd_old.append(max(math.dist(a[k:k + 3], best[8][k:k + 3]) for k in (0, 3, 6)))
            lag_dt.append(a[20] - lag * 1000.0)
            if a[21] >= 0: drawn_dt.append(a[20] - a[21])
        if ex is not None:
            b, best = ex[0], ex[1]
        else:
            b = best[8]
        per = [math.dist(a[k:k + 3], b[k:k + 3]) for k in (0, 3, 6)]
        pd.append(max(per))
        if ex is not None and len(pd_new) < len(pd_old):   # (the same frames as pd_old, by the new pairing)
            pd_new.append(max(per))
        # (bone 0 against its own model, in the root frame, the probe's 17th to 19th values: where the body stands on its
        # model, apart from the bones' shape above and from the model's own place, the root's error; coop_enemy_pose.c
        # coop_enemy_pose_probe)
        if len(a) >= 19 and len(b) >= 19:
            pb0.append(math.dist(a[16:19], b[16:19]))
        # (streamed or not: the probe's 14th value, the frames since the owner's streamed pose was last put on this copy,
        # -1 none in 10 s: coop_enemy_pose.c coop_enemy_pose_probe. 1 is a put in the frame before the record, 2 one
        # frame missed; the owner streams only the enemies near another player, at most 32, so a run
        # holds both)
        streamed = len(a) >= 14 and 1 <= a[13] <= 2
        (pd_s if streamed else pd_u).append(max(per))
        if streamed:
            pd_ov[1 if len(b) > 9 and b[9] == 1 else 3].append(max(per))
        if len(r) > 9 and r[9] is not None:   # (the flip test: the copy's frames by window, and how many not streamed)
            pd_fu[r[9] and 1 or 0][0] += 1
            pd_fu[r[9] and 1 or 0][1] += not streamed
        if streamed and len(r) > 9 and r[9] is not None:   # (the flip test: the copy's streamed frames with the option on and off)
            (pd_fon if r[9] else pd_foff).append(max(per))
        for k in range(3):
            pbone[k].append(per[k])
        pcmd[r[3]].append(max(per))
        if max(per) > POSE_P95:
            ptail.append((r[0], max(per), r[3], best[3], r[4] - best[4]))
    res['pose_n'] = len(pd)
    res['pose_b0'] = (len(pb0), pct(pb0, 0.5), pct(pb0, 0.95)) if len(pb0) >= 30 else None
    # (pops: the copy's largest step of its three probe bones from one frame to the next, in its root frame, split by the
    # frame's kind: streamed or not)
    # (and, of the streamed steps whose two root moments T are in its owner's record, the owner's step between the same two
    # moments, blended as the drawn pose's pairing is: the copy's p99 is to be no larger than that, history/PLAN.md E22)
    steps = {'streamed': [], 'unstreamed': []}
    own_steps, mine = [], []
    prev = None
    for r in cop:
        if len(r) < 9 or not r[8] or len(r[8]) < 14 or (len(r[8]) > 9 and r[8][9] != 3):
            prev = None; continue
        if prev is not None and r[6] is not None and prev[6] is not None and r[6] - prev[6] == 1:
            st = max(math.dist(r[8][k:k + 3], prev[8][k:k + 3]) for k in (0, 3, 6))
            a = r[8]
            kind = 'streamed' if 1 <= a[13] <= 2 else 'unstreamed'
            steps[kind].append(st)
            p = prev[8]
            if kind == 'streamed' and len(a) >= 22 and len(p) >= 22 and 1 <= p[13] <= 2 and a[20] >= 0 and p[20] >= 0:
                o1, o0 = own_blend(r[0] - a[20] / 1000.0), own_blend(prev[0] - p[20] / 1000.0)
                if o1 and o0:
                    own_steps.append(max(math.dist(o1[0][k:k + 3], o0[0][k:k + 3]) for k in (0, 3, 6)))
                    mine.append(st)
        prev = r
    res['pose_steps'] = {k: (len(v), pct(v, 0.99)) for k, v in steps.items() if len(v) >= 30}
    res['pose_steps_own'] = (len(mine), pct(mine, 0.99), pct(own_steps, 0.99), max(mine), max(own_steps)) if len(mine) >= 30 else None
    res['pose_flip_u'] = (pd_fu[1], pd_fu[0]) if pd_fu[0][0] or pd_fu[1][0] else None
    res['pose_flip'] = [(len(v), pct(v, 0.95) if len(v) >= 30 else None, sum(1 for x in v if x > POSE_P95)) for v in (pd_fon, pd_foff)] if pd_fon or pd_foff else None
    res['pose_split'] = [(len(v), pct(v, 0.95) if len(v) >= 30 else None, sum(1 for x in v if x > POSE_P95)) for v in (pd_s, pd_u)] if pd_s else None
    res['pose_exact'] = ((len(pd_old), pct(pd_old, 0.95), sum(1 for x in pd_old if x > POSE_P95), pct(pd_new, 0.95), sum(1 for x in pd_new if x > POSE_P95)), pct(lag_dt, 0.5), (pct(drawn_dt, 0.05), pct(drawn_dt, 0.5), sum(1 for x in drawn_dt if x < -33))) if len(pd_old) >= 30 and drawn_dt else None
    res['pose_ownview'] = [(len(v), pct(v, 0.95) if len(v) >= 30 else None, sum(1 for x in v if x > POSE_P95)) for v in (pd_ov[3], pd_ov[1])] if pd_ov[1] else None
    # (the shapes' bone targets: with the stream put before the model phase's own push, the
    # probe's 15th and 16th values are how many bone targets the copy's sensors, bodies and equipment read after the put
    # in its last phase, and the largest gap between a target's bone then and as drawn; coop_enemy_pose.c en_pose_target,
    # research enemy/gaps R69. A copy frame alone, no owner needed: its blows come from where it is drawn when the gap is 0)
    # (measured with the stream put before the push and, since the put after it is measured too, without: the flip
    # test's on and off apart when it runs)
    tg = [r[8][15] for r in cop if len(r) > 8 and r[8] and len(r[8]) >= 16 and r[8][14] > 0]
    res['shape_gap'] = (len(tg), pct(tg, 0.95), max(tg)) if len(tg) >= 30 else None
    tgf = [[r[8][15] for r in cop if len(r) > 9 and r[9] == w and r[8] and len(r[8]) >= 16 and r[8][14] > 0] for w in (1, 0)]
    res['shape_flip'] = [(len(v), pct(v, 0.95), max(v)) if len(v) >= 30 else (len(v), None, None) for v in tgf] if any(tgf) else None
    # (the tail, the frames over POSE_P95, by what differs: the command the two games play, their clip clocks over
    # POSE_CLOCK_APART units apart in one command, or neither (the same command and clock: a pose the clip does not
    # give, a bone a request or a look moves); and its stretches, frames under 0.2 s apart, for the moments)
    cats = defaultdict(list)
    for t, v, cc, oc, dc in ptail:
        k = f'commands differ ({cc} on the copy, {oc} on the owner)' if cc != oc else             f'{cc}, clocks over {POSE_CLOCK_APART:g} units apart' if abs(dc) > POSE_CLOCK_APART else f'{cc}, same command and clock'
        cats[k].append(v)
    res['pose_tail'] = sorted(((len(v), pct(v, 0.5), max(v), k) for k, v in cats.items()), reverse=True)[:8]
    runs, cur = [], []
    for x in ptail:
        if cur and x[0] - cur[-1][0] >= 0.2:
            runs.append(cur); cur = []
        cur.append(x)
    if cur:
        runs.append(cur)
    res['pose_runs'] = sorted(((len(u), u[0][0], u[-1][0], max(x[1] for x in u), sorted({x[2] for x in u})) for u in runs), reverse=True)[:6]
    # (where it is: each bone's p95, and the commands of the copy's frames with the largest p95, for the read of a cause)
    res['pose_bones'] = [pct(x, 0.95) if len(x) >= 30 else None for x in pbone]
    res['pose_cmds'] = sorted(((pct(v, 0.95), c, len(v)) for c, v in pcmd.items() if len(v) >= 30), reverse=True)[:4]
    res['pose_p50'] = pct(pd, 0.5) if len(pd) >= 30 else None
    res['pose_p95'] = pct(pd, 0.95) if len(pd) >= 30 else None
    return res


# An enemy's parts made at run time: (the enemy's names, the parts' names, at most one part of each name). A Talus's arms
# are Shooter-made actors of their own (research enemy/moves Talus.md), keyed by the spawn sync, so the once-a-second
# compare pairs them by key and cannot see a second set (each game's own and its copies of the other's all pair).
# A part's enemy: the nearest one within PART_NEAR that the parent pattern matches and, for a Stal head, whose name is the
# head's without "_Head" (a head finds a body at run time, research enemy/gaps/R5).
# A Stalnox's eye is its bone enemy's "head" (its BoneEnemyParam: HeadActorLinkKey Eye, HeadMaterialName Mt_Eye), a child
# of its holder slot Eye; the bones it tears off and throws (Rib, Chin, Arm_L) are its Shooter's reserve children.
PARTS = [(re.compile(r'^Enemy_Golem(?!_Little)(?!.*_Arm_[LR]$)(?!.*WeakPoint)'), re.compile(r'^Enemy_Golem.*_(Upper|Lower)_Arm_[LR]$')),
         (re.compile(r'^Enemy_(?!Giant_)\w+_Bone_(?!.*_Head)'), re.compile(r'^Enemy_\w+_Bone_\w*_Head\w*$')),
         (re.compile(r'^Enemy_Giant_Bone(_AllDay)?$'), re.compile(r'^Enemy_Giant_Bone_(Eye(_AllDay)?|Rib|Chin|Arm_L)$'))]


def mats_of(a):
    """(shown, found) of an enemy's part materials as bit masks: the record's "mats" (bit k shown, bit 8 + k found), or
    before it "mat" (found at 4 + k, four materials), None neither"""
    if 'mats' in a:
        return a['mats'] & 0xff, (a['mats'] >> 8) & 0xff
    if 'mat' in a:
        return a['mat'] & 0xf, (a['mat'] >> 4) & 0xf
    return None


def part_parent(part_name, parent_name):
    """whether parent_name can be the enemy of a part of that name"""
    if '_Head' in part_name:
        return parent_name == part_name.replace('_Head', '')
    return True
PART_NEAR = 25.0   # m: a part this near its enemy is counted as its
PART_STILL = 0.5   # m from where its game first showed it: a copy standing there
PART_PLACE_M = 1.0   # m: a part out of its enemy, its copy from its owner's (plus a quarter second of the owner's speed)
DRAWN_BONE_M = 1.5   # m: a bone's place from bone 0, owner against copy: the seconds' samples are each game's own frame and the
                     # copy runs ~70 ms behind, so a fast bone is a metre apart by that alone (a Talus walking, 0.99 m held 71 s in
                     # the talus-throw run; the pose test, same moment, measured 2.3 cm median, 50 cm worst)
DRAWN_ROOT_M = 1.0   # m: bone 0 from the model's place


def wrap10(x):
    """a difference of two places read on 10 m steps (the record's "b0"), to -5..5 m"""
    return x - 10.0 * round(x / 10.0)




TEX_ACTOR = re.compile(r'^Enemy_Golem(?!.*WeakPoint)')


def texture_check(SA, SB, names, report):
    """texture (the docstring above), per paired second; returns {id: seconds} of those shown in both games with no
    texture in one record or the other"""
    by_sec = [{int(round(x['t'])): x for x in S} for S in (SA, SB)]
    none = defaultdict(int)
    for sec in sorted(set(by_sec[0]) & set(by_sec[1])):
        acts = [{a['id']: a for a in by_sec[g][sec].get('a', []) if alive(a.get('st', 0)) and TEX_ACTOR.match(a['n'])} for g in (0, 1)]
        for i in sorted(set(acts[0]) & set(acts[1])):
            a, b = acts[0][i], acts[1][i]
            if a.get('st') in (3, 6) or b.get('st') in (3, 6) or a.get('ds') or b.get('ds'):
                continue   # (an arm asleep in its reserve: no one sees it, and it is painted when it is prepared)
            names[i] = a['n']
            ta, tb = a.get('tx'), b.get('tx')
            if not ta or not tb:
                none[i] += 1
                continue
            # (by the texture's number, the place in the array being each game's own; by the value where a number is not known)
            same = len(ta) == len(tb) and all(x[0] == y[0] if x[0] >= 0 and y[0] >= 0 else x[1] == y[1] for x, y in zip(ta, tb))
            if not same:
                report('texture', i, sec, f"the ground's texture its model shows, per material (number, value): A {ta}, B {tb}")
    return none


def parts_check(SA, SB, names, report, stood=((), ()), framed=frozenset()):
    """parts-count, parts-double, part-stuck and part-place (the docstring above), per paired second"""
    first_at = [{}, {}]   # (game) part id -> where that game first showed it
    by_sec = [{int(round(x['t'])): x for x in S} for S in (SA, SB)]
    prev = [{}, {}]
    for sec in sorted(set(by_sec[0]) & set(by_sec[1])):
        snaps = (by_sec[0][sec], by_sec[1][sec])
        acts = [{a['id']: a for a in x.get('a', []) if alive(a.get('st', 0))} for x in snaps]
        for g in (0, 1):
            for i, a in acts[g].items():
                first_at[g].setdefault(i, a['p'])
        for pre, part in PARTS:
            parents = [i for i in acts[0] if i in acts[1] and pre.match(acts[0][i]['n'])]
            # (each part shown in both games against its enemy, by game 0's places: run by the same game or a FAIL)
            for i, a in acts[0].items():
                if not part.match(a['n']) or i not in acts[1]:
                    continue
                near = [(dist(acts[0][pi]['p'], a['p']), pi) for pi in parents if part_parent(a['n'], acts[0][pi]['n'])]
                near = [x for x in near if x[0] <= PART_NEAR]
                if not near:
                    continue
                pi = min(near)[1]
                if any(acts[g][i].get('ds') and acts[g][i].get('st') != 6 for g in (0, 1)):
                    continue   # (a part in its death, a thrown Talus arm landed: its death is the game's that threw it)
                # (asleep after it, the arm between two throws, it is judged: the game that runs its Talus wakes it for
                # the next throw. Left out with the rest before, the survey's talus-throw run read no part-owner while
                # its left arms stayed B's and its right arms A's through five changes of the Talus's owner)
                po = [g for g in (0, 1) if acts[g][i].get('r') == 'o']
                eo = [g for g in (0, 1) if acts[g][pi].get('r') == 'o']
                if len(po) == 1 and len(eo) == 1 and po != eo:
                    names[i] = a['n']
                    report('part-owner', i, sec, f"run by game {'AB'[po[0]]}, its enemy {acts[0][pi]['n']} {pi} by game {'AB'[eo[0]]}")
            for pi in parents:
                names[pi] = acts[0][pi]['n']
                counts = []
                for g in (0, 1):
                    pp = acts[g][pi]['p']
                    # (each part counted for its nearest enemy only: Stal bodies of one name stand together)
                    mine = []
                    for a in acts[g].values():
                        if not part.match(a['n']) or dist(a['p'], pp) > PART_NEAR:
                            continue
                        rivals = [dist(acts[g][q]['p'], a['p']) for q in parents if q != pi and q in acts[g] and part_parent(a['n'], acts[g][q]['n'])]
                        if part_parent(a['n'], acts[g][pi]['n']) and all(dist(a['p'], pp) <= r for r in rivals):
                            mine.append(a)
                    counts.append(len(mine))
                    per = defaultdict(list)
                    for a in mine:
                        per[a['n']].append(a['id'])
                    for n, ids in per.items():
                        if len(ids) > 1:
                            report('parts-double', pi, sec, f"game {'AB'[g]} has {len(ids)} {n} about it ({', '.join(sorted(ids))})")
                if counts[0] != counts[1]:
                    report('parts-count', pi, sec, f'its parts number {counts[0]} in A and {counts[1]} in B')
        # (of an enemy one game runs and the other shows as its copy: one no game runs ("r", resting: both Links far, or
        # parked by the battle LOD manager) or not yet synced ("l") is drawn by each game's own idle, and a camp 1.6 km
        # from both Links read 1.5 to 2.0 m apart in its WaitAtCamp in one game and Squat in the other: build/takes-lynel,
        # the tester's play of 2026-11-22)
        # what is drawn: bones and the body's offset from its actor (records with "bn"), not in a second either game's
        # world stood: a game in a menu draws its copies as they stood. In the survey's horriblin-hang run each game that
        # had just given its Horriblins away at its own stand ("offered (this game's world stands)") drew them where they
        # had hung for 2 s while their actors followed the new owner 1.9 m, which read as 8.1 m on the raw 10 m steps
        if any(x <= snaps[g]['t'] + 0.5 and snaps[g]['t'] - 0.5 <= y for g in (0, 1) for x, y in stood[g]):
            continue
        for i, a in acts[0].items():
            b = acts[1].get(i)
            # (of an enemy one game runs and the other shows as its copy: one no game runs ("r", resting: both Links far,
            # or parked by the battle LOD manager) or not yet synced ("l") is drawn by each game's own idle, and a camp
            # 1.6 km from both Links read 1.5 to 2.0 m apart in its WaitAtCamp in one game and Squat in the other:
            # build/takes-lynel, the tester's play of 2026-11-22)
            if not b or 'bn' not in a or 'bn' not in b or a.get('rag') or b.get('rag') or {a.get('r'), b.get('r')} != {'o', 'c'}:
                continue
            if (i, sec) in framed:   # (judged every frame there, the copy at its lag: drawn pose below)
                continue
            # (nor a model either game does not draw: asleep (state 3 or 6) or hidden (its drawn bit clear, its not-drawn mask
            # set). It is not posed, and its bones stand where it was last drawn: a Talus's arm, asleep between two
            # throws, read bone 0 9 m from its actor in the parts-hang builder's talus-throw run)
            if any(x.get('st') in (3, 6) or not x.get('vis', 1) or x.get('hide') for x in (a, b)):
                continue
            if any(x.get('vw', 3) != 3 for x in (a, b)):
                # (nor where either game does not draw it in a camera ("vw", the LOD view class): a copy not drawn is not
                # posed. A Keese's and a Fire Chuchu's copies held bone 0 still for 3 and 7 s while their actors followed
                # their owners within 0.2 m, read as 1.0 to 1.4 m, the survey's gate batch 1)
                continue
            worst = max((dist(x, y) for x, y in zip(a['bn'], b['bn'])), default=0)
            d0 = math.sqrt(sum(wrap10(a['b0'][k] - b['b0'][k]) ** 2 for k in range(3))) if 'b0' in a and 'b0' in b else 0.0
            # (bone 0's place moves with the enemy, and the two samples are each game's own moment, the copy showing its
            # owner of about 80 ms before: as "pos", a quarter second of the owner's speed more)
            og = 0 if a.get('r') == 'o' else 1
            po = prev[og].get(i)
            spd = dist(acts[og][i]['p'], po) if po is not None else 0.0
            if worst > DRAWN_BONE_M or d0 > DRAWN_ROOT_M + 0.25 * spd:
                names[i] = a['n']
                report('drawn-pose', i, sec, f"bones from bone 0 up to {worst:.2f} m apart, bone 0 drawn {d0:.2f} m apart "
                       f"(A {', '.join(f'{v:.2f}' for v in a.get('b0', []))}, B {', '.join(f'{v:.2f}' for v in b.get('b0', []))}, on 10 m steps)")
        for pre, part in PARTS:
            parents = [i for i in acts[0] if i in acts[1] and pre.match(acts[0][i]['n'])]
            # what an enemy's model shows of its parts, of the materials found in both games
            for pi in parents:
                ma, mb = (mats_of(acts[g][pi]) for g in (0, 1))
                if ma is None or mb is None:
                    continue
                found = ma[1] & mb[1]
                if (ma[0] ^ mb[0]) & found:
                    report('parts-shown', pi, sec, f'its part materials shown: A {ma[0]:07b}, B {mb[0]:07b} (found in both {found:07b}; '
                           f'bit k the k-th of its kind\'s list, from the right)')
            # a copy of a part that stays where it was first shown while its owner's moves
            for g in (0, 1):
                for i, a in acts[g].items():
                    if a.get('r') != 'c' or not part.match(a['n']) or i not in acts[1 - g] or acts[1 - g][i].get('r') != 'o':
                        continue
                    o, op = acts[1 - g][i], prev[1 - g].get(i)
                    if (dist(a['p'], first_at[g][i]) <= PART_STILL and dist(o['p'], a['p']) > 3 and op is not None
                            and dist(o['p'], op) > 1):
                        names[i] = a['n']
                        report('part-stuck', i, sec, f"game {'AB'[g]}'s copy stands at {', '.join(f'{v:.1f}' for v in a['p'])}, where it "
                               f"was first shown, its owner's {dist(o['p'], a['p']):.1f} m off and moving")
            # where a part is: awake in the game that runs it, its copy awake in the other within PART_PLACE_M; asleep or
            # hidden in the game that runs it, not awake in the other (the tester's Stalnox play, 2026-11-22: the owner's
            # eye lay on the ground, the other game had no eye out and showed it in the head). A part in its death is the
            # game's that runs it alone.
            for g in (0, 1):
                for i, a in acts[g].items():
                    if not part.match(a['n']) or a.get('ds'):
                        continue
                    b = acts[1 - g].get(i)
                    # (asleep is state 3 or 6, as the runtime's COOP_STATE_ASLEEP: a Stal head sleeps in its body's slot in
                    # state 3 from its making until a wake. Read as out, the heads a copy body's game had made asleep read
                    # "out in game B as a copy" 40 to 46 s in the tester's follow play of 2026-12-18)
                    out_a = a.get('st') not in (3, 6) and not a.get('hide')
                    out_b = b is not None and b.get('st') not in (3, 6) and not b.get('hide')
                    if a.get('r') == 'o':
                        if out_a and not out_b:
                            names[i] = a['n']
                            report('part-place', i, sec, f"out in game {'AB'[g]}, which runs it, at {', '.join(f'{v:.1f}' for v in a['p'])}; "
                                   f"{'asleep or hidden' if b is not None else 'not shown'} in game {'AB'[1 - g]}")
                        elif out_a:
                            op = prev[g].get(i)
                            d, spd = dist(a['p'], b['p']), (dist(a['p'], op) if op is not None else 0.0)
                            if d > PART_PLACE_M + 0.25 * spd:
                                names[i] = a['n']
                                report('part-place', i, sec, f"out in both games, game {'AB'[1 - g]}'s copy {d:.2f} m from the owner's")
                    elif a.get('r') == 'c' and out_a and (b is None or not out_b):
                        names[i] = a['n']
                        report('part-place', i, sec, f"out in game {'AB'[g]} as a copy; {'asleep or hidden' if b is not None else 'not shown'} "
                               f"in game {'AB'[1 - g]}")
        # where every relation-keyed part sits (the record's "part" entries: a Talus's ore, a Gleeok's head marks, any
        # holder or Shooter child the enemy sync does not list): awake in both games, the copy's within PART_PLACE_M of its
        # owner's, plus a quarter second of the owner's speed for the copy's lag (the lead, 2026-11-24)
        for g in (0, 1):
            for i, a in acts[g].items():
                if not a.get('part') or a.get('r') != 'o' or a.get('st') in (3, 6):
                    continue
                b = acts[1 - g].get(i)
                if b is None or b.get('r') != 'c' or b.get('st') in (3, 6):
                    continue
                part_sits_n[0] += 1
                op = prev[g].get(i)
                d, spd = dist(a['p'], b['p']), (dist(a['p'], op) if op is not None else 0.0)
                if d > PART_PLACE_M + 0.25 * spd:
                    names[i] = a['n']
                    report('part-sits', i, sec, f"game {'AB'[1 - g]}'s copy {d:.2f} m from its owner's in game {'AB'[g]}")
        prev = [{i: a['p'] for i, a in acts[g].items()} for g in (0, 1)]


part_sits_n = [0]   # (seconds a relation-keyed part was compared, both games awake: printed with the parts)


def animal_class(n):
    # (history/PLAN.md "Animals: one world": its classes, by name)
    if n.startswith('GameRomHorse'):
        return 'horse'
    if not n.startswith('Animal_'):
        return None
    if n.endswith('_Swarm'):
        return 'swarm'
    if n.startswith('Animal_Fish'):
        return 'fish'
    if n.startswith('Animal_Insect'):
        return 'insect'
    if any(n.startswith('Animal_' + b) for b in ('LittleBird', 'SkyLittleBird', 'Crow', 'SkyCrow', 'Gull', 'SkyGull', 'Pigeon',
                                                  'SkyPigeon', 'Hawk', 'Heron', 'WildDuck', 'Ptarmigan')):
        return 'bird'
    if n.startswith('Animal_Horse') or n.startswith('Animal_Donkey'):
        return 'scenery'
    return 'land'


def animals_line(SA, SB, kinds, names, u_held):
    # Per class of animal (history/PLAN.md "Animals: one world"): how many were listed, in both games or one, how many the sync
    # took ("o" or "c" somewhere) or not ("u"), the gait's share alike, and which findings held: of the synced ones (also
    # counted above), and apart of those the sync did not take ("u" in both records: not counted above, the control's).
    ids = [defaultdict(set), defaultdict(set)]
    role = defaultdict(set)
    for g, S in ((0, SA), (1, SB)):
        for s in S:
            for a in s['a']:
                c = animal_class(a.get('n', ''))
                if c:
                    ids[g][c].add(a['id'])
                    role[a['id']].add(a.get('r'))
    classes = sorted(set(ids[0]) | set(ids[1]))
    if not classes:
        return
    print('  animals (history/PLAN.md "Animals: one world"), by class:')
    for c in classes:
        both, one = ids[0][c] & ids[1][c], ids[0][c] ^ ids[1][c]
        allc = ids[0][c] | ids[1][c]
        synced = sum(1 for i in allc if role[i] & {'o', 'c'})
        found, ufound = defaultdict(int), defaultdict(int)
        for kind, lst in kinds.items():
            for i, _ in lst:
                if animal_class(names.get(i, '')) == c:
                    found[kind] += 1
        for (kind, i) in u_held:
            if animal_class(names.get(i, '')) == c:
                ufound[kind] += 1
        ga = sum(gait_n[i][0] for i in allc if i in gait_n)
        gt = sum(gait_n[i][1] for i in allc if i in gait_n)
        fs = ', '.join(f'{k} {v}' for k, v in sorted(found.items())) or 'none'
        us = ', '.join(f'{k} {v}' for k, v in sorted(ufound.items())) or 'none'
        gs = f', gait alike {ga} of {gt} s ({100.0 * ga / gt:.0f} %)' if gt else ''
        print(f'    {c:8} {len(allc)} listed: {len(both)} in both, {len(one)} in one only; {synced} synced, '
              f'{len(allc) - synced} not taken ("u"){gs}; findings held: synced {fs}; not taken {us}')


# ---- Horses and animals (history/PLAN.md "Animals: one world", gate 1) ---------------------------------------------------------
AN_NEAR = 60.0       # an animal is judged in a second it stands within this of both games' own Links (horizontal)
AN_SHARE = 0.02      # pos and anim: under this share of the class's paired seconds
GAIT_SHARE = 0.95    # the gait alike (GAIT_STX, compare_snaps' "gait") in this share of the seconds both games read it
AN_DEAD_S = 1.0      # dead in both games within this of each other
AN_TABLE = re.compile(r'coop: en: table: (\d+) entries .* peak (\d+) of (\d+) entries, (\d+) entries refused')
AN_SENT = re.compile(r'coop: an: sent: (\d+) states, (\d+) bytes with their MOUNTs in the last second \(to each peer\); budget (\d+); (\d+) animals run here, (\d+) frames of one dropped a tier')
AN_TIERS = re.compile(r'coop: an: tiers \([^)]*\):(.*)$')
AN_TIER = re.compile(r'([0-9a-f]{16}):(\d)/(\d)(k?)@(\d+)')
AN_LAND = ('Animal_Bear', 'Animal_Boar', 'Animal_Bull', 'Animal_Cassowary', 'Animal_SkyCassowary', 'Animal_Cow', 'Animal_Deer',
           'Animal_Doe', 'Animal_Elk', 'Animal_Dog', 'Animal_Fox', 'Animal_Goat', 'Animal_WildGoat', 'Animal_Sheep', 'Animal_Kokko',
           'Animal_Pao', 'Animal_RupeeRabbit', 'Animal_Squirrel', 'Animal_Sunazarashi', 'Animal_Wolf')
AN_BIRD = ('Animal_LittleBird', 'Animal_Crow', 'Animal_Gull', 'Animal_Pigeon', 'Animal_Hawk', 'Animal_Heron', 'Animal_WildDuck',
           'Animal_Ptarmigan', 'Animal_Sky')

AN_SKY_LAND = ('Animal_SkyCassowary',)   # (a land animal whose name begins as the sky birds' forms do)


def an_class(name):
    """'horse', 'land', 'bird', 'swarm', 'fish', 'insect', 'scenery' (a scenery horse or an event donkey: no brain),
    'other', or None (not an animal)"""
    if not name:
        return None
    if name.startswith('GameRomHorse'):
        return None if name.startswith(('GameRomHorseSaddle', 'GameRomHorseReins')) else 'horse'
    if not name.startswith('Animal_'):
        return None
    if name.endswith('_Swarm'):
        return 'swarm'
    if name.startswith(('Animal_Horse_', 'Animal_Donkey_')):
        return 'scenery'
    if name.startswith('Animal_Fish'):
        return 'fish'
    if name.startswith(('Animal_Insect', 'Animal_UnderInsect')):
        return 'insect'
    if name.startswith(AN_SKY_LAND):
        return 'land'
    if name.startswith(AN_BIRD):
        return 'bird'
    if name.startswith(AN_LAND):
        return 'land'
    return 'other'


def gait_judged(SA, SB, gl, names, fail):
    """A quadruped enemy's gait (a Lynel, a Hinox: the record's every-frame "g" lines), each copy frame against its
    owner's at the copy's lag: under GAIT_SHARE of its seconds alike is a FAIL. Horses and animals are the animals
    section's (animals_judged)."""
    role = {}
    for k, S in enumerate((SA, SB)):
        for sn in S:
            for a in sn['a']:
                role[(a['id'], int(sn['t']), k)] = a.get('r')

    def owner_of(i, s):
        ra, rb = role.get((i, s, 0)), role.get((i, s, 1))
        return 0 if (ra, rb) == ('o', 'c') else 1 if (ra, rb) == ('c', 'o') else None
    for i in sorted(set(gl[0]) & set(gl[1])):
        if an_class(names.get(i, '')):
            continue
        ok, n = gait_alike(gl, i, owner_of)
        if n < 10:
            continue
        print(f'Gait (every frame, the copy at its lag): {names.get(i, "?")} {i}: alike in {ok} of {n} seconds ({100.0 * ok / n:.1f} %)')
        if ok < GAIT_SHARE * n:
            fail.append(f'{names.get(i, "?")} {i}: gait alike in {100.0 * ok / n:.1f} % of seconds (the bar {100 * GAIT_SHARE:.0f} %)')


def animals_judged(args, SA, SB, FA, FB, held, names, fail, classes=('horse', 'land'), judge=True):
    """Gate 1's conditions per class of horses and animals, for each animal within AN_NEAR of both games' own Links in a
    second both record: no missing, unpaired or dup; pos and anim under AN_SHARE of the paired seconds; the gait
    (the record's "gq": RequestGear the same, StickX within GAIT_STX) alike in GAIT_SHARE of the seconds both read
    it; no near or kept animal dropped a send tier (the "an: tiers" lines); an animal dead in one game dead in the other within AN_DEAD_S; and, from the logs, the entries
    the enemy table held at most and refused (EN_N), and the animals' bytes a second against their budget. Only the
    classes given are judged (gate 1: horses and land animals); the others are listed. Returns (judged, the held keys
    of animals): the main count leaves those out, judged here or not at all. judge False (an enemy run: neither game
    logged "coop: mount: on" and --animals was not given): every animal is listed, as information, and fails nothing;
    since 2026-11-23 the record lists each game's own animals, which differ by design while the setting is off."""
    print('Horses and animals (history/PLAN.md "Animals: one world"):' + ('' if judge else
          ' information only, not judged (no "coop: mount: on" in either log and no --animals: a control run takes --animals)'))
    if not judge:
        fail = []   # (listed, not counted)
    bysec = [{int(x['t']): x for x in S} for S in (SA, SB)]
    secs = sorted(set(bysec[0]) & set(bysec[1]))
    start = next((s + SETTLE for s in secs if bysec[0][s].get('me') and bysec[1][s].get('me')), None)
    judged_s = defaultdict(set)    # class -> {(id, sec)} within AN_NEAR of both Links
    paired_s = defaultdict(set)    # class -> {(id, sec)} also listed by both games
    roles = defaultdict(Counter)   # class -> role pairs seen (A's then B's)
    owner_of = {}                  # (id, sec) -> 0 / 1, the game that runs it ("o", the other "c")
    dead_at = [{}, {}]             # id -> first second dead in that game
    cls_of = {}
    for s in secs:
        if start is None or s < start:
            continue
        snap = [bysec[0][s], bysec[1][s]]
        own = [x['links'][0] if x.get('links') else None for x in snap]
        if not own[0] or not own[1]:
            continue
        acts = [{a['id']: a for a in snap[k]['a']} for k in (0, 1)]
        for k in (0, 1):
            for i, a in acts[k].items():
                c = an_class(a['n'])
                if c:
                    cls_of[i] = c
                    if (a.get('hp', 1) == 0 or not alive(a.get('st', 0))) and i not in dead_at[k]:
                        dead_at[k][i] = s
        for i in sorted(set(acts[0]) | set(acts[1])):
            c = cls_of.get(i)
            if not c:
                continue
            x = acts[0].get(i) or acts[1].get(i)
            if hdist(x['p'], own[0]) > AN_NEAR or hdist(x['p'], own[1]) > AN_NEAR:
                continue
            judged_s[c].add((i, s))
            if i in acts[0] and i in acts[1]:
                paired_s[c].add((i, s))
                ra, rb = acts[0][i].get('r', '?'), acts[1][i].get('r', '?')
                roles[c][ra + rb] += 1
                if ra == 'o' and rb == 'c':
                    owner_of[(i, s)] = 0
                elif rb == 'o' and ra == 'c':
                    owner_of[(i, s)] = 1
    # the held findings by class, in the judged seconds
    found = defaultdict(lambda: defaultdict(set))   # class -> kind -> {(id, sec)}
    mine = []
    for (kind, i), occ in held.items():
        c = cls_of.get(i) or an_class(names.get(i))
        if not c:
            continue
        mine.append((kind, i))
        for sec, _ in occ:
            if (i, sec) in judged_s.get(c, ()):
                found[c][kind].add((i, sec))
    # the gait: every frame at the copy's lag where the record has "g" lines (gait_alike), else the seconds' "gq"
    gl = gait_lines(args)
    gait = defaultdict(lambda: [0, 0])   # class -> [seconds alike, seconds compared]
    gait_how = 'the copy at its lag, every frame' if gl[0] or gl[1] else "each game's own moment, once a second"
    if gl[0] or gl[1]:
        for i in sorted(set(gl[0]) & set(gl[1])):
            c = cls_of.get(i)
            if c:
                ok, n_ = gait_alike(gl, i, lambda i_, s_: owner_of.get((i_, s_)), judged_s[c])
                gait[c][0] += ok
                gait[c][1] += n_
    else:
        synced = {i for (i, _s) in owner_of}
        for i, (ok, tot) in gait_n.items():
            c = cls_of.get(i)
            if c and i in synced:
                gait[c][0] += ok
                gait[c][1] += tot
    judged = False
    for c in sorted(set(judged_s) | set(gait)):
        j, p = len(judged_s[c]), len(paired_s[c])
        ids = len({i for i, _ in judged_s[c]})
        f = found[c]
        print(f"  {c:8} {ids} animals, {j} animal-seconds within {AN_NEAR:.0f} m of both Links, {p} listed by both; roles (A then B) "
              + ', '.join(f'{k} {n}' for k, n in roles[c].most_common(4)))
        cnt = {k: len(f[k]) for k in f}
        if cnt:
            print('           findings (animal-seconds): ' + ', '.join(f'{k} {n}' for k, n in sorted(cnt.items())))
        g = gait.get(c)
        if g and g[1]:
            print(f'           gait alike (RequestGear the same, StickX within {GAIT_STX}; {gait_how}) in {g[0]} of {g[1]} seconds ({100.0 * g[0] / g[1]:.1f} %)')
        if c not in classes:
            print(f'           (class {c}: listed, not judged by this gate)')
            continue
        if not j:
            continue
        judged = True
        for k in ('missing', 'unpaired', 'dup'):
            if cnt.get(k):
                fail.append(f'animals ({c}): {cnt[k]} animal-seconds "{k}" within {AN_NEAR:.0f} m of both Links')
        for k in ('pos', 'anim'):
            if p and cnt.get(k, 0) >= AN_SHARE * p:
                fail.append(f'animals ({c}): "{k}" in {cnt[k]} of {p} paired animal-seconds ({100.0 * cnt[k] / p:.1f} %, the bar {100 * AN_SHARE:.0f} %)')
        if cnt.get('owner'):
            fail.append(f'animals ({c}): {cnt["owner"]} animal-seconds not run for all by exactly one game')
        if not g or not g[1]:
            fail.append(f'animals ({c}): no gait compared in both games (the record\'s "gq": an older build, or no quadruped synced)')
        elif g[0] < GAIT_SHARE * g[1]:
            fail.append(f'animals ({c}): gait alike in {100.0 * g[0] / g[1]:.1f} % of the seconds both read it (the bar {100 * GAIT_SHARE:.0f} %)')
    # deaths: an animal dead in one game is dead in the other within AN_DEAD_S
    deaths = 0
    for i, c in sorted(cls_of.items()):
        if c not in classes:
            continue
        da, db = dead_at[0].get(i), dead_at[1].get(i)
        if da is None and db is None:
            continue
        deaths += 1
        if da is None or db is None or abs(da - db) > AN_DEAD_S:
            fail.append(f'animals ({c}): {names.get(i, "?")} {i} dead in A at {da}, in B at {db}')
        else:
            print(f'  dead in both: {names.get(i, "?")} {i} (A {da}, B {db})')
    print(f"  deaths judged: {deaths} (their drops are the loot audit's, sync_audit.py, not this check)")
    # the table and the bytes, from the logs
    for d, who in ((args[0], 'A'), (args[1], 'B')):
        peak, size, refused, sent, nt, bad, groups = 0, 0, 0, [], 0, [], []
        for l in log_lines(d):
            m = AN_TABLE.search(l)
            if m:
                peak, size, refused = max(peak, int(m.group(2))), int(m.group(3)), int(m.group(4))
            m = AN_SENT.search(l)
            if m:
                sent.append((int(m.group(2)), int(m.group(3)), int(m.group(5))))
                groups.append([])   # (the tier lines that follow, up to the next "sent", are that second's: coop_an_second)
            m = AN_TIERS.search(l)
            if m:
                for x in AN_TIER.finditer(m.group(1)):
                    nt += 1
                    worst, base, kept = int(x.group(2)), int(x.group(3)), bool(x.group(4))
                    if groups:
                        groups[-1].append((worst, base, kept))
                    if worst > base and (base == 0 or kept):
                        bad.append(f'{x.group(1)} tier {worst} of {base}{" kept" if kept else ""} at {x.group(5)} m')
        # (the budget cuts the farthest first: one within 40 m of another Link (base tier 0) or kept (aiming at a
        # Link, in a battle verb, ridden) never drops a tier: coop_animal.c, the lead's rule of 2026-11-23)
        if nt:
            print(f'  {who}: {nt} animal-seconds of tiers; a near or kept one dropped in {len(bad)}' + (f': {bad[0]}' if bad else ''))
            if bad:
                fail.append(f'animals: game {who}: a near or kept animal dropped a tier in {len(bad)} animal-seconds ({bad[0]})')
        if size:
            print(f'  {who}: the enemy table held at most {peak} of {size} entries; {refused} entries refused for a full table')
        if sent:
            over = [b for b, bud, _ in sent if b > bud]
            print(f'  {who}: animals sent {pct([b for b, _, _ in sent], 0.5):.0f} bytes a second (median), {max(b for b, _, _ in sent)} at most, '
                  f'budget {sent[-1][1]}; over it in {len(over)} of {len(sent)} seconds; {sum(x for _, _, x in sent)} animal-frames dropped a tier')
            # (over the budget, a second fails only when an animal the budget could cut stayed at its tier: not kept
            # and not yet once a second. The kept ones (within 40 m, aiming at a Link, in a battle verb, ridden) never
            # drop, by the lead's rule of 2026-11-23, and what they cost is reported)
            uncut, kept_over = 0, []
            for (b_, bud, _), grp in zip(sent, groups):
                if b_ <= bud:
                    continue
                kept_over.append(sum(1 for _, _, kp in grp if kp))
                uncut += any(not kp and w == bs and bs < 3 for w, bs, kp in grp)
            if over:
                print(f'  {who}: over the budget in {len(over)} seconds with {pct(kept_over, 0.5) if kept_over else 0:.0f} kept animals (median) '
                      f'that never drop; in {uncut} of them an animal the budget could cut was not cut')
            if uncut:
                fail.append(f'animals: game {who} was over its animal budget in {uncut} seconds with an animal left uncut')
    if not judge:
        return False, mine
    # (the per-copy motion lines of "Every frame" above, of a horse or an animal: its command the same under 95 % of
    # frames, its clip's steps held or jumped over its owner's, its phase. They fail the run as an enemy's do and are
    # gate 1's too, the lead's word of 2026-11-23: what a player sees as stutter)
    motion = [f_ for f_ in fail if f_.startswith(('Animal_', 'GameRomHorse')) and '(run by' in f_]
    print(f"  per-copy motion: {len(motion)} of the 'Every frame' fails are a horse's or an animal's (counted for the gate)"
          + (': ' + '; '.join(motion[:4]) + (' ...' if len(motion) > 4 else '') if motion else ''))
    if not judged:
        print(f'  NOT JUDGED here: no {" or ".join(classes)} within {AN_NEAR:.0f} m of both Links in a second both recorded')
    return judged, mine


# ---- The census (docs/coop/census.md): what one game made that the other did not.
CENSUS_PAIR_M = 4.0    # a creation pairs with the other game's of the same name within this distance
CENSUS_PLACED_M = 0.5  # a thing no enemy made, at the other game's no-maker make of its name this near at any time: map-placed (census_judged)
CENSUS_PAIR_S = 20.0   # and within this time, the nearest in time taken (PC clock, each creation stamped when the game marks it
                       # created): the two games load an area seconds apart (build/survey-census2: the camp's FireFruit, 50 in
                       # A and 105 in B and none paired at 3 s, B's load some 5 s after A's)
CENSUS_NEAR_M = 120.0  # judged only where the other game had a Link (its own or a stand-in) this near at that second
CENSUS_OWN_M = 90.0    # and a thing no enemy made, a map-placed one, only where the other game's own Link was this near
CENSUS_FRUIT_M = 57.0  # and the element field of a fruit the map hangs on a tree, at that fruit's place: each game makes it
                       # live only while its own Link is within about 57 m, flickers it made-while-going at 63 to 66 m and
                       # drops it at 60 to 73 m (build/beh-live-bow, -spear, -two-hand: the three FireFruit of the
                       # Obj_TreeChemical_B_01 at -61 129 609, B's own Link 56.7 m off made them, A's never nearer than 65.8 m)
CENSUS_FRUIT_AT = 0.3  # a field this near a placed fruit's place is that fruit's (the tree's fields lay within 0.01 m of theirs)
def open_romfs(root):
    """the extracted romfs (this checkout's build\\extracted\\v143\\romfs, else the main checkout's) as
    coop_mode_keys.RomFS, or None when neither is there"""
    roms = [os.path.join(root, 'build', 'extracted', 'v143', 'romfs')]
    main = record.main_checkout()
    if main:
        roms.append(os.path.join(main, 'build', 'extracted', 'v143', 'romfs'))
    rom_dir = next((p for p in roms if os.path.isdir(p)), None)
    if rom_dir is None:
        return None
    here = os.path.dirname(os.path.abspath(__file__))
    for p in (here, os.path.dirname(here)):
        if p not in sys.path:
            sys.path.insert(0, p)
    from pathlib import Path
    from coop_mode_keys import RomFS
    return RomFS(Path(rom_dir))


# An animal's reach for "missing": DisplayRadius + DeleteRadiusOffset of the kind's 1.4.3 RSDB/ActorInfo row, the
# radius of the far unload (each actor's own lifetime function main+0x2f48a0 asks its delete once every observer is
# beyond it, docs/coop/facts/engine.md 4.3; coop_enemy.c keep_range_of): Insect_H, _T and _P 45 + 10 = 55 m, _Q and _E
# 50, _S 60, 50 to 110 by kind; the little birds 55, the herons 100; capped at MISS_NEAR. Beyond it of the other game's
# Link that game deletes an animal of its own as far, and a copy made there too, so the one-game animal cannot be shown
# there and is no miss (the Sandworm record's four LittleBird_E at 56 and 57 m). What holds that: [read] the far test
# deletes an actor once every observer pair is out of range, pair 0 at that radius and the others at 40 m more
# (facts/engine.md 4.3); [measured] game B deleted camp Juniors as far 2 s after its Link stood 176 m off, past their
# 150 + 10 m (coop_enemy.c keep_range_of, build/beh-e1b-one-hand), so no observer near the Link held them to 200 m;
# [inferred] observer 0 is the Link. The metric, the row's R+0xb0, is across the ground for every Animal_ row (none
# has the key, and its default is EuclideanXZ [read: docs/coop/facts/engine.md 4.3]), as this check measures. The
# CalcRadius (the DisplayRadius again for every insect kind but Insect_EP) is not used: the ActorInfo parser
# main+0x8798c0 stores it at the row's +0x90, and the lifetime function reads it there in a second range, CalcRadius
# plus the row's +0x98, taken for the classes with [[P+0x18]+0xbc] bit 17 (main+0x2f5290 on), which was not followed
# further; its use as a bound of the update is not read. In the move tour
# records of 2026-11-26 (build/night-moves, 16 places) 170 of the 171 first listings of a game's own insects (roles o
# and l) came within the kind's CalcRadius of that game's Link (a correlation, not a read): between the CalcRadius and
# the far range the game may not update it, which this reach still counts as missing (the Sandworm record's three
# LittleBird_E at 47 to 51 m, 38 of the night records' insects at 45 to 55 m; horizontal, as the
# rest of this check), and MISS_NEAR for a kind the table does not give or with no romfs to read it from (said once).
ANIMAL_CACHE_V = '# check.py animal far range v1'
_ANIMAL_REACH = None


def animal_reach(name):
    """the reach within which a one-game actor named name counts as missing: its ActorInfo DisplayRadius +
    DeleteRadiusOffset for an Animal_ kind (read once from the extracted romfs, cached in
    build\\animal_far_range.tsv), else MISS_NEAR"""
    global _ANIMAL_REACH
    if not name or not name.startswith('Animal_'):
        return MISS_NEAR
    if _ANIMAL_REACH is None:
        root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
        cache = os.path.join(root, 'build', 'animal_far_range.tsv')
        got = {}
        try:
            with open(cache, encoding='utf-8') as f:
                lines = f.read().splitlines()
            if lines and lines[0] == ANIMAL_CACHE_V:
                for l in lines[1:]:
                    n, r = l.split('\t')
                    got[n] = float(r)
            else:
                lines = None
        except OSError:
            lines = None
        if lines is None:
            rom = open_romfs(root)
            if rom is not None:
                import byml
                try:
                    for row in byml.read(rom.unzs(rom.read('RSDB/ActorInfo.Product.143.rstbl.byml.zs'))):
                        n, r, o = str(row.get('__RowId', '')), row.get('DisplayRadius'), row.get('DeleteRadiusOffset')
                        if n.startswith('Animal_') and r is not None and o is not None and float(r) > 0 and float(o) >= 0:
                            got[n] = float(r) + float(o)
                except Exception:   # (a table the reader can't take: the flat reach)
                    got = {}
                if got:
                    os.makedirs(os.path.dirname(cache), exist_ok=True)
                    with open(cache, 'w', encoding='utf-8') as f:
                        f.write(ANIMAL_CACHE_V + '\n' + ''.join('%s\t%.1f\n' % kv for kv in sorted(got.items())))
        _ANIMAL_REACH = got
        if not got:
            print(f"  (the animals' far range not read: no extracted romfs or its ActorInfo; animals judged at {MISS_NEAR:.0f} m)")
    return min(MISS_NEAR, _ANIMAL_REACH.get(name, MISS_NEAR))


FRUIT_CACHE_V = '# check.py placed fruits v1'
_PLACED_FRUIT = None


def placed_fruits():
    """{(x, z) rounded to the metre: [(name, (x, y, z))]} of the fruits the map places (every Banc/MainField and
    Banc/MinusField actor whose Gyaml ends in "Fruit": the trees' fire, ice and shock fruit), read once from the extracted
    romfs (this checkout's build\\extracted\\v143\\romfs, else the main checkout's) and cached in this checkout's
    build\\census_placed_fruits.tsv; {} when neither is there (the rule that needs it is then not applied)"""
    global _PLACED_FRUIT
    if _PLACED_FRUIT is not None:
        return _PLACED_FRUIT
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    cache = os.path.join(root, 'build', 'census_placed_fruits.tsv')
    rows = []
    try:
        with open(cache, encoding='utf-8') as f:
            lines = f.read().splitlines()
        if lines and lines[0] == FRUIT_CACHE_V:
            for l in lines[1:]:
                n, x, y, z = l.split('\t')
                rows.append((n, (float(x), float(y), float(z))))
        else:
            lines = None
    except OSError:
        lines = None
    if lines is None:
        rom = open_romfs(root)
        if rom is None:
            _PLACED_FRUIT = {}
            return _PLACED_FRUIT
        for p, a in rom.banc_actors(('Banc/MainField/', 'Banc/MinusField/')):
            g, t = a.get('Gyaml', ''), a.get('Translate')
            if g.endswith('Fruit') and t:
                rows.append((g, (float(t[0]), float(t[1]), float(t[2]))))
        os.makedirs(os.path.dirname(cache), exist_ok=True)
        with open(cache, 'w', encoding='utf-8') as f:
            f.write(FRUIT_CACHE_V + '\n' + ''.join('%s\t%.3f\t%.3f\t%.3f\n' % (n, *xyz) for n, xyz in rows))
    out = {}
    for n, xyz in rows:
        out.setdefault((round(xyz[0]), round(xyz[2])), []).append((n, xyz))
    _PLACED_FRUIT = out
    return out


def hanging_fruit_at(p):
    """the name of the fruit the map places within CENSUS_FRUIT_AT of p, or None"""
    fr = placed_fruits()
    cx, cz = round(p[0]), round(p[2])
    for dx in (-1, 0, 1):
        for dz in (-1, 0, 1):
            for n, q in fr.get((cx + dx, cz + dz), ()):
                if math.dist(p[:3], q) <= CENSUS_FRUIT_AT:
                    return n
    return None
# A Link's or a stand-in's dressing at a load (census_judged): its own kinds of gear, and what of a Link's gear goes with it
DRESS_RX = re.compile(r'^(Armor_\d|Armor_Default|Accessory_|PurificationWave|Weapon_(Sheath|Quiver)_)|^Expand\w*Field_Player')
GEAR_RX = re.compile(r'^(Armor_|Weapon_|Accessory_|PurificationWave)|^Expand\w*Field_Player')
DRESS_MIN, DRESS_S, DRESS_M = 4, 1.0, 3.0
CENSUS_MIN = 2         # a name unpaired this many times in one game is a finding (with no maker known), in a record
                       # without the co-op code's makers ("mkby" lines, from 2026-11-25 on)
CENSUS_MIN_MARKED = 1  # and in one with them: a single one. With the mirror's copies, the equipment sync's makes and the
                       # stand-ins' gear unnamed, CENSUS_MIN 2 hid them, and with them a real miss (the census's single
                       # rows read 2026-11-25: survey-droppick5's B Bokoblin_Junior ate an Item_Meat_01 that stood 25 s,
                       # its copy in A played EatMeat with none; one a run, as the effects check's FX_TOL_N hid a move)
CENSUS_MARKED = {}     # a record's folder -> its "mkby" header (census_lines): it names those makers, and whether its birds,
                       # fish and insects are synced ("an")
CENSUS_MIN_MADE = 1    # and this many with its maker known: its parent by the relation, or an enemy within CENSUS_ARM_M in an
CENSUS_ARM_M = 10.0    # attack (a boss's one pillar, totem or minion: the miss the tester found by eye; the lead, 2026-11-24)
CENSUS_MAKER_S = 60.0  # the second pass: the same name and the same maker (a sync identity, the same in both games) within this
CENSUS_MAKER_M = 60.0  # time and place: a thrown rock flies, and the games load an area up to 27 s apart, the maker standing
                       # elsewhere then (build/moves-bokoblin1: each Bokoblin's two held rocks 30.6 m apart in the two games)
# Made by each game for itself, not a fault when the other game has none: (a regular expression on the actor's name,
# why). Kept short and explained; a name added here is one no sync is meant to carry.
CENSUS_OWN = [
    (r'^(Player|PlayerPuppet)', "a Link and the stand-ins: each game's own, the players' sync shows them"),
    (r'Arrow', "an arrow, and its copy before the object mirror makes it: the mirror's own record judges it"),
    (r'^Obj_Grass|Grass_?Cut|^Obj_.*Cut$', "grass and the like cut by a game's own Link: not synced"),
    (r'^(Area|.*Tag$|.*Sensor|Camera|SpotBgm)', "an area, a tag, a sensor or a camera: a game's own system actor"),
    (r'^Dm_', "a demo's actor, made by that game's own event"),
    # (each game's map streaming makes the merged-mesh groups about its own Link as it comes; the other game, its Link
    # there before, made them before the record: night-moves LikeLike_S, B's two at the frame the tour put its Link
    # 98 m, A's Link standing 56 m from them all along, and never paired in any record. The object mirror refuses them,
    # runtime/coop_players.c deny_pre: a copy asked for by name hung the actor manager)
    (r'^MergedActor', "a merged-mesh group of the map, made by each game's own map streaming about its own Link"),
]
# (an animal where the record does not sync it: before 2026-11-25 the birds, fish and insects were each game's own (the
# tours' hawks and herons, one a run in A or B alone, made by each game's area spawner), and the land animals before
# 2026-11-23 (runtime/coop_mount.c coop_mount_kind). A record with the "mkby" header
# says so ("an"); in one without it only the insects are left out, as before (build/survey-census2: 23 and 19 insects,
# none at the same place)
CENSUS_ANIMAL_OWN = "an animal, made by each game's own area spawner: this record syncs no birds, fish or insects (its census header; in a record from before it, the insects alone, as before)"
CENSUS_MAKER_OWN = {
    'mirror': "the object mirror's copy of the other game's object (runtime/coop_players.c, named in the record): the mirror's own record judges it",
    'equip': "the equipment sync's make in a copy enemy's slot, as its owner's enemy holds (runtime/coop_enemy_copy.c, named in the record): the equipment checks judge it",
    'standin': "a stand-in's gear, given by the players' sync (runtime/coop_players.c, named in the record): the players' census judges it",
}


MIRROR_EARLY_S, MIRROR_LATE_S = 1.0, 2.5   # a make is the object mirror's copy when the copy is first listed this near in time


def mirror_copies(d):
    """the object mirror's copies in that game of another game's objects (coop_players.c, the sync audit's "copies": each
    with an actor, once a second), as [[name, first second listed, place then, last second listed, place then]]: one per
    run of seconds a copy of one object is listed, a gap of over 1.5 s starting another (a copy let go and made again:
    inet-150 B's Weapon_Sword_108, object 2)"""
    path = logf(d, 'audit.jsonl')
    out, last = [], {}
    if not os.path.exists(path):
        return out
    for r in record.rows(path, has='"copies":[{'):
        t, me = r.get('t'), r.get('id')
        for c in r.get('copies') or []:
            if c.get('owner') == me or not c.get('p'):
                continue
            k = (c.get('owner'), c.get('id'), c.get('name'))
            if k not in last or t - last[k][3] > 1.5:
                last[k] = [c.get('name'), t, c['p'], t, c['p']]
                out.append(last[k])
            last[k][3], last[k][4] = t, c['p']
    return out


def census_lines(d):
    """[(kind, record)] of a game's "mk" and "rm" lines (runtime/coop_check.c census_frame), with its "s" lines' Links, and
    its "s" lines' actors listed under a key both games share (a placement's p, a spawn's r): key -> [name, [(t, place)]]"""
    mk, rm, links, lost, listed = [], [], [], 0, {}
    live, by_id, mb_wait = {}, {}, {}   # (live: address -> name; mb_wait: a maker's line before its make's, by address and name)
    path = logf(d, 'check.jsonl')
    if not os.path.exists(path):
        return mk, rm, links, lost, listed
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            if '"k":"mk' not in line and '"k":"rm"' not in line and '"k":"s"' not in line and '"mklost"' not in line:
                continue
            try:
                r = json.loads(line)
            except json.JSONDecodeError:
                continue
            k = r.get('k')
            if k == 'mk':
                # (one per actor: the game marks one created more than once, at state 3 and again at 4, and records
                # before 2026-11-24's fix wrote a line each time; a new line for an address counts again only after its rm)
                # (keyed by address and name: an address made again under another name is another actor, the old one's rm
                # not seen. pose-pack's build/phx-b2 Toby: 5 of B's 14 guards' FireFruit at addresses of things made before,
                # left out, so 5 of A's 14 stood unpaired)
                if live.get(r.get('id')) == r.get('n'):
                    continue
                live[r.get('id')] = r.get('n')
                mk.append(r)
                by_id[r.get('id')] = r
                pm = mb_wait.pop((r.get('id'), r.get('n')), None)
                if pm and r['t'] - pm[1] <= 5.0:   # (its maker's line came first: the mirror names a copy at its claim)
                    r['mb'] = pm[0]
            elif k == 'mkrel':   # (its relation key, known after its line: the record's own, merged in)
                m = by_id.get(r.get('id'))
                if m is not None:
                    m['rk'] = r.get('rk')
                    if r.get('by', '').startswith('rel:'):
                        m['by'] = r['by']
            elif k == 'mkby':   # (a maker the co-op code names: runtime/coop_check.c coop_census_maker; id "0": the record has them)
                if r.get('id') == '0':
                    CENSUS_MARKED[d] = {'an': r.get('an', 0)}
                    continue
                m = by_id.get(r.get('id'))
                if m is not None and m.get('n') == r.get('n') and abs(r['t'] - m['t']) <= 5.0:   # (its make's line first, or its rm too: a copy gone in under a second)
                    m['mb'] = r.get('by')
                else:
                    mb_wait[(r.get('id'), r.get('n'))] = (r.get('by'), r['t'])
            elif k == 'rm':
                if live.get(r.get('id')) == r.get('n'):
                    del live[r.get('id')]
                rm.append(r)
            elif k == 's':
                links.append((r['t'], r.get('links') or []))
                for a in r.get('a') or []:
                    i = a.get('id') or ''
                    if i[:1] in ('p', 'r') and a.get('p'):
                        listed.setdefault(i, [a.get('n'), []])[1].append((r['t'], a['p']))
            elif k == 'mklost':
                lost = r.get('n', 0)
    # (each make's going: the first rm of its address and name after it. After the read, as a make's line can be written
    # after its rm's: moves-b8-Wizzrobe_S, B's fields made at 37137.85 and gone at 37138.43, their rm lines first)
    rms = defaultdict(list)
    for x in rm:
        rms[(x.get('id'), x.get('n'))].append(x['t'])
    # (and its record's last time, so a make whose rm the record's end cut off is known as such: "end")
    end = None
    with open(path, 'rb') as f:
        f.seek(0, 2)
        f.seek(max(0, f.tell() - 16384))
        ts = re.findall(rb'"t":([\d.]+)', f.read())
        if ts:
            end = float(ts[-1])
    for m in mk:
        ts = [t for t in rms.get((m.get('id'), m.get('n')), ()) if t >= m['t']]
        if ts:
            m['gone'] = min(ts)
        m['end'] = end
    return mk, rm, links, lost, listed


CENSUS_FX = []
# (effects every enemy makes all the time, footsteps and the like: one summary line each in the census, not one per enemy,
# so they neither flood the list nor hide a regression; the lead, 2026-11-24)
# (and an effect each game makes by its own camera: the Zonai constructs' ZonauStringParticle is their ELink users'
# property trigger カメラとの距離 (distance to the camera) [read: the users' property tables, Enemy_Zonau_Robot_* and
# Enemy_Zonau_Golem_*], made from the property pass (main+0x3921f8) once per entry into its condition. A copy runs it on
# its own game's camera, so its starts follow that player's view, not its owner's steps: the night's 26 Construct records
# (build/beh-night-zonau*, night-moves/Zonau_Robot_D) had 100 starts by owners and 126 by copies, each game's own, and
# the step judge read it missing in 24 of the 25 judged)
CENSUS_COMMON = re.compile(r'^(FootStep|Footprint|GrassTrack|Drag:|RagdollLand|v_Rebound|jump$|v_noise|ZonauStringParticle$)|Track|Loop$')   # (and a held loop, a trail: its start and stop a few frames apart in the two
#  games, not a missing source: pose-pack's read of moves-four1's WaterTrack, 46 and 45 paired, 8 and 5 alone)
# (an effect each game makes by its own camera, ZonauStringParticle above, is also left out of the per-enemy count in
# judge(), both games' starts: taken with the common keys it was still counted in a copy's extra share. Its trigger is
# the ELink user's property カメラとの距離 < 30.0, a container on IsPlayingStringLoop [read: Enemy_Zonau_Golem_Junior's
# ELink property table, 2026-12-18], so its starts follow each game's own view. The enemy tour of 2026-12-18
# (Zonau_Golem, p84e5b7, run by A, standing still): A's Link stood 25 to 26 m off and A made it 4 times from 11726.9 to
# 11728.3, then walked to 38 m at 11732 and made none; B's Link stood 21 to 27 m off, turning, and B's copy made it 11
# times from 11728.3 to 11738.7, every one from the property pass (main+0x3921f8), the run's "7 of the copy's 11 the
# owner had not" [seen: check.jsonl, the seconds' lines]. A Link's distance stands in for the camera's, which no record
# holds)
OWN_VIEW = re.compile(r'^ZonauStringParticle$')
CENSUS_KEYCNT = defaultdict(lambda: [0, 0, 0, set()])   # effect name -> owners' made, found in the copy's game, copy's extra, enemies short
FX_PLACES = {}   # (enemy id, owner game, key) -> the first time one game made it with none paired in the other (by time)
FX_TOL_FRAC, FX_TOL_N = 0.10, 2   # an enemy's key whose two games' counts differ by more than both of these is a finding
# A held effect, a loop or a trail (its key ends in Loop or holds Track): the record has its starts (and from the stop
# events on, its ends, judged by loop_ends after this), and the two
# games restart one a few frames apart (pose-pack's read of moves-four1's WaterTrack, 46 and 45 paired, 8 and 5 alone),
# so it is judged neither by count nor start by start but by presence over time (research enemy R77 9: a copy that
# never showed its owner's ElectricLoop glow passed before). The owner's starts of one enemy's key are taken as spells,
# a start within LOOP_GAP_S of the one before going on the same spell; a spell is shown when the copy's game started that
# key on that enemy from LOOP_SLACK_S before the spell's first start to MATCH_S after its last (a copy may begin it a
# little early, or carry it over from a start just before). A spell not shown is a finding.
LOOP_KEY = re.compile(r'Loop\Z|Track')   # (as runtime/coop_check.c coop_check_emit_end tests a key: Loop at its end, Track anywhere)
LOOP_GAP_S = 3.0
LOOP_WIN_S = 5.0   # and a spell is at most this long: a loop restarting every 3 s or less is one chain for a whole fight,
                   # which one copy start passed (the lead's review of 2f46debae); each 5 s window of it needs its own
LOOP_SLACK_S = 1.0
TOUR_VIS = {'ran': False, 'visible': 0, 'shown': 0, 'missing': 0, 'none': 0, 'unjudged': 0}   # (the move tour's steps as a player sees them: steps_judged; no visible step judged on its copy is NOT JUDGED)
LOOP_STATE = {'spells': 0, 'judged': 0, 'nj_keys': [], 'ends_nj': None, 'q_noact': [0, 0]}   # (the run's spells and those judged, and each key with spells and none judged: main says NOT JUDGED for each; the ends' NOT JUDGED; each game's ends the hook found no actor for)
# Their ends: a record from the stop events on (runtime/coop_check.c coop_check_emit_end, the "q" lines: an XLink event
# freed, of a held effect or a trail, "of" its system) judges a copy left on past its owner's end, or ended while its
# owner's ran on. Each end is paired with its own start in its game, a spell, by the event's generation both lines carry
# ("ev", records from the event numbers on: runtime/coop_check.c coop_check_emit_made, whose start line of one carries
# it once its emit made an event; a start without one made none and is left out). Not by order: a start line written at
# an emit that made no event (B's two after a hand-over at 137081 in beh-live-one-hand) would shift every later pair.
# Paired by key alone, a copy's end of its owner's last spell, told at the owner's end and freed about 0.54 s after it,
# fell after the owner's restart 12 ms after that end and read as the new spell ending early (moblin-builder,
# beh-live-one-hand, -two-hand and -bow, 2026-11-26); a record without the numbers is judged by key as before, but any
# end of the other side's within STOP_S matches (loop_ends). Then each owner's spell is paired with the copy game's spell of that key whose start is nearest
# within SPELL_PAIR_S (one to one, nearest first), and each pair's two ends are judged: the copy's still on STOP_S after
# its owner's ended (no end by then), or ended STOP_S before its owner's (the owner's ran on). An end is judged only
# while both games showed the enemy near a Link from the other side's start through T + STOP_S (frame lines without a
# gap over STOP_GAP_S: a game that lost the enemy from its list of users loses its ends too), it ran by one owner from
# the pair's start through T + STOP_S, and no game stood.
STOP_S = 2.0
STOP_GAP_S = 1.0
SPELL_PAIR_S = 1.0   # (a copy's start of its owner's spell: told and made 10 to 100 ms after it, at most PHX_OUT_WAIT_NS 0.5 s)


def fx_count_ok(a, b):
    """the owner's count of an effect key against its copy's: the same, give or take what the run's ends and the time
    window leave over (the lead, 2026-11-24: more than about 10 % and 2 apart is a finding)"""
    if a > 0 and b == 0:
        # (a key the owner made and the copy's game never: an attack done once or twice in a run, a grab, a throw, a
        # special, is exactly what the tolerance hid; always a finding. The lead, 2026-11-25)
        return False
    d = abs(a - b)
    return d <= FX_TOL_N or d <= FX_TOL_FRAC * max(a, b)


def census_common(k):
    return bool(CENSUS_COMMON.search(k or ''))


def own_view(k):
    return bool(OWN_VIEW.search(k or ''))   # (enemy name, enemy id, owner game, kind, [effects the owner made the copy's game had not], [the copy's the owner had not])


SHOT_LINE = re.compile(r'coop: en: shot: arrow: (the copy )?\S+ ([0-9a-f]{16}) (?:\(run here\) )?shoots ([0-9a-f]{8})/')
# (the runtime's line once a game's arrow lines reach their cap, coop_enemy_shot.c arrow_say. Records made before it was
# said, at a cap of 400: a game with exactly 400 such lines stopped there too)
SHOT_CAP = 'coop: en: shot: arrow: lines stop here'
SHOT_CAP_OLD = 400
# (a copy's shoot dropped as due while its game's world stood: coop_enemy_shot.c phase 0. Not a miss of the replay: the
# copy's world did not run while it was due, and a shot made a second late is not made. shot_replay.py judges each such
# drop against the record's own stands; here it is only taken off the count it is owed. build/night-moves/Lizalfos_D: an
# Ice Lizalfos's 2 shoots of 27 dropped in game A's stand read as lost)
SHOT_STOOD = re.compile(r"coop: en: shot: the copy \S+'s shoot of ([0-9a-f]{8})/\d+ dropped: due while this game's world stood.*\(enemy ([0-9a-f]{16}), ")
SHOT_NAMES = [f'{side}_{kind}' for side in ('Left', 'Center', 'Right') for kind in ('Beam_Small', 'Burst_Beam_Small', 'Burst_Beam_Large')] + \
             ['Arrow', 'Bullet', 'Bomb', 'Rock', 'Fire', 'Ice', 'Electric', 'Beam']


def shots_judged(args, fail, game_names=('A', 'B')):
    """A pooled shootable's use (move-tour.md "why the census cannot see it"): a Shooter's projectiles are made once,
    at its enemy's load, in both games, so a shot makes nothing for the census to see. Each game logs each shot of an
    enemy it runs ("(run here) shoots <key>/<index>") and each it replays on a copy ("the copy ... shoots"). Per enemy
    and shootable key, the owner's shots are matched with the copy's replays in the other game; a difference is a
    finding. The keys are named where a known name hashes to them (MurmurHash3, as the game hashes its keys)."""
    own, rep = defaultdict(int), defaultdict(int)
    capped = set()   # (games whose arrow lines stopped at the runtime's cap: coop_enemy_shot.c arrow_say)
    stood = defaultdict(int)   # (copy's game, enemy, key): shoots a copy dropped as due while its world stood
    for g, d in enumerate(args):
        n_lines = 0
        for l in log_lines(d):
            m = SHOT_LINE.search(l)
            if m:
                (rep if m.group(1) else own)[(g, m.group(2), m.group(3))] += 1
                n_lines += 1
            elif SHOT_CAP in l:
                capped.add(g)
            elif 'dropped: due while this game' in l:
                md = SHOT_STOOD.search(l)
                if md:
                    stood[(g, md.group(2), md.group(1))] += 1
        if n_lines == SHOT_CAP_OLD:
            capped.add(g)
    names = {'%08x' % mm3_name(n): n for n in SHOT_NAMES}
    # (the reach rule: a shot line has no time; the record's "u" lines have, with their shooter (coop_check.c
    # coop_check_shot_use), but not one for one: a fruit's field carries its guard as shooter, and an older record wrote
    # a shoot twice. So an enemy's shots in a game are not judged only when every "u" line of it there was made with it
    # beyond MISS_NEAR of the other game's own Link, by that game's seconds' listing of it; one within reach or not
    # placed, and all its shots are judged)
    far, near_ = defaultdict(int), set()
    for g, d in enumerate(args[:2]):
        listing = census_lines(d)[4]
        for e in load(d)[4]:
            if e.get('w') == 'u' and e.get('a') not in (None, '-'):
                if beyond_reach(1 - g, place_at(listing.get(e['a'], [None, []])[1], e['t']), e['t']):
                    far[(g, e['a'][1:])] += 1
                else:
                    near_.add((g, e['a'][1:]))
    print('Shots of pooled shootables (an owner\'s shots against the copy\'s replays in the other game, per enemy and key):')
    rows = 0
    REACH['n']['shots'] = [0] * 6
    sub_names = [census_lines(d)[4] for d in args[:2]]   # (counted by shot line: the "u" lines only place them)
    for (g, en, key), n in sorted(own.items()):
        r = rep.get((1 - g, en, key), 0)
        nf = n if far.get((g, en)) and (g, en) not in near_ else 0
        REACH['n']['shots'][0] += n - nf
        REACH['n']['shots'][1] += nf
        if is_subject(next((v[0] for i, v in sub_names[g].items() if i[1:] == en), None)):
            REACH['n']['shots'][3] += n - nf
            REACH['n']['shots'][4] += nf
        cap = capped & {g, 1 - g}
        ns = stood.get((1 - g, en, key), 0)
        print(f'  {en} run by {game_names[g]}: {names.get(key, key)} shot {n} times, replayed {r} in game {game_names[1 - g]}'
              + (f' (not judged: its enemy beyond {MISS_NEAR:.0f} m of that game\'s own Link at each of its {far[(g, en)]} "u" lines)' if nf else '')
              + (f', {ns} dropped there as due while its world stood (shot_replay.py judges each against its stands)' if ns else '')
              + (f' (not judged: game {" and ".join(game_names[k] for k in sorted(cap))}\'s arrow lines stopped at the cap, so its count is short; shot_replay.py judges each shot)' if cap else ''))
        rows += 1
        if r < n - nf - ns and not cap:
            fail.append(f'shots: {names.get(key, key)} of {en}: {n} shot in game {game_names[g]}, {r} replayed in game {game_names[1 - g]}')
    for (g, en, key), r in sorted(rep.items()):
        if (1 - g, en, key) not in own:
            print(f'  {en}: {names.get(key, key)} replayed {r} times in game {game_names[g]} with no owner\'s shot logged')
            rows += 1
    if not rows:
        print('  no shot of an enemy logged')


def mm3_name(text):   # (the game's 32-bit MurmurHash3, seed 0, of a key's name)
    d, h, n = text.encode(), 0, len(text)
    c1, c2 = 0xcc9e2d51, 0x1b873593
    rot = lambda x, r: ((x << r) | (x >> (32 - r))) & 0xffffffff
    for i in range(0, n // 4 * 4, 4):
        k = rot(int.from_bytes(d[i:i + 4], 'little') * c1 & 0xffffffff, 15) * c2 & 0xffffffff
        h = (rot(h ^ k, 13) * 5 + 0xe6546b64) & 0xffffffff
    t = d[n // 4 * 4:]
    if t:
        h ^= rot(int.from_bytes(t, 'little') * c1 & 0xffffffff, 15) * c2 & 0xffffffff
    h ^= n
    h ^= h >> 16
    h = h * 0x85ebca6b & 0xffffffff
    h ^= h >> 13
    h = h * 0xc2b2ae35 & 0xffffffff
    return h ^ (h >> 16)


def census_judged(args, fail, game_names=('A', 'B')):
    """Each game's creations near a Link paired with the other game's (name, place within CENSUS_PAIR_M, time within
    CENSUS_PAIR_S); each unpaired one where the other game had a Link within CENSUS_NEAR_M is listed by name, with what
    made it; a name unpaired CENSUS_MIN times or more in one game is a finding. The effects and sounds made by any path
    that one game made and the other did not (the effects compare above, CENSUS_FX) are listed in the same report.
    Returns {name: [unpaired in A, unpaired in B, paired, first creator, first place]}"""
    C = [census_lines(d) for d in args[:2]]
    have_mk = any(c[0] for c in C)
    # (a thing the object mirror made in one game as its copy of the other game's object: that game made no thing, its
    # object being older, a weapon an enemy held from its load and dropped. inet-150's camp: B's mirror copies of the
    # weapons A's enemies dropped were 10 of its 11 census rows. Taken once per copy, matched by name, the copy's first
    # listing from MIRROR_EARLY_S before the make to MIRROR_LATE_S after, and its place then within CENSUS_PAIR_M of the
    # make's place as made or as recorded (the audit's second is coarse; a dropped weapon falls).
    # And a make where and when such a copy's listing ended: a copy enemy took the copy up and the game made the weapon
    # it holds, its owner's enemy holding the original (inet-150 B: the copies of objects 1, 2, 4, 6 and 7 each left the
    # list as a weapon of its name was made within 2 m, at 65058.98 to 65064.36)
    mirror = [mirror_copies(d) for d in args[:2]]
    mirror_used = [set(), set()]

    def mirror_copy(g, r):
        near = lambda p: min(dist(p, r['p']), dist(p, r.get('p0') or r['p'])) <= CENSUS_PAIR_M
        for end in (0, 1):
            for j, (n, t0, p0, t1, p1) in enumerate(mirror[g]):
                if (j, end) in mirror_used[g] or n != r.get('n'):
                    continue
                if (not end and r['t'] - MIRROR_EARLY_S <= t0 <= r['t'] + MIRROR_LATE_S and near(p0)) or \
                   (end and t1 - MIRROR_EARLY_S <= r['t'] <= t1 + MIRROR_LATE_S and near(p1)):
                    mirror_used[g].add((j, end))
                    return True
        return False
    # (a Link's or a stand-in's dressing: DRESS_MIN or more of its own kinds of gear, armour by number, accessories, the
    # sheath and quiver, the sword beams, the element fields of its arrows, made within DRESS_S of each other; it is made
    # at a load, before the Link or stand-in stands where it is shown, so the 3 m rule misses it. Its place: the median of
    # those, and what else of a Link's gear is made then within DRESS_M of it is its too)
    dress = [[], []]
    for g in (0, 1):
        ds = sorted((r for r in C[g][0] if DRESS_RX.search(r.get('n', ''))), key=lambda r: r['t'])
        i = 0
        while i < len(ds):
            j = i
            while j + 1 < len(ds) and ds[j + 1]['t'] - ds[i]['t'] <= DRESS_S:
                j += 1
            if j - i + 1 >= DRESS_MIN:
                ps = sorted((x['p'] for x in ds[i:j + 1]), key=lambda q: q[0])
                dress[g].append((ds[i]['t'], ds[j]['t'], ps[len(ps) // 2]))
            i = j + 1

    def in_dressing(g, r):
        return any(t0 - DRESS_S <= r['t'] <= t1 + DRESS_S and dist(r['p'], q) <= DRESS_M for t0, t1, q in dress[g])
    own = [(re.compile(rx), why) for rx, why in CENSUS_OWN]
    import bisect

    def other_near(g, t, p, own=False, m=CENSUS_NEAR_M):   # (the other game had a Link within m of p at about t; own: its own Link, the first of the line's)
        L = C[1 - g][2]
        if not L:
            return False
        ts = [x[0] for x in L]
        j = min(range(max(0, bisect.bisect_left(ts, t) - 1), min(len(L), bisect.bisect_left(ts, t) + 1)), key=lambda k: abs(ts[k] - t))
        return any(dist(p, q) <= m for q in (L[j][1][:1] if own else L[j][1]))

    def on_a_link(g, t, p):   # (made within 3 m of a Link or stand-in in its own game: its gear, armour or held thing)
        L = C[g][2]
        if not L:
            return False
        ts = [x[0] for x in L]
        k = bisect.bisect_left(ts, t)
        return any(dist(p, q) <= 3.0 for j in (k - 1, k) if 0 <= j < len(L) for q in L[j][1])

    by = {}
    left_out = defaultdict(int)
    not_near = [0, 0]
    own_far = [defaultdict(int), defaultdict(int)]   # (no-maker makes left out for the other game's own Link 90 to 120 m off, by name)
    own_fruit = [defaultdict(int), defaultdict(int)]   # (hanging fruits' fields left out for the other game's own Link past CENSUS_FRUIT_M)
    pool = [sorted(C[g][0], key=lambda r: r['t']) for g in (0, 1)]
    used = [set(), set()]
    pairs = []   # (each pair once: (game, index, the other game, its index), the other None for a pair by listing)
    # (an actor both games list under one key, a placement's or an announced spawn's, at a make's place soon after it: made
    # in both games, whatever their make lines say. A game loading an area logs some makes and not others, and a pooled
    # make is logged at its parked place. moves-b10-Zombie_D: all 13 placed Gibdos listed in both games for the whole
    # run, B's makes of two of them unpaired; moves-b11-Toby: A's Chuchu made at 2749.9 1183.2 and moved to 2727 1199
    # before its first listing, B's copy made there by the spawn sync. A key taken once per game)
    shared = {}
    for i, (n, ts) in C[0][4].items():
        if i in C[1][4] and C[1][4][i][0] == n:
            shared.setdefault(n, []).append((i, ts + C[1][4][i][1]))
    key_used = [set(), set()]
    n_listed = [0, 0]
    n_mirror = [0, 0]
    n_maker = [0, 0]   # (left out by the maker the record names: CENSUS_MAKER_OWN)
    marked = [CENSUS_MARKED.get(d) or {} for d in args[:2]]
    cmin = [CENSUS_MIN_MARKED if marked[g] else CENSUS_MIN for g in (0, 1)]
    n_unloaded = [0, 0]
    first_listed = [{i: min(t for t, _ in ts) for i, (n, ts) in C[g][4].items() if ts} for g in (0, 1)]

    # (each game's no-maker makes by name, for the map-placed rule below)
    placed = [defaultdict(list), defaultdict(list)]
    for g in (0, 1):
        for x in C[g][0]:
            if not x.get('by'):
                placed[g][x.get('n')].append(x)

    def placed_live(g, n, p, t):   # (game g's no-maker makes of n within CENSUS_PLACED_M of p, made by t and not gone by then)
        return sum(1 for x in placed[g].get(n, ()) if x['t'] <= t and (x.get('gone') is None or t < x['gone']) and
                   dist(x.get('p0') or x['p'], p) <= CENSUS_PLACED_M)

    def by_listing(g, r, pl):
        for i, ts in shared.get(r.get('n'), ()):
            if i in key_used[g]:
                continue
            if any(r['t'] - 1.0 <= t <= r['t'] + CENSUS_PAIR_S and min(dist(q, r['p']), dist(q, pl(r))) <= CENSUS_PAIR_M for t, q in ts):
                key_used[g].add(i)
                return True
        return False
    for g in (0, 1):
        for k, r in enumerate(pool[g]):
            n = r.get('n', '?')
            why = next((w for rx, w in own if rx.search(n)), None)
            if not why and n.startswith('Animal_') and (not marked[g].get('an') if marked[g] else n.startswith('Animal_Insect')):
                why = CENSUS_ANIMAL_OWN
            if not why and re.match(r'^(Armor_|Weapon_)', n) and not r.get('byn') and on_a_link(g, r['t'], r['p']):
                why = "a Link's or a stand-in's gear, made within 3 m of it by its own game (build/survey-census2: a stand-in's armour and sword)"
            if not why and GEAR_RX.search(n) and in_dressing(g, r):
                why = ("a Link's or a stand-in's gear, made in its dressing at a load (its armour, accessories, sheath and quiver made "
                       "together, before it stands where it is shown: parts-builder's read of moves-b7-LikeLike_D)")
            # (gone within a second, or its record ended within a second of it before its rm: build/beh-night-bokoblin-
            # unarmed+barrel, B's last two fire-tree fields at 149630.06, the record's end 0.2 s later, read "made in B only")
            if not why and n.startswith('Expand') and (r.get('st') or 0) >= 7 and (
                    (r.get('gone') is not None and r['gone'] - r['t'] <= 1.0) or (r.get('gone') is None and r.get('end') is not None and r['end'] - r['t'] <= 1.0)):
                why = ("a pooled element field marked made while already going away (state 7 to 11) and gone within a second: "
                       "shown in neither game (moves-b3-Zombie: a shock-fruit tree's fields, Obj_TreeChemical_B_01 with its "
                       "ElectricalFruit, 54 and 164 such in A and B, 15 and 27 pooled addresses, each gone in 0.2 to 0.6 s)")
            # (an element field made asleep with the actor whose pool it is, in the same 20 ms at its place: each summoned
            # Electric Keese and Electric Chuchu is made with 2 ExpandElectricField_ChuchuLv1 and 2
            # ExpandFruitElectricWaterField, asleep. build/beh-night-wizzrobe-summon: B made one Keese and one Chuchu more
            # than A, by the spawn sync, and 2 and 2 fields more with them. Asleep it shows nothing; its maker's own census
            # line judges the make, and its wake is the uses')
            if not why and n.startswith('Expand') and (r.get('st') or 0) == 3:
                par = next((m for m in C[g][0] if not m.get('n', '').startswith('Expand') and abs(m['t'] - r['t']) <= 0.02 and dist(m['p'], r['p']) <= 0.5), None)
                if par:
                    why = f"an element field made asleep with its {par['n']}, in the same 20 ms at its place: judged by that one's own census line, its wake by the uses"
            if why:
                left_out[(n, why)] += 1
                continue
            if k in used[g]:
                continue
            o = 1 - g
            pl = lambda x: x.get('p0') or x['p']   # (its place as made, where the record has it)
            if r.get('rk'):   # (first by its relation key: the same key is one thing in both games, wherever and whenever made)
                m = next((j for j, x in enumerate(pool[o]) if j not in used[o] and x.get('n') == n and x.get('rk') == r['rk']), None)
                if m is not None:
                    used[g].add(k), used[o].add(m), pairs.append((g, k, o, m))
                    by.setdefault(n, [0, 0, 0, None, None, 0, 0])[2] += 1
                    continue
            # (by its place as made or its place 10 frames on, whichever is nearer: a pooled or carried thing is made at a
            # parked place and moved there a frame later, in one game and not the other. pose-pack's build/phx-b1: 4 of
            # B's 14 guards' FireFruit made at -38.6 131.7 546.6 and at its guard by the line, 4 of A's left unpaired)
            pd = lambda x, y: min(dist(pl(x), pl(y)), dist(x['p'], y['p']))
            cand = [j for j, x in enumerate(pool[o]) if j not in used[o] and x.get('n') == n and abs(x['t'] - r['t']) <= CENSUS_PAIR_S and pd(x, r) <= CENSUS_PAIR_M]
            m = min(cand, key=lambda j: abs(pool[o][j]['t'] - r['t'])) if cand else None
            e = by.setdefault(n, [0, 0, 0, None, None, 0, 0])
            if m is not None:
                used[g].add(k), used[o].add(m), pairs.append((g, k, o, m))
                e[2] += 1
                continue
            mk_id = r.get('by', '')
            if mk_id.startswith(('rel:', 'near:')):   # (the second pass: the same maker, by its identity in both games)
                cand = [j for j, x in enumerate(pool[o]) if j not in used[o] and x.get('n') == n and x.get('by') == mk_id and
                        abs(x["t"] - r["t"]) <= CENSUS_MAKER_S and pd(x, r) <= CENSUS_MAKER_M]
                m = min(cand, key=lambda j: abs(pool[o][j]['t'] - r['t'])) if cand else None
                if m is not None:
                    used[g].add(k), used[o].add(m), pairs.append((g, k, o, m))
                    e[2] += 1
                    continue
            if by_listing(g, r, pl):
                pairs.append((g, k, None, None))
                e[2] += 1
                n_listed[g] += 1
                continue
            if r.get('mb') in CENSUS_MAKER_OWN:   # (after both pairings: a named copy still pairs with its original's make)
                left_out[(n, CENSUS_MAKER_OWN[r['mb']])] += 1
                n_maker[g] += 1
                continue
            if mirror_copy(g, r):
                left_out[(n, "the object mirror's copy of the other game's object, or the weapon made as a copy enemy took that copy "
                             "up (the audit's copies): the mirror's own record judges it")] += 1
                n_mirror[g] += 1
                continue
            # (a thing no enemy made, the world's own placed or made, is loaded around each game's own Link, never a
            # stand-in: judged only where the other game's own Link was near. survey-builder's moves-b3-Horablin: A's
            # Link 100 m from ten LikeLikeRock made at once (a load), B's own 175 m off with A's
            # stand-in 100 m from them; B made none)
            if not other_near(g, r['t'], r['p'], own=not r.get('by')):
                not_near[g] += 1
                continue
            # (a thing no enemy made, which the other game also made with no maker at its very place in the run: a
            # map-placed actor, which each game loads and unloads by its own Link's distance at its own times, so a make
            # of one is not the other's within CENSUS_PAIR_S. build/night-moves Moriblin_Bone_D: the Depths'
            # Weapon_Lsword_001 at -4360.1 -369.2 3332.0, loaded once in A at 170033.2 and kept, and in B at 170067.9,
            # 170137.3 and 170199.9 as its Link came and went, read "made 3 times in game B with none in game A"; the
            # same two lying swords in Lizalfos_D, Lizalfos_Dark, Toby_D and the beh-night Zonau_Robot_D setups. Within
            # CENSUS_PLACED_M of its place as made, the place a placed thing loads at.
            # Bounded by count, not by time (the lead's review of f91e85b9f): one is left out only while its game holds no
            # more of its name live at that place than the other game ever held there at once. A load and unload makes it
            # again with the old one gone, one live at a time, and stays left out however often; five live at once in one
            # game against one in the other leave four standing. Live at once, not makes over time, by design: each game streams
            # its own map, so a map thing can load and unload again and again in one game alone. tests/coop_check_uses.py, "map-placed")
            if not r.get('by') and max(1, placed_live(g, n, pl(r), r['t'])) <= max(
                    (max(1, placed_live(o, n, pl(r), x['t'])) for x in placed[o].get(n, ()) if dist(pl(x), pl(r)) <= CENSUS_PLACED_M), default=0):
                left_out[(n, "a map-placed thing (no maker), made at its own place in both games: each game loads it by its own Link's "
                             "distance, at its own times")] += 1
                continue
            # (and within CENSUS_OWN_M of it: a map-placed actor loads within its own distance of each game's own Link,
            # shorter than 120 m for some. In the Lynel tours (moves-lynel2, moves-net8) A made a hidden Korok, its plant
            # and its Area with its Link 104 m off, and B, its own Link 111 m off, none. One left out by this is counted
            # by name, so a real miss at 90 to 120 m still shows)
            if not r.get('by') and not other_near(g, r['t'], r['p'], own=True, m=CENSUS_OWN_M):
                own_far[g][n] += 1
                continue
            # (and a hanging fruit's element field, at the place of a fruit the map puts on a tree, within CENSUS_FRUIT_M:
            # each game makes it only while its own Link is that near, whoever stood nearest. Neither game shows a fire
            # there: no wake, no fruit gone from the tree. One left out by this is counted by name, so a field the other
            # game should have made within 57 m still fails)
            # (the hanging fruit itself too, made at its own place on the tree: in build/beh-night-moriblin-one-hand-chase
            # game B made two of the Obj_TreeChemical_B_01's FireFruit going away (state 2 and 7), asleep and gone in
            # 0.4 s, its own Link 65.1 m off and A's 67.0 m; A's one pair took one, the other stood unpaired)
            if (n.startswith('Expand') or n.endswith('Fruit')) and not other_near(g, r['t'], r['p'], own=True, m=CENSUS_FRUIT_M) and hanging_fruit_at(pl(r)):
                own_fruit[g][n] += 1
                continue
            # (the reach rule: a thing an enemy made, by the relation or the nearest enemy then, judged only while that
            # enemy stood within MISS_NEAR of the other game's own Link, by its own game's listing of it)
            if mk_id.startswith(('rel:', 'near:')) and reach('census', copy_game(g, mk_id.split(':', 1)[1], r['t']),
                                                              place_at(C[g][4].get(mk_id.split(':', 1)[1], [None, []])[1], r['t']), r['t'],
                                                              C[g][4].get(mk_id.split(':', 1)[1], [None])[0]):
                continue
            # (and only where the other game had its nearest enemy by then: a thing made and gone before the other game
            # loaded its maker was never there to be copied. internet-play's runs: B's Link reached the camp first, B
            # claimed its Bokoblins and their camp meal made an Item_Meat_01 in hand, gone within 0.6 s as they saw the
            # Link; A's copies of them appeared 4 s later. Unpaired in every run, LAN too. A thing still there when the
            # other game loads its maker is judged as before)
            if mk_id.startswith('near:') and mk_id[5:] in C[o][4]:
                fl = first_listed[o].get(mk_id[5:])
                if fl is not None and fl > (r.get('gone') if r.get('gone') is not None else r['t']) + 1.0:
                    n_unloaded[g] += 1
                    continue
            e[g] += 1
            if mk_id.startswith('rel:') or (mk_id.startswith('near:') and r.get('arm') and (r.get('nm') or 99) <= CENSUS_ARM_M):
                e[5 + g] += 1   # (its maker known: a single one is a finding)
            if e[3] is None:
                b, bn = r.get('by', ''), r.get('byn') or '?'
                # (who made it, as plainly as it is known: "near" is only the nearest enemy then, a guess, not its maker)
                e[3] = (f"made by {bn} (its parent by the relation, {b[4:]})" if b.startswith('rel:') else
                        'made by the spawn sync, by name for the other game' if b == 'spawn' else
                        f"maker not known; the nearest enemy then {bn} {b[5:]}" if b.startswith('near:') else 'maker not known, no enemy within 30 m')
                e[4] = (g, r['p'], r['t'])
    print(f"Census (what one game made that the other did not; paired by name within {CENSUS_PAIR_M:.0f} m and {CENSUS_PAIR_S:.0f} s (the nearest in time), "
          f"judged where the other game had a Link within {CENSUS_NEAR_M:.0f} m):")
    rows = sorted(((n, e) for n, e in by.items() if e[0] or e[1]), key=lambda x: -(x[1][0] + x[1][1]))
    for n, (ua, ub, pr, mk_by, at, ka, kb) in rows[:60]:
        g, p0, t0 = at
        print(f"  {n}: made {ua} times in game {game_names[0]} and {ub} in game {game_names[1]} with no match in the other ({pr} paired); "
              f"the first {mk_by} at {p0[0]:.1f} {p0[1]:.1f} {p0[2]:.1f} in {game_names[g]} at {t0:.2f}")
        for gg, u, kn in ((0, ua, ka), (1, ub, kb)):
            if u >= cmin[gg] or kn >= CENSUS_MIN_MADE:
                fail.append(f"census: {n} made {u} times in game {game_names[gg]} with none in game {game_names[1 - gg]} ({mk_by})")
    if len(rows) > 60:
        print(f"  ... {len(rows) - 60} names more")
    if not have_mk:
        print("  no creation lines in either record (a record from 2026-11-24 on, TOTK_COOP_CENSUS): only the effects below")
    elif not rows:
        print("  none unpaired")
    for k, (made, found, extra, short) in sorted(CENSUS_KEYCNT.items(), key=lambda x: -x[1][0]):
        if made:
            print(f"  {k}: copies made {found * 100 // made} % of their owners' {made}" + (f", {len(short)} enemies short" if short else '') +
                  (f"; {extra} made by a copy alone" if extra else ''))
    for (i, nm, ow, kind, miss, ext) in CENSUS_FX:
        from collections import Counter
        for lst, made_in in ((miss, ow), (ext, 1 - ow)):
            lst = [x for x in lst if not census_common(x)]
            if not lst:
                continue
            cnt = Counter(lst)
            print(f"  {kind} on {nm} {i} (run by {game_names[ow]}): " + ', '.join(
                  f"{k} {v} more" + (f" (the first unpaired at {FX_PLACES[(i, ow, k)]:.2f})" if (i, ow, k) in FX_PLACES else '')
                  for k, v in cnt.most_common(8)) + f" in game {game_names[made_in]} than in the other, over the run")
    paired = sum(e[2] for e in by.values())
    def mk_name(g, r):
        b = r.get('by', '')
        return C[g][4].get(b.split(':', 1)[1], [None])[0] if b.startswith(('rel:', 'near:')) else None
    for g, k, o, m in pairs:   # (a pair is judged, once, its maker named by either side)
        reach_pair('census', mk_name(g, pool[g][k]) or (mk_name(o, pool[o][m]) if o is not None else None))
    nt = reach_note('census', "the copy's game")
    if nt:
        print(f"  the reach rule, of the unpaired an enemy made: {nt}")
    print(f"  paired {paired}; not judged (no Link of the other game within {CENSUS_NEAR_M:.0f} m): {not_near[0]} of {game_names[0]}'s, {not_near[1]} of {game_names[1]}'s; "
          f"creations the records lost: {C[0][3]} and {C[1][3]}; paired as one actor both games list under one key, "
          f"its other make not logged or logged elsewhere: {n_listed[0]} of {game_names[0]}'s, {n_listed[1]} of {game_names[1]}'s")
    if any(n_unloaded):
        print(f"  not judged, made and gone before the other game listed its nearest enemy: "
              f"{n_unloaded[0]} of {game_names[0]}'s, {n_unloaded[1]} of {game_names[1]}'s")
    if any(n_maker):
        print(f"  left out by the maker the record names (the object mirror, the equipment sync, a stand-in's gear): "
              f"{n_maker[0]} of {game_names[0]}'s, {n_maker[1]} of {game_names[1]}'s")
    if not all(marked):
        print(f"  a record without the co-op code's makers ({', '.join(game_names[g] for g in (0, 1) if not marked[g])}): a name counts "
              f"there from {CENSUS_MIN} unpaired, and its insects are taken as each game's own")
    if any(n_mirror):
        print(f"  left out as the object mirror's copies of the other game's objects, or a copy enemy's take of one: "
              f"{n_mirror[0]} of {game_names[0]}'s, {n_mirror[1]} of {game_names[1]}'s")
    for g in (0, 1):
        if own_far[g]:
            print(f"  not judged, made by no enemy in game {game_names[g]} with the other game's own Link {CENSUS_OWN_M:.0f} to {CENSUS_NEAR_M:.0f} m off "
                  f"(a map-placed actor may load nearer): " + ', '.join(f"{n} {c}" for n, c in sorted(own_far[g].items(), key=lambda x: -x[1])[:20]))
        if own_fruit[g]:
            print(f"  not judged, a hanging fruit or its field made in game {game_names[g]} with the other game's own Link over {CENSUS_FRUIT_M:.0f} m "
                  f"off (each game makes it only within that of its own Link): " + ', '.join(f"{n} {c}" for n, c in sorted(own_fruit[g].items(), key=lambda x: -x[1])))
    if not placed_fruits():
        print("  hanging fruits' fields judged as any map-placed thing: no extracted romfs to read the placed fruits from")
    if left_out:
        print("  left out as each game's own: " + '; '.join(f"{n} {c} ({w})" for (n, w), c in sorted(left_out.items(), key=lambda x: -x[1])[:12]))
    return by


# ---- The players' census (docs/coop/census.md): each Link against its stand-in in the other game.
PL_FX_BEFORE, PL_FX_AFTER = 0.3, 0.8   # an effect or sound of the stand-in's within this before and after its Link's (the pose stream's lag)
PL_CLIP_S = 0.6                        # a clip the stand-in starts within this of its Link's start of it
PL_SRW_S = 0.5                         # a stand-in's start of a clip within this of its last start of it is that start weighted again
PL_FLASH_S = 0.03                      # a clip its Link's slot held less than this (one frame, at 60 fps) is not judged
PL_FAINT_W = 0.1                       # a Link's start under this weight is shown by its stand-in's start of it under 0.05 too ("pf")
PL_CAUSE_S = 1.5                       # a blow or hit on that Link this long before is given as the cause
PL_MIN = 1                             # a key or clip one side made this many times with none on the other is a finding:
                                       # one missing sword swing is one (2 forgave it, research enemy R77 3)
PL_KIND_MIN = 2                        # and of a kind PL_KINDS sums (footsteps, voices, trails, landings ...), this many
PL_NEW_S = 1.0                         # the first this long of a stand-in (made, or made again after a load or a travel)
                                       # and of its Link's record is not judged, either side: what a new actor shows first


def pl_spans(d, a, own):
    """when game d had actor a ("L<id>": its own Link with own True, a stand-in with own False): [(t0, t1)], from its
    Link lines (each frame, "lk": a gap over 0.25 s ends a span) cut again at each make of it ("pn", runtime/coop_check.c
    players_frame), or None in a record without Link lines; and the record's last time"""
    path = logf(d, 'check.jsonl')
    ts, news, last, seen = [], [], None, False
    if not os.path.exists(path):
        return None, None, []
    tag, tag_pn = f'["{a}",', f'"a":"{a}","own":{1 if own else 0}'
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            k = line.find('"t":')
            if k >= 0:
                try:
                    last = float(line[k + 4:line.index(',', k)])
                except ValueError:
                    pass
            if '"k":"lk"' in line:
                seen = True
                if tag in line:
                    ts.append(last)
            elif '"k":"pn"' in line and tag_pn in line:
                news.append(last)
    if not seen:
        return None, last, news
    out = []
    for t in ts:
        if out and t - out[-1][1] <= 0.25 and not any(out[-1][1] < x <= t for x in news):
            out[-1][1] = t
        else:
            out.append([t, t])
    return [tuple(x) for x in out], last, news


PL_REMAKE_N, PL_REMAKE_S = 3, 60.0   # a stand-in made more than this many times within this long is a finding: a re-make loop


def pl_groups(rows, gap=PL_CLIP_S):
    """a side's clip starts as groups, each a start and its blend weighted again: a start of a clip within PL_CLIP_S of
    that clip's last start, in any slot, joins that start's group (a Link's AS weights a blend clip again three or four
    times in 0.6 s and moves it between its slots, its stand-in fewer: SlippingDownLand's 1135 and 1137, Crouch's 459 in
    slots 1 to 3; a let-go between, 65535, does not part them, the stand-in keeping the clip at weight 0 where its Link
    lets go). One start, on both sides. The same clip twice within 0.6 s is one start so; two clips are two.
    [[rows of a group, by time]], by the group's first time"""
    last, out = {}, []
    for r in sorted(rows, key=lambda r: r['t']):
        if r['clip'] == 65535:
            continue
        gr = last.get(r['clip'])
        if gr is not None and r['t'] - gr[-1]['t'] <= gap:
            gr.append(r)
        else:
            gr = [r]
            out.append(gr)
            last[r['clip']] = gr
    return out


def pl_in(spans, t, before=0.0, after=0.0):
    """t judged in one of spans: past its first PL_NEW_S plus before, and after more of it still to come"""
    return any(s0 + PL_NEW_S + before <= t and t + after <= s1 for s0, s1 in spans)
# What a Link makes that its stand-in is not meant to (each with why); filled from the first pair's record.
PLAYER_OWN = [
    (r'^(Se_Sys|Sys_|UI_|Ui_)', "a system or menu sound of the player's own game"),
]


# (a Link's effects made all the time, one summary line a kind for a player, as the enemies' footsteps: the lead, 2026-11-24)
PL_KINDS = [('footsteps', r'^(FootStep|Footprint)'), ('voice', r'^PV\d'), ('trails', r'Track'), ('equipment noise', r'^EquipmentNoise'),
            ('falls and landings', r'^(Fall|.*Land$)'), ('wind', r'^WindDirect')]


def pl_kind(k):
    return next((n for n, rx in PL_KINDS if re.search(rx, k or '')), None)


def player_lines(d):
    """[pa and pc records] of a game (runtime/coop_check.c players_frame), its "me" (its player id) and [pf records]
    (a stand-in's starts under 0.05 weight) and [ph records] (a slot of the game's own Link no longer showing its clip;
    records from 2026-11-27 on)"""
    pa, pc, me, pf, ph = [], [], None, [], []
    path = logf(d, 'check.jsonl')
    if not os.path.exists(path):
        return pa, pc, me
    for r in record.rows(path, keep=lambda line: '"k":"pa"' in line or '"k":"pc"' in line or '"k":"pf"' in line or '"k":"ph"' in line or (me is None and '"k":"s"' in line)):
        k = r.get('k')
        if k == 'pa':
            pa.append(r)
        elif k == 'pc':
            pc.append(r)
        elif k == 'pf':
            pf.append(r)
        elif k == 'ph':
            ph.append(r)
        elif k == 's' and me is None:
            me = r.get('me')
    return pa, pc, me, pf, ph


def players_judged(args, EA, EB, fail, game_names=('A', 'B')):
    """Each player's Link in its own game against its stand-in in the other: the effects and sounds made on each ("y" and
    "t" records of "L<id>", by key) and the clips each animation slot starts ("pa"); what one side made and the other did
    not, by key, with the Link's AS command then and the blow or hit on it just before when the record has one."""
    P = [player_lines(d) for d in args[:2]]
    E = (EA, EB)
    own = [(re.compile(rx), why) for rx, why in PLAYER_OWN]
    print("Players (each Link in its own game against its stand-in in the other: effects and sounds by key, clips started):")
    if P[0][2] is None or P[1][2] is None or not (P[0][0] or P[1][0]):
        print("  no players' lines in the records (from 2026-11-24 on, with the census)")
        return

    def cmd_at(g, a, t):   # (the Link's AS command at t, from its game's "pc" lines)
        c = ''
        for r in P[g][1]:
            if r['a'] != a or r['t'] > t:
                continue
            c = r.get('cmd', '')
        return c

    def cause_at(g, a, t):   # (a blow or a hit on that Link just before, in its own game's record)
        for x in reversed(E[g]):
            if x['t'] > t or x['t'] < t - PL_CAUSE_S:
                continue
            if x['w'] == 'h' and x.get('by') == a:
                return f"after its own blow on {x.get('a')}"
            if x['w'] == 'h' and x.get('a') == a:
                return f"after a blow on it by {x.get('by')}"
            if x['w'] == 'r' and x.get('key', '').startswith('G1'):
                return "after an enemy's hit on it"
        return ''

    for g in (0, 1):
        pid = P[g][2]
        a, o = f'L{pid}', 1 - g
        # (what a Link did is judged only while the other game showed its stand-in, from PL_NEW_S after each make of it
        # to its end there less the window it has to show it in; what the stand-in did, only while its Link's own game
        # recorded it too. Each record's first "pa" lines are the Link's slots as they stood when the record began, and
        # the stand-in is made seconds later: Wait's clips 1063 and 459 at the Link's first line in every kept record,
        # its stand-in's 2 to 3 s later. And a start in a record's last moments has nothing after it in the other game,
        # which may have stopped first: of the 12 kept records PL_MIN 1 newly failed, 7 had their lines there
        # (beh-e1-one-hand's last Land, beh-p2-spear's Fall and Land 1 to 5 s after B's record ended, inet-150g's last
        # DotonCharge with its magic effects). Spans from the Link lines each frame; in an older record from the
        # stand-in's first line to the other record's end)
        so, end_o, makes_o = pl_spans(args[o], a, False)
        sg, end_g, _ = pl_spans(args[g], a, True)
        # (a stand-in made over and over is a re-make loop a player sees, and its spans judge almost nothing)
        mk = sorted(makes_o)
        worst = max((sum(1 for y in mk if x <= y < x + PL_REMAKE_S) for x in mk), default=0)
        if worst > PL_REMAKE_N:
            fail.append(f"players: player {pid}'s stand-in in game {game_names[o]} made {worst} times within {PL_REMAKE_S:g} s ({len(mk)} in all)")
        st0 = min((r['t'] for r in P[o][0] if r['a'] == a and not r.get('own')), default=None)
        st0 = min([t for t in (st0, min((x['t'] for x in E[o] if x.get('a') == a), default=None)) if t is not None], default=None)
        if so is None:
            so = [(st0, end_o)] if st0 is not None and end_o is not None else []
        if sg is None:
            g0 = min((r['t'] for r in P[g][0] if r['a'] == a and r.get('own')), default=None)
            sg = [(g0, end_g)] if g0 is not None and end_g is not None else []
        early = 0
        # effects and sounds
        # (every one of the Link's is paired, so a stand-in's start of one the Link made outside the judged time is not
        # left over as the stand-in's own; only the judged ones count as missing)
        mine_all = [x for x in E[g] if x['w'] in 'yt' and x.get('a') == a]
        mine = [x for x in mine_all if pl_in(so, x['t'], 0, PL_FX_AFTER)]
        early += len(mine_all) - len(mine)
        theirs = [x for x in E[o] if x['w'] in 'yt' and x.get('a') == a]
        used = set()
        miss, extra = defaultdict(list), defaultdict(int)
        left = defaultdict(int)
        judged_ids = {id(x) for x in mine}
        for x in mine_all:
            why = next((w for rx, w in own if rx.search(x.get('key', ''))), None)
            if why:
                left[(x.get('key'), why)] += id(x) in judged_ids
                continue
            m = next((j for j, y in enumerate(theirs) if j not in used and y.get('key') == x.get('key') and x['t'] - PL_FX_BEFORE <= y['t'] <= x['t'] + PL_FX_AFTER), None)
            if m is None:
                if id(x) in judged_ids:
                    miss[x.get('key')].append(x['t'])
            else:
                used.add(m)
        for j, y in enumerate(theirs):
            # (the stand-in's own, judged where both it and its Link's record ran: its first PL_NEW_S of each make left out)
            if j not in used and not any(rx.search(y.get('key', '')) for rx, _ in own) and pl_in(so, y['t']) and pl_in(sg, y['t'], PL_FX_BEFORE, PL_FX_BEFORE):
                extra[y.get('key')] += 1
        # clips started
        # (clip 65535 is a slot let go of, no clip: not judged)
        cl_mine = [r for r in P[g][0] if r['a'] == a and r.get('own') and r['clip'] != 65535]
        early += sum(1 for r in cl_mine if not pl_in(so, r['t'], 0, PL_CLIP_S))
        cl_mine = [r for r in cl_mine if pl_in(so, r['t'], 0, PL_CLIP_S)]
        if st0 is None and (mine or cl_mine or early):
            # (a stand-in never recorded at all in the other game, while that game recorded: nothing of its Link was
            # shown there; no other check of this file sees it)
            if any(r['a'] != a for r in P[o][0]):
                fail.append(f"players: player {pid}'s stand-in was never recorded in game {game_names[o]} (its Link's {early} effects and clip starts not shown)")
        # (a clip its Link's slot held under PL_FLASH_S, the next start in that slot a frame on, is not judged: the
        # stand-in takes its owner's slots at the pose rate and steps over it. moves-r7's Bokoblin_D: at each DamageM the
        # Link's slot 1 went 457, 459, 458 one frame apart, and the stand-in 457 then 458, three times "clip 459 started
        # by the Link only")
        # (a start's hold runs to its slot's next start or, in records with "ph" lines, to when that slot stopped showing
        # it, whichever comes first: a slot that took back a clip shown in another slot logs no start, and one whose
        # weight fell away none either, and the LockOnTurn 937 shown one frame in slots 0 and 1 was held 0.5 s by the
        # next start alone, 9 records of 2026-11-26. A start of the clip its slot let go of under PL_FLASH_S before, its
        # weight dipping a frame, is a flash too: the stand-in, a frame apart, never saw the dip, the Link's LockOnWait
        # 965 at each one-frame LockOnTurn in build/beh-night-horablin-unarmed)
        ends = [r for r in (P[g][4] if len(P[g]) > 4 else []) if r['a'] == a]
        rows_g = [(r, 0) for r in P[g][0] if r['a'] == a and r.get('own')] + [(r, 1) for r in ends]
        nxt = {}
        for r, end in sorted(rows_g, key=lambda x: (-x[0]['t'], x[1])):
            if not end:
                r['_held'] = nxt.get(r['sl'], 1e18) - r['t']
            nxt[r['sl']] = r['t']
        let_go = {}
        for r, end in sorted(rows_g, key=lambda x: (x[0]['t'], -x[1])):
            if end:
                let_go[r['sl']] = r
            else:
                e = let_go.get(r['sl'])
                r['_dip'] = bool(e) and e['clip'] == r['clip'] and r['t'] - e['t'] < PL_FLASH_S
        flash = 0
        cl_theirs = [r for r in P[o][0] if r['a'] == a and not r.get('own') and r['clip'] != 65535]
        # (a clip start is shown when the stand-in started that clip within PL_CLIP_S of it, one to one: each of the
        # stand-in's starts shows one of its Link's at most. The lead's third review of b3ec6608d: its count by chain
        # took any stand-in start of the clip near a start left over, so one stand-in start showed two of the Link's
        # (the Link's 20.0, 20.7 and 21.4 against the stand-in's 20.35, 21.35 and 21.96 passed: 20.35 showed both 20.0
        # and 20.7, and 20.7's swing was not shown). Re-weights are merged first on both sides (pl_groups), a Link's
        # group judged at its first start, a stand-in's within PL_SRW_S: its real restarts come closer than its Link's,
        # inet-80g Golem's LockOnWait 451 restarted 0.62 s apart on the Link and 0.58 s apart on its stand-in, which
        # merged within PL_CLIP_S made a miss of a clip shown each time. In the Link's time order, each takes of the
        # stand-in's groups within reach the first (on equal windows the most pairs), its one-frame flashes after the
        # rest, from what is left)
        in_mine = {id(r) for r in cl_mine}
        g_mine = [gr for gr in pl_groups([r for r in P[g][0] if r['a'] == a and r.get('own')]) if id(gr[0]) in in_mine]
        jx = {id(y): j for j, y in enumerate(cl_theirs)}
        g_theirs = defaultdict(list)
        for gr in pl_groups(cl_theirs, PL_SRW_S):
            g_theirs[gr[0]['clip']].append(gr)
        usedg, usedc = set(), set()
        cmiss = defaultdict(list)
        def is_flash(gr):
            return all(r['_held'] < PL_FLASH_S or r.get('_dip') for r in gr)
        # (a Link's start under PL_FAINT_W with no stand-in start of it: shown when the stand-in's slot took that clip
        # under 0.05 weight within PL_CLIP_S, a "pf" line, one to one. The census logs a start at 0.05 and over; a
        # blend partner such as SlippingDownLand's clip 1136 starts at 0.05 on the Link and its weight moves each
        # frame, so its stand-in, which takes its owner's slots a frame apart from the census's reading, logged no
        # start of it once in five, fed every frame: build/beh-live-spear, 2026-11-26. A clip that never reached the
        # stand-in has no "pf" line either, and still fails)
        pf_theirs = [r for r in P[o][3] if r['a'] == a] if len(P[o]) > 3 else []
        used_pf, faint = set(), 0
        def take_faint(r0):
            j = next((j for j, y in enumerate(pf_theirs) if j not in used_pf and y['clip'] == r0['clip'] and abs(y['t'] - r0['t']) <= PL_CLIP_S), None)
            if j is None:
                return False
            used_pf.add(j)
            return True
        # (a group is judged at its first start held past a flash, a flash before it being stepped over by the stand-in:
        # the tester's follow play of 2026-12-18, player 2's LockOnMove 225 held 0.02 s at 69272.40 and started again at
        # 69273.00, its stand-in's at 69273.01, judged at the flash and so 0.61 s late. And a stand-in group already taken
        # still shows a later group of its Link's by one of its own starts within reach that paired none (pv): the stand-in's
        # 451 at 69821.82, 69822.27 and 69822.69 was one group, merged 0.45 and 0.42 apart, and paired the Link's 69821.80
        # alone, its Link's 69822.68 counted as not shown)
        pv = set()   # (the stand-in starts each pairing was made by)
        for fl in (False, True):
            for gr in sorted((x for x in g_mine if is_flash(x) == fl), key=lambda x: x[0]['t']):
                t0 = gr[0]['t'] if fl else next(r['t'] for r in gr if not (r['_held'] < PL_FLASH_S or r.get('_dip')))
                y = next((y for y in g_theirs.get(gr[0]['clip'], []) if id(y) not in usedg and any(abs(v['t'] - t0) <= PL_CLIP_S for v in y)), None)
                v2 = None if y is not None else next((v for y2 in g_theirs.get(gr[0]['clip'], []) if id(y2) in usedg for v in y2
                                                      if id(v) not in pv and abs(v['t'] - t0) <= PL_CLIP_S), None)
                if y is not None:
                    usedg.add(id(y))
                    usedc.update(jx[id(v)] for v in y)
                    pv.add(id(min(y, key=lambda v: abs(v['t'] - t0))))
                elif v2 is not None:
                    pv.add(id(v2))
                elif fl:
                    flash += 1   # (shown one frame and stepped over: paired if the stand-in showed it, else not judged)
                elif gr[0].get('w', 1) < PL_FAINT_W and take_faint(gr[0]):
                    faint += 1
                else:
                    cmiss[(gr[0]['clip'], gr[0].get('cmd', ''))].append(t0)
        cextra = defaultdict(int)
        for j, y in enumerate(cl_theirs):
            if j not in usedc:
                cextra[y['clip']] += 1
        print(f"  player {pid}'s Link (game {game_names[g]}) against its stand-in in game {game_names[o]}: effects and sounds {len(mine)} and {len(theirs)}, "
              f"{len(mine) - sum(len(v) for v in miss.values()) - sum(left.values())} paired; clips started {len(cl_mine)} and {len(cl_theirs)}, {len(usedc)} paired"
              + (f"; {flash} held one frame on the Link and not on its stand-in, not judged" if flash else '')
              + (f"; {faint} started under {PL_FAINT_W:g} weight on the Link and under 0.05 on its stand-in, paired" if faint else '')
              + (f"; {early} outside the stand-in's time there (its first {PL_NEW_S:g} s after each make, or after it or the record ended), not judged" if early else '')
              + ("; its stand-in never recorded there" if st0 is None else ''))
        kmiss, kext = defaultdict(int), defaultdict(int)
        for k, ts in miss.items():
            if pl_kind(k):
                kmiss[pl_kind(k)] += len(ts)
        for k, n in extra.items():
            if pl_kind(k):
                kext[pl_kind(k)] += n
        for kn in sorted(set(kmiss) | set(kext)):
            print(f"    {kn}: {kmiss[kn]} on the Link with none on its stand-in, {kext[kn]} on the stand-in with none on its Link")
            if kmiss[kn] >= PL_KIND_MIN:
                fail.append(f"players: player {pid}'s Link made {kmiss[kn]} {kn} its stand-in in game {game_names[o]} did not")
        miss = {k: v for k, v in miss.items() if not pl_kind(k)}
        extra = {k: v for k, v in extra.items() if not pl_kind(k)}
        for k, ts in sorted(miss.items(), key=lambda x: -len(x[1]))[:15]:
            cause = cause_at(g, a, ts[0])
            print(f"    {k}: {len(ts)} times on the Link, its stand-in 0" + (f"; the first {cause}" if cause else '') + f" (AS command then {cmd_at(g, a, ts[0]) or '?'})")
            if len(ts) >= PL_MIN:
                fail.append(f"players: player {pid}'s Link made {k} {len(ts)} times, its stand-in in game {game_names[o]} none")
        for k, n in sorted(extra.items(), key=lambda x: -x[1])[:8]:
            print(f"    {k}: {n} times on the stand-in, its Link 0")
            if n >= PL_MIN:
                fail.append(f"players: player {pid}'s stand-in in game {game_names[o]} made {k} {n} times, its Link none")
        for (clip, c), ts in sorted(cmiss.items(), key=lambda x: -len(x[1]))[:12]:
            cause = cause_at(g, a, ts[0])
            print(f"    clip {clip} ({c or 'AS command not known'}): {len(ts)} times started by the Link, its stand-in 0" + (f"; the first {cause}" if cause else ''))
            if len(ts) >= PL_MIN:
                fail.append(f"players: player {pid}'s Link started clip {clip} ({c}) {len(ts)} times, its stand-in in game {game_names[o]} none")
        for clip, n in sorted(cextra.items(), key=lambda x: -x[1])[:6]:
            print(f"    clip {clip}: {n} times started by the stand-in, its Link 0")
        if left:
            print("    left out as the player's own: " + '; '.join(f"{k} {n} ({w})" for (k, w), n in sorted(left.items(), key=lambda x: -x[1])[:8]))


# ---- The stand-ins' motion: each Link in its own game against its stand-in in the other, frame by frame, as an
# enemy's copy against its owner (motion(): lag, place error at that lag, stutter, and the drawn pose), from the Link
# lines ("lk", runtime/coop_check.c links_line). Before, a stand-in was judged once a second by sync_audit on place, gear
# and hands only: one that stuttered, glided 0.3 s behind or stood in another pose passed (research enemy R77 3).
# The targets are the enemies' (TARGET, POSE_P95): no record had the Link lines when they were set, so a stand-in's own
# usual lag is not measured yet. A stand-in frame is judged within OWN_NEAR of its game's own Link, outside that game's
# stands and its owner's.
def link_rows(d):
    """{player id: [series rows]} of a game's Link lines, one per frame, as series() keeps an enemy's: (t, place, turn,
    no command, clock 0, no arming, the frame's number, no flags, the pose [nine bones, view 3] or None, None), per id
    its skeleton's bone counts, and when that game's world stood by its own Link line ("ps" 1: coop_runs_for_ms below
    0), [(t0, t1)]; None when the record has no Link line (older than R77 3)"""
    path = logf(d, 'check.jsonl')
    if not os.path.exists(path):
        return None
    out, nb, seen, ps = defaultdict(list), defaultdict(lambda: defaultdict(int)), False, []
    for r in record.rows(path, has='"k":"lk"'):
        seen = True
        if r.get('ps'):
            if ps and r['t'] - ps[-1][1] <= 0.1:
                ps[-1][1] = r['t']
            else:
                ps.append([r['t'], r['t']])
        for a in r.get('lk', []):
            if len(a) < 9:
                continue
            pid = int(str(a[0])[1:]) if str(a[0])[1:].isdigit() else None
            if pid is None:
                continue
            pose = list(a[9:18]) + [3] if a[8] and len(a) >= 18 else None
            nb[pid][a[8]] += 1
            out[pid].append((r['t'], a[1:4], a[4:8], '00000000', 0.0, None, r.get('fr'), None, pose, None))
    return (out, nb, [(a - 0.05, b + 0.05) for a, b in ps]) if seen else None


STANDIN_MIN_PAIRED = 30   # a stand-in is judged on its place when this many of its frames pair with its Link's


def standins_motion(args, stood, hitch, fail, game_names=('A', 'B')):
    """judges each Link's stand-in; returns (the stand-ins judged on their place and lag, those whose drawn pose was
    judged, why each other one was not, the players whose stand-in was not judged): main makes a record NOT JUDGED when
    any player's stand-in was not judged, each said with its reason (the lead's reviews of 19c96f9ba and 2622ab082: a run
    whose stand-in was never recorded passed, and so did one with one stand-in judged and the other not)"""
    print("Stand-ins' motion (each Link in its own game against its stand-in in the other, frame by frame: lag, place error at that lag, stutter, drawn pose):")
    L = [link_rows(d) for d in args[:2]]
    judged, posed, why, unj = [], [], [], []
    if L[0] is None or L[1] is None:
        w = 'no Link lines in ' + ' and '.join(game_names[g] for g in (0, 1) if L[0 + g] is None) + ' (a record older than research enemy R77 3)'
        print(f'  {w}: not judged')
        return judged, posed, [w], ['both players']
    P = [player_lines(d)[2] for d in args[:2]]
    # (each game's own stands by its Link line's "ps", beside the audit's and the log's: stood_of)
    stood = [list(stood[g]) + L[g][2] for g in (0, 1)]
    for g in (0, 1):
        pid, o = P[g], 1 - g
        if pid is None:
            why.append(f'game {game_names[g]}: no "me" in its record')
            unj.append(f'game {game_names[g]}\'s player')
            print(f'  game {game_names[g]}: no "me" in its record, its Link not known: not judged')
            continue
        own = list(L[g][0].get(pid, []))
        mine_o = {int(r[0] * 1000): r[1] for r in L[o][0].get(P[o], [])} if P[o] is not None else {}
        cop = []
        for r in L[o][0].get(pid, []):   # (the stand-in, where the other game's own Link stands within OWN_NEAR)
            lk = mine_o.get(int(r[0] * 1000))
            if lk is None or hdist(r[1], lk) <= OWN_NEAR:
                cop.append(r)
        tag = f"player {pid}'s stand-in in game {game_names[o]}"
        if own and not L[o][0].get(pid):
            # (its Link recorded, the other game's Link lines never listing its stand-in: never made there, or never with
            # a finite place; links_line leaves a row out only then. players_judged says whether its clips were seen)
            fail.append(f"stand-in: {tag}: never in that game's Link lines, its Link in {len(own)} of its own")
        if not own or not cop:
            why.append(f"{tag}: {len(own)} Link frames, {len(cop)} stand-in frames within {OWN_NEAR:.0f} m of that game's Link")
            unj.append(tag)
            print(f"  {why[-1]}: not judged")
            continue
        # (the pose only where both skeletons have one bone count: the probe's bones are n/4, n/2 and 3n/4 of each)
        nl = max(L[g][1][pid], key=L[g][1][pid].get)
        ns = max(L[o][1][pid], key=L[o][1][pid].get)
        if nl != ns or not nl:
            own = [x[:8] + (None,) + x[9:] for x in own]
            cop = [x[:8] + (None,) + x[9:] for x in cop]
            pose_why = f'the Link\'s skeleton read {nl} bones, the stand-in\'s {ns}: pose not judged'
        else:
            pose_why = ''
        global COPY_GAME
        COPY_GAME = o
        r = motion(own, cop, [], (), None, stood[o], None, stood[g], hitch[o], hitch[g])
        # (judged on its place where enough frames paired: at its fitted lag, or with its Link standing at the usual
        # lag, where a stand-in off its still Link is as wrong as one off a running one)
        if (r.get('paired') or 0) >= STANDIN_MIN_PAIRED:
            judged.append(tag)
        else:
            why.append(f"{tag}: {r.get('paired') or 0} frames paired with its Link's (under {STANDIN_MIN_PAIRED})")
            unj.append(tag)
        if r.get('pose_p95') is not None:
            posed.append(tag)
        if r.get('lag_ms') is None:
            print(f"  {tag}: its Link moved {r['moved_s']:.1f} s, too little for lag and stutter" +
                  (f"; error p95 {r['err_p95']:.2f} m over {r['paired']} frames at the usual lag, {place_judged(r)}" if r.get('paired') else '; no frame paired'))
        else:
            print(f"  {tag}: lag {r['lag_ms']} ms, error p50 {r['err_p50']:.2f} p95 {r['err_p95']:.2f} max {r['err_max']:.2f} m, {place_judged(r)}, "
                  + (f"stutter {r['stutter']:.2f}x" if r['stutter'] is not None else 'stutter not measured')
                  + f" ({len(cop)} stand-in frames, {r.get('stand_left', 0)} left out as either game stood)")
        if r.get('pose_p95') is not None:
            print(f"      drawn pose (three bones in the root frame, at its lag): p50 {r['pose_p50']:.3f} p95 {r['pose_p95']:.3f} m over {r['pose_n']} frames")
        elif pose_why:
            print(f'      {pose_why}')
        for key, v, bad, msg in (('lag_ms', r.get('lag_ms'), lambda v: v > TARGET['lag_ms'], f"lag over {TARGET['lag_ms']} ms"),
                                 ('err_judged', r.get('err_judged') if (r.get('paired') or 0) >= STANDIN_MIN_PAIRED else None, lambda v: v > TARGET['err_p95'], f"place error p95 over {TARGET['err_p95']} m"),
                                 ('stutter', r.get('stutter'), lambda v: v > TARGET['stutter'], f"stutter over {TARGET['stutter']}x"),
                                 ('pose_p95', r.get('pose_p95'), lambda v: v > POSE_P95, f"drawn pose p95 over {POSE_P95} m")):
            if v is not None and not (isinstance(v, float) and math.isnan(v)) and bad(v):
                fail.append(f"stand-in: {tag}: {msg} ({v:.2f})" if isinstance(v, float) else f"stand-in: {tag}: {msg} ({v})")
        if r.get('pose_p95') is None and not pose_why:
            pose_why = f"its pose too few frames ({r.get('pose_n', 0)}, 30 asked)"
        if pose_why:
            why.append(f'{tag}: {pose_why}')
    return judged, posed, why, unj


# ---- The uses' census (docs/coop/census.md): each wake of a pooled actor ("wk": a shot fired, an impact shown) paired
# between the games. A shot's wake is exact in time: the copy's shooter fires its owner's at the copy's delay.
USE_PAIR_S = 1.0     # a wake pairs with the other game's of the same name within this time
USE_PAIR_M = 8.0     # and this distance (where it woke: a copy's shooter stands where its owner's does, give or take its error)
USE_MAKER_M = 40.0   # or, with the same maker, this distance (a beam that wakes at its head, whose turn differs a little)
USE_MIN = 2          # unpaired with no maker known (or only the nearest enemy) this many times is a finding; one is with its maker known
USE_THROW_S = 1.5    # a wake this near its own game's paired throw of its name (and within USE_PAIR_M of it) is that throw's
USE_THROW_ARM_S = 2.0   # and a Talus's own arm's: it holds an arm 1.4 to 1.6 s before its throw (talus-arms2's B, 1.64 s)
USE_ARM = re.compile(r'^Enemy_Golem.*_(Upper|Lower)_Arm_[LR]$')
USE_TAKE_S = 2.0     # a wake this near a hand-over of the enemy it names pairs within USE_TAKE_PAIR_S
USE_TAKE_PAIR_S = 1.5
USE_LINK_S = 0.3     # a stand-in's thing wakes within this of its shot (0.04 to 0.07 s seen)
USE_SHOWN_S = 1.5    # a stand-in's shot of a pooled thing shows it within this (0.2 to 0.4 s seen)
USE_LK_S = 0.1      # a Link's shot is placed by its Link line this near it in time (one a frame), else by the sample nearest


SKY_PLACE_M = 4.0   # (a block's landing place in the two games: within this, horizontal and vertical alike)
SKY_TIME_S = 2.0    # (and its landing time: the mirror's copy follows its owner's at the pose stream's delay)
SKY_FALL_M = 20.0   # (a rest counts as a landing only this far below its first line: one still a moment after its make, up
# in the sky, is not one; runtime/coop_check.c sky_track the same, the lead's review of 557ecb0cc)


SKY_FLIGHT_S, SKY_FLIGHT_V, SKY_FLIGHT_T = 0.15, 10.0, 0.3   # two that went in flight, this fast or faster: their last samples this long of flight apart at most


def sky_falls(d):
    """{(id, g): {name, t0, p0, t, p, rest}} of a game's sky blocks by their "sk" lines (runtime/coop_check.c sky_track): the
    first line, and the first line at rest SKY_FALL_M or more below the first (else the last). Keyed by address and the
    actor's +0x10 ("g"; None in records before it), so a block made again at a freed address is another block"""
    out = {}
    path = logf(d, 'check.jsonl')
    if not os.path.exists(path):
        return out
    for r in record.rows(path, has='"k":"sk"'):
        key = (r['id'], r.get('g'))
        b = out.get(key)
        if b is None or (b['n'] != r['n']):
            b = out[key] = {'n': r['n'], 't0': r['t'], 'p0': r['p'], 't': r['t'], 'p': r['p'], 'rest': 0}
        if r.get('rest', 0) and 'rt' not in b:   # (its first rest whatever its fall: a counterpart's match only, below)
            b['rt'], b['rp'] = r['t'], r['p']
        # (gone in its flight: the last two samples tell its speed, and it was nowhere at rest)
        if r.get('gone') and not b['rest'] and 'lp' in b and b['lt'] > b['pt']:
            n = math.dist(b['lp'], b['pp'])
            b['v'], b['w'] = n / (b['lt'] - b['pt']), [(q - r) / n if n else 0.0 for q, r in zip(b['lp'], b['pp'])]
        if not r.get('gone'):
            b['pt'], b['pp'] = b.get('lt', r['t']), b.get('lp', r['p'])
            b['lt'], b['lp'] = r['t'], r['p']
        if not b['rest']:
            fell = r['p'][1] <= b['p0'][1] - SKY_FALL_M
            b['t'], b['p'], b['rest'] = r['t'], r['p'], 1 if (r.get('rest', 0) and fell) else 0
    return out


def record_span(d):
    """The first and last frame time ("f" lines) of a game's check.jsonl, (None, None) with none."""
    t0 = t1 = None
    path = logf(d, 'check.jsonl')
    if os.path.exists(path):
        with open(path, encoding='utf-8', errors='replace') as f:
            for line in f:
                if line.startswith('{"k":"f"'):
                    i = line.find('"t":')
                    try:
                        t = float(line[i + 4:line.index(',', i)])
                    except ValueError:
                        continue
                    t0 = t if t0 is None else t0
                    t1 = t
    return t0, t1


def sky_judged(args, fail, game_names=('A', 'B')):
    """Each sky drop's block (Obj_SkyFallenBox*, made by the scene's JunkBoxMgr; docs/coop/sky-drops.md) is to land in both
    games at one place and time: one game drops it and the object mirror makes and drives the other game's. Each block that
    came to rest in one game is paired one to one with a block of its name in the other whose rest place is within
    SKY_PLACE_M and rest time within SKY_TIME_S; one with none is a FAIL, judged only while the other game's record ran
    (its first to last line). A record with no "sk" lines says so and judges nothing."""
    F = [sky_falls(d) for d in args[:2]]
    if not any(F):
        print('sky drops: none recorded (no "sk" lines: an older build, or no block fell near a Link)')
        return
    span = [record_span(d) for d in args[:2]]
    used = [set(), set()]
    rows, n_pair, n_unj = [], 0, 0
    for g in (0, 1):
        o = 1 - g
        for bid, b in sorted(F[g].items(), key=lambda kv: kv[1]['t']):
            if bid in used[g]:   # (paired from the other game's side)
                continue
            if not b['rest']:
                rows.append(f'  {game_names[g]} {b["n"]} {bid[0]}: still falling at the record\'s end (last {b["p"]} at {b["t"]:.2f}): not judged')
                n_unj += 1
                continue
            best, bd = None, None
            for cid, cb in F[o].items():
                # (the counterpart may match on its first rest even without a 20 m fall of its own: a copy the mirror
                # made late in its owner's fall, a Link come within reach then, is first logged low; the lead's review of
                # eb324a502. The block judged here has fallen its 20 m.)
                cp, ct = (cb['p'], cb['t']) if cb['rest'] else (cb.get('rp'), cb.get('rt'))
                if cid in used[o] or cb['n'] != b['n'] or cp is None:
                    continue
                dp = math.dist(cp, b['p'])
                dt = abs(ct - b['t'])
                # (both went in their flight, as a star given up near a wall does: there is no landing place, only each game's last
                # sample, a tenth of a second apart. build/star-wait: 13.6 m at 142 m/s, one path, gone 0.1 s apart)
                # Along that path alone: beside it the place is held as any.
                lim, side = SKY_PLACE_M, 0.0
                if min(b.get('v', 0), cb.get('v', 0)) >= SKY_FLIGHT_V:
                    d, w = [q - r for q, r in zip(cp, b['p'])], b['w']
                    along = sum(q * r for q, r in zip(d, w))
                    side = math.sqrt(max(0.0, sum(q * q for q in d) - along * along))
                    lim = SKY_PLACE_M + SKY_FLIGHT_S * max(b['v'], cb['v'])
                    side = SKY_PLACE_M + 1 if dt > SKY_FLIGHT_T and dp > SKY_PLACE_M else side   # (and at one moment)
                if side > SKY_PLACE_M:
                    continue
                if dp <= lim and dt <= SKY_TIME_S and (bd is None or dp < bd):
                    best, bd = cid, dp
            if best is not None:
                used[o].add(best), used[g].add(bid)
                n_pair += 1
                cb = F[o][best]
                cp, ct = (cb['p'], cb['t']) if cb['rest'] else (cb['rp'], cb['rt'])
                rows.append(f'  {b["n"]}: landed at {[round(x, 1) for x in b["p"]]} in {game_names[g]} at {b["t"]:.2f} and {[round(x, 1) for x in cp]} in {game_names[o]} at {ct:.2f} ({bd:.2f} m, {ct - b["t"]:+.2f} s)')
                continue
            t0, t1 = span[o]
            if t0 is None or not (t0 <= b['t'] <= t1):
                rows.append(f'  {game_names[g]} {b["n"]} {bid[0]}: landed at {b["t"]:.2f}, outside the other game\'s record: not judged')
                n_unj += 1
                continue
            near = sorted(((math.dist(cb['p'], b['p']), cb['t'] - b['t'], cb['n']) for cb in F[o].values()), key=lambda x: x[0])[:1]
            fail.append(f'sky drop: {b["n"]} landed at {[round(x, 1) for x in b["p"]]} in game {game_names[g]} at {b["t"]:.2f} (made at {[round(x, 1) for x in b["p0"]]} at {b["t0"]:.2f}), and game {game_names[o]} had none within {SKY_PLACE_M:.0f} m and {SKY_TIME_S:.0f} s'
                        + (f' (its nearest: {near[0][2]} {near[0][0]:.1f} m off, {near[0][1]:+.1f} s)' if near else ' (it had no block)'))
    print(f'sky drops: {len(F[0])} block(s) in {game_names[0]}, {len(F[1])} in {game_names[1]}; {n_pair} landed in both at one place and time, {n_unj} not judged')
    for r in rows:
        print(r)
    # A shooting star's Star Fragment (Item_Ore_J, its death drop): one in each game, at one place (docs/coop/sky-drops.md
    # 'Shooting stars'). Each game's census makes of it (within 1000 m of a Link) are paired by place within SKY_PLACE_M;
    # one unpaired is a FAIL, and two in one game at one place (a copy's own drop besides its owner's) too.
    if any(b['n'] == 'FldObj_ShootingStar' for Fg in F for b in Fg.values()):
        frag = [[], []]
        for g, d in enumerate(args[:2]):
            path = logf(d, 'check.jsonl')
            if os.path.exists(path):
                with open(path, encoding='utf-8', errors='replace') as f:
                    for line in f:
                        if line.startswith('{"k":"mk"') and '"Item_Ore_J"' in line:
                            try:
                                frag[g].append(json.loads(line))
                            except json.JSONDecodeError:
                                pass
        print(f'star fragments: {len(frag[0])} in {game_names[0]}, {len(frag[1])} in {game_names[1]}')
        for g in (0, 1):
            for i, a in enumerate(frag[g]):
                if any(math.dist(a['p'], b['p']) <= SKY_PLACE_M for b in frag[g][i + 1:]):
                    fail.append(f'star fragment: two made in game {game_names[g]} at {[round(x, 1) for x in a["p"]]}')
        used = set()
        for a in frag[0]:
            m = [j for j, b in enumerate(frag[1]) if j not in used and math.dist(a['p'], b['p']) <= SKY_PLACE_M]
            if m:
                used.add(m[0])
                b = frag[1][m[0]]
                print(f'  Item_Ore_J at {[round(x, 1) for x in a["p"]]} in {game_names[0]} at {a["t"]:.2f} and in {game_names[1]} at {b["t"]:.2f} ({math.dist(a["p"], b["p"]):.2f} m)')
            else:
                fail.append(f'star fragment: made in game {game_names[0]} at {[round(x, 1) for x in a["p"]]} at {a["t"]:.2f}, none in game {game_names[1]} within {SKY_PLACE_M:.0f} m')
        for j, b in enumerate(frag[1]):
            if j not in used:
                fail.append(f'star fragment: made in game {game_names[1]} at {[round(x, 1) for x in b["p"]]} at {b["t"]:.2f}, none in game {game_names[0]} within {SKY_PLACE_M:.0f} m')


STRIKE_PLACE_M = 2.0   # (a lightning strike in the two games: the receiving game makes it at the sent place, xz and y alike)
STRIKE_TIME_S = 1.0    # (and within this of it: sent five times over a second, made at the first that comes)
STRIKE_BOTH_M = 100.0  # (two games' own storm strikes this near (xz) and soon after each other: both storms rolled, near Links)
STRIKE_BOTH_S = 30.0


def strikes_of(d):
    """[{t, p, own, st}] of a game's lightning strikes by their "ls" lines (runtime/coop_check.c coop_census_strike):
    own 1 one of the game's own, 0 another game's shown there; st 1 from the storm's two callers"""
    out = []
    path = logf(d, 'check.jsonl')
    if not os.path.exists(path):
        return out
    for r in record.rows(path, has='"k":"ls"'):
        out.append({'t': r['t'], 'p': r['p'], 'own': r.get('own', 1), 'st': r.get('st', 0)})
    return out


def strike_makes_of(d):
    """[{t, p, by}] of the strike blasts a game made by the census's own "mk" lines (LightningStrike*, the strike's pooled
    actor), whatever made them: by "mirror" when a "mkby" line names the object mirror as its maker"""
    out, by = [], {}
    path = logf(d, 'check.jsonl')
    if not os.path.exists(path):
        return out
    for r in record.rows(path, keep=lambda line: not ('LightningStrike' not in line or ('"k":"mk"' not in line and '"k":"mkby"' not in line))):
        if not str(r.get('n', '')).startswith('LightningStrike'):
            continue
        if r['k'] == 'mkby':
            by[r['id']] = r.get('by', '')
        elif 'p' in r:
            out.append({'t': r['t'], 'p': r['p'], 'id': r['id']})
    for m in out:
        m['by'] = by.get(m['id'], '')
    return out


def strike_makes_judged(args, fail, game_names=('A', 'B')):
    """The strikes again, from what each game made rather than from the sync's own lines: every LightningStrike blast the
    census saw made in one game is paired one to one with one in the other within STRIKE_PLACE_M and STRIKE_TIME_S, and
    two made in one game at one place (STRIKE_PLACE_M, 2 s) are a FAIL: a second blast, such as an object mirror's copy
    beside the strike sync's (build/storm-sync1, B), which the "ls" lines, written at the strike's hook, do not see"""
    M = [strike_makes_of(d) for d in args[:2]]
    L = [strikes_of(d) for d in args[:2]]
    if not any(M):
        print('lightning strike blasts: none made near a Link in the census' + (' (but the strikes\' own lines name some: not judged)' if any(L) else ''))
        return
    # (judged only where each game's census saw a blast for every strike its own lines name: a game whose "mk" lines fall
    # short (a blast taken from the pool unseen, the census's actor list full) would fail a good run or pass an unjudged
    # one, so the blasts are then not judged at all; the lead's review of dea171818)
    short = [game_names[g] for g in (0, 1) if sum(1 for m in M[g] if m['by'] != 'mirror') < len(L[g])]
    if short:
        print(f'lightning strike blasts (the census\'s makes): NOT JUDGED: game {", ".join(short)} has fewer LightningStrike makes than strikes '
              f'({", ".join(f"{len(M[g])} makes, {len(L[g])} strikes in {game_names[g]}" for g in (0, 1))})')
        return

    def nearest(lines, p, t, dt_max):
        c = [s for s in lines if math.dist(s['p'], p) <= STRIKE_PLACE_M and abs(s['t'] - t) <= dt_max]
        return min(c, key=lambda s: (math.dist(s['p'], p), abs(s['t'] - t))) if c else None

    def cause(g, m):   # ('other' for an arrow's or a node's strike, 'storm' for the storm's, 'none' for a blast no strike made)
        s = nearest(L[g], m['p'], m['t'], 0.5)
        if s is None:
            return 'none'   # (no strike line: not made by the strike, as the mirror's copy)
        if not s['own']:   # (a strike shown here: its cause is in its own game's line)
            s = nearest([x for x in L[1 - g] if x['own']], s['p'], s['t'], STRIKE_TIME_S)
            if s is None:
                return 'storm'
        return 'storm' if s['st'] else 'other'
    for g in (0, 1):   # (two blasts at one place in one game, unless one is the game's own arrow's or node's strike)
        ms = sorted(M[g], key=lambda m: m['t'])
        for a, b in zip(ms, ms[1:]):
            if math.dist(a['p'], b['p']) <= STRIKE_PLACE_M and b['t'] - a['t'] <= 2.0 and 'other' not in (cause(g, a), cause(g, b)):
                fail.append(f'lightning strike: game {game_names[g]} made two blasts at {[round(x, 1) for x in a["p"]]} within {b["t"] - a["t"]:.2f} s'
                            + (f' (one by the {b["by"] or a["by"]})' if (a['by'] or b['by']) else ''))
    used1, n_pair = set(), 0   # (one to one, nearest first, from game A's side; what is left in either game had no pair)
    left0 = []
    for m in sorted(M[0], key=lambda m: m['t']):
        best, bd = None, None
        for j, cm in enumerate(M[1]):
            if j in used1:
                continue
            dp, dt = math.dist(cm['p'], m['p']), abs(cm['t'] - m['t'])
            if dp <= STRIKE_PLACE_M and dt <= STRIKE_TIME_S and (bd is None or dp < bd):
                best, bd = j, dp
        if best is None:
            left0.append(m)
        else:
            used1.add(best)
            n_pair += 1
    left1 = [cm for j, cm in enumerate(M[1]) if j not in used1]
    for g, left in ((0, left0), (1, left1)):
        for m in left:
            fail.append(f'lightning strike: a blast made in game {game_names[g]} at {[round(x, 1) for x in m["p"]]} at {m["t"]:.2f}{" by the " + m["by"] if m["by"] else ""}, '
                        f'and game {game_names[1 - g]} made none to pair with it within {STRIKE_PLACE_M:.0f} m and {STRIKE_TIME_S:.0f} s')
    print(f'lightning strike blasts (the census\'s makes): {len(M[0])} in {game_names[0]}, {len(M[1])} in {game_names[1]}; {n_pair} paired')


def strikes_judged(args, fail, game_names=('A', 'B')):
    """Each lightning strike is to be made in both games once, at one place and time (docs/coop/world-spawners.md "Storm
    lightning strikes twice"): the game whose strike it is makes it and sends it, the other shows it. Every strike in one
    game is paired one to one with one in the other within STRIKE_PLACE_M and STRIKE_TIME_S; one with none, while the
    other game's record ran, is a FAIL: a strike shown in one game only, or a storm strike of a game's own beside the
    roller's (the doubled storm). Each game's own storm strikes are counted, so a run shows which game rolled. A record
    with no "ls" lines says so and judges nothing."""
    S = [strikes_of(d) for d in args[:2]]
    if not any(S):
        print('lightning strikes: none recorded (no "ls" lines: an older build, or no strike near a Link)')
        return
    span = [record_span(d) for d in args[:2]]
    used = [set(), set()]
    rows, n_pair, n_unj = [], 0, 0
    for g in (0, 1):
        o = 1 - g
        for k, s in sorted(enumerate(S[g]), key=lambda kv: kv[1]['t']):
            if k in used[g]:
                continue
            best, bd = None, None
            for j, cs in enumerate(S[o]):
                if j in used[o]:
                    continue
                dp, dt = math.dist(cs['p'], s['p']), abs(cs['t'] - s['t'])
                if dp <= STRIKE_PLACE_M and dt <= STRIKE_TIME_S and (bd is None or dp < bd):
                    best, bd = j, dp
            kind = ('a storm strike of its own' if s['st'] else 'a strike of its own') if s['own'] else "another game's strike shown"
            if best is not None:
                used[o].add(best), used[g].add(k)
                n_pair += 1
                cs = S[o][best]
                rows.append(f'  {game_names[g]} {kind} at {[round(x, 1) for x in s["p"]]} at {s["t"]:.2f}, {game_names[o]} {"its own" if cs["own"] else "shown"} ({bd:.2f} m, {cs["t"] - s["t"]:+.2f} s)')
                continue
            t0, t1 = span[o]
            if t0 is None or not (t0 <= s['t'] <= t1):
                rows.append(f'  {game_names[g]} {kind} at {[round(x, 1) for x in s["p"]]} at {s["t"]:.2f}, outside the other game\'s record: not judged')
                n_unj += 1
                continue
            near = sorted(((math.dist(cs['p'], s['p']), cs['t'] - s['t']) for cs in S[o]), key=lambda x: x[0])[:1]
            fail.append(f'lightning strike: {kind} in game {game_names[g]} at {[round(x, 1) for x in s["p"]]} at {s["t"]:.2f}, and game {game_names[o]} had none within {STRIKE_PLACE_M:.0f} m and {STRIKE_TIME_S:.0f} s'
                        + (f' (its nearest {near[0][0]:.1f} m off, {near[0][1]:+.1f} s)' if near else ' (it had none)'))
    strike_makes_judged(args, fail, game_names)
    own_storm = [sum(1 for s in S[g] if s['own'] and s['st']) for g in (0, 1)]
    # (both storms rolling: pairing alone passes a doubled storm, as each game's own strike is paired with its copy in the
    # other. A storm strike falls within about 45 m of its roller's Link, so two games' own storm strikes within
    # STRIKE_BOTH_M and STRIKE_BOTH_S of each other were rolled by two storms around Links near each other, which the
    # hold makes one: a FAIL, said once with the count)
    both = [(s, cs) for s in S[0] if s['own'] and s['st'] for cs in S[1] if cs['own'] and cs['st']
            and math.dist(s['p'][::2], cs['p'][::2]) <= STRIKE_BOTH_M and abs(cs['t'] - s['t']) <= STRIKE_BOTH_S]
    if both:
        s, cs = both[0]
        fail.append(f'lightning strike: both games\' storms rolled strikes near each other, {len(both)} pair(s) within {STRIKE_BOTH_M:.0f} m and {STRIKE_BOTH_S:.0f} s '
                    f'(first {game_names[0]} at {[round(x, 1) for x in s["p"]]} at {s["t"]:.2f}, {game_names[1]} at {[round(x, 1) for x in cs["p"]]} at {cs["t"]:.2f}): the storm is to be rolled once')
    print(f'lightning strikes: {len(S[0])} in {game_names[0]} ({own_storm[0]} of its own storm), {len(S[1])} in {game_names[1]} ({own_storm[1]} of its own storm); '
          f'{n_pair} made in both at one place and time, {n_unj} not judged')
    for r in rows[:40]:
        print(r)


def uses_judged(args, fail, game_names=('A', 'B'), stood=None):
    """Each game's wakes of pooled actors paired with the other's; each name woken in one game only, where the other had
    a Link near, with its maker; one with its Shooter's enemy known by the relation is a finding, two otherwise. Two
    wakes within one stand of either game (stood_of, padded a second either side), widened by USE_PAIR_S, pair however
    far apart in time: a game whose world stands wakes nothing until it runs again, so its copy's wake comes at the
    stand's end, seconds after its owner's (survey's beh-live-bow Bokoblin: game B in its scripted pause from about
    137753.3 to 57.3, the copy's replayed prepare at 54.74 asked its arrow awake, and it woke at 56.44, 1.7 s after its
    owner's in A). A wake with no match even so stays a finding, but for three (the lead's rule of 2026-11-26, from the
    night-moves records' one-game rocks and arrows):
    - one within USE_THROW_S before or after a throw of its name by its own game, within USE_PAIR_M of it, a throw
      paired with the other game's, is that throw's use (USE_THROW_ARM_S for a Talus's arm, which it holds up to 1.6 s
      before it throws: build/talus-arms2, B's Lower_Arm_L woken at 180345.73 and thrown at 347.37 after its take, A's
      copy's wake dropped as its throw's. Only for the arms: a wider window for every name would let a rock or an arrow
      woken alone stand behind any throw of its name), judged by the throw's pair, but only when the other game's
      paired throw had a wake of its own of that name in the same window and place: one that throw itself took as its
      shot's (the filter below), or one unpaired whose line names that throw's shooter (by the relation, or as the
      nearest enemy at its make); name and place alone are not enough, as another enemy's rock woken there has them
      (the lead's review of 55cb6cc62). That wake is then the other game's throw's use too, not judged again. Else the other game threw what it never woke, a projectile left lying
      awake (build/night-moves Zonau_Robot_D, B's rock thrown from the ground 6.4 m from its owner's launch), and the
      wake stays a finding (the lead's review of 3da634894). One to one: a paired throw excuses one wake of each game,
      and each of the other game's wakes stands for one throw. A wake or a throw with no place excuses nothing. Only the
      nearest such throw is asked, and only the nearest such wake of the other game's: with two throws of one name close
      together, the second's wake no longer stands for the first, a ground throw: a wake stands only for the throw of
      its own game nearest it (the lead's second review;
      tests/coop_check_uses.py). At a hand-over while the other
      game's world stood, the new owner picked its rock up 0.5 s before its throw and the copy's rock woke 0.3 s after
      its replayed throw, so the copy's wake went as its shot's (below) and the owner's stood alone: Bokoblin 149928.6,
      Bokoblin_Archer 151373.5, Golem_Fort's Cliff Bokoblin (night-moves). A throw that is unpaired keeps its wake judged.
    - near a hand-over of its shooter (the enemy its line names by the relation, "rel:", or a shot's "shooter:"; not
      the nearest enemy a "near:" line names, which need not be its shooter; within USE_TAKE_S of a take in either
      game's log, takeovers_of) two wakes pair within USE_TAKE_PAIR_S, not USE_PAIR_S: the same rock's wake 1.03 s apart in the two games at
      Octarock_D's take of its Stal Bokoblin (172789.7), 1.26 s at Horablin's.
    - one after both games' last sample (the run ended; each game's own last "s" line) is not judged, said apart: Lizalfos's A wake at 153153.63, both
      games' last sample at 153153.0.
    A Link's shot (its Shooter "L" and the player's number) has no place in its line, 0 0 0: it is where that player's Link is in
    the game's own Link line nearest it (one a frame; within USE_LK_S), else in its sample nearest it (once a second: both
    Links stepped 11 to 12 m in one frame in that, 0.2 s before their waves, build/survey-2026-12-18 Lynel). So it is judged as any: its other game's stand-in's is to pair with it, and a wake near
    it is its use, one wake a shot. And a stand-in's shot of a pooled thing is to show it there: a wake, a make or a going to
    sleep of its name within USE_PAIR_M and USE_SHOWN_S (build/pose1130 Lynel, pose58b: each has a "sl" line 0.2 to 0.4 s on; the
    first has no wake, its pool actor awake since its make), else it is a finding by itself. Until 2026-11-30 the place 0 0 0 was
    taken: four stand-ins' wakes read "in one game only", and no Link's shot was ever judged.
    A wake is its shot's (the filter above) by the time between them less either game's stands between them, by the Link
    lines' "ps" (run_dt; none in a record without Link lines): a world that stands wakes nothing until it runs again, and a
    copy whose owner's game stands has no state to go on (build/survey-2026-12-18 Giant and Golem_Fort)."""
    seen_at, unshown = [], []   # (each game's wakes, makes and sleeps of pooled names; stand-ins' shots with none)
    W, absorbed, last_s = [], [], []   # (absorbed: each game's wakes the shot filter took as their shot's; last_s: its last sample)
    sp_g = []   # (when either game's world stood, by its Link lines' "ps", one a frame; none for a record without them)
    for d in args[:2]:
        path = logf(d, 'check.jsonl')
        if os.path.exists(path):
            with open(path, encoding='utf-8', errors='replace') as f:
                for line in f:
                    m = re.match(r'\{"k":"lk","t":([\d.]+),"fr":\d+,"ps":1', line)
                    if m:
                        t = float(m.group(1))
                        if sp_g and sp_g[-1][2] is d and t - sp_g[-1][1] <= 0.1:
                            sp_g[-1][1] = t
                        else:
                            sp_g.append([t, t, d])
    sp, sp_g = sorted((a - 0.05, b + 0.05) for a, b, _ in sp_g), []
    for a, b in sp:   # (overlapping stands of the two games, as one)
        if sp_g and a <= sp_g[-1][1]:
            sp_g[-1] = (sp_g[-1][0], max(sp_g[-1][1], b))
        else:
            sp_g.append((a, b))

    def run_dt(t0, t1):   # (t1 - t0 less the stands between them; as is when t1 comes first)
        return t1 - t0 - sum(max(0.0, min(b, t1) - max(a, t0)) for a, b in sp_g) if t1 > t0 else t1 - t0
    for d in args[:2]:
        w, live, ls, at, seen, lk = [], {}, None, [], [], []
        path = logf(d, 'check.jsonl')
        if os.path.exists(path):
            with open(path, encoding='utf-8', errors='replace') as f:
                for line in f:
                    if line.startswith('{"k":"lk"'):   # (each frame's Links by player: a Link's shot is placed by these first)
                        try:
                            q = json.loads(line)
                        except json.JSONDecodeError:
                            continue
                        lk.append((q['t'], {int(str(a[0])[1:]): a[1:4] for a in q.get('lk', ()) if len(a) >= 4 and str(a[0])[1:].isdigit()}))
                        continue
                    if line.startswith('{"k":"s"'):
                        mt = re.match(r'\{"k":"s","v":\d+,"t":([\d.]+)', line)
                        if mt:
                            ls = float(mt.group(1))
                            ml = re.search(r'"me":(\d+).*?"links":(\[\[.*?\]\])', line)
                            if ml:
                                at.append((ls, int(ml.group(1)), json.loads(ml.group(2))))
                        continue
                    if line.startswith(('{"k":"sl"', '{"k":"mk"', '{"k":"wk"')):
                        try:
                            q = json.loads(line)
                        except json.JSONDecodeError:
                            continue
                        if q.get('p') is not None:
                            seen.append((q['t'], q.get('n'), q['p'], q['k']))
                    if '"k":"wk"' in line or '"w":"u"' in line:
                        try:
                            r = json.loads(line)
                        except json.JSONDecodeError:
                            continue
                        if r.get('w') == 'u':   # (a shot: every Shooter's shoot, its projectile and its shooter, coop_check.c coop_check_shot_use)
                            r = {'k': 'wk', 't': r['t'], 'n': r.get('key'), 'p': r.get('p'), 'shot': 1,
                                 'by': ('shooter:' + r['a']) if r.get('a') not in (None, '-') else '', 'byn': r.get('byn', '')}
                        w.append(r)
        w.sort(key=lambda r: r['t'])
        lk.sort(key=lambda x: x[0])
        lk_t = [x[0] for x in lk]
        import bisect
        for r in w:   # (a Link's shot: where that Link is)
            m = re.match(r'shooter:L(\d+)$', r.get('by', '')) if r.get('shot') else None
            if not m or (r.get('p') and any(r['p'])):
                continue
            # (by the Link line nearest it, one a frame, when one within USE_LK_S has that Link: the once-a-second sample
            # left a Link 11 m from where it shot, build/survey-2026-12-18 Lynel: both Links stepped 11 to 12 m in one
            # frame at 3020.21 and 3020.26 (a put of the tour's, likely; not read), A's stand-in L2 shot at 3020.47
            # was placed at its 3020.01 sample, and its wave, woken 2 m from it, read "not seen there")
            j = bisect.bisect_left(lk_t, r['t'])
            x = min((lk[i] for i in (j - 1, j) if 0 <= i < len(lk) and int(m.group(1)) in lk[i][1]), key=lambda x: abs(x[0] - r['t']), default=None)
            if x is not None and abs(x[0] - r['t']) <= USE_LK_S:
                r['p'], r['link'] = x[1][int(m.group(1))], 1
                continue
            s = min(at, key=lambda s: abs(s[0] - r['t']), default=None)
            k = None if s is None or abs(s[0] - r['t']) > 2.0 else 0 if int(m.group(1)) == s[1] else 1
            r['p'], r['link'] = (s[2][k], 1) if k is not None and k < len(s[2]) else (None, 1)
        dd = []   # (a shoot logged twice within 10 ms, by the hook's own re-dispatch in records before 2026-11-24's fix: once)
        for r in w:
            if r.get('shot') and dd and dd[-1].get('shot') and dd[-1]['n'] == r['n'] and dd[-1].get('by') == r.get('by') and r['t'] - dd[-1]['t'] < 0.01:
                continue
            dd.append(r)
        # (a wake of a name this game shot within the second before is that shot's projectile waking from its pool: the
        # shot is the use, judged once. Seen by the 3-frame look in one game and missed in the other, it was a use "in
        # one game only": pose-pack's build/phx-b2, B's PlayerShockWave woken 0.03 s after B's shoot of it, A's shoot
        # with no wake seen)
        shots = defaultdict(list)
        for r in dd:
            if r.get('shot'):
                shots[r['n']].append((r['t'], r.get('p'), r))
        # (and from 0.3 s before it: the prepare wakes the projectile 0 to 0.2 s before its shoot, in the same frame the wake
        # logged first. build/beh-night-lizalfos-one-hand-low: A woke its Lizalfos_Water 1 ms before each shoot and B
        # 0.03 s after, so B's were left out as their shots and A's read "woken in game A only", 22 wakes each, at the
        # same moments. Only within USE_PAIR_M of the shot's place: a wake from the same pool 0 to 0.3 s before another
        # enemy's shot is its own use, not that shot's. The wake line names no record, so two shooters within 8 m of
        # each other still share the window. A Link's takes one wake, the nearest in time of those in its window)
        # (each wake taken so keeps the shot nearest it in time that took it, "ab": the throw rule below asks for that
        # throw's own wake, not any wake of its name a shot took)
        # (an enemy's shot takes one wake too, the pairs nearest in time first: a shot is one record's projectile. Before,
        # it took every wake of its name in its window: build/survey-2026-12-18/Bokoblin_Boss, game B ran a Bokoblin's
        # prepares of two records in one frame at the end of its stand, the first one's arrow put to sleep by its owner
        # since, and its shoot of the second took both wakes, so game A's wake of the first read "woken in game A only")
        cands = []
        for i, r in enumerate(dd):
            if r.get('shot'):
                continue
            for t, sp, s in shots.get(r['n'], ()):
                if (-0.1 <= r['t'] - t <= USE_LINK_S if s.get('link') else -0.3 <= r['t'] - t <= 1.0) and \
                        ((sp is None and not s.get('link')) or r.get('p') is None or sp is not None and dist(r['p'], sp) <= USE_PAIR_M):
                    cands.append((abs(s['t'] - r['t']), i, s))
        ab_of, took = {}, set()
        for _, i, s in sorted(cands, key=lambda c: c[0]):
            if i not in ab_of and id(s) not in took:
                ab_of[i] = s
                took.add(id(s))
        # (a wake left out of that window only by a stand between: its shot's by the time less either game's stands
        # between them (run_dt), noted as "late" and excused only when it pairs with nothing in the other game: a world
        # that stands wakes nothing until it runs again. build/survey-2026-12-18 Giant: A's copy replayed its Hinox's
        # EnemyShockWave shoot at 3231.23, A's world stood from 3231.28 to 3233.65, and the wave woke at 3233.65, read
        # "woken in game A only". Taken as its shot's at once, it unpaired Golem_Fort's arrows at 3650.62 in A and 3651.81
        # in B, paired across B's stand: B's went as its shot's, A's, 12 m from its own, stayed alone. Only shots no wake
        # took above)
        keep = []
        for i, r in enumerate(dd):
            if i in ab_of:
                r['ab'] = ab_of[i]
            elif not r.get('shot'):
                late = min((sh for t, sp, sh in shots.get(r['n'], ()) if id(sh) not in took and
                            (-0.1 <= run_dt(t, r['t']) <= USE_LINK_S if sh.get('link') else -0.3 <= run_dt(t, r['t']) <= 1.0) and
                            ((sp is None and not sh.get('link')) or r.get('p') is None or sp is not None and dist(r['p'], sp) <= USE_PAIR_M)),
                           key=lambda sh: abs(sh['t'] - r['t']), default=None)
                if late is not None:
                    r['late'] = late
                    took.add(id(late))
            keep.append(i not in ab_of)
        links = {r['n'] for r in dd if r.get('link')}
        for r, k in zip(dd, keep):   # (a wake of what a Link shoots, at a Link and no shot's: one is a finding)
            s = min(at, key=lambda s: abs(s[0] - r['t']), default=None) if k and r['n'] in links and not r.get('shot') and not r.get('by') else None
            if s is not None and r.get('p') is not None and any(dist(p, r['p']) <= USE_PAIR_M for p in s[2]):
                r['extra'] = 1
        pooled = {n for _, n, _, k in seen if k != 'mk'}
        unshown.append([r for r in dd if r.get('link') and str(r.get('byn', '')).startswith('PlayerPuppet') and r.get('p') is not None and
                        not any(n == r['n'] and -0.3 <= t - r['t'] <= USE_SHOWN_S and dist(p, r['p']) <= USE_PAIR_M for t, n, p, _ in seen)])
        seen_at.append(pooled)
        absorbed.append([r for r, k in zip(dd, keep) if not k])
        dd = [r for r, k in zip(dd, keep) if k]
        W.append(dd)
        last_s.append(ls)
    print(f"Uses of pooled actors (each wake from asleep, a shot fired or an impact shown; paired by name within {USE_PAIR_S:.0f} s and {USE_PAIR_M:.0f} m, "
          f"or {USE_MAKER_M:.0f} m with the same maker):")
    if not W[0] and not W[1]:
        print("  no wake lines in either record (from 2026-11-24 on, with the census)")
        return
    CL = [census_lines(d) for d in args[:2]]
    links = [c[2] for c in CL]
    import bisect

    def maker_name(g, b):   # (the maker's name by the listing, or the line's own)
        i = b.split(':', 1)[1] if ':' in b else ''
        return CL[g][4].get(i, [None])[0]

    def maker_at(g, b, t):   # (the place of the maker a "by" names, from its game's seconds' listing, or None)
        i = b.split(':', 1)[1] if ':' in b else ''
        rows = CL[g][4].get(i, [None, []])[1]
        return place_at(rows, t)

    def other_near(g, t, p):
        L = links[1 - g]
        if not L:
            return False
        ts = [x[0] for x in L]
        k = bisect.bisect_left(ts, t)
        return any(dist(p, q) <= CENSUS_NEAR_M for j in (k - 1, k) if 0 <= j < len(L) for q in L[j][1])

    def fx_near_of(d):
        """the game's attack effects shown about each stand-in, from its sync audit's seconds (logs/audit.jsonl "fx_near",
        coop_objects.c attack_fx_scan: a PlayerShockWave or PlayerAttackGrave seen awake by its pool, whoever made the
        pool): [(t, the stand-in's player, name, place)]"""
        out = []
        path = logf(d, 'audit.jsonl')
        if os.path.exists(path):
            with open(path, encoding='utf-8', errors='replace') as f:
                for line in f:
                    if '"fx_near":[{' not in line:
                        continue
                    try:
                        q = json.loads(line)
                    except json.JSONDecodeError:
                        continue
                    for x in q.get('fx_near') or ():
                        if isinstance(x, dict) and x.get('p') and 't' in x:
                            out.append((x['t'], x.get('owner'), x.get('name'), x['p']))
        return out
    fxn, fxn_used = [None, None], [set(), set()]
    for g in (0, 1):   # (a stand-in's shot of a pooled thing, and nothing of it seen there)
        for r in unshown[g]:
            if r['n'] not in seen_at[0] | seen_at[1] or (last_s[g] is not None and r['t'] + USE_SHOWN_S > last_s[g]):
                continue
            # (shown by the audit's look when the census has no line of its pool actor: a stand-in made again at a put
            # has its pool made where the old one stood, out of the census' reach (CENSUS_M from a Link), and its wakes
            # are never noted. build/survey-2026-12-18/Giant_Bone: game B's stand-in of player 1 made again at 12565.86
            # with p0 at the start spot, about 1.1 km off; its four waves (12607.13 to 12611.88) answered 1 and stood in
            # B's audit "fx_near" for player 1 at 12607.147, 12608.597, 12610.313 and 12611.902, at their places, while
            # its pool actor had no census line at all. Same name, that stand-in's player, within USE_SHOWN_S and
            # USE_PAIR_M; one sighting a shot, the nearest in time not yet taken: two shots 0.6 s apart are not both
            # shown by one wave, the review of dfb64c17)
            mp = re.match(r'shooter:L(\d+)$', r.get('by', ''))
            if mp and r.get('p') is not None:
                if fxn[g] is None:
                    fxn[g] = fx_near_of(args[g])
                    fxn_used[g] = set()
                j = min((j for j, (t, o, n, p) in enumerate(fxn[g]) if j not in fxn_used[g] and n == r['n'] and o == int(mp.group(1)) and
                         -0.3 <= t - r['t'] <= USE_SHOWN_S and dist(p, r['p']) <= USE_PAIR_M), key=lambda j: abs(fxn[g][j][0] - r['t']), default=None)
                if j is not None:
                    fxn_used[g].add(j)
                    continue
            fail.append(f"uses: {r['n']} shot by the stand-in {r.get('by', '')[8:]} in game {game_names[g]} at {r['t']:.2f} and not seen there: no wake, make or sleep of it within {USE_PAIR_M:.0f} m")
            print(f"  {fail[-1][6:]}")
    used = [set(), set()]
    pairs = []
    by = {}
    spans = sorted((t0 - USE_PAIR_S, t1 + USE_PAIR_S) for gs in (stood or ()) for t0, t1 in gs)
    n_st = 0
    takes = defaultdict(list)   # (enemy key -> the PC seconds of its hand-overs, both games' logs: docstring)
    for d in args[:2]:
        takeovers_of(log_lines(d), takes)
    run_end = max(last_s) if None not in last_s else None
    n_end, n_throw, n_late, late_used = 0, 0, 0, set()

    def at_take(r):   # (a wake near a hand-over of its shooter: its "rel:" or "shooter:" enemy only, docstring)
        b = r.get('by', '')
        if not b.startswith(('rel:', 'shooter:')):
            return False
        key = b.split(':', 1)[1][-16:]
        return any(abs(t - r['t']) <= USE_TAKE_S for t in takes.get(key, ()))

    def near_in_time(t, u, take=False):   # (within USE_PAIR_S (USE_TAKE_PAIR_S at a take), or both within one stand of either game: above)
        return abs(t - u) <= (USE_TAKE_PAIR_S if take else USE_PAIR_S) or any(t0 <= t <= t1 and t0 <= u <= t1 for t0, t1 in spans)
    lone = []

    for g in (0, 1):
        o = 1 - g
        for k, r in enumerate(W[g]):
            if k in used[g]:
                continue
            n = r.get('n')
            tk = not r.get('shot') and at_take(r)
            cand = [j for j, x in enumerate(W[o]) if j not in used[o] and x.get('n') == n and bool(x.get('shot')) == bool(r.get('shot')) and near_in_time(x['t'], r['t'], tk) and
                    ((x.get('p') is None or r.get('p') is None or dist(x['p'], r['p']) <= USE_PAIR_M) if r.get('link') and x.get('by') == r.get('by') else
                     x.get('p') is not None and r.get('p') is not None and dist(x['p'], r['p']) <= USE_PAIR_M or (x.get('by') and x.get('by') == r.get('by') and dist(x['p'], r['p']) <= USE_MAKER_M))]
            m = min(cand, key=lambda j: abs(W[o][j]['t'] - r['t'])) if cand else None
            e = by.setdefault(n + (' (shot)' if r.get('shot') else ' (woken)'), [0, 0, 0, None, 0, 0])
            if m is not None:
                used[g].add(k), used[o].add(m), pairs.append((g, k, o, m))
                e[2] += 1
                n_st += abs(W[o][m]['t'] - r['t']) > USE_PAIR_S
                continue
            lone.append((g, k, r))
    throw_of = [{}, {}]   # (a paired throw: its game's index -> the other game's throw it pairs with)
    for g, k, o, m in pairs:
        if W[g][k].get('shot'):
            throw_of[g][k], throw_of[o][m] = m, k
    said = []
    lone_at = [[r for g2, _, r in lone if g2 == g and not r.get('shot')] for g in (0, 1)]
    throw_used = [set(), set()]   # (paired throws that excused a wake, by game and index: one each)
    ev_used = [set(), set()]      # (the other game's wakes that stood for a throw, by id(): one each)

    def its_own(y, x):   # (the other game's evidence: wake y tied to its throw x itself. A line naming an enemy, by the
        # relation, a shot's shooter or the nearest enemy at its make, ties it only when that enemy is x's shooter; a line
        # naming none ties it only when x's own shot took it ("ab"). Name and place alone are not enough: another enemy's
        # rock woken there has them, the lead's review of 55cb6cc62 and c854e8e0b. A throw whose shooter is not known (an
        # empty "by") is tied only to an unlabelled wake its shot took: stricter, by the lead's re-review of 494fa03aa)
        sk = x.get('by', '')[-16:] if x.get('by', '').startswith('shooter:') else None
        b = y.get('by', '')
        if b.startswith(('rel:', 'near:', 'shooter:')):
            return sk is not None and b[-16:] == sk
        return y.get('ab') is x

    def not_another(y, x):   # (the wake excused, y, is not another enemy's by its line: one naming none stays the throw's.
        # build/night-moves Bokoblin_Archer: A's Rock_Moriblin woke 0.60 s before its own throw, its line naming no one, the
        # pick-up 3da634894 excuses; Bokoblin_Bone_D: A's arrow woke near p98b6827, 0.39 s before p3524ff39's throw: not that
        # one's. So an unlabelled wake of another shooter's rock within USE_PAIR_M and the window of a throw can pass as its
        # pick-up, the evidence still asked of the other game. With the throw's shooter not known, a labelled one is not excused)
        sk = x.get('by', '')[-16:] if x.get('by', '').startswith('shooter:') else None
        b = y.get('by', '')
        return not b.startswith(('rel:', 'near:', 'shooter:')) or (sk is not None and b[-16:] == sk)

    def own_wake(o, j, n, tw):   # (the other game's paired throw j had a wake of name n of its own, in its window and place)
        x = W[o][j]
        if x.get('p') is None:
            return None
        def nearest_throw(y):   # (the throw of its name in its own game nearest the wake: the one it stands for)
            ts = [i for i, z in enumerate(W[o]) if z.get('shot') and z.get('n') == n and z.get('p') is not None and dist(z['p'], y['p']) <= USE_PAIR_M]
            return min(ts, key=lambda i: abs(W[o][i]['t'] - y['t'])) if ts else None
        ys = [y for y in absorbed[o] + lone_at[o] if id(y) not in ev_used[o] and id(y) not in claim and y.get('n') == n and y.get('p') is not None and
              abs(y['t'] - x['t']) <= tw and dist(y['p'], x['p']) <= USE_PAIR_M and nearest_throw(y) == j and its_own(y, x)]
        return min(ys, key=lambda y: abs(y['t'] - x['t'])) if ys else None
    # (two passes, so the games' order does not matter: first every lone wake beside its own game's paired throw claims
    # that throw's pair's own wake in the other game, then each is judged. In one pass game A's evidence wake was judged,
    # and failed, before game B's wake claimed it: the lead's re-review of 494fa03aa)
    claim, near_th = {}, {}
    for g, k, r in lone:
        n = r.get('n')
        if id(r) in ev_used[g] or r.get('shot') or r.get('p') is None or (run_end is not None and r['t'] > run_end):
            continue
        tw = USE_THROW_ARM_S if USE_ARM.match(n or '') else USE_THROW_S
        th = sorted((j for j, x in enumerate(W[g]) if x.get('shot') and j in throw_of[g] and j not in throw_used[g] and x.get('n') == n and
                     x.get('p') is not None and abs(r['t'] - x['t']) <= tw and dist(x['p'], r['p']) <= USE_PAIR_M and not_another(r, x)),
                    key=lambda j: abs(W[g][j]['t'] - r['t']))
        if not th:
            continue
        near_th[id(r)] = th[0]
        y = own_wake(1 - g, throw_of[g][th[0]], n, tw)   # (the nearest paired throw only, and its pair's own nearest wake: docstring)
        if y is not None:
            claim[id(r)] = (th[0], y)
            throw_used[g].add(th[0]), throw_used[1 - g].add(throw_of[g][th[0]]), ev_used[1 - g].add(id(y))
    for g, k, r in lone:
        n = r.get('n')
        e = by[n + (' (shot)' if r.get('shot') else ' (woken)')]
        if id(r) in ev_used[g] and id(r) not in claim:   # (taken as its paired throw's own wake by the other game's wake's
            # pairing: that throw's use, one wake of each game, docstring; before the lead's review of 55cb6cc62 it was judged again here and failed)
            n_throw += 1
            continue
        if run_end is not None and r['t'] > run_end:   # (after both games' last sample: not judged, docstring)
            n_end += 1
            said.append(f"    {n} woken in game {game_names[g]} at {r['t']:.2f}: after both games' last sample ({run_end:.2f}), not judged")
            continue
        if r.get('late') is not None and id(r['late']) not in late_used:   # (its own game's shot's, woken after a stand: above; one a shot)
            late_used.add(id(r['late']))
            n_late += 1
            said.append(f"    {n} woken in game {game_names[g]} at {r['t']:.2f}: its own game's shot at {r['late']['t']:.2f}, "
                        f"{r['t'] - r['late']['t'] - run_dt(r['late']['t'], r['t']):.2f} s of a stand between: that shot's use")
            continue
        th = [near_th[id(r)]] if id(r) in near_th else []
        if id(r) in claim:
            j, y = claim[id(r)]
            n_throw += 1
            said.append(f"    {n} woken in game {game_names[g]} at {r['t']:.2f}: its own game's throw at {W[g][j]['t']:.2f} ({W[g][j]['t'] - r['t']:+.2f} s), "
                        f"paired with game {game_names[1 - g]}'s at {W[1 - g][throw_of[g][j]]['t']:.2f}, whose own wake at {y['t']:.2f}: that throw's use")
            continue
        if th:
            said.append(f"    {n} woken in game {game_names[g]} at {r['t']:.2f}: its own game's paired throw at {W[g][th[0]]['t']:.2f}, but game {game_names[1 - g]}'s "
                        f"throw at {W[1 - g][throw_of[g][th[0]]]['t']:.2f} had no wake of its own: judged")
        if r.get('p') is None or not other_near(g, r['t'], r['p']):
            continue
        b_ = r.get('by', '')
        if reach('uses', copy_game(g, b_.split(':', 1)[1] if ':' in b_ else '', r['t']), maker_at(g, b_, r['t']), r['t'], maker_name(g, b_)):
            continue   # (the reach rule: its maker beyond MISS_NEAR of the other game's own Link)
        e[g] += 1
        b = r.get('by', '')
        if r.get('extra') or b.startswith(('rel:', 'near:', 'shooter:')):   # (a pooled shot wakes at its shooter: the nearest enemy at its make is one too)
            e[4 + g] += 1
        if e[3] is None:
            bn = r.get('byn') or '?'
            e[3] = (f"its shooter {bn} {b[8:]} (its shoot)" if b.startswith('shooter:') else
                    f"its shooter {bn} (by the relation, {b[4:]})" if b.startswith('rel:') else
                    f"maker not known; the nearest enemy at its make {bn} {b[5:]}" if b.startswith('near:') else 'maker not known')
    rows = sorted(((n, e) for n, e in by.items() if e[0] or e[1]), key=lambda x: -(x[1][0] + x[1][1]))
    for n, (ua, ub, pr, mk, ka, kb) in rows[:40]:
        print(f"  {n}: woken {ua} times in game {game_names[0]} and {ub} in game {game_names[1]} with no match in the other ({pr} paired); {mk}")
        for gg, u, kn in ((0, ua, ka), (1, ub, kb)):
            if kn >= 1 or u >= USE_MIN:
                fail.append(f"uses: {n} woken {u} times in game {game_names[gg]} with none in game {game_names[1 - gg]} ({mk})")
    if not rows:
        print("  none unpaired")
    nt = reach_note('uses', "the copy's game")
    print(f"  paired {sum(e[2] for e in by.values())}; wakes recorded {len(W[0])} and {len(W[1])}" + (f"; of those unpaired, {nt}" if nt else '') +
          (f"; {n_st} of the pairs over a game's stand, more than {USE_PAIR_S:.0f} s apart" if n_st else '') +
          (f"; {n_throw} unpaired wakes taken as their own game's paired throw's, within {USE_THROW_S} s of it ({USE_THROW_ARM_S} s for a Talus's arm)" if n_throw else '') +
          (f"; {n_end} not judged: after both games' last sample" if n_end else '') +
          (f"; {n_late} unpaired wakes taken as their own game's shot's, within 1 s of it but for a stand between" if n_late else ''))
    for l in said[:12]:
        print(l)
    for g, k, o, m in pairs:   # (a pair is judged, once, its maker named by either side)
        reach_pair('uses', maker_name(g, W[g][k].get('by', '')) or maker_name(o, W[o][m].get('by', '')))


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    show_all = '--all' in sys.argv
    if len(args) != 2:
        print(__doc__)
        return 2
    (SA, FA, pa, bada, EA, losta), (SB, FB, pb, badb, EB, lostb) = load(args[0]), load(args[1])
    fail = []
    for p, n in ((pa, losta), (pb, lostb)):
        if n:
            fail.append(f'{n} events of {p} were lost (the ring was full): the event lists are not whole')
    for p, nb in ((pa, bada), (pb, badb)):
        if nb:
            fail.append(f'{nb} lines of {p} could not be read (a number written as nan or inf?)')
    for d, S, p in ((args[0], SA, pa), (args[1], SB, pb)):
        if not S:
            fail.append(f'no record in {p}')
    for d, who in ((args[0], 'A'), (args[1], 'B')):
        fat = [l.strip() for l in log_lines(d) if 'FATAL' in l]
        if fat:
            fail.append(f'{who}: FATAL in its log: {fat[0][:160]}')
    if fail and not (SA and SB):
        print('\n'.join(fail))
        return 1

    names = {}
    global NET_ADDED_S
    for d in args:   # (the simulated link: the lag target and the usual lag move by its one-way delay and jitter)
        for l in log_lines(d):
            m = NET_LINE.search(l)
            if m:
                d, j = (m.group(1), m.group(2)) if m.group(1) else (m.group(3), m.group(4))
                NET_ADDED_S = max(NET_ADDED_S, (float(d) + float(j)) / 1000.0)
                break
    for g, d in enumerate(args):   # (TOTK_COOP_TEST_CLOCK: each game's skew, for the probe's cross-game moments)
        for l in log_lines(d):
            m = SKEW_LINE.search(l)
            if m:
                CLOCK_SKEW[g] = (float(m.group(1)), float(m.group(2) or 0))
                print(f"Game {'AB'[g]}'s stamp is skewed (TOTK_COOP_TEST_CLOCK): {CLOCK_SKEW[g][0]:.0f} ms and {CLOCK_SKEW[g][1]:g} ppm ahead of the PC's counter; the probe's moments are taken back to it.")
                break
    if NET_ADDED_S:
        TARGET['lag_ms'] += round(NET_ADDED_S * 1000)
        print(f"The simulated link (TOTK_COOP_TEST_NET) adds up to {NET_ADDED_S * 1000:.0f} ms each way: the lag target is "
              f"{TARGET['lag_ms']} ms, the usual lag {(NOMINAL_LAG + NET_ADDED_S) * 1000:.0f} ms, the drawn-pose lag fit reaches "
              f"{(12 + round(NET_ADDED_S * 60)) * 1000 / 60:.0f} ms.")
    ser = [series(FA), series(FB)]
    gl_all = gait_lines(args)
    GAIT_FRAMED.clear()
    GAIT_FRAMED.update(set(gl_all[0]) & set(gl_all[1]))
    held, far, compared, first, start, rest_old, in_load, in_stand, dying_kept = compare_snaps(
        SA, SB, names, clip_rate(ser), [load_stands(d) | travel_loads(S) for d, S in zip(args, (SA, SB))],
        [stood_of(d) for d in args], ser)
    if SHORT_ROWS[0]:
        print(f"  ({SHORT_ROWS[0]} enemy rows of a second left out of the place, turn and life compare: a part's row, without "
              f"{'/'.join(SNAP_KEYS)})")
    if PART_ASLEEP[0]:
        print(f"  ({PART_ASLEEP[0]} part rows of a second left out of the place, turn, life and death compare, drawn still compared: the part asleep in both games)")
    nudges = []
    for d, who, S in ((args[0], 'A', SA), (args[1], 'B', SB)):
        for l in log_lines(d):
            m = NUDGE.search(l)
            if m:
                w0, ln = float(m.group(4)), float(m.group(5))
                # world seconds to the PC clock, from that game's own seconds lines
                pts = [(s['world'], s['t']) for s in S if s.get('world', -1) >= 0]
                off = min(pts, key=lambda p: abs(p[0] - w0)) if pts else None
                t0 = w0 - off[0] + off[1] if off else None
                nudges.append(dict(game=who, name=m.group(1), key=m.group(2), t0=t0, t1=t0 + ln if t0 else None))

    # (an enemy's parts: held two seconds in a row, as the compare's differences)
    part_seen = defaultdict(list)
    # (the drawn pose of an enemy with a frame row holding the pose probe in both games that second is judged every frame,
    # the copy against its owner at its lag (poses_judged), so not by the seconds' samples: those are each game's own
    # moment, about 80 ms apart, and the Lynel's charge read 1.72 m held 4 s where its frames read p95 0.064 m,
    # build/takes-lynel)
    framed = set.intersection(*[{(i, int(round(r[0]))) for i, rows in g.items() for r in rows if len(r) > 8 and r[8]} for g in ser])
    parts_check(SA, SB, names, lambda kind, i, sec, text: part_seen[(kind, i)].append((sec, text)), [stood_of(d) for d in args], framed)
    for i, n in sorted(texture_check(SA, SB, names, lambda kind, i, sec, text: part_seen[(kind, i)].append((sec, text))).items()):
        print(f"  texture  {names[i]} {i}: NOT JUDGED, no texture of its model in a record for {n} s (a record before 2026-11-30, or its model never looked up)")
    if part_sits_n[0]:
        print(f'Relation-keyed parts (a Talus ore, head marks, holder and Shooter children), the copy against its owner each second: {part_sits_n[0]} seconds compared')
    for k, occ in part_seen.items():
        runs = [o for j, o in enumerate(occ) if (j > 0 and occ[j - 1][0] == o[0] - 1) or (j + 1 < len(occ) and occ[j + 1][0] == o[0] + 1)]
        if runs:
            held[k] = runs
    print(f'Once a second: {compared} actor-seconds compared in both games (from {start} on, PC seconds).')
    if not compared:
        fail.append('nothing compared once a second')
    # (an animal or a horse the sync does not take, listed as role "u" in every second of
    # both records: what the animal settings leave out, history/PLAN.md "Animals: one world". Its findings are the animals
    # line's, by class, and not this run's differences: a run about something else near animals is not failed by them)
    u_only = set()
    roles_of = defaultdict(set)
    for S in (SA, SB):
        for sn in S:
            for a in sn['a']:
                roles_of[a['id']].add(a.get('r'))
    u_only = {i for i, r in roles_of.items() if r == {'u'}}
    u_held = {k: v for k, v in held.items() if k[1] in u_only}
    for k in u_held:
        del held[k]
    kinds = defaultdict(list)
    for (kind, i), occ in held.items():
        kinds[kind].append((i, occ))
    order = ['missing', 'unpaired', 'owner', 'dup', 'pos', 'rot', 'life', 'dead', 'ragdoll', 'drawn', 'anim', 'gait', 'equip', 'shown',
             'parts-count', 'parts-double', 'part-stuck', 'part-owner', 'parts-shown', 'part-place', 'part-sits', 'texture', 'drawn-pose']
    for kind in order:
        for i, occ in sorted(kinds.get(kind, []), key=lambda x: x[1][0][0]):
            print(f'  {kind:8} {names.get(i, "?")} {i}: {len(occ)} s from {occ[0][0]}: {occ[0][1]}')
            if show_all:
                for s, dd in occ[1:]:
                    print(f'           {s}: {dd}')
    if not held:
        print('  no difference held two seconds')
    animals_line(SA, SB, kinds, names, u_held)
    for i, ss in sorted(far.items()):
        reach = animal_reach(names.get(i))
        print(f'  far      {names.get(i, "?")} {i}: in one game only for {len(ss)} s, beyond {reach:.0f} m of the other\'s Link'
              + (" (its kind's far range; not counted)" if reach < MISS_NEAR else ' (not counted)'))
    if in_load:
        print(f'  (missing not judged in {len(in_load)} actor-seconds, {len({i for i, _ in in_load})} actors: the game '
              'without it sat in a load or the menu stand after one, which lets its copies go, or its Link had just been '
              'moved far and its world listed no enemy yet)')
    if dying_kept:
        print(f'  (missing not judged in {len(dying_kept)} actor-seconds, {len({i for i, _ in dying_kept})} actors: dying in '
              "the one game, whose world stood with its death, while the other game's copy had run its death to its end)")
    if in_stand:
        print(f'  (a copy not judged in {len(in_stand)} actor-seconds, {len({i for i, _ in in_stand})} actors: its own game '
              'stood then, in a menu or a load, and its world with it)')
    if rest_old:
        ids = sorted({i for i, _ in rest_old})
        print(f'  (an older record: {len(rest_old)} actor-seconds of roles "l" in both games, {len(ids)} actors, not judged as '
              f'"owner": resting in both or run by both unsynced cannot be told apart without the "r" role: '
              + ', '.join(f'{names.get(i, "?")} {i}' for i in ids[:6]) + ')')

    # the planted desync
    skip = defaultdict(list)
    if '--expect-nudge' in sys.argv and not nudges:
        print('Planted desync: asked for, but no game logged one (no enemy copy was shown when it was due).')
        fail.append('the planted desync was asked for and never made')
    for n in nudges:
        ids = {'p' + n['key'], 'r' + n['key']}
        hit = [(i, occ) for (kind, i), occ in held.items() if kind == 'pos' and i in ids]
        inwin = [s for i, occ in hit for s, _ in occ if n['t0'] and n['t0'] - 2 <= s <= n['t1'] + 2]
        where = f"{n['name']} {n['key']} in {n['game']}, PC {n['t0']:.0f} to {n['t1']:.0f} s" if n['t0'] else f"{n['name']} {n['key']} in {n['game']}"
        if inwin:
            print(f'Planted desync {where}: found ({len(inwin)} s of "pos").')
        else:
            print(f'Planted desync {where}: NOT found.')
            fail.append('the planted desync was not found')
        for i in ids:
            if n['t0']:
                skip[i].append((n['t0'] - 1, n['t1'] + 1))

    # every frame
    takeovers = defaultdict(list)   # key -> [PC seconds]: when an owner change was logged, in either game
    for d in args:
        takeovers_of(log_lines(d), takeovers)
    owner = defaultdict(dict)   # id -> {second: the game that runs it then}
    for S, who in ((SA, 0), (SB, 1)):
        for s in S:
            for a in s['a']:
                if a['r'] == 'o':
                    owner[a['id']][int(s['t'])] = who
    me_ids = []
    for S in (SA, SB):   # (each game's own Link: "L<its net id>", the id most of its seconds' lines carry)
        cnt = defaultdict(int)
        for x in S:
            if x.get('me'):
                cnt[x['me']] += 1
        me_ids.append(max(cnt, key=cnt.get) if cnt else None)
    # (each game's own Link's blows on an enemy: that game's hit-stops, for the arm check's late side)
    stalls = [[e['t'] for e in E if e['w'] == 'h' and me_ids[g] is not None and e.get('by') == f'L{me_ids[g]}'
               and not str(e.get('a', '')).startswith('L')] for g, E in enumerate((EA, EB))]
    crate = clip_rate(ser)
    stood = [stood_of(d) for d in args]   # (when each game's world stood: a copy there is not judged for arming then)
    hitch = [hitches_of(F) for F in (FA, FB)]   # (and each game's hitches, for the arming alone)
    own_links = [{int(x['t']): x['links'][0] for x in S if x.get('links')} for S in (SA, SB)]   # (each game's own Link a second)
    # (each game's stand-ins per frame, by the frame line's time, as series() keeps it; a frame with none has no "sl")
    sl_at = [{r['t']: r['sl'] for r in F if r.get('sl')} for F in (FA, FB)]
    sl_ts = [sorted(m) for m in sl_at]

    def sl_near(g, t, p, want, exact):
        """whether the stand-in of player `want` (any, for None) stands within 40 m of p in game g's frame line at t (that
        line, or with exact False the nearest within 50 ms), by the place "sl" gives, its weapon's (coop_check.c
        stand_ins_json: a held or sheathed weapon, on the stand-in); None when the line cannot tell: no line near t, or
        that stand-in carries no weapon and so no place (the caller then takes the once-a-second Link place)"""
        if not sl_ts[g]:
            return None
        if exact:
            rows = sl_at[g].get(t)
        else:
            k = bisect.bisect_left(sl_ts[g], t)
            q = min((j for j in (k - 1, k) if 0 <= j < len(sl_ts[g])), key=lambda j: abs(sl_ts[g][j] - t), default=None)
            rows = sl_at[g][sl_ts[g][q]] if q is not None and abs(sl_ts[g][q] - t) <= 0.05 else None
        if rows is None:
            return None
        rows = [s for s in rows if want is None or s[0] == f'L{want}']
        if not rows or any(len(s) < 5 for s in rows):
            return None
        return any(hdist(p, s[2:5]) <= 40.0 for s in rows)
    frozen = [frozen_of(d) for d in args]   # (each game's enemies frozen by an element, by key: the owner's clip check leaves them out)
    present = [present_of(S) for S in (SA, SB)]
    print('Every frame (copy against owner):')
    measured = moved = arm_left_all = 0
    cand, judged = set(), set()   # (the enemies with paired frames, and those whose lag was measured: the "judged N of M" floor)
    for i in sorted(owner):
        for who in (0, 1):
            # (both sides over the seconds who ran it, one second more of the owner's on each side for the lag: the
            # owner's frames of other seconds are of the enemy as a copy there, and a jerk taken over the whole run
            # set a calm copy against a violent owner or the reverse; research R27)
            secs = owner[i]
            own = [r for r in ser[who].get(i, []) if any(secs.get(int(r[0]) + d) == who for d in (-1, 0, 1))]
            # (the copy's frames while who ran it; in a second after whose sample the other game took the enemy over,
            # only those before the take-over: from then on the frames there are the new owner's own, not a copy's.
            # With no take-over moment in the logs for that second, the whole second is left out; research R34 1)
            def before_take(t):
                s = int(t)
                if secs.get(s + 1, who) == who:
                    return True
                tk = [x for x in takeovers.get(i[1:], []) if s <= x < s + 1]
                return bool(tk) and t < min(tk)
            cop = [r for r in ser[1 - who].get(i, []) if secs.get(int(r[0])) == who and before_take(r[0])]
            # (only where the copy's game's own Link is within OWN_NEAR: the per-frame record lists an enemy near any
            # Link shown, a stand-in too, but a copy that game's player is far from may have its calc parked by that
            # game. history/PLAN.md step 6.1's cliff run at the defaults: A's copy of a Cliff lookout stood at one clock for a
            # second near B's stand-in while A's Link was 257 m off, before A's travel; 118 of its 176 command misses)
            cop = [r for r in cop if (lk := own_links[1 - who].get(int(r[0]))) is None or hdist(r[1], lk) <= OWN_NEAR]
            if not own or not cop:
                continue
            if names.get(i, '').startswith('Enemy_'):
                cand.add(i)
            global COPY_GAME
            COPY_GAME = 1 - who
            r = motion(own, cop, skip.get(i, []), stalls[1 - who], crate, stood[1 - who], ser[1 - who].get(i, []), stood[who], hitch[1 - who], hitch[who])
            if r.get('lag_fit_ms') is not None or r.get('lag_ms') is not None:   # (the gait is compared at it: gait_alike)
                FITTED_LAG[i] = (r['lag_fit_ms'] if r.get('lag_fit_ms') is not None else r['lag_ms']) / 1000.0
            # (the owner's own steadiness, judged only where the other game's Link was within 40 m: one near its own Link
            # only, its game may thin as it would alone; research R47)
            # (only the frames who ran it, as the copy's above: `own` takes a second more on each side for the lag fit,
            # and those are frames of its copy in who's game. Insect_H 378e9738 in build/beh-p4-unarmed-bokoblin, run by A
            # to 97944.31, was 14.5 % "held" with them, its copy in A standing after the hand-over as its new owner
            # stood, and 0.8 % without)
            seen_own = [x for x in sorted(own, key=lambda x: x[0]) if secs.get(int(x[0])) == who and before_take(x[0])]
            # (and the other Link's distance per frame, from its stand-in in the owner's own frame line (sl_near), the
            # once-a-second Link place only for a frame that cannot tell. Insect_T 59ad1a05 in build/beh-p4-spear, run by
            # B: its clip stood while A's stand-in stood 49.8 m off after the tour moved A's Link at 97665.17, and the
            # second's Link place, 39.4 m at 97665.01, counted those frames as seen: 19 % with them and the frames of the
            # window above, 0.6 % by the frame)
            def own_near(x):
                v = sl_near(who, x[0], x[1], me_ids[1 - who], True)
                if v is None:
                    lk = own_links[1 - who].get(int(x[0]))
                    v = lk is not None and hdist(x[1], lk) <= 40.0
                return v
            seen_own = [x for x in seen_own if own_near(x)]
            n_near = len(seen_own)
            seen_own = [x for x in seen_own if not any(t0 <= x[0] <= t1 for t0, t1 in stood[who])]   # (nor in its own game's menu or load stand, where its world stands)
            n_stand = n_near - len(seen_own)
            fz = frozen_for(frozen[who], i, names.get(i, ''), present[who])
            seen_own = [x for x in seen_own if not any(t0 <= x[0] <= t1 for t0, t1 in fz)]   # (nor while frozen by an element: its clip stands, the game's freeze)
            r['own_left'] = (n_stand, n_near - n_stand - len(seen_own))
            r['own_uneven'] = clip_uneven(seen_own)[0]
            # (and the copy over the same window: within 40 m of its own game's Link, and in frames its game draws when the
            # record says (view class 2 or 3); the copy was judged up to OWN_NEAR, 120 m, against an owner judged within
            # 40 m, and the Boss Bokoblin repro's two copy FAILs were that, the copies outside every camera's view: R55)
            # (and, as motion() takes them, none in either game's menu or load stand: the copy's world stands there and only
            # the hard writes move its clock, one jump in 3 to 5 frames; left in, a copy's own game's two inventory pauses
            # were nearly all of its held steps in the Boss Bokoblin repro on 00ab4866, 230 of Armor_Dark's 253)
            # (the copy's game's own Link per frame too: its stand-in in the owner's game's frame line nearest in time
            # (sl_near). The same tour move: A's copy of that Insect_T stood with its owner 6 % of its steps while A's Link
            # was 49.8 m off, which the second's place, 39.4 m, counted as seen)
            def cop_near(x):
                v = sl_near(who, x[0], x[1], me_ids[1 - who], False)
                if v is None:
                    lk = own_links[1 - who].get(int(x[0]))
                    v = lk is not None and hdist(x[1], lk) <= 40.0
                return v
            seen_cop = [x for x in sorted(cop, key=lambda x: x[0]) if cop_near(x)
                        and not (len(x) > 8 and x[8] and len(x[8]) > 9 and x[8][9] < 2)
                        and not any(t0 <= x[0] <= t1 for t0, t1 in stood[1 - who]) and not any(t0 <= x[0] <= t1 for t0, t1 in stood[who])]
            # (its standing stretches left out only where its owner's frames while who ran it stood too, at its delay)
            own_ran = [x for x in sorted(own, key=lambda x: x[0]) if secs.get(int(x[0])) == who and before_take(x[0])]
            # (nor, for its held or jumped steps, its frames frozen by an element in both games: not_frozen_both)
            lag_c = (r.get('lag_fit_ms') or r.get('lag_ms') or NOMINAL_LAG * 1000) / 1000.0
            seen_cop_cl = not_frozen_both(seen_cop, frozen_for(frozen[1 - who], i, names.get(i, ''), present[1 - who]), fz, lag_c)
            r['clip_uneven'], r['clip_steps'] = clip_uneven(seen_cop_cl, own_ran, lag_c)
            r['cop_frozen'] = len(seen_cop) - len(seen_cop_cl)
            # (and its clip standing while its owner's moved, over the same frames: copy_frozen, against the owner's frames
            # while who ran it, at the copy's delay)
            r['copy_frozen'] = copy_frozen(seen_cop, own_ran, (r.get('lag_fit_ms') or r.get('lag_ms') or NOMINAL_LAG * 1000) / 1000.0)
            r['copy_overrun'] = copy_overrun(seen_cop, own_ran, (r.get('lag_fit_ms') or r.get('lag_ms') or NOMINAL_LAG * 1000) / 1000.0)
            if not r.get('frames'):
                continue
            measured += 1
            moved += r.get('lag_ms') is not None
            if r.get('lag_ms') is not None and names.get(i, '').startswith('Enemy_'):
                judged.add(i)
            arm_left_all += r.get('arm_left', 0)
            report_motion(i, who, r, names, fail)
    if not measured:
        print('  no enemy within 40 m was run by one game and shown by the other')
    floor_short = bool(cand) and len(judged) < JUDGED_SHARE * len(cand)
    print(f'  judged {len(judged)} of {len(cand)} enemies (lag, place error at that lag and stutter measured, of those whose copy had '
          f'frames paired with its owner\'s; at least {JUDGED_SHARE * 100:.0f} % asked){": under it" if floor_short else ""}')
    contacts = [contact_lines(log_lines(d)) for d in args]
    devon = [devon_lines(log_lines(d)) for d in args]
    listed = [{} for _ in (0, 1)]   # (when each game's seconds' lines first list each enemy: its actor's appearance there)
    eq_held = [defaultdict(list) for _ in (0, 1)]   # (per enemy: (second, what each equipment slot holds) from those lines)
    for g, S in enumerate((SA, SB)):
        for s in S:
            for a in s.get('a', []):
                listed[g].setdefault(a['id'], s['t'])
                if a.get('eq'):
                    eq_held[g][a['id']].append((s['t'], [x[0] if isinstance(x, list) else x for x in a['eq']]))
    # (each enemy's element generators by second, as each game's record has them: element touches, compare_events)
    chg_by = [{(a['id'], int(x['t'])): a['chg'] for x in S for a in x.get('a', []) if isinstance(a, dict) and 'chg' in a} for S in (SA, SB)]
    # (and its Condition slots' touch bits: coop_enemy_copy.c cnd_bits)
    cnd_by = [{(a['id'], int(x['t'])): a['cnd'] for x in S for a in x.get('a', []) if isinstance(a, dict) and 'cnd' in a} for S in (SA, SB)]
    # (the slots its Condition update armed, by second: a copy's against its owner's, whatever touched)
    cna_by = [{(a['id'], int(x['t'])): a['cna'] for x in S for a in x.get('a', []) if isinstance(a, dict) and a.get('cna')} for S in (SA, SB)]
    if any(cna_by):
        same = diff = 0
        dl = []
        for g in (0, 1):
            for (en, t), v in cna_by[g].items():
                ow = owner.get(en, {}).get(t)
                if ow is None or ow == g or (en, t) not in cna_by[ow]:
                    continue
                if (v & 0xff) == (cna_by[ow][(en, t)] & 0xff):
                    same += 1
                else:
                    diff += 1
                    dl.append((t, g, en, v & 0xff, cna_by[ow][(en, t)] & 0xff))
        if same or diff:
            print(f"  element touch arming (Condition slots armed, a copy's second against its owner's): {same} alike, {diff} not")
            for t, g, en, a_, b_ in sorted(dl)[:8]:
                print(f"    at {t}: {names.get(en, en)} {en} in {'AB'[g]} armed {a_:#x}, its owner {b_:#x}")
    # (its element generators by second, a copy's against its owner's, both read (-1: none): an element enemy's glow and
    # loop, ElectricLoop on an Electric Lizalfos, are its generators' (coop_enemy_copy.c chg_bits))
    if any(chg_by):
        same = diff = 0
        dl = []
        for g in (0, 1):
            for (en, t), v in chg_by[g].items():
                ow = owner.get(en, {}).get(t)
                if ow is None or ow == g or (en, t) not in chg_by[ow]:
                    continue
                w = chg_by[ow][(en, t)]
                if v < 0 or w < 0:
                    continue
                if v == w:
                    same += 1
                else:
                    diff += 1
                    dl.append((t, g, en, v, w))
        if same or diff:
            print(f"  element generators (a copy's second against its owner's): {same} alike, {diff} not")
            for t, g, en, a_, b_ in sorted(dl)[:8]:
                print(f"    at {t}: {names.get(en, en)} {en} in {'AB'[g]} has {a_:#x} on, its owner {b_:#x}")
    for g, d in enumerate(args[:2]):
        COPY_AT[g] = copies_of(log_lines(d))
    REACH['L'] = [audit_links(d) for d in args[:2]]
    REACH['n'].clear()
    REACH['copy'].clear()
    REACH['owner'] = owner
    REACH['subj'] = record_subject(args)
    LOOP_STATE['q_noact'] = [max([s.get('q_noact', 0) for s in S] or [0]) for S in (SA, SB)]
    blows_unjudged = compare_events(EA, EB, owner, ser, names, fail, me_ids, (stand_ins(FA), stand_ins(FB)), contacts, stood,
                                    listed, eq_held, [takes_of(log_lines(d)) for d in args],
                                    [takes_of(log_lines(d), any_pos=True) for d in args], chg_by, cnd_by, devon)
    steps_judged(args, EA, EB, ser, names, fail, (SA, SB))   # (a move tour's each performed step: its effects and voices on its copy)
    wakes_judged(SA, SB, fail)   # (an enemy that wakes on its owner wakes on its copy: a Pebblit's sleep)
    sleeps_judged(SA, SB, fail)   # (and wakes on its owner at all)
    mph_judged(SA, SB, fail)   # (a copy's looping material animations at its owner's phase: the Zonai glow)
    players_judged(args, EA, EB, fail)   # (each Link against its stand-in in the other game: docs/coop/census.md)
    sm_judged, sm_posed, sm_why, sm_unj = standins_motion(args, stood, hitch, fail)   # (and its stand-in's place, lag, stutter and pose, frame by frame)
    shots_judged(args, fail)   # (a pooled shootable's shots, owner against replays: the census cannot see them)
    uses_judged(args, fail, stood=stood)   # (each wake of a pooled actor, a shot or an impact: docs/coop/census.md)
    census_judged(args, fail)   # (every actor made near a Link, one game's against the other's, with the effects compare's unmatched ones)
    sky_judged(args, fail)   # (each sky drop's block landed in both games at one place and time: docs/coop/sky-drops.md)
    strikes_judged(args, fail)   # (each lightning strike made in both games once: docs/coop/world-spawners.md)
    freezes(ser, (SA, SB), owner, stood, [menu_samples(d) for d in args], takeovers, [offers_of(log_lines(d)) for d in args],
            names, fail, crate, holds=[holds_of(log_lines(d)) for d in args])
    stuck_clips(ser, (SA, SB), owner, takeovers, [takes_of(log_lines(d)) for d in args], names, fail)
    running_in_place(ser, (SA, SB), owner, takeovers, stood, names, fail, crate)
    clip_idle(args, (SA, SB), stood, names, fail)
    owner_changes(owner, names, fail, [offers_to_of(log_lines(d)) for d in args])
    poses_judged(args, (SA, SB), names, fail)
    dynbody_judged(args, (SA, SB), fail)
    gear_judged(args, names, fail)
    arrows_judged(args, names, fail)
    charges_judged(args, SA, SB, names, fail)   # (and what that fruit showed as the bow was drawn)
    lifts_judged(args, fail)
    blasts_judged(args, fail)
    riders_judged(args, names, fail)
    boards_judged(args, fail)
    targets_judged(args, (FA, FB), names, fail)   # (an enemy's battle target not pulled to and fro between two players)
    keys_judged(args)
    bb_judged(SA, SB, FA, FB, fail)
    mount_riders_judged(SA, SB, FA, FB, fail, stood=stood)
    here = os.path.dirname(os.path.abspath(__file__))
    if here not in sys.path:
        sys.path.insert(0, here)
    import ride_check   # (one mount, one rider, one owner, the copy and the rider on it smooth)
    ride_check.judge([log_lines(d) for d in args], FA, FB, fail, names)
    rides_judged(enemy_mounts(args), SA, SB, FA, FB, names, fail)
    flocks_judged(FA, FB, fail, logs=[log_lines(d) for d in args])
    hitfx_judged(EA, EB, fail, stood, FA, FB, me_ids, SA, SB)
    flocks_judged(FA, FB, fail, 'fv', 'Carried', CARRY_M, jitter_m=CARRY_JITTER_M)   # (what an enemy drives: history/PLAN.md "What an enemy carries or drives")
    nodes_judged(args, stood, fail, (SA, SB))
    takeovers_judged(args, SA, SB, FA, FB, fail)
    deaths_judged(SA, SB, FA, FB, fail)
    held_judged(SA, SB, fail, stood, logs=[log_lines(d) for d in args[:2]])
    # (a hook that never fires records nothing, and nothing would fail: each record must have something in it)
    armed = sum(1 for g in (0, 1) for s in ser[g].values() for r in s if r[5])
    nfx = sum(1 for E in (EA, EB) for e in E if e['w'] in 'xs')
    nmade = sum(1 for E in (EA, EB) for e in E if e['w'] in 'yt')
    ndp = sum(1 for E in (EA, EB) for e in E if e['w'] in 'dp')
    nblow = sum(1 for E in (EA, EB) for e in E if e['w'] == 'h')
    print(f'Records: {armed} armed frames, {nfx} effects and sounds by key, {nmade} made by any path, {ndp} draws and put-aways, {nblow} blow contacts (both games).')
    hits_judged(args, (SA, SB), (EA, EB), names, me_ids, fail)
    shots_aim(EA, EB, owner, names, fail, stood)
    # (effects by key: only AI nodes and a few engine paths start them, so a fight may have none; that measure alone is
    # then not judged, and says so, while the run is judged on the rest)
    # (no armed frame, but every blow on a Link a shot: the fight was there and its attacks are shots, which no arming
    # makes. The survey's Like Like and Octorok places: an Electric Like Like's 18 blows were all its shots, and an
    # Octorok's arming is among the 22 not found, facts/enemies.md. "attacks armed" is then not asked of the record)
    link_blows = [e for E in (EA, EB) for e in E if e['w'] == 'h' and str(e.get('a', '')).startswith('L')]
    shots_only = not armed and bool(link_blows) and all(e.get('shot') for e in link_blows)
    if shots_only:
        print(f'Attacks armed: none recorded, and all {len(link_blows)} blows on a Link were shots: not asked of this record.')
    empty = [n for n, v in (('attacks armed', armed or shots_only), ('blows', nblow)) if not v]
    if blows_unjudged:
        empty.append(f"a Link's blows on enemies by its own id (game {' and '.join(blows_unjudged)})")
    if not nfx:
        print('Effects by key: none started in either game, so not judged (and the record not shown to work).')
    if not ndp:
        print('Draws and put-aways: none in either game, so not judged.')
    over = max([s.get('over', 0) for s in SA + SB] or [0])
    arms_full = max([s.get('arms_full', 0) for s in SA + SB] or [0])
    if over or arms_full:
        fail.append(f'the record left actors out ({over} over its effect table, {arms_full} arm calls over its arm table)')

    def planted(key):   # the planted desync's own "pos", inside its window
        kind, i = key
        return kind == 'pos' and any(i in ('p' + n['key'], 'r' + n['key']) and n['t0'] and
                                     all(n['t0'] - 2 <= s <= n['t1'] + 2 for s, _ in held[key]) for n in nudges)
    gait_judged(SA, SB, gl_all, names, fail)
    an_run = '--animals' in sys.argv or any('coop: mount: on' in l for d in args for l in log_lines(d))
    an_judged, an_keys = animals_judged(args, SA, SB, FA, FB, {**held, **u_held}, names, fail, judge=an_run)
    an_keys = set(an_keys) if an_judged else set()   # (an animal run: the animals judged by the class shares there)
    counted = [k for k in held if not planted(k) and k not in an_keys]
    if counted:
        fail.append(f'{len(counted)} differences held two seconds' + (' (the planted one aside)' if nudges else ''))
    print()
    if arm_left_all:
        print(f'Attacks armed: {arm_left_all} owner frames left out in all (a copy\'s clip through its own game\'s stand, '
              'a menu or a load).')
    print('Not checked here: effects and sounds not started by key (a clip\'s own), blows between two enemies or two'
          ' Links, drops, throws, whether a shot that struck a Link was its owner\'s (shots are counted only), a copy\'s'
          ' arming and blows on a clip that ran through its own game\'s menu or load (it arms late once,'
          ' facts/enemies.md 5.3),'
          ' a copy standing while its owner stood beyond 40 m of every Link (judged from the seconds\' lines only) or'
          ' in a game that did not run it (listed, not counted), a clip standing while its enemy stands too or moves'
          ' under 0.5 m/s, what a player sees on screen (the pictures are for that).')
    # (each game's send and receive rate: survey.ps1 puts it on the batch line's load part)
    nr = net_rates(args)
    if nr:
        print('Survey counts: net: ' + '; '.join(
            f"{g} sent {tm:.1f} KB/s mean, {tp:.1f} p95 ({pk:.0f} datagrams/s), received {rm:.1f} mean, {rp:.1f} p95"
            + (f" (most sent: {', '.join(f'{k} {v:.1f}' for k, v in top)})" if top else '')
            for g, tm, tp, rm, rp, pk, top in nr))
    # (the reach rule's share per rule, and of the record's subject; NOT JUDGED only where the subject's events were all
    # beyond reach)
    subj = ', '.join(x + '*' for x in REACH['subj']) or 'none named (no move tour or test spawn line): every enemy'
    print(f"The reach rule (an owner's event judged only while its maker stood within {MISS_NEAR:.0f} m of the copy's game's own Link; "
          f"the record's subject: {subj}):")
    for rule, (j, far, unk, sj, sfar, sunk) in sorted(REACH['n'].items()):
        print(f"  {rule}: judged {j + unk} of {j + far + unk}, {far} out of reach" + (f" ({unk} with the maker or its place not known)" if unk else '')
              + (f"; the subject's: judged {sj + sunk} of {sj + sfar + sunk}, {sfar} out of reach" + (f" ({sunk} with the maker or its place not known)" if sunk else '') if sj + sfar + sunk else '')
              + (f"; not judged: {far - sfar} of other enemies out of reach" if far - sfar else '')
              + (f"; the copies' own {REACH['copy'][rule]} while their owner stood out of reach, not counted as extra" if REACH['copy'].get(rule) else ''))
    reach_nj = [f"{rule}: all {sfar} of the subject's ({subj}) events beyond {MISS_NEAR:.0f} m of the copy's game's own Link (the reach rule), none judged"
                for rule, (j, far, unk, sj, sfar, sunk) in sorted(REACH['n'].items()) if sfar and not sj and not sunk]
    if fail:
        print('FAIL:')
        for f_ in fail:
            print(f'  {f_}')
        return 1
    loop_nj = LOOP_STATE['spells'] and not LOOP_STATE['judged']
    tour_nj = TOUR_VIS['ran'] and not TOUR_VIS['shown']
    if not moved or empty or floor_short or sm_unj or loop_nj or LOOP_STATE['nj_keys'] or reach_nj or LOOP_STATE['ends_nj'] or tour_nj:
        if tour_nj:
            print(f"NOT JUDGED: the move tour: no step visible on its owner was judged on its copy ({TOUR_VIS['visible']} visible, {TOUR_VIS['none']} with nothing visible, {TOUR_VIS['unjudged']} not judged)")
        for r_ in reach_nj:
            print(f"NOT JUDGED: {r_}")
        if LOOP_STATE['ends_nj']:
            print(f"NOT JUDGED: {LOOP_STATE['ends_nj']}")
        if loop_nj:
            print(f"NOT JUDGED: {LOOP_STATE['spells']} spells of held effects and trails, none with its copy recorded near a Link through it.")
        for k_ in LOOP_STATE['nj_keys']:
            print(f"NOT JUDGED: loop key {k_}")
        for u in sm_unj:
            print(f"NOT JUDGED: {u} not judged on its place and lag (" + ('; '.join(w for w in sm_why if w.startswith(u)) or '; '.join(sm_why[:2])) + ')')
        if not moved:
            print('NOT JUDGED: no enemy copy moved enough (2 s) to measure lag, place error at that lag and stutter.')
        elif floor_short:
            print(f'NOT JUDGED: {len(judged)} of {len(cand)} enemies judged (lag, place error and stutter), under '
                  f'{JUDGED_SHARE * 100:.0f} %: the others moved too little or were never fitted.')
        if empty:
            print(f"NOT JUDGED: nothing recorded of {', '.join(empty)} (a fight has all three; a hook that never fires has none).")
        return 2
    for t_ in sm_judged:
        if t_ not in sm_posed:
            print(f"Not judged in this pass: {t_}'s drawn pose (" + ('; '.join(w[len(t_) + 2:] for w in sm_why if w.startswith(t_) and 'pose' in w) or 'too few frames') + ')')
    print('PASS')
    return 0


HIT_SENT = re.compile(r'coop: en: hit: this player took (\d+) life from the copy of (\S+) ([0-9a-f]{16}) \(hit \d+\): sent to its owner(?: \((.*)\))?$')
HIT_TAKEN = re.compile(r"coop: en: hit: another player's hits take (\d+) life from (\S+) ([0-9a-f]{16}): (-?\d+) -> (-?\d+)")
HIT_DYING = re.compile(r'coop: en: own: (\S+) ([0-9a-f]{16})/\d+ epoch \d+ (?:dying|dead) ')
HIT_WHOLE = re.compile(r"coop: en: hit: this player's blow on the copy of (\S+) ([0-9a-f]{16}) \(blow (\d+)\): .*sent whole")
HIT_ADDED = re.compile(r"coop: en: hit: player (\d+)'s blow (\d+) added to ")
HIT_TOOK = re.compile(r"coop: en: hit: player (\d+)'s blow (\d+) took (\d+) life from (\S+) ([0-9a-f]{16})")
HIT_FALLBACK = re.compile(r"coop: en: hit: player (\d+)'s \d+ life of dropped blow (\d+) taken from ")
WHOLE_TAG = re.compile(r'blow (\d+) sent whole')
HIT_HOT = re.compile(r'coop: en: hit: the copy of (\S+) ([0-9a-f]{16}) lost (\d+) life burning, frozen or charged as its owner\'s')


SHOT_START_M = 1.5    # m: a copy's projectile from its owner's at its first sample (the heads that fire it move: a lag's worth)
SHOT_AIM_DEG = 15.0   # degrees: a copy's direction from its projectile to its aim point, against its owner's
SHOT_PAIR_S = 1.5     # s: an owner's sample and its copy's of the same enemy, record and frame are this near in PC time
SHOT_STOOD_S = 1.0     # s: a copy's shot sample is not judged when either game stood from this before its shoot (its prepare) to the sample
SHOT_VEL_MIN = 1.0    # m/s: a sample's body velocity this fast in both games judges the shot by its flight's direction
SHOT_STRUCK_SHARE = 0.7   # of its first sample's level speed: a thrown shot slower than this has struck something
SHOT_TURN_SHARE = 0.15    # of the same: a thrown shot whose level velocity moved this far from its first sample's has too
SHOT_END_M = 1.5      # m: two struck shots this near at frame 90 ended in one place (the first sample's own limit)
SHOT_FLY_SHARE = 0.5  # of its owner's way between the same two samples: a copy with no body velocity that went this far flies
SHOT_AIM_MIN_M = 1.0  # m: an angle is judged only when both projectiles are this far from their aim points (moves-r2
                      # Golem_D: 186 of 283 pairs had a shorter one, 55 of its 81 off samples; a 0.3 m vector turns 140
                      # degrees for 0.5 m of start lag)


# ---- The move tour, step by step (the lead, 2026-11-25): each performed step's effects and voices on its copy.
# The count compare above judges a whole run; in a move tour a move is done once, so a key a step made once or twice
# on its owner and never on its copy hid inside the count tolerance. A tour run's logs say each step: "test: moves:
# step N of M: verb V ...", "<enemy> <actor>: step N started", "step N of M (verb V on slot S) ends: performed ..."
# (coop_enemy_act.c's tour). Those lines carry no time: each is stamped with the last "en: pos:" line of an enemy that
# game runs before it (POS_OWN, the PC clock), so a step's window starts at most a frame early. The game that
# performed it ran the enemy; its actor is named by the "en: clip: <id> <actor>" lines. For each performed step, every
# effect and voice key (made by any path, "y" and "t") its owner's game made on that enemy from the step's start to
# its own logged end (its "ends" line: in the move tour said as the next step begins, so the move plays on past its
# 0.5 s hold; in survey's behaviour tour, "step N of 0", a record's or AS command's real end, however long it ran) is
# looked for on the copy in the other game from TOUR_PRE_S before the start to TOUR_LAG_S after the end (the pose
# stream's delay, about 0.1 s, and a trigger late in a clip). Only a step with no end line is capped, at
# TOUR_STEP_MAX_S (an older move tour: to the next step's start); footsteps and the like (census_common) are
# left out. A step whose copy the other game did not show (no frame row of it in the window) is not judged. Hand play
# has no such lines and keeps the count compare alone.
TOUR_STEP_ON = re.compile(r'coop: test: moves: step (\d+) of (\d+|open): (.*)$')   # ("of open": the behaviour tour's windows; "of 0" before 2026-11-25)
TOUR_STARTED = re.compile(r'coop: test: moves: (\S+) ([0-9a-f]+): step (\d+) started')
TOUR_ENDS = re.compile(r'coop: test: moves: step (\d+) of (?:\d+|open) \((.*?)\) ends: (.*)$')
CLIP_ACTOR = re.compile(r'coop: en: clip: ([0-9a-f]{16}) ([0-9a-f]+)')
OWN_LOST = re.compile(r'coop: en: own: .*?([0-9a-f]{16})/\d+ epoch \d+ another game\'s now')   # (this game's enemy given up to another: coop_enemy.c)
OWN_AT = re.compile(r'\) at (\d+)\s*$')   # (the own line's time, coop_sess_frame_ns, since the lead's review of e355a4656)
TOUR_PRE_S, TOUR_LAG_S, TOUR_STEP_MAX_S = 0.1, 0.6, 5.0   # (the cap, for a step with no end line: the older tour put a step every 5 s)


def tour_steps(lines):
    """the performed steps of one game's tour: [{n, what, actor, name, t0, t1}], stamped as above"""
    last, steps, cur, actor_id, ons, what, of0, lost = None, [], {}, {}, [], '?', False, {}
    nst = 0   # (step starts so far: each address's ids are kept against it)
    for l in lines:
        m = POS_OWN.search(l)
        if m:
            last = int(m.group(1)) / 1e9
            continue
        m = TOUR_STEP_ON.search(l)
        if m and last is not None:
            ons.append(last)
        m = CLIP_ACTOR.search(l)
        if m:
            # (an actor's address is used again after it is deleted: A's 15f83e758 was an Animal_Insect_T, sync id 1e6aba71,
            # then the toured Bokoblin_Guard_Middle, 623dee94, and its 22 steps were judged against the insect's copy, "game B
            # showed no copy of it then", build/night-moves/Bokoblin_Archer. So each address keeps its ids in the log's order
            # and a step takes the one said last before it, else the first after it)
            actor_id.setdefault(m.group(2), []).append((nst, m.group(1)))
            continue
        m = OWN_LOST.search(l)
        if m:   # (its own time, on the "pos:" lines' clock, from coop_enemy.c en_log_own; an older line takes the stamp)
            at = OWN_AT.search(l)
            t = int(at.group(1)) / 1e9 if at else last
            if t is not None:
                lost.setdefault(m.group(1), []).append(t)
            continue
        if 'test: moves:' not in l:
            continue
        m = TOUR_STEP_ON.search(l)
        if m:
            what, of0 = re.sub(r' \(0x[0-9a-f]+\)', '', m.group(3)), m.group(2) in ('0', 'open')
        m = TOUR_STARTED.search(l)
        if m and last is not None:
            nst += 1
            s = {'n': int(m.group(3)), 'name': m.group(1), 'actor': m.group(2), 't0': last, 't1': None, 'what': what, 'of0': of0, 'k': nst}
            cur.setdefault(s['n'], []).append(s)
            steps.append(s)
            continue
        m = TOUR_ENDS.search(l)
        if m:   # (a tour from 2026-11-25 on says how each step ended; an older one only that it started)
            for s in cur.pop(int(m.group(1)), []):
                s['what'] = m.group(2)
                s['t1'] = last
                if not m.group(3).startswith('performed'):
                    steps.remove(s)
    for s in steps:
        ids = actor_id.get(s['actor'], [])
        before = [x for k, x in ids if k < s['k']]
        s['id'] = before[-1] if before else (ids[0][1] if ids else None)
        if s['t1'] is None or s['t1'] < s['t0']:
            # (no end line: an older move tour, or a record still running when the log ends. A move tour's step runs to
            # the next step's start, a behaviour tour's windows overlap, so only the cap; at most TOUR_STEP_MAX_S either way)
            nxt = None if s['of0'] else next((t for t in ons if t > s['t0']), None)
            s['t1'] = min(nxt if nxt is not None else s['t0'] + TOUR_STEP_MAX_S, s['t0'] + TOUR_STEP_MAX_S)
        # (and at the first change of owner after its start: from there this game's keys are a copy's. A tour before
        # coop_enemy_act_test.c beh_window_cut left a window open across a hand-over until this game ran the enemy again:
        # survey's beh-e1c-shield-only B step 16 ran to 105220 from 105180.2, B the copy from 105181.6)
        cut = next((t for t in lost.get(s['id'] or '', []) if s['t0'] < t < s['t1']), None)
        if cut is not None:
            s['t1'], s['cut'] = cut, True
    return steps


PAUSE_LEAD_S = 0.15   # (the game's own pause test waits 150 ms of a still clock and Link: coop_players.c, the tick)


def game_pauses(d):
    """the spans that game's world stood by its own state, not by what its copies did (a stalled copy sync holds the
    copies' AS_update counts just as a pause does, so a pause inferred from them would excuse the miss; the lead's
    review, 2026-11-25). From its frame rows' "ps" (coop_check.c coop_check_frame: 1 while coop_players.c
    coop_runs_for_ms is below 0: the co-op tick's test of its clock and its Link both still 150 ms, a menu or a load;
    no game menu flag is read), each span begun PAUSE_LEAD_S earlier. A record from before that field: its log's "this
    Link is paused" to "this Link runs" lines (the same test), timed by the input script's PLUS before each (its
    "input: script frame N at MS ms: PLUS", MS on the clock lines' "world" seconds), else from the clock line before
    the first to the one after the second; one still open at the log's end runs to its last clock line"""
    path = logf(d, 'check.jsonl')
    spans, start, prev_t, has_ps = [], None, None, False
    if os.path.exists(path):
        for r in record.rows(path, keep=lambda line: not ('"k":"f"' not in line or '"ps"' not in line)):
            has_ps, t, ps = True, r.get('t', 0), r.get('ps') == 1
            if ps and start is None:
                start = t - PAUSE_LEAD_S
            elif not ps and start is not None:
                spans.append((start, t))
                start = None
            prev_t = t
        if start is not None:
            spans.append((start, prev_t))
    if has_ps:
        return spans
    t = world = plus = start = None
    for line in log_lines(d):
        if 'coop: clock:' in line:
            m = re.search(r' t (\d+\.\d+) world (-?\d+\.\d+)', line) or re.search(r' t (\d+\.\d+) ', line)
            if m:
                t = float(m.group(1))
                world = float(m.group(2)) if m.re.groups > 1 else None
                if start is not None and start[1] is not None and start[1] is True:
                    spans.append((start[0], t))   # (no PLUS timed its end: the next clock line)
                    start = None
        elif ': PLUS' in line and 'input: script frame' in line and t is not None and world is not None:
            m = re.search(r' at (\d+\.\d+) ms: PLUS', line)
            if m:
                plus = t + float(m.group(1)) / 1000.0 - world
        elif 'coop: this Link is paused' in line and t is not None and start is None:
            start = [plus if plus is not None and t - 1.5 <= plus else t, None]
        elif 'coop: this Link runs' in line and start is not None:
            if plus is not None and plus > start[0] + 0.1:
                spans.append((start[0], plus))
                start = None
            else:
                start[1] = True
    if start is not None and t is not None:
        spans.append((start[0], t))
    return spans


FRAME_NEAR = 40.0   # runtime/coop_check.c CHECK_NEAR: the per-frame line's reach, horizontal, from the nearest Link it lists


def line_places(snaps):
    """of a game's once-a-second lines: [(t, [the Links' (x, z)], {enemy id without its prefix: (x, z)})] by time"""
    out = []
    for r in snaps or []:
        lk = [(p[0], p[2]) for p in r.get('links') or [] if p and len(p) >= 3]
        out.append((r['t'], lk, {a['id'][1:]: (a['p'][0], a['p'][2]) for a in r.get('a') or [] if a.get('id') and a.get('p')}))
    out.sort(key=lambda x: x[0])
    return out


LINE_WIN_S = 1.0   # the once-a-second line read for a moment: the nearest to it within this


LINE_AFTER_S = 1.25   # a stop's evidence: the first once-a-second line after it, at most this long after
LINE_AGREE_M = 3.0    # the copy's place on its game's line against its owner's at that line's time, horizontal
ROW_GAP_S = 0.1       # a line "with no frame row of the enemy around it": none within this of the line's time
LINE_PAIR_S = 2.5     # a frozen copy: its game's other line naming it, at most this far from the one chosen
FROZEN_M = 0.1        # ... has it within this of the same place
OWNER_MOVED_M = 1.0   # ... while its owner moved more than this between the two lines' times


def line_beyond(line, sid):
    """a once-a-second line (t, Links, places) names enemy sid more than FRAME_NEAR from every Link it lists: its place,
    else None. None when there is no line, it lists no Link, it does not name the enemy (gone or never made), or it has
    it at FRAME_NEAR or nearer (the frame line takes it at exactly 40 m: coop_check.c skips only one farther)"""
    if line is None:
        return None
    _, lk, a = line
    p = a.get(sid)
    if not lk or p is None:
        return None
    return p if min(math.hypot(p[0] - x, p[1] - z) for x, z in lk) > FRAME_NEAR else None


def owner_place(places, orows, sid, t):
    """the owner's horizontal place at t: its frame row nearest t within ROW_GAP_S, else its game's two lines around t
    (each within LINE_WIN_S) interpolated, else None"""
    j = bisect.bisect_left(orows, (t,))
    rs = [orows[q] for q in (j - 1, j) if 0 <= q < len(orows) and abs(orows[q][0] - t) <= ROW_GAP_S]
    if rs:
        r = min(rs, key=lambda x: abs(x[0] - t))
        return (r[1][0], r[1][2])
    named = [x for x in places if sid in x[2] and abs(x[0] - t) <= LINE_WIN_S]
    before = [x for x in named if x[0] <= t]
    after = [x for x in named if x[0] >= t]
    if not before or not after:
        return None
    a, b = before[-1], after[0]
    pa, pb = a[2][sid], b[2][sid]
    f = 0.0 if b[0] == a[0] else (t - a[0]) / (b[0] - a[0])
    return (pa[0] + f * (pb[0] - pa[0]), pa[1] + f * (pb[1] - pa[1]))


def left_line(places, o, sid, line, orows):
    """the evidence that the copy game's (o) frame rows of enemy sid lacked it because it was out of that game's frame
    line, not a copy lost, stuck or misplaced: the copy game's line chosen (one taken while that game wrote no frame row
    of it: steps_judged) places the copy beyond FRAME_NEAR of that game's Links, and within LINE_AGREE_M of its owner's
    place at that line's time (owner_place). The owner game's own Links are not asked: it writes frame rows only within
    FRAME_NEAR of them, and the two Links are often far apart, so a copy placed right 46 m from A's Link while its owner
    fights by B's is out of A's line. A copy stuck at its spawn far off fails the agreement; one its line has near, or
    does not name, fails the first (the lead's reviews of a5adbb627 and 10b0c2290). A copy frozen at its owner's place
    fails too: its game's line before or after the one chosen, within LINE_PAIR_S, has it within FROZEN_M of the same
    place while its owner moved more than OWNER_MOVED_M between those times (the lead's review of b2db79728)"""
    p = line_beyond(line, sid)
    if p is None:
        return False
    q = owner_place(places[1 - o], orows, sid, line[0])
    if q is None or math.hypot(p[0] - q[0], p[1] - q[1]) > LINE_AGREE_M:
        return False
    named = [x for x in places[o] if sid in x[2] and x[0] != line[0] and abs(x[0] - line[0]) <= LINE_PAIR_S]
    for other in (max((x for x in named if x[0] < line[0]), key=lambda x: x[0], default=None),
                  min((x for x in named if x[0] > line[0]), key=lambda x: x[0], default=None)):
        if other is None:
            continue
        p2, q2 = other[2][sid], owner_place(places[1 - o], orows, sid, other[0])
        if q2 is not None and math.hypot(p[0] - p2[0], p[1] - p2[1]) <= FROZEN_M and math.hypot(q[0] - q2[0], q[1] - q2[1]) > OWNER_MOVED_M:
            return False
    return True



WAKE_S = 3.0   # s: a copy leaves its Sleep clip within this of its owner (the snapshots are a second apart)
WAKE_HOLD_S = 5.0   # s: an owner out of its Sleep clip this long on end has woken


def wakes_judged(SA, SB, fail):
    """An enemy's wake: its owner goes from asleep (a Sleep... slot-0 clip, or hidden: the snapshot's "hide" 1 or "vis" 0,
    a Chuchu buried before its pop-up, build/night-moves/Chuchu) to awake in its game's second snapshots, and its copy in
    the other game must be awake within WAKE_S of that, or FAIL. A Pebblit's roll and approach are
    its LandBattle's (Golem_Little_RangeKeepMove), which a sleeping one never enters and which no tour step lists, so a
    Pebblit waking on its owner and sleeping on its copy would pass as its own motion (build/night-moves/Golem_Little, the
    lead, 2026-11-26). A copy runs no brain verb of its own: what it shows is its clip, the "anim" of the "s" lines"""
    def clip(a):
        an = a.get('anim') or []
        return an[0][0] if an and isinstance(an[0], list) and an[0] else ''
    rows = [defaultdict(list), defaultdict(list)]   # game -> id -> [(t, role, clip)]
    for g, S in enumerate((SA, SB)):
        for s in S:
            for a in s.get('a', []):
                if isinstance(a, dict) and a.get('id') and a.get('n', '').startswith('Enemy_') and a.get('r') in ('o', 'c'):
                    asleep = clip(a).startswith('Sleep') or a.get('hide', 0) == 1 or a.get('vis', 1) == 0
                    rows[g][a['id']].append((s['t'], a['r'], clip(a), a.get('n'), asleep))
    woke, shown, bad, unj = 0, 0, [], 0
    for g in (0, 1):
        for i, xs in rows[g].items():
            own = [x for x in xs if x[1] == 'o']
            # (out of Sleep for WAKE_HOLD_S on end: a tour step's forced swing plays from the sleep and goes back to it,
            # all four of build/night-moves/Golem_Little's at its BasicAttack step, NoWeaponAttack_L, never awake)
            t_w = next((b[0] for k, (a, b) in enumerate(zip(own, own[1:])) if a[4] and b[2] and not b[4]
                        and b[0] - a[0] <= 1.5 and own[-1][0] - b[0] >= WAKE_HOLD_S
                        and all(x[2] and not x[4] for x in own[k + 1:] if x[0] - b[0] <= WAKE_HOLD_S)), None)
            # (or a pop-up: a buried Chuchu is in no sync until it comes up, so its first row already plays Appear, as
            # net-sim's build/chu-place Chuchu_Fire's pc323a4338cb9b752: Appear, Wait, JumpAttack)
            if t_w is None and own and own[0][2].startswith('Appear') and not own[0][4]:
                t_w = own[0][0]
            if t_w is None:
                continue
            woke += 1
            cop = [x for x in rows[1 - g].get(i, []) if x[1] == 'c' and t_w - 0.5 <= x[0] <= t_w + WAKE_S + 1.0]
            nm = own[0][3]
            if not cop:
                unj += 1
                print(f"  {nm} {i}: woke on its owner in {'AB'[g]} at {t_w:.1f} (it left its sleep); not judged: no copy of it in {'AB'[1 - g]} then")
            elif not any(x[2] and not x[4] for x in cop):
                # (awake only where a row shows it: a clip and not hidden. A row with no clip and not hidden shows
                # nothing either way, not judged at that row, and a copy never seen awake while its owner woke fails: the
                # lead's review of d9e8e4a71, where an empty clip read awake)
                n_as, n_unk = sum(1 for x in cop if x[4]), sum(1 for x in cop if not x[4])
                bad.append(f"wake: {nm} {i} woke on its owner in {'AB'[g]} at {t_w:.1f}, its copy in {'AB'[1 - g]} never seen awake "
                           f"within {WAKE_S:g} s ({n_as} rows asleep{', the last ' + cop[-1][2] if cop[-1][2] else ''}, {n_unk} with no clip)")
                print('  ' + bad[-1])
            else:
                shown += 1
                c1 = next(x for x in cop if x[2] and not x[4])
                print(f"  {nm} {i}: woke on its owner in {'AB'[g]} at {t_w:.1f}, its copy in {'AB'[1 - g]} too ({c1[2]} at {c1[0]:.1f})")
    print(f"Survey counts: wakes: {woke} enemies woke on their owner (left a Sleep clip or their hiding), {shown} on their copy within {WAKE_S:g} s, {len(bad)} not, {unj} not judged")
    fail.extend(bad)


# What a sleeper's own graph looks for while it sleeps, by name: the range of its intuition (the receiver's IntuitionParam,
# no sight, no noise, no stealth asked of it by name) and how much of it counts here (its bone against the Link's feet).
# Pebblits alone: a Talus's and an Evermean's sleep sequences look by the same sense with conditions that are not read.
SLEEP_SENSE = [(re.compile(r'^Enemy_Golem_Little'), 10.0)]
SLEEP_NEAR = 0.8    # of the range, in space
SLEEP_S = 3         # seconds of moving world on end


def sleeps_judged(SA, SB, fail):
    """A sleeper wakes when its game's Link comes near it: an enemy run in a game, in a Sleep... clip, that game's own Link
    within SLEEP_NEAR of its waking range for SLEEP_S seconds on end while its world moves, is a FAIL (the tester's Pebblits,
    build/play-20261130-pebblit: "aren't waking up", the Link 1.1 m from one). The record's "grs" (its controller's move state
    and contact, while its body is static; since 2026-11-30) is given where the record has it: not 0 and 1, it cannot wake. What a
    crouching Link or a stealth buff does to the intuition is not read: a FAIL with a Link that sneaks, and "grs" 0 and 1, asks first"""
    bad, near_n = [], 0
    for g, S in enumerate((SA, SB)):
        run = defaultdict(list)   # id -> [(t, distance)]
        told, prev = set(), None
        for s in S:
            moved = prev is None or s.get('world', -1) < 0 or s['world'] > prev.get('world', -1) + 0.2
            gap = prev is not None and s['t'] - prev['t'] > 1.5
            prev = s
            links = s.get('links') or []
            here = set()
            for a in s.get('a', []) if links and moved else []:
                r = next((m for rx, m in SLEEP_SENSE if rx.match(a.get('n', ''))), None)
                an = a.get('anim') or []
                if r is None or a.get('r') != 'o' or not alive(a.get('st', 0)) or a.get('ds') or not (an and an[0] and str(an[0][0]).startswith('Sleep')):
                    continue
                d = math.dist(a['p'], links[0])
                if d > r * SLEEP_NEAR:
                    continue
                i = a['id']
                here.add(i)
                if gap:
                    run[i].clear()
                run[i].append((s['t'], d))
                if len(run[i]) == SLEEP_S:
                    near_n += 1
                if len(run[i]) >= SLEEP_S and i not in told:
                    told.add(i)
                    grs = a.get('grs')
                    bad.append(f"asleep: {a['n']} {i}, run by {'AB'[g]}, sleeps on at {s['t']:.1f} with that game's Link {min(x[1] for x in run[i]):.1f} m from it for {SLEEP_S} s (it looks for one within {r:g} m)"
                               + ('' if not grs else f"; its body static, its controller's state {grs[0]} (0 the ground's) and contact {grs[1]} (1 the ground's)" + ('' if grs == [0, 1] else ': it cannot wake')))
                    print('  ' + bad[-1])
            for i in [i for i in run if i not in here and moved]:
                run[i].clear()
    print(f"Survey counts: sleepers: {len(bad)} slept on with their own game's Link within their waking range for {SLEEP_S} s ({near_n} stays that long)")
    fail.extend(bad)


MPH_PAIR_S = 0.6    # s: an owner's once-a-second line and its copy's in the other game, at most this apart
MPH_SLACK_S = 0.3   # s: a copy's material animation at most this far from its owner's phase (its median over the pairs)
MPH_MIN_N = 3       # pairs of an entry before it is judged


def mph_judged(SA, SB, fail):
    """A copy's looping material animations run at its owner's phase (the Zonai constructs' PowerStedy glow:
    coop_enemy_fx.c ENM_MATPH, the lead's review of b895612b2). Each "s" line's "mph" holds an enemy's entries [id,
    frame, rate (frames a second), loop (frames, 0 not known)] as its own game tracks them. For each owner line and the
    copy line of the same enemy in the other game nearest it (within MPH_PAIR_S), each entry of the same id whose owner
    knows its loop: the copy's frame against the owner's moved on by its rate to the copy line's time, the difference
    folded into half a loop, in seconds. An entry with MPH_MIN_N pairs or more FAILs when the median of those is
    farther than MPH_SLACK_S; one whose owner knows no loop (a one-shot, or a loop not seen to close twice) is not
    judged. The copy is shown at its owner's time less the sync's delay, so a copy in step reads a little behind.
    An entry its owner knows the loop of that the copy's paired lines lack in MPH_MIN_N pairs or more and in more than
    half of them FAILs as absent (a copy that never shows its owner's glow; a copy line has no "mph" when its game reads
    none: coop_check.c). A record whose lines carry no "mph" anywhere predates it: nothing is judged (the lead's review
    of e2b4521c7)"""
    rows = [defaultdict(list), defaultdict(list)]   # game -> id -> [(t, role, name, mph)]: owners with one, copies all
    for g, S in enumerate((SA, SB)):
        for s in S:
            for a in s.get('a', []):
                if isinstance(a, dict) and a.get('id') and (a.get('r') == 'c' or (a.get('r') == 'o' and a.get('mph'))):
                    rows[g][a['id']].append((s['t'], a['r'], a.get('n', ''), a.get('mph') or []))
    judged, bad, unj, loops = 0, [], 0, []
    for g in (0, 1):
        for i, xs in rows[g].items():
            own = [x for x in xs if x[1] == 'o']
            cop = sorted((x for x in rows[1 - g].get(i, []) if x[1] == 'c'), key=lambda x: x[0])
            if not own or not cop:
                continue
            ct = [x[0] for x in cop]
            offs, seen_loop, absent = defaultdict(list), defaultdict(list), defaultdict(int)
            for t, _, nm, mo in own:
                j = bisect.bisect_left(ct, t)
                near = [cop[q] for q in (j - 1, j) if 0 <= q < len(cop) and abs(cop[q][0] - t) <= MPH_PAIR_S]
                if not near:
                    continue
                c = min(near, key=lambda x: abs(x[0] - t))
                for e in mo:
                    if len(e) < 4:
                        continue
                    mid, fo, rate, L = e[0], e[1], e[2], e[3]
                    if L > 0:
                        seen_loop[mid].append((L, rate))
                    ce = next((x for x in c[3] if len(x) >= 2 and x[0] == mid), None)
                    if ce is None:
                        if L > 0 and rate > 0:
                            absent[mid] += 1
                        continue
                    if not (L > 0 and rate > 0):
                        offs[mid].append(None)
                        continue
                    d = (ce[1] - (fo + rate * (c[0] - t))) % L
                    if d > L / 2:
                        d -= L
                    offs[mid].append(d / rate)
            nm = own[0][2]
            for mid, na in absent.items():
                npres = sum(1 for o in offs.get(mid, []) if o is not None)
                if na >= MPH_MIN_N and na > npres:
                    judged += 1
                    bad.append(f"material absent: {nm} {i} material {mid} (owner in {'AB'[g]}, a loop it knows): not on its copy in "
                               f"{'AB'[1 - g]} in {na} of {na + npres} paired lines")
                    print('  ' + bad[-1])
                    offs.pop(mid, None)
            for mid, os_ in offs.items():
                v = sorted(o for o in os_ if o is not None)
                if len(v) < MPH_MIN_N:
                    unj += 1
                    print(f"  {nm} {i} material {mid} (owner in {'AB'[g]}): not judged ({len(v)} pairs with a loop its owner knows, {len(os_) - len(v)} without)")
                    continue
                judged += 1
                med = v[len(v) // 2]
                Ls = [x[0] for x in seen_loop[mid]]
                rs = [x[1] for x in seen_loop[mid]]
                loops.append(f"{nm} {mid}: loop {min(Ls):.1f}..{max(Ls):.1f} frames at {min(rs):.1f}..{max(rs):.1f} a second")
                say = f"{nm} {i} material {mid} (owner in {'AB'[g]}): its copy's phase {med:+.2f} s from its owner's (median of {len(v)}, {min(v):+.2f} to {max(v):+.2f}; loop {Ls[-1]:.1f} frames)"
                if abs(med) > MPH_SLACK_S:
                    bad.append(f"material phase: {say}, over {MPH_SLACK_S:g} s")
                    print('  ' + bad[-1])
                else:
                    print('  ' + say)
    for x in sorted(set(loops))[:12]:
        print(f"  (seen: {x})")
    print(f"Survey counts: material phase: {judged} looping material animations judged, {judged - len(bad)} at their owner's phase within {MPH_SLACK_S:g} s, {len(bad)} not, {unj} not judged")
    fail.extend(bad)


def shot_there(d, path):
    """whether a logged picture's file is there: at its logged path, or under the record's shots folder (a kept record
    is copied from where the game wrote it: shots/<game folder name>/<file>)"""
    if os.path.exists(path):
        return True
    f = os.path.basename(path.replace('\\', '/'))
    return os.path.exists(os.path.join(os.path.dirname(os.path.abspath(d)), 'shots', os.path.basename(os.path.abspath(d)), f))

def steps_judged(args, EA, EB, ser, names, fail, snaps=None):
    lines = [log_lines(d) for d in args[:2]]
    places = [line_places(s) for s in (snaps or [[], []])]
    pauses = [game_pauses(d) for d in args[:2]]
    if not any('test: moves: step' in l for L in lines for l in L):
        return
    E = [EA, EB]
    verb_name = {}
    mv = os.path.join(os.path.dirname(os.path.abspath(args[0])), 'moves.txt')
    if os.path.exists(mv):
        with open(mv, encoding='utf-8', errors='replace') as f:
            for l in f:
                p = l.split()
                if len(p) >= 2 and p[0].isdigit():
                    verb_name.setdefault(p[0], p[1])
    print("The move tour, step by step (each performed step's animations, armed attack, effects and voices, its owner's against its copy's game):")
    # (an attack step's pictures, in both games at its start + 0.3 s and + 0.8 s, ZL held: coop_enemy_act.c "A tour
    # step's pictures in both games". Each game logs each picture it asks for, "coop: test: shot: step N of player P,
    # +0.3 s: <path>, ..."; a step's own are the lines of its owner's player id, which its owner's game logs as its own)
    pics = [defaultdict(list), defaultdict(list)]   # (game -> (step, owner's player id) -> [(plus, file name)])
    pid = [None, None]
    for gg in (0, 1):
        for l in lines[gg]:
            m = re.search(r'coop: test: shot: step (\d+) of player (\d+) \(\S+ [0-9a-f]+, .*?\) at t ', l)
            if m and pid[gg] is None:
                pid[gg] = int(m.group(2))   # (said where this game starts a step's pictures: its own id)
            m = re.search(r'coop: test: shot: step (\d+) of player (\d+), \+0\.(\d) s: (\S+), asked ([\d.]+) ms after its time, ZL (held|not held)', l)
            if m:   # (a picture asked for is named only when its file is there: a game that closed before its next frame saved none)
                pics[gg][(int(m.group(1)), int(m.group(2)))].append((m.group(3), os.path.basename(m.group(4)), m.group(6), shot_there(args[gg], m.group(4))))

    def pic_note(g, n):
        if pid[g] is None:
            return ''
        o = 1 - g
        own, cop = pics[g].get((n, pid[g]), []), pics[o].get((n, pid[g]), [])
        if not own and not cop:
            return ''
        say = lambda L, gm: (', '.join(f"{f}{'' if z == 'held' else ' (ZL not held)'}{'' if ok else ' (picture missing)'}" for _, f, z, ok in sorted(L)) or 'none') + f" in {gm}"
        full = len(own) == 2 and len(cop) == 2 and all(x[3] for x in own + cop)
        return f"; pictures: {say(own, 'AB'[g])}; {say(cop, 'AB'[o])}" + ('' if full else ' (a pair not complete)')
    shown_n = miss_n = unj = visible_n = vis_none = end_cut = 0
    vis_steps, shown_steps, missed_steps, reach_out = set(), set(), set(), set()
    TOUR_VIS['ran'] = True
    # (each game's last frame row, of any enemy: a key, animation or armed attack its owner made less than TOUR_LAG_S
    # before the copy's game stopped recording makes the step not judged, counted apart: the copy, about 0.1 s behind,
    # makes it after the record's end. Unless something before it is missing, which is judged as ever. build/beh-moblin-
    # unarmed+bokoblin's steps 103 and 106: B's Moriblin_Catch at 141951.485, A's last frame row at 141951.498; steps
    # 100 and 107: B's Bokoblin began 7baf43ae at 141951.429. moblin-builder, 2026-11-26)
    rec_end = [max((r[0] for rows in ser[g].values() for r in rows), default=None) for g in (0, 1)]
    for g in (0, 1):
        o = 1 - g
        for s in tour_steps(lines[g]):
            vm = re.search(r'verb (\d+)', s['what'])
            label = f"step {s['n']} ({s['what']}" + (f", {verb_name[vm.group(1)]}" if vm and vm.group(1) in verb_name else '') + (', cut at a change of owner' if s.get('cut') else '') + ')'
            if not s['id']:
                print(f"  {label} in {'AB'[g]} on {s['name']} {s['actor']}: not judged (no clip line names its enemy)")
                unj += 1
                continue
            i = next((k for k in ser[o] if k[1:] == s['id']), None)
            rows = ser[o].get(i, []) if i else []
            if not any(s['t0'] <= r[0] <= s['t1'] + TOUR_LAG_S for r in rows):
                # (neither game wrote a frame row of it in the step: it stood beyond CHECK_NEAR, 40 m, of every Link in both,
                # so no player saw the move. Counted apart and left out of the visible share's steps, not a move held with
                # nothing to see: build/night-moves/Giant's Hinox climbed 20 to 48 m up a hill 56 to 112 m off, where no Link
                # had stood, so no leash put found a recorded floor near it (coop_notices.c strike_test) for 5 steps)
                io0 = next((k for k in ser[g] if k[1:] == s['id']), None)
                if any(e is not None and s['t0'] > e for e in rec_end):   # (after a game's judged record ended: a fall's cut, step6_run.ps1)
                    print(f"  {label} in {'AB'[g]} on {s['name']} {s['id']}: not judged (after the judged record's end in game {'AB'[0 if rec_end[0] is not None and s['t0'] > rec_end[0] else 1]})")
                elif not any(s['t0'] <= r[0] <= s['t1'] for r in (ser[g].get(io0, []) if io0 else [])):
                    print(f"  {label} in {'AB'[g]} on {s['name']} {s['id']}: not judged (out of reach: neither game recorded it within 40 m of a Link in the step)")
                    reach_out.add(s['n'])
                else:
                    print(f"  {label} in {'AB'[g]} on {s['name']} {s['id']}: not judged (game {'AB'[o]} showed no copy of it then)")
                unj += 1
                continue
            own_ev = [e for e in E[g] if e['w'] in 'yt' and e['a'][1:] == s['id'] and e.get('key') and not census_common(e['key'])
                      and s['t0'] <= e['t'] <= s['t1']]
            # (a key its owner made only while the copy's game was paused is not looked for: that game showed nothing)
            paused = lambda t: any(a - TOUR_PRE_S <= t <= b + TOUR_LAG_S for a, b in pauses[o])
            # (what its owner made less than TOUR_LAG_S before the copy game's last frame row, rec_end: the copy makes it
            # after the record stops. Not judged, the step with it, unless something before it is missing)
            # (and the same for the copy game's rows of this enemy alone: they stop when it leaves that game's 40 m frame
            # line (runtime/coop_check.c, "f"), and a part its owner made less than TOUR_LAG_S before is made after the
            # rows stop. A stop is a row followed by none for over TOUR_LAG_S. The lead's Bokoblin_Guard_Junior items,
            # 2026-11-26: beh-night-bokoblin-one-hand-chase step 72, the owner B's 2a396ed0 begun at 149261.769, A's rows of
            # its copy stopping at 149261.748 for 4.4 s, the enemy 46 m from A's Link; -swap-nearer step 238, B's 1979ee35
            # at 149447.777, A's rows stopping at 149447.838)
            ct = [r[0] for r in rows]
            # (a stop cuts a part only with evidence, at the part's own time, that the enemy was out of the frame line:
            # left_line. A copy lost, gone, stuck or misplaced stops its rows too, and its parts are missing, not cut: the
            # lead's reviews of ef019cc06 and a5adbb627)
            stops = [ct[q] for q in range(len(ct)) if q + 1 == len(ct) or ct[q + 1] - ct[q] > TOUR_LAG_S]
            def stop_after(t):   # (the copy game's rows of it stopping under TOUR_LAG_S after t: that stop, else None)
                # (from half a second before t: the copy, behind its owner, shows what its owner began just after its
                # rows' stop later still; past that, far below takes it)
                return next((x for x in stops if t - 0.5 <= x < t + TOUR_LAG_S), None)
            ended_rec = lambda t: rec_end[o] is not None and t > rec_end[o] - TOUR_LAG_S
            # (a part cut by a stop of the rows alone, not the record's end, is cut only if the copy did not show it: a part
            # it showed before its rows stopped is shown. The record's end cuts as 8814ba344 did)
            io = next((k for k in ser[g] if k[1:] == s['id']), None)
            orows_all = ser[g].get(io, []) if io else []
            # (the evidence line, taken while the copy's game wrote no frame row of it: the line nearest the part's time
            # cannot serve, as one taken before the stop, rows still running, has the copy near by definition. For a
            # stop: the first line after it with no row between, within LINE_AFTER_S. For no row near: the nearest line
            # to the part, within LINE_WIN_S, with no row within ROW_GAP_S of it)
            def no_row(a, b):
                j = bisect.bisect_left(ct, a)
                return not (j < len(ct) and ct[j] <= b)
            def line_after(x):
                lp = places[o]
                j = bisect.bisect_right([y[0] for y in lp], x)
                while j < len(lp) and lp[j][0] <= x + LINE_AFTER_S:
                    if no_row(x + 1e-6, lp[j][0] + ROW_GAP_S):
                        return lp[j]
                    j += 1
                return None
            def line_near(t):
                c = [x for x in places[o] if abs(x[0] - t) <= LINE_WIN_S and no_row(x[0] - ROW_GAP_S, x[0] + ROW_GAP_S)]
                return min(c, key=lambda x: abs(x[0] - t)) if c else None
            stopped = lambda t: (lambda x: x is not None and left_line(places, o, s['id'], line_after(x), orows_all))(stop_after(t))
            ended = lambda t: ended_rec(t) or stopped(t)
            # (a key its owner made only while the copy's game had no frame row of it within 0.5 s, the enemy beyond 40 m
            # of that game's Links, is not looked for, as the effects measure's near() leaves it out; one the copy made
            # anyway is still counted shown. The lead's swap-nearer steps 53 and 55, a 41 s pick in which B's two
            # Bokoblins danced at 149399.3 to 149400.5, 74 m from both Links, neither game writing a row of them, and their
            # copies' Vo_Dance and v_Search were counted missing)
            # (no row near t, and both games' lines nearest t placing it beyond the frame line, as the stops above)
            far = lambda t: (lambda j: not ((j < len(ct) and ct[j] - t <= 0.5) or (j > 0 and t - ct[j - 1] <= 0.5)))(bisect.bisect_left(ct, t)) \
                and left_line(places, o, s['id'], line_near(t), orows_all)
            cp = {e['key'] for e in E[o] if e['w'] in 'yt' and e['a'][1:] == s['id'] and e.get('key')
                  and s['t0'] - TOUR_PRE_S <= e['t'] <= s['t1'] + TOUR_LAG_S}
            near_keys = {e['key'] for e in own_ev if not paused(e['t']) and not far(e['t'])}
            judged_ev = [e for e in own_ev if not paused(e['t']) and (e['key'] in near_keys or e['key'] in cp)]
            key_cut = lambda e: ended_rec(e['t']) or (stopped(e['t']) and e['key'] not in cp)
            cut_t = [e['t'] for e in judged_ev if key_cut(e)]
            own = sorted({e['key'] for e in judged_ev if not key_cut(e)})
            in_pause = sorted({e['key'] for e in own_ev if paused(e['t'])} - set(own))
            in_far = sorted({e['key'] for e in own_ev if not paused(e['t'])} - set(own) - {e['key'] for e in judged_ev})
            missing = [k for k in own if k not in cp]
            # (what a player sees of the move: the animation commands its owner started in the step and whether its
            # attack was armed, from the frame rows (series: slot 0's AS command, the armed bits), against the copy's in
            # the same window. The AI holding a verb 0.5 s is "performed" to the tour, not to a player: a swing with no
            # effect key was judged by nothing before (the tester, 2026-11-26))
            # (the owner's rows taken while the copy's game was paused begin nothing judged, but its command still follows
            # through them, so one it began in the pause is not read as begun at the pause's end: the lead's review of
            # b2db79728. The copy's rows are not left out alike: a pause's window runs TOUR_PRE_S before and TOUR_LAG_S
            # past it, and the copy's rows there are what it showed of a command its owner began just outside it, as
            # swap-nearer's step 133 (SheathHorn) and beh-night-lizalfos-one-hand's step 103 read missing with them out)
            srows = [r for r in orows_all if s['t0'] <= r[0] <= s['t1']]
            arows = [r for r in srows if not paused(r[0])]
            crows = [r for r in rows if s['t0'] - TOUR_PRE_S <= r[0] <= s['t1'] + TOUR_LAG_S]
            ccmds = {r[3] for r in crows}
            c_armed = any(r[5] for r in crows)
            arm_cut = lambda t: ended_rec(t) or ((stopped(t) or far(t)) and not c_armed)   # (far: no copy row near, its line beyond)
            orows = [r for r in arows if not arm_cut(r[0])]
            prev = next((r[3] for r in reversed(ser[g].get(io, []) if io else []) if r[0] < s['t0']), None)
            started, last_cmd = [], prev
            # (a command begun in a pause's tail, up to TOUR_LAG_S after it, is left out only while the copy's game has
            # written no frame row of it since the pause's end: lag. Once its rows have resumed, the copy was shown again
            # and a command its owner began then is judged: the lead's review of e2b4521c7)
            cmd_paused = lambda t: any(a - TOUR_PRE_S <= t <= b or (b < t <= b + TOUR_LAG_S and no_row(b + 1e-6, t)) for a, b in pauses[o])
            for r in srows:   # (in order; one begun at the record's end goes to cut_t)
                if r[3] != last_cmd and r[3] != '00000000' and r[3] not in started and not cmd_paused(r[0]):
                    if ended_rec(r[0]) or ((stopped(r[0]) or far(r[0])) and r[3] not in ccmds):
                        cut_t.append(r[0])
                    else:
                        started.append(r[3])
                last_cmd = r[3]
            own_armed = any(r[5] for r in orows)
            if any(r[5] for r in arows if arm_cut(r[0])) and not own_armed:
                cut_t.append(min(r[0] for r in arows if arm_cut(r[0]) and r[5]))   # (armed only at the record's end)
            cmd_missing = [c for c in started if c not in ccmds]
            arm_missing = own_armed and not any(r[5] for r in crows)
            # (keys made only while paused or out of the line, and nothing else to judge: not judged. A command begun or
            # an attack armed near is still judged with such keys: this came before the commands were, and let a step
            # with one far key skip a near command the copy missed)
            if (in_pause or in_far) and not own and not cut_t and not started and not own_armed:
                print(f"  {label} in {'AB'[g]}: not judged (" + '; '.join(
                    ([f"game {'AB'[o]} paused while its owner made {in_pause[:8]}"] if in_pause else [])
                    + ([f"game {'AB'[o]} had it beyond its frame line's 40 m while its owner made {in_far[:8]}"] if in_far else [])) + ')')
                unj += 1
                continue
            if cut_t and not missing and not cmd_missing and not arm_missing:
                end_cut += 1
                unj += 1
                t_cut = min(cut_t)
                if ended_rec(t_cut):
                    print(f"  {label} in {'AB'[g]}: not judged (the copy's record ended {(rec_end[o] - t_cut) * 1000:.0f} ms after its owner made a part of it, in game {'AB'[o]})")
                elif stopped(t_cut):
                    print(f"  {label} in {'AB'[g]}: not judged (game {'AB'[o]}'s frame rows of the copy stopped {(stop_after(t_cut) - t_cut) * 1000:+.0f} ms from its owner's making a part of it, its line after placing it beyond {FRAME_NEAR:g} m of that game's Links, at its owner's place: out of that game's frame line)")
                else:
                    print(f"  {label} in {'AB'[g]}: not judged (game {'AB'[o]} wrote no frame row of the copy within 0.5 s of its owner's making a part of it, its line placing it beyond {FRAME_NEAR:g} m of that game's Links, at its owner's place: out of that game's frame line)")
                continue
            if not own and not orows:
                # (the owner's game wrote no frame row of it in the step, e.g. no Link within CHECK_NEAR: what it
                # played is unknown, which is not the same as nothing played)
                print(f"  {label} in {'AB'[g]}: not judged (game {'AB'[g]} recorded no frame of its owner in the step)")
                unj += 1
                continue
            if not own and not started and not own_armed:
                vis_none += 1
                print(f"  {label} in {'AB'[g]}: nothing visible: its owner started no animation, armed no attack and made no effect or voice in the step ({s['t1'] - s['t0']:.2f} s)")
                continue
            visible_n += 1
            vis_steps.add(s['n'])
            what_missing = ([f"effects {missing[:6]}"] if missing else []) + ([f"animation {cmd_missing[:4]}"] if cmd_missing else []) + (['the armed attack'] if arm_missing else [])
            seen = f"{len(started)} animations{', armed' if own_armed else ''}, {len(own)} effect keys"
            if what_missing:
                miss_n += 1
                missed_steps.add(s['n'])
                print(f"  {label} in {'AB'[g]}: shown on the copy: no, missing {'; '.join(what_missing)} (its owner: {seen})" + pic_note(g, s['n']))
                fail.append(f"move tour {label} run by {'AB'[g]} on {s['name']} {s['id']}: the copy in {'AB'[o]} did not show {'; '.join(what_missing)}")
            else:
                shown_n += 1
                shown_steps.add(s['n'])
                print(f"  {label} in {'AB'[g]}: shown on the copy: yes ({seen})" + (f"; made while game {'AB'[o]} was paused, not looked for: {in_pause[:8]}" if in_pause else '') + pic_note(g, s['n']))
    print(f"  steps with every key on the copy {shown_n}, with keys missing {miss_n}, not judged {unj}"
          + (f" ({end_cut} of them as the copy's record, or its frame rows of that enemy, ended under {TOUR_LAG_S:g} s after a part of it)" if end_cut else ''))
    print(f"Survey counts: tour visible: {len(vis_steps)} moves visible on the owner, {len(shown_steps - missed_steps)} shown on the copy in every game that ran them;"
          f" step-games {visible_n} visible, {shown_n} shown, {miss_n} not, {vis_none} with nothing visible, {unj} not judged"
          + (f"; out of reach: {len(reach_out - vis_steps)} steps ({','.join(str(n) for n in sorted(reach_out - vis_steps))})" if reach_out - vis_steps else ''))
    TOUR_VIS.update(visible=visible_n, shown=shown_n, missing=miss_n, none=vis_none, unjudged=unj)


def shot_rests(S, C, o, x):
    """whether the owner's thrown shot (its samples S) had struck something by its sample o, the copy's (C) by its x, and the
    two lay SHOT_END_M or less apart at frame 90: each world's own small bounce, whose direction is not judged. Struck: the
    level speed under SHOT_STRUCK_SHARE of its launch's (the first sample that flies), or the level velocity
    SHOT_TURN_SHARE of that speed or more away from the launch's (a thrown body's changes little in the air: a Like
    Like's flame, dragged, goes from 4.3 to 3.9 m/s level by frame 30, under a tenth). Both, and the
    end: an owner's that struck and a copy's that flew on, or the two that came to rest apart, stay findings (the report
    checker's plants of 2026-11-30; build/bomb1130's rocks end up to 5.0 m apart, history/PLAN.md E27)"""
    def at(L, e, fr):
        n = [y for y in L if bool(y.get('c')) == bool(e.get('c')) and y['a'] == e['a'] and y['rec'] == e['rec'] and y['fr'] == fr
             and (y.get('no') == e.get('no') if e.get('no') is not None else True)
             and abs((y['t'] - y['fr'] / 60.0) - (e['t'] - e['fr'] / 60.0)) <= SHOT_PAIR_S]
        return min(n, key=lambda y: abs((y['t'] - y['fr'] / 60.0) - (e['t'] - e['fr'] / 60.0))) if n else None

    def launched(L, e):
        # (the shot's first sample before e that flies: its frame-1 sample may be taken before the launch, at rest where
        # its reserve kept it. build/survey-2026-12-18/Keese: a Fire Like Like's flames (LikeLikeFlame) lie at its root
        # with no velocity at frame 1 and leave its mouth, 8 m on, at frame 2; a copy's record may have no frame 1 at all)
        for f in sorted({y['fr'] for y in L if y['fr'] < e['fr']}):
            y = at(L, e, f)
            if y and y.get('vel') and math.hypot(y['vel'][0], y['vel'][2]) > SHOT_VEL_MIN:
                return y
        return None

    def struck(L, e):
        f = launched(L, e)
        if not e.get('vel') or not f:
            return False
        v0 = math.hypot(f['vel'][0], f['vel'][2])
        # (or turned: a body's level velocity changes little in the air, so one SHOT_TURN_SHARE of it or more away from
        # its launch's has struck something, though it left as fast. build/survey-2026-12-18/Bokoblin_Boss: a Dark
        # Bokoblin's rock, its owner's struck its Link in game B at frame 59, its copy in A bounced off the ground beyond
        # that Link's stand-in at 16 m/s against its 13 at the start, and the two lay 0.7 to 1.5 m apart at frame 90)
        turn = math.hypot(e['vel'][0] - f['vel'][0], e['vel'][2] - f['vel'][2])
        return v0 > SHOT_VEL_MIN and (math.hypot(e['vel'][0], e['vel'][2]) < SHOT_STRUCK_SHARE * v0 or turn >= SHOT_TURN_SHARE * v0)
    eo, ec = at(S, o, 90), at(C, x, 90)
    return bool(eo and ec and struck(S, o) and struck(C, x) and dist(eo['p'], ec['p']) <= SHOT_END_M)


def flies_by_place(copies, owners, x, o):
    """the copy's shot sample x and its owner's o: whether the copy's shot went SHOT_FLY_SHARE of its owner's way or more
    between x and its nearest other sample that both have (the same shot's, by its number, or by time in a record with none)"""
    def of(S, e):
        return {y['fr']: y for y in S if bool(y.get('c')) == bool(e.get('c')) and y['a'] == e['a'] and y['rec'] == e['rec']
                and (y.get('no') == e.get('no') if e.get('no') is not None else True)
                and abs((y['t'] - y['fr'] / 60.0) - (e['t'] - e['fr'] / 60.0)) <= SHOT_PAIR_S}
    cs, os_ = of(copies, x), of(owners, o)
    frs = sorted((f for f in cs if f in os_ and f != x['fr']), key=lambda f: (abs(f - x['fr']), f))
    for f in frs:
        way = dist(os_[f]['p'], o['p'])
        if way > 0.2:   # (the owner's itself moved: an arm that lies tells nothing)
            return dist(cs[f]['p'], x['p']) >= SHOT_FLY_SHARE * way
    return bool(frs)   # (its owner's hardly moved between them either: it lies, and the velocity is its last)


def shots_aim(EA, EB, owner, names, fail, stood=((), ())):
    """shot-aim (the docstring above): each copy's shot sample against its owner's of the same enemy, record and frame"""
    samples = [[e for e in E if e.get('w') == 'j'] for E in (EA, EB)]
    if not samples[0] and not samples[1]:
        print('Shots aimed: no shot samples in either record (a record from before 2026-11-22, or no shot): not judged.')
        return
    pairs = bad = short = held = stillc = after = 0
    # (a copy's sample is not judged when either game stood from SHOT_STOOD_S before its shoot to the sample: a world
    # that stands wakes no projectile, so a prepare and shoot its copy replayed then fly once it runs again, from where
    # the prepare put them. build/beh-moblin-two-hand: game A stood from 140718.4 to 140720.3 as it gave its enemies to B,
    # and the prepares and shoots it replayed at 140719.5 and 140720.1 left three rocks asleep at their shooters' feet
    # and an arrow 1.61 m off, all launched about 20 frames late)
    def stood_near(g, t0, t1):
        return any(a <= t1 and t0 <= b for a, b in stood[g])
    worst = {}
    for g in (0, 1):
        for o in samples[g]:
            if o.get('c'):
                continue   # (an owner's sample, its copy's in the other game)
            near = [x for x in samples[1 - g] if x.get('c') and x['a'] == o['a'] and x['rec'] == o['rec'] and x['fr'] == o['fr']
                    and abs(x['t'] - o['t']) <= SHOT_PAIR_S]
            if not near:
                continue
            x = min(near, key=lambda y: abs(y['t'] - o['t']))
            if shot_rests(samples[g], samples[1 - g], o, x):
                after += 1
                continue
            t_shot = x['t'] - x['fr'] / 60.0
            if stood_near(1 - g, t_shot - SHOT_STOOD_S, x['t']) or stood_near(g, o['t'] - o['fr'] / 60.0 - SHOT_STOOD_S, o['t']):
                held += 1
                continue
            pairs += 1
            # (a sample with no aim point, its shootable's not set, is judged by its place alone: runtime/coop_check.c ev_flush)
            da = [o['aim'][k] - o['p'][k] for k in range(3)] if o.get('aim') else [0.0] * 3
            db = [x['aim'][k] - x['p'][k] for k in range(3)] if x.get('aim') else [0.0] * 3
            na, nb = math.sqrt(sum(v * v for v in da)), math.sqrt(sum(v * v for v in db))
            # (a thrown or fired shot, its body velocity in both samples, is judged by the direction it flies: its "aim
            # point" is its launch place, so place minus launch is the start's offset seen from a metre or two away.
            # A Horriblin's rock (Horablin_Rock_Weapon) in build/beh-night-horablin-spear and -one-hand flew with its
            # owner's very velocity, 0.83 m beside it all the way, and was called 26 degrees off at frame 10)
            va, vb = o.get('vel'), x.get('vel')
            sa = math.sqrt(sum(v * v for v in va)) if va else 0.0
            sb = math.sqrt(sum(v * v for v in vb)) if vb else 0.0
            why = []
            if sa > SHOT_VEL_MIN and sb > SHOT_VEL_MIN:
                da, db, na, nb = va, vb, max(sa, SHOT_AIM_MIN_M), max(sb, SHOT_AIM_MIN_M)
                ang = math.degrees(math.acos(max(-1.0, min(1.0, sum(a * b for a, b in zip(va, vb)) / (sa * sb)))))
            else:
                ang = math.degrees(math.acos(max(-1.0, min(1.0, sum(a * b for a, b in zip(da, db)) / (na * nb))))) if na > 1e-3 and nb > 1e-3 else 0.0
                # (its owner's flies and the copy's does not, both samples carrying a body velocity: a copy shot left
                # lying or held where its owner's was thrown, which the place test above passes for a thrown shot whose
                # "aim point" is its launch place; the lead's review of d40c8b1a5)
                # A copy that is an enemy of its own, a Talus's thrown arm, has a static body put where its owner's is, so
                # its body velocity reads 0 all the way (both arms of build/play-20261130-talus, 30 of 30 samples): whether
                # it flies is told by its places, between this sample and the nearest other of the same shot, against its
                # owner's between the same two.
                if va is not None and vb is not None and sa > SHOT_VEL_MIN and not flies_by_place(samples[1 - g], samples[g], x, o):
                    stillc += 1
                    why.append(f'it does not fly ({sb:.1f} m/s, its owner\'s {sa:.1f})')
            off = dist(o['p'], x['p'])
            if o['fr'] == 1 and off > SHOT_START_M:
                why.append(f'its start {off:.2f} m from its owner\'s')
            if min(na, nb) < SHOT_AIM_MIN_M:
                short += 1
            elif ang > SHOT_AIM_DEG:
                why.append(f'its aim {ang:.0f} degrees off its owner\'s')
            if why:
                bad += 1
                k = (o['a'], o['rec'])
                if k not in worst or ang > worst[k][0]:
                    worst[k] = (ang, f"{names.get(o['a'], o['a'])} {o['rec']}: game {'AB'[1 - g]}'s copy at frame {o['fr']} after the shoot "
                                     f"(t {o['t']:.1f}): {', '.join(why)} (owner's in game {'AB'[g]})")
    print(f'Shots aimed: {pairs} copy samples against their owner\'s, {bad} off (start over {SHOT_START_M} m, or aim over {SHOT_AIM_DEG:.0f} degrees); '
          f'{short} with a projectile under {SHOT_AIM_MIN_M} m from its aim point, its angle not judged'
          + (f'; {held} not judged as a game stood within {SHOT_STOOD_S:g} s before its shoot or after it' if held else '')
          + (f'; {after} not judged as both games\' had struck something by then (under {SHOT_STRUCK_SHARE:g} of the level speed they flew at, or turned {SHOT_TURN_SHARE:g} of it) and lie within {SHOT_END_M:g} m at frame 90' if after else '')
          + (f'; {stillc} whose owner\'s flew over {SHOT_VEL_MIN:g} m/s and the copy\'s not' if stillc else '') + '.')
    for k, (ang, line) in sorted(worst.items(), key=lambda kv: -kv[1][0]):
        print(f'  shot-aim {line}')
    if bad:
        fail.append(f'{bad} copy shot samples off their owner\'s (shot-aim)' + of_actors(f"{names.get(k[0], k[0])} {k[0]}" for k in worst))


def hits_judged(args, snaps, events, names, me_ids, fail):
    """The hits of a Link on the other game's enemies, and the survey's counts of what the fight exercised.

    A blow on a copy is applied in the striker's game, and the life the copy lost goes to the owner as a HIT
    (coop_enemy_hit.c en_hit_phase0, its line "this player took N life from the copy of ..."); the owner takes it from
    its enemy ("another player's hits take N life from ..."). The life check above cannot show a lost or a doubled hit:
    the copy's life is written from its owner's, so both games agree again within 1.5 s either way. So here, per enemy:
    the life all games sent for it against the life its owners took. Less taken is a lost hit (a FAIL), unless the
    enemy died, after which a hit is not applied by design. More taken than sent is an owner's own damage and is not
    judged here. A sent loss with no blow of that player's in the 2 s before (the hit line says so) is listed as a
    likely double: the element sync's burning or freezing of the copy, or the copy's own world (history/PLAN.md, the eighth
    survey's follow-ups). The flinch, ragdoll and death of the copy after the hit are the per-second checks above
    ("ragdoll", "dead", "anim")."""
    sent, taken, dbl, died, hot = defaultdict(int), defaultdict(int), defaultdict(int), set(), defaultdict(int)
    # (a blow sent whole, coop_enemy_hit.c "Blows whole": the striker's line names the enemy and the blow's number, the
    # owner's lines the number when it is added and the life it took)
    whole, added, took = defaultdict(set), set(), defaultdict(int)
    as_number, natively = set(), set()   # (blows taken as their number, blows added to a hit list: both is a blow taken twice)
    test_kill = False
    tagged = defaultdict(list)   # enemy -> [((striker, blow), life)]: numbers sent with a blow sent whole
    nm = {}
    for g, d in enumerate(args):
        striker = me_ids[g] if g < len(me_ids) else None   # (a blow's number is its striker's game's own: keyed with the striker)
        for line in log_lines(d):
            m = HIT_SENT.search(line)
            if m:
                k = m.group(3)
                sent[k] += int(m.group(1)); nm[k] = m.group(2)
                if m.group(4) and m.group(4).startswith(('no blow', 'no contact')):
                    dbl[k] += int(m.group(1))
                # (a number that rides on a blow sent whole: its owner takes it only when that blow never reached its
                # hit list, coop_enemy_hit.c; owed below only then)
                t = WHOLE_TAG.search(m.group(4) or '')
                if t:
                    tagged[k].append(((striker, int(t.group(1))), int(m.group(1))))
                continue
            m = HIT_FALLBACK.search(line)
            if m:
                added.add((int(m.group(1)), int(m.group(2))))   # (a dropped blow whose number was taken: covered)
                as_number.add((int(m.group(1)), int(m.group(2))))
                continue
            if 'is made to lose all its life' in line:   # (TOTK_COOP_EN_TEST_KILL: its 100000 is no player's hit)
                test_kill = True
            m = HIT_TAKEN.search(line)
            if m:
                taken[m.group(3)] += int(m.group(1)); nm[m.group(3)] = m.group(2)
                continue
            m = HIT_DYING.search(line)
            if m:
                died.add(m.group(2))
                continue
            # (a copy's life lost while hot, as its owner's, not sent: coop_enemy_hit.c leaves it to the owner's own
            # element damage. Listed against what the owner took, which this ledger cannot split by cause: a blast or a
            # fire with no kept contact on a burning copy is withheld too, the `k` question narrowed, not closed)
            m = HIT_WHOLE.search(line)
            if m:
                whole[m.group(2)].add((striker, int(m.group(3)))); nm[m.group(2)] = m.group(1)
                continue
            m = HIT_ADDED.search(line)
            if m:
                added.add((int(m.group(1)), int(m.group(2))))
                natively.add((int(m.group(1)), int(m.group(2))))
                continue
            m = HIT_TOOK.search(line)
            if m:
                took[m.group(5)] += int(m.group(3)); nm[m.group(5)] = m.group(4)
                continue
            m = HIT_HOT.search(line)
            if m:
                hot[m.group(2)] += int(m.group(3)); nm[m.group(2)] = m.group(1)
    print('Hits of a Link on the other game\'s enemies (the life a copy lost, sent to its owner, against what its owners took):')
    if not sent:
        print('  none sent')
    for k in sorted(whole):
        lost_b = sorted(b for b in whole[k] if b not in added)
        note = ''
        if lost_b and k in died:
            note = f'; {len(lost_b)} never added, the enemy having died (not judged)'
        elif lost_b:
            fail.append(f'{nm[k]} {k}: {len(lost_b)} of the {len(whole[k])} blows sent whole were never added to it by its owner (a lost hit)')
            note = f'; {len(lost_b)} LOST (blows {[b for _, b in lost_b[:6]]})'
        print(f'  {nm[k]} {k}: {len(whole[k])} blows sent whole, {len(whole[k]) - len(lost_b)} added, {took.get(k, 0)} life taken by its owner{note}')
    for b in sorted(as_number & natively):
        fail.append(f'player {b[0]}\'s blow {b[1]} was both added to a hit list and taken as its number (a hit taken twice)')
        print(f'  player {b[0]}\'s blow {b[1]}: added and also taken as its number: TAKEN TWICE')
    for k in sorted(hot):
        print(f"  {nm[k]} {k}: {hot[k]} life its copies lost while hot as their owner's, not sent (its owner's element damage); its owners took {taken.get(k, 0)} of players' hits")
    for k in sorted(sent):
        # (owed as a number: every number sent, but those of blows the owner added, whose life its own calculator took
        # instead, listed with the blows above; a blow dropped there leaves its number owed, and the owner takes it)
        covered = sum(n for b, n in tagged.get(k, []) if b in natively)   # (added to a hit list: a blow taken as its number is in `taken`)
        lost = sent[k] - covered - taken.get(k, 0)
        note = ''
        if lost > 0 and k in died:
            note = f'; {lost} not taken, the enemy having died (not judged)'
        elif lost > 0:
            fail.append(f'{nm[k]} {k}: {lost} of the {sent[k]} life its copies lost to a Link were never taken from it by its owner (a lost hit)')
            note = f'; {lost} LOST'
        elif lost < 0 and not test_kill:
            # (more taken than sent: a number taken beside its blow, or one taken by two games across a change of owner,
            # coop_enemy_hit.c "A hand-over's life")
            fail.append(f'{nm[k]} {k}: its owners took {-lost} life more than its copies lost to a Link (a hit taken twice)')
            note = f'; {-lost} TAKEN TWICE'
        if dbl[k]:
            note += f"; {dbl[k]} of it sent with no blow of that player's in the 2 s before (the element sync's double or the copy's own world, the written follow-ups)"
        print(f'  {nm[k]} {k}: {sent[k]} sent, {taken.get(k, 0)} taken'
              + (f', {covered} of it by {len([1 for b, _ in tagged[k] if b in natively])} blows sent whole and added' if covered else '') + note)
    # The survey's counts (tools/coop/survey.ps1 asks each family for them, by its names): landed blows of each game's
    # own Link on an enemy in that game, one per swing; blows of an enemy on a Link, in either game; enemies whose death
    # word was valid in both games' records.
    landed = [defaultdict(int), defaultdict(int)]
    for g in (0, 1):
        own, last = (f'L{me_ids[g]}' if me_ids[g] is not None else None), {}
        for e in events[g]:
            if e['w'] != 'h' or e['by'] != own or str(e['a']).startswith(('L', 'a')) or e.get('cls', 0) != 0:
                continue
            k = (e['a'], e['by'], e.get('aid'))
            if k in last and e['t'] - last[k] < 1.0:
                continue
            last[k] = e['t']
            landed[g][names.get(e['a'], e['a'])] += 1
    on_link, last = defaultdict(int), {}
    for g in (0, 1):
        for e in events[g]:
            if e['w'] != 'h' or not str(e['a']).startswith('L') or str(e['by']).startswith(('L', 'a')):
                continue
            k = (g, e['a'], e['by'], e.get('aid'))
            if k in last and e['t'] - last[k] < 1.0:
                continue
            last[k] = e['t']
            on_link[names.get(e['by'], e['by'])] += 1
    dead_in = [set(), set()]
    for g in (0, 1):
        for x in snaps[g]:
            for a in x.get('a', []):
                if (a.get('ds') or 0) & 1:
                    dead_in[g].add(a['id'])
    deaths = defaultdict(int)
    for i in dead_in[0] & dead_in[1]:
        deaths[names.get(i, i)] += 1
    fmt = lambda c: ', '.join(f'{k}={v}' for k, v in sorted(c.items())) or 'none'
    print(f"Survey counts: Link blows landed in their player's own game: A: {fmt(landed[0])}; B: {fmt(landed[1])}")
    print(f'Survey counts: enemy blows on a Link: {fmt(on_link)}')
    print(f'Survey counts: deaths seen in both games: {fmt(deaths)}')


def loop_ends(E, owner_at, shown, stood, names, fail, subj_spells=0):
    """held effects' and trails' ends (the "q" lines) in the two games, each game's end against the other game's: the
    copy's still on STOP_S after its owner's ended, or ended STOP_S while its owner's ran on (STOP_S above). Never
    silent (the lead's review of 28f8c9f19): a record without them says so; one with them where spells of the record's
    subject were judged (subj_spells) but none of its ends was is NOT JUDGED (LOOP_STATE['ends_nj'], exit 2)."""
    LOOP_STATE['ends_nj'] = None
    has_q = [any(e['w'] == 'q' for e in E[g]) for g in (0, 1)]
    noact = LOOP_STATE['q_noact']
    noact_s = f"; ends the hook found no listed actor for: A {noact[0]}, B {noact[1]}" if any(noact) else ''
    if not any(has_q):
        print('  loop ends: not recorded (no q lines: an older build or the record off)')
        return
    if not all(has_q):
        print(f"  loop ends: not judged (only game {'AB'[has_q.index(True)]} recorded them){noact_s}")
        if subj_spells:
            LOOP_STATE['ends_nj'] = f"loop ends: only game {'AB'[has_q.index(True)]} recorded them, so none of the subject's was judged ({subj_spells} of its spells were)"
        return
    by_ev = all(any(e['w'] == 'q' and e.get('ev') for e in E[g]) for g in (0, 1))   # (event numbers recorded: LOOP_KEY's comment)
    spells = [defaultdict(list), defaultdict(list)]   # (actor, system, key) -> [[start t or None, end t or None]], by start
    lines = [defaultdict(list), defaultdict(list)]   # (an older record's) (actor, system, key) -> [(t, 0 an end or 1 a start)]
    for g in (0, 1):
        open_ev = {}
        for e in sorted((e for e in E[g] if e['w'] in 'ytq' and e.get('key')), key=lambda e: e['t']):
            start = e['w'] != 'q'
            if start and not LOOP_KEY.search(e['key']):
                continue
            k3 = (e['a'], e['w'] if start else e.get('of', 'y'), e['key'])
            if not by_ev:
                lines[g][k3].append((e['t'], int(start)))
                continue
            if start:
                if e.get('ev'):   # (else its emit made no event)
                    s = [e['t'], None]
                    spells[g][k3].append(s)
                    open_ev[(k3, e['ev'])] = s
                continue
            s = open_ev.pop((k3, e.get('ev')), None)
            if s is None:
                spells[g][k3].append([None, e['t']])   # (its start before the record, or not numbered)
            else:
                s[1] = e['t']
    def has(g, k3, a, b, kind):   # (an older record's: a line of that kind from a to b)
        v = lines[g].get(k3, [])
        j = bisect.bisect_left(v, (a, -1))
        return j < len(v) and v[j][0] <= b and any(x[1] == kind for x in v[j:bisect.bisect_right(v, (b, 2))])
    def last_start(g, k3, t):   # (an older record's: that game's start of it if its last line at or before t is a start, else None)
        v = lines[g].get(k3, [])
        j = bisect.bisect_right(v, (t, 0)) - 1
        return v[j][0] if j >= 0 and v[j][1] == 1 else None
    def through(g, i, a, b):   # (that game's frame lines list the enemy from a to b with no gap over STOP_GAP_S)
        tss = shown[g].get(i)
        if not tss:
            return False
        j = bisect.bisect_left(tss, a - STOP_GAP_S)
        if j >= len(tss) or tss[j] > a:
            return False
        while j + 1 < len(tss) and tss[j] < b:
            if tss[j + 1] - tss[j] > STOP_GAP_S:
                return False
            j += 1
        return tss[j] >= b
    def own(i, t):
        return owner_at(0, {'a': i, 't': t, 'w': 'q'})
    def stands(a, b):
        return any(x <= b and y >= a for g in (0, 1) for x, y in stood[g])
    res = defaultdict(lambda: [0, 0, None, 0, 0, None])   # (actor, owner, key) -> owner's ends judged, the copy on after; copy's ends judged, ended early (each with the first's time)
    nj = [0, 0]
    lone = [0, 0]   # (each game's spells with no spell of the other game's to pair: shown or not is the presence rule's)
    for k3 in set(spells[0]) | set(spells[1]):
        i = k3[0]
        sp = [spells[0].get(k3, []), spells[1].get(k3, [])]
        cand = []   # (start distance, the spell's place in A's list, in B's)
        starts_b = [(s[0], q) for q, s in enumerate(sp[1]) if s[0] is not None]
        starts_b.sort()
        for p, s in enumerate(sp[0]):
            if s[0] is None:
                continue
            j = bisect.bisect_left(starts_b, (s[0] - SPELL_PAIR_S, -1))
            while j < len(starts_b) and starts_b[j][0] <= s[0] + SPELL_PAIR_S:
                cand.append((abs(starts_b[j][0] - s[0]), p, starts_b[j][1]))
                j += 1
        cand.sort()
        used = [set(), set()]
        for _, p, q in cand:   # (one to one, nearest first)
            if p in used[0] or q in used[1]:
                continue
            used[0].add(p), used[1].add(q)
            pair = (sp[0][p], sp[1][q])
            t0 = min(pair[0][0], pair[1][0])
            ow = own(i, t0)
            if ow is None:
                continue   # (no owner: a Link's, or a second with no line of it, as the presence rule leaves them)
            for side in (0, 1):   # (0: the owner's end against the copy's; 1: the copy's end against the owner's)
                g = ow if side == 0 else 1 - ow
                t, other = pair[g][1], pair[1 - g][1]
                if t is None:
                    continue
                if own(i, t) != ow or own(i, t + STOP_S) != ow:
                    nj[side] += 1
                    continue
                if not through(1 - g, i, pair[1 - g][0], t + STOP_S) or not through(g, i, t, t + STOP_S) or stands(t - STOP_S, t + STOP_S):
                    nj[side] += 1
                    continue
                r = res[(i, ow, k3[2] + ('' if k3[1] == 'y' else ' (sound)'))]
                r[3 * side] += 1
                if other is None or other > t + STOP_S:   # (the other side's spell ran on STOP_S past this end)
                    r[3 * side + 1] += 1
                    if r[3 * side + 2] is None:
                        r[3 * side + 2] = t
        for g in (0, 1):
            lone[g] += sum(1 for p, s in enumerate(sp[g]) if s[0] is not None and p not in used[g])
    # An older record, without event numbers: each end against the other game's ends of that key, actor and system
    # within STOP_S either side, else the other game's was still on (its last line before it a start) and none came by
    # T + STOP_S. An end the same game restarted within STOP_S is not judged. Any end of the other game's within STOP_S
    # matches, one before a restart too: the copy's end of its owner's last spell comes about 0.54 s after the owner's,
    # after the owner's restart (LOOP_KEY's comment), so only an end with none of the other side's near it is a finding.
    for g in ((0, 1) if not by_ev else ()):
        o = 1 - g
        for k3, v in lines[g].items():
            i = k3[0]
            for t, kind in v:
                if kind or has(g, k3, t, t + STOP_S, 1):
                    continue   # (a start, or a restart)
                ow = own(i, t)
                if ow is None:
                    continue   # (no owner: a Link's, or a second with no line of it, as the presence rule leaves them)
                side = 0 if g == ow else 1   # (0: the owner's end against the copy; 1: the copy's end against the owner)
                if own(i, t + STOP_S) != ow:
                    nj[side] += 1
                    continue
                s0 = last_start(o, k3, t)
                ok = has(o, k3, t - STOP_S, t + STOP_S, 0) or s0 is None   # (s0 None: the other game's was off already)
                if not through(o, i, s0 if s0 is not None else t, t + STOP_S) or not through(g, i, t, t + STOP_S) or stands(t - STOP_S, t + STOP_S):
                    nj[side] += 1
                    continue
                r = res[(i, ow, k3[2] + ('' if k3[1] == 'y' else ' (sound)'))]
                r[3 * side] += 1
                if not ok:
                    r[3 * side + 1] += 1
                    if r[3 * side + 2] is None:
                        r[3 * side + 2] = t
    subj_n =sum(r[0] + r[3] for (i, ow, k), r in res.items() if is_subject(names.get(i)))
    if subj_spells and not subj_n:
        LOOP_STATE['ends_nj'] = (f"loop ends: none of the subject's judged, though {subj_spells} of its spells were "
                                 f"({sum(r[0] + r[3] for r in res.values())} of other enemies' judged, {sum(nj)} not judged, the rest unpaired or without an owner)")
    if by_ev:
        print(f"  loop spells (each end with its own start by its event's number; each owner's spell with the copy's started within {SPELL_PAIR_S:g} s of it): "
              f"{sum(len(v) for g in (0, 1) for v in spells[g].values())} in all; with none in the other game to pair: A {lone[0]}, B {lone[1]}")
    print(f"  loop ends (the \"q\" lines), " + (f"each against the other game's end of the same spell within {STOP_S:g} s" if by_ev else
          f"each against the other game's ends of that key within {STOP_S:g} s (a record without event numbers)") + f": the owners' {sum(r[0] for r in res.values())} judged, "
          f"{sum(r[1] for r in res.values())} with the copy still on after; the copies' {sum(r[3] for r in res.values())} judged, "
          f"{sum(r[4] for r in res.values())} while the owner's ran on"
          + (f"; not judged: {nj[0]} of the owners' and {nj[1]} of the copies' (a game did not list the enemy near a Link through it, its owner changed, or a game stood)" if any(nj) else '')
          + ('' if res or any(nj) else '; no paired spell with an owner') + noact_s)
    for (i, ow, k), (n0, b0, t0, n1, b1, t1) in sorted(res.items(), key=lambda x: (-x[1][1] - x[1][4], x[0])):
        if b0:
            fail.append(f"{names.get(i, '?')} {i} (run by {'AB'[ow]}): its copy's {k} still on {STOP_S:g} s after its owner's ended, {b0} of {n0} ends judged (the first at {t0:.2f})")
        if b1:
            fail.append(f"{names.get(i, '?')} {i} (run by {'AB'[ow]}): its copy's {k} ended {STOP_S:g} s or more before its owner's, {b1} of {n1} ends judged (the first at {t1:.2f})")


def given_up(E, e, copies):
    """whether e, a game's own draw or put-away, was undone by that game's own sync within GIVE_S (the same slot's other
    action), that game having become the copy about then (copies: its moments, by the last position line before the log's,
    so up to a second early)"""
    other = {'d': 'p', 'p': 'd'}.get(e['w'])
    return other is not None and not e.get('src') and any(e['t'] - 1.0 <= t <= e['t'] + GIVE_S for t in copies) and any(
        x['w'] == other and x['a'] == e['a'] and x['key'] == e['key'] and x.get('src') == 'sync' and 0 <= x['t'] - e['t'] <= GIVE_S for x in E)


GIVE_S = 0.15


def compare_events(EA, EB, owner, ser, names, fail, me_ids, sl, contacts, stood=((), ()), listed=({}, {}), eq_held=({}, {}),
                   takes=({}, {}), takes_at=({}, {}), chg_by=({}, {}), cnd_by=({}, {}), devon=({}, {})):
    """effects and sounds by key: the owner's against the copy's game; blows between an enemy and a Link"""
    E = [EA, EB]
    shown = [{i: [r[0] for r in s] for i, s in ser[g].items()} for g in (0, 1)]
    # (a draw or put-away about the moment a game's seconds' lines first list the enemy is the actor's own at its load,
    # made by each game for itself when the enemy appears about its Link, and not judged. PLAN step 6.1's west run: a
    # Moblin drew its slot 4 in A when A's Link came, at 41671.5, and in B when B's came, at 41675.8, neither under an
    # action or a replay (src empty), and B's was counted as the copy's extra. Not the first per-frame line: that lists
    # only enemies within 40 m, so it would also take one that walks in and draws, which must be judged)
    at_load = [0]
    at_copy_start = [0]
    before_copy = [0]
    by_view = [0, 0]   # (effects each game makes by its own camera, own_view: the owners' and the copies', not judged)
    in_stand = [0]
    by_ai = [0]
    at_take = [0]
    at_give = [0]

    def owner_at(g, e):
        # Whose the enemy was at the event: the seconds' lines say it by the whole second. But a draw or put-away
        # by the AI's own node outside any action or replay (src empty, "from" the node) is that game's AI running the
        # enemy, which no copy does: that game ran it then, whatever its second's line said. history/PLAN.md step 6.1's second
        # tower run: B took a lookout over at 50841.9 and its own AI put the horn away at 50842.35, while the 50842 line
        # still named A; it was counted as the copy's extra.
        ow = owner.get(e['a'], {}).get(int(e['t']))
        # (in the second of a take-over, the owner by the take-over's moment, not the second's line: the Hinox move tour
        # (step2-refusals worktree, build/moves-giant2): A took p9e17d over at 10927.44 and made Throw_front at 10927.65,
        # which the 10927 line, naming B, counted as A's, a copy's, extra)
        s = int(e['t'])
        tk = sorted((x, h) for h in (0, 1) for x in takes_at[h].get(e['a'][1:], []) if s <= x < s + 1)
        if tk:
            before = [h for x, h in tk if x <= e['t']]
            ow = before[-1] if before else 1 - tk[0][1]
        fr = e.get('from')
        if ow is not None and ow != g and e['w'] in 'dp' and not e.get('src') and fr is not None and int(fr, 16) == NODE_DP:
            if not e.get('by_ai'):
                e['by_ai'] = 1
                by_ai[0] += 1
            return g
        return ow

    def appearing(g, e):
        f = listed[g].get(e['a'])
        if f is not None and e['w'] in 'dp' and -APPEAR_S[0] <= e['t'] - f <= APPEAR_S[1]:
            return True
        # (nor a draw or put-away made inside other code, not the AI's own node nor the sync's replay: a record from
        # 2026-11-19 on says where the call came from. In PLAN step 6.1's cliff run a lookout's owner dropped its horn
        # and the drop put the slot away (a "p" from elsewhere, no Sheathed told); its copy follows a drop by letting go,
        # the sync's, and makes no such call)
        fr = e.get('from')
        if e['w'] in 'dp' and fr is not None and e.get('src') != 'sync' and int(fr, 16) != NODE_DP:
            return True
        # (nor a put-away after which the slot holds nothing in that game's next second's line: the thing left the
        # holder, knocked away or dropped, and a copy follows a drop by letting go, the sync's, with nothing left to put
        # away. In the second cliff run a lookout's owner was smashed mid-alarm (InterruptSmash, a heavy reaction its
        # copy is told as a stop); the smash knocked its horn loose and its own module's ChangeState node, the AI's
        # main+0x25260ac, put slot 5 away 5 ms later)
        if e['w'] == 'p':
            k = int(e['key']) if str(e.get('key', '')).isdigit() else -1
            for t, eq in eq_held[g].get(e['a'], []):
                if t > e['t'] and k >= 0:
                    return t - e['t'] <= DP_GONE_S and k < len(eq) and not eq[k]
        return False

    def became_copy_just(g, e):   # (that game's actor of it became a copy in the second before, by the log's moment)
        k = e['a'][1:]
        return any(0 <= e['t'] - t <= 1.0 for t in COPY_AT[g].get(k, []))

    def copy_start(g, e):
        # (an effect or sound of a copy in its first second after it appeared in that game or became the copy there: the
        # copy starting an action its owner began before the copy existed, through its first AS poll; right, not a gap.
        # pose-pack's read of moves-four1: each extra one per key, the Talus's Unite, the Molduga's Dive, Appear, was that)
        if e['w'] not in 'xsyt':
            return False
        f = listed[g].get(e['a'])
        if f is not None and 0 <= e['t'] - f <= 1.0:
            return True
        if became_copy_just(g, e):
            return True
        ow = owner.get(e['a'], {})
        sec = int(e['t'])
        for s0 in (sec, sec - 1):
            if ow.get(s0) is not None and ow.get(s0) != g and ow.get(s0 - 1) in (None, g) and 0 <= e['t'] - s0 <= 1.0:
                return True
        return False

    def own_at(g, i, t):   # (that game's place of the enemy from its frame lines, within half a second, or None)
        tss = shown[g].get(i)
        if not tss:
            return None
        j = bisect.bisect_left(tss, t)
        k = min((x for x in (j - 1, j) if 0 <= x < len(tss)), key=lambda x: abs(tss[x] - t), default=None)
        return ser[g][i][k][1] if k is not None and abs(tss[k] - t) <= 0.5 else None

    def near(g, i, t):   # the game shows that enemy within 40 m about then
        tss = shown[g].get(i)
        if not tss:
            return False
        j = bisect.bisect_left(tss, t - 0.5)
        return j < len(tss) and tss[j] <= t + 0.5

    def take(pool, t, test):   # the first unused event of the pool at t - 0.3 .. t + MATCH_S that passes test
        for e in pool:
            if not e.get('used') and t - 0.3 <= e['t'] <= t + MATCH_S and test(e):
                e['used'] = 1
                return e
        return None
    def judge(kinds, what):   # the owner's events of these kinds against the copy's game; returns {kind: [made, found]}
        def tagk(e):   # (an event's key as listed: with its kind where the kinds share keys, "d5" a draw of slot 5)
            return e['w'] + e['key'] if kinds == 'dp' else e['key']
        by_kind = defaultdict(lambda: [0, 0])
        fx = defaultdict(lambda: [0, 0, 0, 0, [], []])   # (id, owner game) -> made, found, copy's, extra, missing keys, extra keys
        far_fx = defaultdict(int)   # (id, owner game) -> the owner's left out by the reach rule
        # (effects and sounds are judged by count: per enemy and key, the owner's against its copy's over the run, and the
        # time pairing only places the ones a count leaves over. A copy starts its owner's at the pose stream's delay, give
        # or take its own AS's frame, so a time window drops some it did make: moblin-builder's check of the moves-b tours against
        # the raw emit counts, Horablin Dig 48 and 48, Lizalfos Vo_Jump 78 and 85, each listed as made in one game only)
        cnt = defaultdict(lambda: [0, 0, [], [], [], []])   # (id, owner game, key) -> owner's, copy's, owner's unpaired times, copy's unpaired times, owner's times, copy's times
        for g in (0, 1):
            for e in E[g]:
                if e['w'] not in kinds:
                    continue
                i = e['a']
                ow = owner_at(g, e)
                if ow is None:
                    continue
                if kinds in ('xs', 'yt') and own_view(e.get('key')):   # (each game's own view: not judged, OWN_VIEW)
                    by_view[g != ow] += 1
                    continue
                o = 1 - ow
                # (an owner's draw or put-away while the copy's game stood, in a menu or a load: its copy's action could
                # not run then, and when that game ran again its owner had gone on (PLAN step 6.1's tower run: each
                # missed draw and put-away fell in the stand of the pause that had just made that game the copy's; the
                # copy's graph ran 0 times in those seconds). Left out and counted, as a copy's arming is then)
                # (only a miss is excused so: one the copy made all the same is judged as any)
                # (an owner's effect or sound started while the copy's game stood: the copy's units ran no calc then, and its
                # own start of the same came only when its world ran again; research R76 round 2: the Gloom swarm's
                # MiasmaArea, started in A 2.56 s after B's, A's world standing 2.49 s in its scripted menu. Its late start,
                # within half a second of the stand's end, is that one and is not counted as the copy's extra)
                if g == ow and e['w'] in 'xs' and near(o, i, e['t']):
                    st = next(((a, b) for a, b in stood[o] if a - 0.3 <= e['t'] <= b + MATCH_S), None)
                    if st:
                        late = next((x for x in E[o] if not x.get('used') and x['w'] == e['w'] and x['a'] == i and x['key'] == e['key']
                                     and e['t'] - 0.3 <= x['t'] <= st[1] + 0.5), None)
                        if late:
                            late['used'] = late['load'] = 1
                        in_stand[0] += 1
                        e['used'] = 1
                        continue
                # (and an effect or sound made by any path while the copy's game stood: a copy makes no animation event
                # there, its AS not updated. The Bokoblin move tour (step2-refusals worktree, build/moves-bokoblin1):
                # every one of the 24 owner-only jump and v_noise, and the Vo_HornAttack_Pre_02, pawing and
                # Moriblin_Catch at 7638, fell in A's menu stands 7578.4 to 7582.4 and 7636.9 to 7640.0)
                # (the copy's same event made when its world ran again, within half a second of the stand's end, is
                # that one made late: its first AS update after the stand runs the triggers the clip passed in it. The
                # Hinox move tour (build/moves-giant2): A made the throw's Throw_front, Throw_rear, PreThrowStone and
                # Vo_PreSmall at 10927.65 to 10927.96 in B's menu stand, B's copy all four at 10929.19 as it ended)
                st = next(((a, b) for a, b in stood[o] if a - 0.3 <= e['t'] <= b + MATCH_S), None) if g == ow and e['w'] in 'dpyt' and near(o, i, e['t']) else None
                if st and not any(not x.get('used') and x['w'] == e['w'] and x['a'] == i and x['key'] == e['key'] and e['t'] - 0.3 <= x['t'] <= e['t'] + MATCH_S for x in E[o]):
                    late = next((x for x in E[o] if not x.get('used') and x['w'] == e['w'] and x['a'] == i and x['key'] == e['key']
                                 and e['t'] <= x['t'] <= st[1] + 0.5), None)
                    if late:
                        late['used'] = late['load'] = 1
                    in_stand[0] += 1
                    e['used'] = 1
                    continue
                # (a put-away by the AI's node in the second after this game took the enemy over, that the copy did not
                # make: the new owner's graph starting, which puts away a slot already away. history/PLAN.md step 6.1's cliff run
                # at the defaults: A took the lookout pb62de over at 52148.46 and its AI put slot 5 away twice, at
                # 52149.13 and 52149.14, the horn shown in both games before and after; B, the copy, made none)
                if g == ow and e['w'] == 'p' and any(0 <= e['t'] - x <= TAKE_S for x in takes[g].get(i[1:], [])) \
                        and not any(not x.get('used') and x['w'] == 'p' and x['a'] == i and x['key'] == e['key'] and e['t'] - 0.3 <= x['t'] <= e['t'] + MATCH_S for x in E[o]):
                    at_take[0] += 1
                    e['used'] = 1
                    continue
                # (a draw or put-away by a game's own AI in the last moment before it heard the other game's claim, which its
                # own sync undid at once as the copy it then was: nothing for the other game to make. build/pose1130/Lynel: B
                # claimed, A put the bow away at 68332.579, heard it at 68332.591 and drew the bow again at 68332.612)
                if g == ow and given_up(E[g], e, COPY_AT[g].get(i[1:], []))                         and not any(not x.get('used') and x['w'] == e['w'] and x['a'] == i and x['key'] == e['key'] and e['t'] - 0.3 <= x['t'] <= e['t'] + MATCH_S for x in E[o]):
                    at_give[0] += 1
                    e['used'] = e['load'] = 1   # ("load": not counted as one the copy made, below)
                    continue
                # (an owner's effect or sound from before the copy's first frame in the other game: no copy there yet to
                # start it. The survey's Sandworm run: B's Molduga played 'BombNotEat' twice at 61831.84, A's copy
                # appeared at 61831.96, just after A's put; near() takes half a second either side)
                tss = shown[o].get(i)
                if g == ow and e['w'] in 'xsyt' and tss and e['t'] < tss[0]:
                    before_copy[0] += 1
                    e['used'] = e['load'] = 1   # ("load": not counted as one the copy made, below)
                    continue
                if g == ow and near(o, i, e['t']) and appearing(g, e):
                    # (left out, and so is the copy's game's event it matches, which is then not the copy's extra)
                    at_load[0] += 1
                    e['used'] = 1
                    m = take([x for x in E[o] if x['w'] == e['w'] and x['a'] == i], e['t'], lambda x: x['key'] == e['key'])
                    if m:
                        m['load'] = 1
                    continue
                if g == ow and e['w'] in 'xsyt' and became_copy_just(g, e):   # (made as a copy: the owner map is by the whole second)
                    at_copy_start[0] += 1
                    e['used'] = 1
                    continue
                if g == ow and kinds in ('xs', 'yt') and near(o, i, e['t']) and reach(what[1], o, own_at(ow, i, e['t']), e['t'], names.get(i)):
                    far_fx[(i, ow)] += 1   # (the reach rule: its maker beyond MISS_NEAR of the copy's game's own Link; not judged)
                    continue
                if g == ow and near(o, i, e['t']):
                    fx[(i, ow)][0] += 1
                    by_kind[e['w']][0] += 1
                    c = cnt[(i, ow, tagk(e))]
                    c[0] += 1
                    c[4].append(e['t'])
                    pool = [x for x in E[o] if x['w'] == e['w'] and x['a'] == i]
                    mt = take(pool, e['t'], lambda x: x['key'] == e['key'])
                    if mt:
                        c[5].append(mt['t'])
                        e['found'] = 1
                        fx[(i, ow)][1] += 1
                        by_kind[e['w']][1] += 1
                        c[1] += 1
                    else:
                        c[2].append(e['t'])
                        if not (kinds == 'yt' and census_common(e['key'])):
                            fx[(i, ow)][4].append(tagk(e))
        for g in (0, 1):   # the copy's game: what it made that the owner had not
            for e in E[g]:
                if e['w'] not in kinds or e.get('used') or (kinds in ('xs', 'yt') and own_view(e.get('key'))):
                    continue
                ow = owner_at(g, e)
                # (only where this game shows the copy within 40 m, as the owner's are judged: one farther off is not
                # judged either way; it was counted as extra before 2026-11-18, which no record had shown)
                if ow is None or ow == g or not near(g, e['a'], e['t']):
                    continue
                # (nor while its owner stood beyond MISS_NEAR of this game's own Link: the reach rule leaves the owner's
                # events then out, and the copy's are not counted against them as its own)
                if kinds in ('xs', 'yt') and beyond_reach(g, own_at(ow, e['a'], e['t']), e['t']):
                    REACH['copy'][what[1]] = REACH['copy'].get(what[1], 0) + 1
                    continue
                if appearing(g, e):
                    at_load[0] += 1
                    continue
                # (nor one made while its owner's game stood, which made none then, the copy running on at its owner's
                # last pace; nor one in the copy's own game's stand or in the half second after it, its first AS update
                # after the stand running the triggers the clip passed there. The Hinox move tour (build/moves-giant2): B
                # owned p9e17d and stood in its menu from 10926.6; A's copy stepped at 10926.90, and B, a copy by then,
                # made that step at 10929.32 as its stand ended. Left out and counted with the owner's in the stands)
                if e['w'] in 'yt' and (any(a <= e['t'] <= b for a, b in stood[ow]) or any(a <= e['t'] <= b + 0.5 for a, b in stood[g])):
                    in_stand[0] += 1
                    continue
                if copy_start(g, e):
                    at_copy_start[0] += 1
                    continue
                # (not one its owner made in the window, judged or not: an owner's event left out above, at the edge of the
                # copy's game's 40 m or its stand, left its copy's match to be counted as made by the copy alone. The
                # survey gate's Talus record (batch 3): each of its 14 AttackHit_Left starts in either game had the other
                # game's within 14 to 35 ms, and the two "extra" were those at B's stand, 2167.66 and 2167.69)
                ox = next((x for x in E[ow] if not x.get('found') and not x.get('paired') and x['w'] == e['w'] and x['a'] == e['a'] and x['key'] == e['key']
                           and e['t'] - MATCH_S <= x['t'] <= e['t'] + 0.3), None)   # (one owner's event for one copy's: a second start is still extra)
                c = cnt[(e['a'], ow, tagk(e))]
                c[1] += 1
                c[5].append(e['t'])
                if ox:
                    ox['paired'] = 1
                    continue
                c[3].append(e['t'])
                fx[(e['a'], ow)][2] += 1
                fx[(e['a'], ow)][3] += 1
                fx[(e['a'], ow)][5].append(tagk(e))
        for g in (0, 1):
            for e in E[g]:
                if e['w'] in kinds and e.get('used') and not e.get('load') and not appearing(g, e):
                    ow = owner_at(g, e)
                    if ow is not None:
                        fx[(e['a'], ow)][2] += 1
        if kinds in ('xs', 'yt'):   # (by count: a key whose two counts are within FX_COUNT_TOL is made in both; the rest
            # are listed by how many one game made over the other, the first unpaired time placing them)
            for v in fx.values():
                v[1], v[3], v[4], v[5] = 0, 0, [], []
            places = {}
            never = defaultdict(list)   # (enemy, owner) -> [keys its owner made that its copy's game never did]
            loops = []   # (enemy, owner, key, spells, spells not shown, the first not shown)
            for (i, ow, k), (n_own, n_cp, t_own, t_cp, *_) in cnt.items():
                v = fx[(i, ow)]
                d = n_own - n_cp
                ok = fx_count_ok(n_own, n_cp)
                if n_own > 0 and n_cp == 0 and not census_common(k):
                    never[(i, ow)].append(f'{k} {n_own}')
                v[1] += n_own if ok else min(n_own, n_cp)
                v[3] += 0 if ok else max(0, -d)
                common = kinds == 'yt' and census_common(k)
                if common:
                    kc = CENSUS_KEYCNT[k]
                    kc[0] += n_own
                    kc[1] += n_own if ok else min(n_own, n_cp)
                    kc[2] += 0 if ok else max(0, -d)
                    if not ok and d > 0:
                        kc[3].add(i)
                if ok or common:
                    continue
                (v[4] if d > 0 else v[5]).extend([k] * abs(d))
                ts = t_own if d > 0 else t_cp
                if ts:
                    places[(i, ow, k)] = min(ts)
            FX_PLACES.update(places)
            if kinds == 'yt':
                # (from the raw events, not the count's: an owner's start of the key on its enemy in the game that ran
                # it, against every start of it on that enemy in the other game, whatever the count left out there (a
                # copy's start taken as at its load, its stand or its first frame as a copy still shows the loop). A
                # window is judged where the copy's game showed that enemy near a Link at its first start and after its
                # last (near()), and neither game stood in it; the rest are counted, never passed)
                lk_own, lk_cp = defaultdict(list), defaultdict(list)
                for g in (0, 1):
                    for e in E[g]:
                        if e['w'] not in 'yt' or not LOOP_KEY.search(e.get('key') or ''):
                            continue
                        ow = owner_at(g, e)
                        if ow is None:
                            continue
                        (lk_own if ow == g else lk_cp)[(e['a'], ow, e['key'])].append(e['t'])
                for (i, ow, k), own_t in lk_own.items():
                    own_t.sort()
                    cp_t = sorted(lk_cp.get((i, ow, k), []))
                    spells = [[own_t[0], own_t[0]]]
                    for t in own_t[1:]:
                        if t - spells[-1][1] <= LOOP_GAP_S and t - spells[-1][0] <= LOOP_WIN_S:
                            spells[-1][1] = t
                        else:
                            spells.append([t, t])
                    o = 1 - ow
                    def stands(a, b):
                        return any(x <= b + MATCH_S and y >= a - LOOP_SLACK_S for x, y in list(stood[o]) + list(stood[ow]))
                    judged = [sp for sp in spells if near(o, i, sp[0]) and near(o, i, sp[1] + MATCH_S) and not stands(sp[0], sp[1])]
                    unshown = [sp for sp in judged if not any(sp[0] - LOOP_SLACK_S <= t <= sp[1] + MATCH_S for t in cp_t)]
                    loops.append((i, ow, k, len(judged), len(unshown), unshown[0][0] if unshown else None, len(spells) - len(judged)))
                if loops:
                    sh = sum(x[3] - x[4] for x in loops)
                    nj = sum(x[6] for x in loops)
                    LOOP_STATE['spells'] += sum(x[3] for x in loops) + nj
                    LOOP_STATE['judged'] += sum(x[3] for x in loops)
                    print(f"  held effects and trails (a key ending Loop or holding Track), by presence in windows of up to {LOOP_WIN_S:g} s: "
                          f"{sum(x[3] for x in loops)} of {sum(x[3] for x in loops) + nj} spells of their owners' judged, {sh} shown in the copy's game too"
                          + (f"; {nj} not judged (the copy's game did not show that enemy near a Link through the spell, or a game stood)" if nj else ''))
                for i, ow, k, n, u, t0, nj in sorted(loops, key=lambda x: (-x[4], -x[6])):
                    if not u and not nj:
                        continue
                    print(f"    {names.get(i, '?')} {i} (run by {'AB'[ow]}): {k}: {n} of {n + nj} spells judged"
                          + (f", {u} not shown on the copy, the first from {t0:.2f}" if u else '') + ('; NOT JUDGED for this key' if not n else ''))
                    if not n:
                        # (a key none of whose spells was judged makes the run NOT JUDGED, as a stand-in not judged
                        # does: else one key judged once passed a run whose other key had 40 spells and none judged)
                        LOOP_STATE['nj_keys'].append(f"{k} of {names.get(i, '?')} {i} (run by {'AB'[ow]}), {nj} spells, none judged (the copy's game did not show that enemy near a Link through the spell, or a game stood)")
                    if u:
                        fail.append(f"{names.get(i, '?')} {i} (run by {'AB'[ow]}): its owner's {k} not shown on the copy in {u} of {n} spells judged (the first from {t0:.2f})")
                loop_ends(E, owner_at, shown, stood, names, fail, sum(x[3] for x in loops if is_subject(names.get(x[0]))))
            for (i, ow), ks in sorted(never.items()):
                fail.append(f"{names.get(i, '?')} {i} (run by {'AB'[ow]}): {what[1]} its owner made and the copy's game never did: {', '.join(sorted(ks)[:8])}")
        for (i, ow), (made, found, copys, extra, miss, ext) in fx.items():
            if (miss or ext) and kinds in ('xs', 'yt'):
                CENSUS_FX.append((i, names.get(i, '?'), ow, 'effects by key' if kinds == 'xs' else 'effects made', list(miss), list(ext)))
        if not fx and not far_fx:
            print(f'  none (no enemy near both Links {what[2]})')
        for (i, ow), nf in sorted(far_fx.items()):
            if (i, ow) not in fx:
                print(f"  {names.get(i, '?')} {i} (run by {'AB'[ow]}): {nf} by the owner, all while it stood beyond {MISS_NEAR:.0f} m of the copy's game's own Link: not judged")
        for (i, ow), (made, found, copys, extra, miss, ext) in sorted(fx.items()):
            tag = f"{names.get(i, '?')} {i} (run by {'AB'[ow]})"
            if far_fx.get((i, ow)):
                print(f"  {tag}: {far_fx[(i, ow)]} more by the owner while it stood beyond {MISS_NEAR:.0f} m of the copy's game's own Link, not judged")
            fr = found / made if made else None
            xr = extra / copys if copys else None
            print(f"  {tag}: {made} by the owner, {found} in the copy's game too" + (" (by count, per key)" if kinds in ('xs', 'yt') else '') +
                  (f"; {extra} of the copy's {copys} the owner had not" if copys else '') +
                  (f"; missing {sorted(set(miss))[:6]}" if miss else '') + (f"; extra {sorted(set(ext))[:6]}" if ext else '') +
                  (f" ({what[3]})" if what[3] else ''))
            if made and fr < TARGET['fx_found']:
                fail.append(f"{tag}: {what[1]} found in the copy's game {fr * 100:.0f} % (under {TARGET['fx_found'] * 100:.0f} %)")
            if copys and xr > TARGET['fx_extra']:
                fail.append(f"{tag}: {what[1]} the owner had not {xr * 100:.0f} % (over {TARGET['fx_extra'] * 100:.0f} %)")

        return by_kind

    print('Effects and sounds started by key (the owner\'s against the copy\'s game):')
    judge('xs', ('', 'effects by key', 'started one by key', ''))
    # (every effect and sound made on an enemy's user, by any path: AI nodes, the user's own triggers, components, the
    # sync's replay; a record from 2026-11-22 on, main+0x340b94. What is drawn: a Molduga's dust, a Chuchu's ice, an Ice
    # Lizalfos's horn trail are the user's own triggers, which "x" never saw)
    if any(e['w'] in 'yt' for E in (EA, EB) for e in E):
        print("Effects and sounds made, by any path (the owner's against the copy's game; key: the effect's name):")
        judge('yt', ('', 'effects made', 'made one', ''))
    if sum(by_view):
        print(f"  left out: {by_view[0]} by owners and {by_view[1]} by copies made by each game's own camera ({OWN_VIEW.pattern}: "
              f"a trigger on the distance to that game's camera, not its owner's steps)")
    if before_copy[0]:
        print(f"  left out: {before_copy[0]} by an owner before its copy's first frame in the other game (no copy there yet)")
    if at_copy_start[0]:
        print(f"  at a copy's start: {at_copy_start[0]} made by a copy in its first second after it appeared or became the copy "
              f"(an action its owner began before, started by the copy's first AS poll: not a gap)")
    # (draws and put-aways of what a slot holds, main+0x4f59ec modes 1 and 2: keyed by the slot; the copy's own action
    # makes them for the action layer's names, the sync's replay for others; history/PLAN.md step 5 item 8)
    print('Draws and put-aways of what a slot holds (the owner\'s against the copy\'s game; key: the slot):')
    dp = judge('dp', ('', 'draws and put-aways', 'drew or put away', 'd a draw, p a put-away, of that slot'))
    print(f"  judged: {dp['d'][0]} draws and {dp['p'][0]} put-aways by an owner, {dp['d'][1]} and {dp['p'][1]} in the copy's game too"
          f"; {at_load[0]} left out, made at the enemy's load in that game (from {APPEAR_S[0]} s before to {APPEAR_S[1]} s after"
          f" its first second's line there) or by other code than the AI's node (\"from\" not main+{NODE_DP:#x}), or a put-away whose slot then held nothing; {in_stand[0]} while the copy's game stood"
          f"; {by_ai[0]} by a game's own AI in a second its line gave the other game (a take-over in that second), judged as that game's"
          f"; {at_take[0]} put-aways by a new owner within {TAKE_S} s of its take-over that the copy did not make (its graph starting)"
          f"; {at_give[0]} by an owner about to hear the other game's claim, undone by its own sync within {GIVE_S} s")

    # An enemy's blow on a Link is decided in that Link's own game (from what it shows; a stand-in takes no enemy
    # contact), so it is in one game only by design: there it must come while the enemy's owner had an attack armed
    # (within 0.4 s before to 0.1 s after), or the blow is one the owner never made. A Link's blow on an enemy counts
    # in its player's own game alone (coop_contact.c contacts_filter takes every stand-in's contact on an enemy out,
    # owner's or copy's): it is listed there with its outcome, and the other game's stand-in contact as information.
    print('Blows of an enemy on a Link (each in a moment its owner had an attack armed); blows of a Link on an enemy '
          '(judged in its player\'s own game, where it counts):')
    blows = [[], []]
    for g in (0, 1):   # (one blow per swing: a contact seen in more than one hit update is one blow; a pair named by an
        last = {}      # address, this game's alone, cannot be matched)
        for e in E[g]:
            if e['w'] != 'h' or e['a'].startswith('a') or e['by'].startswith('a'):
                continue
            k = (e['a'], e['by'], e['aid'])
            if k in last and e['t'] - last[k] < 1.0:
                continue
            last[k] = e['t']
            blows[g].append(e)
    cls_name = {0: 'hit', 1: 'guarded', 3: 'guarded in time', 4: 'avoided'}

    def contact_of(g, e):   # that game's log line of the blow: same attack id, the same enemy first, nearest in time
        best = None
        for c in contacts[g]:
            if e['aid'] and c['aid'] != e['aid']:
                continue
            lo, hi = c['t0'], c['t1']
            if lo is None and hi is None:
                continue
            gap = max((lo if lo is not None else hi) - e['t'], e['t'] - (hi if hi is not None else lo), 0.0)
            rank = (c['key'] != e['by'][1:], gap)
            if gap <= 2.0 and (best is None or rank < best[0]):
                best = (rank, c)
        return best[1] if best else None

    # A shot (an arrow, a thrown thing) needs no armed attack: its blows are counted, not held against the owner's
    # arming. The record says so since 2026-11-18 ("shot", coop_check.c coop_check_hits); for an older record the
    # same game's contact line nearest in time says what struck (contact_lines).
    phantom, backed, unjudged, shots, stood_out, thrown = [], 0, 0, [], [], []
    elem_on, elem_off, elem_unj = 0, [], 0   # (element touches: a copy's fire, ice or electric touch on a Link, judged by its owner's Condition bits)
    dev_on, dev_off, dev_unj = 0, [], 0   # (and those of a device in its hand, judged by its owner's device)

    lifts_known = all(any(r[7] is not None for rows in ser[gg].values() for r in rows[:1]) for gg in (0, 1))
    def thrower_of(e, c):
        # A blow by a body an enemy threw (a Moblin's thrown Bokoblin): the striking object is an enemy's body, not the
        # attacker the contact names, and the contact's byte +0x92 is 0, the value of every thrown thing in the records
        # (rocks, arrows, bombs, fire fruit), where every armed body blow reads 3. The body is in flight or just down,
        # not attacking: its blow is the thrower's, and the lift and throw are the thrower's family's to sync (history/PLAN.md
        # step 6.1's plateau run, the Moblin step). From the record ("nam", "b92", since 2026-11-19) or its log line.
        # (a record that has "b92" decides alone: an empty "nam" there is no thrower. The survey's Golem run: a Talus's
        # blow on B's Link read b92 0 and nam "", and its contact line named no attacker ("-") and the Talus's own body
        # as the striking object, so the log's test below took the Talus for a body it had thrown itself)
        # (a record whose frame lines carry the bodies' Liftable state, since history/PLAN.md step 6.2's survey 6 round: a body
        # is taken as thrown only if it was in the thrown state, 6, in either game within 3 s before its blow. Survey 5's
        # Zombie_Boss run: an electric Chuchu, a placed enemy never lifted, struck B's Link 48 times with its own body,
        # +0x92 at 0, the contacts naming the Zombie_Boss_Junior, whose bullet had struck that Link 50 ms before)
        if lifts_known:
            thrown_then = False
            for gg in (0, 1):
                rows = ser[gg].get(e['by'], [])
                j = bisect.bisect_left(rows, (e['t'] - 3.0,))
                for r in rows[j:]:
                    if r[0] > e['t'] + 0.1:
                        break
                    if r[7] is not None and (r[7] & 0x7f) == 6:
                        thrown_then = True
                        break
            if not thrown_then:
                return None
        if e.get('b92') is not None:
            return e['nam'] if e['b92'] == 0 and e.get('nam') else None
        if c and c.get('b92') == 0 and c['what'].startswith('Enemy_') and c['what'] != c['att']:
            for k in ('p' + c['key'], 'r' + c['key']):
                if k in names:
                    return k
            return c['att'] + ' ' + c['key']
        return None
    def blow_owner(en, t):
        # Whose the enemy was at the blow: the seconds' lines say it by the whole second, but a take-over logged in
        # that second before the blow makes the game that took it the owner from then on. PLAN step 6.2's west run:
        # B took the Junior pda1f2702dce2bc55 over at 55648.003 (its log) and its own enemy struck B's Link at
        # 55648.81, B's contact line saying "this game decides for it"; A's 55648 line, written at 55648.005 before
        # A offered it, still named A, and the blow was counted as a copy's with its owner unarmed.
        ow, best = owner.get(en, {}).get(int(t)), None
        for gg in (0, 1):
            for x in takes_at[gg].get(en[1:], []):
                if int(x) == int(t) and x <= t and (best is None or x > best[0]):
                    best = (x, gg)
        return best[1] if best else ow
    for g in (0, 1):
        for e in blows[g]:
            if not e['a'].startswith('L'):
                continue
            c = contact_of(g, e)
            shot, src = e.get('shot'), 'record'
            if shot is None:
                shot, src = (c['shot'], 'log') if c else (False, None)
            if shot:
                shots.append((g, e, c['what'] if c else '?', src))
                continue
            en, ow = e['by'], blow_owner(e['by'], e['t'])
            thr = thrower_of(e, c)
            if thr and ow is not None and ow != g:
                thrown.append((g, e, ow, thr))
                continue
            if ow is None or ow == g:
                # (in the owner's own game the blow is the enemy's own: nothing to hold it against; and not every blow
                # is armed by main+0x1bf20cc, measured 2026-11-17: some of an owner's own blows came with none armed)
                unjudged += ow is None
                continue
            # (a copy's swing on a clip that ran through its own game's stand, a menu or a load: its events came late
            # by about how long that game stood, facts/enemies.md 5.3, so its blow may land after its owner's ended.
            # In the third step 4a run game B's arrow strip stood its world 2 s; a Bokoblin Junior copy's swing begun
            # then armed 1 s after its owner's and struck B's Link. Judged too since 2026-11-30 (history/PLAN.md O16): a blow of
            # such a clip while its owner had an attack armed, as any blow, is right; one its owner's attack was over for
            # landed late, and fails. Left out only where its owner's frames do not say)
            # (not a fire, ice or electric touch, which no arming makes: its own rule below judges it, stand or none. A Keese's
            # in build/night-moves/Keese_D, 1,393 of them)
            if e.get('ty') not in (10, 11, 12) and through_stand(ser[g].get(en, []), stood[g], e['t']):
                stood_out.append((g, e, ow, stood_late(ser[ow].get(en, []), e['t'])))
                continue
            # (a fire, ice or electric touch, entry kind 10 to 12 (the record's "ty", since 2026-11-21): an attack the
            # enemy's Condition component arms while a slot's state bit for that element is on (research R68). Judged
            # by its owner's bits for that element in that second or the next to it (the record's "cnd", since
            # 2026-11-21): a touch while the owner had them off in all three is one its owner never made. Unjudged
            # with no "cnd" (older records, or an enemy without Condition slots))
            # (a touch by a Zonai device the enemy holds, a captain construct's flamethrower fused to its weapon: the
            # device's own flame, which no Condition slot arms. The tour of 2026-12-18 at the Chuchu place: a Dark
            # captain's flamethrower burned B's Link four times, its contact naming SpObj_FlameThrower_A_01 held by it, while no
            # burn condition of the captain was ever logged in either game; B's own captain burned it so too when B ran it. Judged
            # by its owner's device (coop_enemy_copy.c "A captain's device", the owner's "its device" lines): on at the touch
            # or within DEVON_LAG_S before it. The record's "held" (since 2026-12-18) says the striking object was in the
            # enemy's hand; an older record's log contact line, a SpObj_ held by something, says it for the 60 lines it has.
            # A held thing of an enemy that has no device lines, a weapon, is judged by the Condition bits below as before)
            held = e.get('held')
            if held is None and c and c.get('holder') not in (None, 'nothing'):
                held = 1 if c['what'].startswith('SpObj_') else None
            tl = devon[ow].get(e['by'][1:], []) if held else []
            if e.get('ty') in (10, 11, 12) and tl:
                st = [x for x in tl if x[0] <= e['t']]
                before = [x for x in st if x[0] <= e['t'] - DEVON_LAG_S]   # (its state DEVON_LAG_S before the touch, and every change since)
                if not st:
                    dev_unj += 1   # (before its owner's first line: its state then not known)
                elif (before and before[-1][1]) or any(x[1] for x in st if x[0] > e['t'] - DEVON_LAG_S):
                    dev_on += 1
                else:
                    dev_off.append((g, e, ow, e['t'] - st[-1][0]))
                continue
            if e.get('ty') in (10, 11, 12):
                bit, ts = {10: 1, 11: 2, 12: 4}[e['ty']], int(e['t'])
                vals = [v for v in (cnd_by[ow].get((e['by'], t)) for t in (ts - 1, ts, ts + 1)) if v]
                if not vals:
                    elem_unj += 1
                elif any(v >> (3 * i) & bit for v in vals for i in range(v >> 24 & 15)):
                    elem_on += 1
                else:
                    elem_off.append((g, e, ow))
                continue
            s_ = ser[ow].get(en, [])
            tss = [r[0] for r in s_]
            j0, j1 = bisect.bisect_left(tss, e['t'] - 0.4), bisect.bisect_right(tss, e['t'] + 0.1)
            if j0 >= j1 or s_[j0][5] is None:
                unjudged += 1   # (the owner's game has no frames of it then, or no arm record)
            elif any(s_[j][5] for j in range(j0, j1)):
                backed += 1
            else:
                phantom.append((g, e, ow))
    print(f"  enemy (a copy) on a Link: {backed} while its owner had an attack armed, {len(phantom)} with none armed there, "
          f'{unjudged} not judged (no owner then)'
          + (f', {len(stood_out)} by a copy\'s clip that ran through its own game\'s stand ({sum(x[3] == 0 for x in stood_out)} with its owner\'s attack armed, '
             f'{sum(bool(x[3]) for x in stood_out)} late, {sum(x[3] is None for x in stood_out)} its owner\'s frames do not say)' if stood_out else '')
          + '; blows in the owner\'s own game are not judged')
    for g, e, ow in phantom[:12]:
        print(f"    in {'AB'[g]} at {e['t']:.1f}: {names.get(e['by'], e['by'])} {e['by']} -> {e['a']}, "
              f"{cls_name.get(e['cls'], e['cls'])}; its owner ({'AB'[ow]}) had no attack armed")
    if elem_on or elem_off or elem_unj:
        print(f"  element touches of a copy on a Link (fire, ice or electric): {elem_on} while its owner's Condition bit for "
              f"it was on, {len(elem_off)} while it was off, {elem_unj} not judged (no owner's bits then)")
    for g, e, ow in elem_off[:12]:
        print(f"    in {'AB'[g]} at {e['t']:.1f}: {names.get(e['by'], e['by'])} {e['by']} -> {e['a']}, type {e['ty']}; "
              f"its owner ({'AB'[ow]}) had that element's Condition bit off")
    if elem_off:
        fail.append(f'{len(elem_off)} element touches of a copy on a Link while its owner had that element\'s Condition bit off')
    if dev_on or dev_off or dev_unj:
        print(f"  element touches of a device in a copy's hand on a Link (a captain's fused flamethrower): {dev_on} while its owner's "
              f"device was on (or within {DEVON_LAG_S} s before), {len(dev_off)} while it was off, {dev_unj} not judged (no owner's device line)")
    for g, e, ow, since in dev_off[:12]:
        print(f"    in {'AB'[g]} at {e['t']:.1f}: {names.get(e['by'], e['by'])} {e['by']} -> {e['a']}, type {e['ty']}; "
              f"its owner's ({'AB'[ow]}) device off {since:.1f} s before")
    if dev_off:
        fail.append(f"{len(dev_off)} element touches of a device in a copy's hand on a Link while its owner's device was off")
    for g, e, ow, late in stood_out[:12]:
        print(f"    in {'AB'[g]} at {e['t']:.1f}: {names.get(e['by'], e['by'])} {e['by']} -> {e['a']}, "
              f"{cls_name.get(e['cls'], e['cls'])}; its clip began before game {'AB'[g]} stood (its owner {'AB'[ow]}): "
              + ("its owner's frames do not say" if late is None else 'its owner had an attack armed' if not late else f"{late:.2f} s after its owner's attack ended"))
    n_late = [x for x in stood_out if x[3]]
    if n_late:
        fail.append(f"{len(n_late)} blows of a copy on a Link landed after its owner's attack had ended, its clip having run through its game's stand (up to {max(x[3] for x in n_late):.2f} s)")
    # (every shot on a Link in either game: a copy's, and an enemy's in the game that runs it)
    nlog = sum(1 for x in shots if x[3] == 'log')
    whose = [owner.get(e['by'], {}).get(int(e['t'])) for g, e, _, _ in shots]
    ncopy = sum(1 for (g, _, _, _), ow in zip(shots, whose) if ow is not None and ow != g)
    nown = sum(1 for (g, _, _, _), ow in zip(shots, whose) if ow == g)
    print(f"  shots on a Link: {len(shots)} ({ncopy} by a copy, {nown} by an enemy that game runs, "
          f"{len(shots) - ncopy - nown} with no owner then; an arrow or a thrown thing, not judged against arming"
          + (f"; {nlog} told by the log's contact line, the record being older" if nlog else '') + ')')
    for (g, e, what, src), ow in list(zip(shots, whose))[:12]:
        print(f"    in {'AB'[g]} at {e['t']:.1f}: {names.get(e['by'], e['by'])} {e['by']} -> {e['a']}, "
              f"{cls_name.get(e['cls'], e['cls'])}, by {what} ({src}; "
              f"{'no owner then' if ow is None else 'run here' if ow == g else 'a copy, run by ' + 'AB'[ow]})")
    if thrown:
        print(f"  a body an enemy threw, on a Link in a game that does not run that body: {len(thrown)} (the throw is "
              f"its thrower's, whose lift and throw the sync does not carry: that family's follow-up; listed under the thrower)")
    for g, e, ow, thr in thrown[:12]:
        print(f"    in {'AB'[g]} at {e['t']:.1f}: {names.get(thr, thr)} {thr if thr in names else ''} threw "
              f"{names.get(e['by'], e['by'])} {e['by']}, which struck {e['a']}, {cls_name.get(e['cls'], e['cls'])}; "
              f"the body run by {'AB'[ow]}")
    by_thr = defaultdict(int)
    for _, _, _, thr in thrown:
        by_thr[thr] += 1
    for thr, n in by_thr.items():
        fail.append(f"{names.get(thr, thr)} {thr if thr in names else ''}: {n} blows on a Link by a body it threw, in a "
                    f"game that does not run the body (thrown by a {'Moblin' if names.get(thr, thr).startswith('Enemy_Moriblin') else 'thrower'}: "
                    f"its lift and throw are not synced)")
    if phantom:
        fail.append(f'{len(phantom)} blows of an enemy on a Link while its owner had no attack armed')

    def stand_in_then(g, lid, en, t):   # what the record has of that stand-in in game g about t: attack on, nearest weapon
        rows = [r for r in sl[g].get(lid, []) if t - 0.3 <= r[0] <= t + 0.5]
        if not sl[g]:
            return 'no stand-in record'
        if not rows:
            return 'the stand-in not recorded then'
        on = any(r[1] for r in rows)
        es = ser[g].get(en, [])
        ets = [r[0] for r in es]
        near_m = None
        for r in rows:
            if r[2] is None or not es:
                continue
            j = min(max(bisect.bisect_left(ets, r[0]), 0), len(es) - 1)
            d = dist(r[2], es[j][1])
            near_m = d if near_m is None else min(near_m, d)
        return (f"its attack {'on' if on else 'off'}" +
                (f", its weapon within {near_m:.1f} m of the enemy" if near_m is not None else ', no weapon place'))
    counted = defaultdict(int)
    found = differ = 0
    missing, differs, unpaired, link_shots = [], [], 0, 0
    for g in (0, 1):
        own = f'L{me_ids[g]}' if me_ids[g] is not None else None
        for e in blows[g]:
            if e['a'].startswith('L') or e['by'] != own:
                continue   # (an enemy's blow, or a stand-in's contact: the latter is listed with its striker's blow below)
            counted[e['cls']] += 1
            en = e['a']
            if e.get('shot'):
                link_shots += 1
                continue   # (an arrow or the like: no stand-in contact to match; the record says so since 2026-11-18)
            if not near(1 - g, en, e['t']):
                continue   # (the other game does not show that enemy near a Link then)
            m = None
            for x in blows[1 - g]:
                if not x.get('seen') and x['a'] == en and x['by'] == e['by'] and abs(x['t'] - e['t']) <= MATCH_S:
                    m = x
                    break
            if not m:
                missing.append((g, e))
                continue
            m['seen'] = 1
            found += 1
            if m['cls'] != e['cls']:
                differ += 1
                differs.append((g, e, m))
    for g in (0, 1):   # stand-in contacts with no blow of their player in that player's game
        own = f'L{me_ids[g]}' if me_ids[g] is not None else None
        unpaired += sum(1 for x in blows[g] if not x['a'].startswith('L') and x['by'] != own and not x.get('seen'))
    n = sum(counted.values())
    print(f"  Link on an enemy, in its player's own game: {n} blows (" +
          ', '.join(f"{v} {cls_name.get(k, k)}" for k, v in sorted(counted.items())) + ')' if n else
          "  Link on an enemy, in its player's own game: none")
    print(f"  the other game's stand-in contact (not counted, information): {found} found ({differ} with another "
          f"outcome), {len(missing)} none; {unpaired} stand-in contacts with no blow in their player's game; "
          f"{link_shots} of the blows by a shot (an arrow or the like), which a stand-in has no contact for")
    for g, e in missing[:12]:
        print(f"    at {e['t']:.1f}: {e['by']} -> {names.get(e['a'], e['a'])} {e['a']}, {cls_name.get(e['cls'], e['cls'])} in "
              f"{'AB'[g]}; no stand-in contact in {'AB'[1 - g]} ({stand_in_then(1 - g, e['by'], e['a'], e['t'])})")
    for g, e, m in differs[:12]:
        print(f"    at {e['t']:.1f}: {e['by']} -> {e['a']}: {cls_name.get(e['cls'], e['cls'])} in {'AB'[g]} (counted), "
              f"{cls_name.get(m['cls'], m['cls'])} by the stand-in in {'AB'[1 - g]} {m['t'] - e['t']:+.2f} s")
    # (each game's own Link must be the striker of some of its blows on an enemy, when that game recorded any blow
    # on an enemy by a striker other than the other game's Link: otherwise the ids do not match, nothing above paired,
    # and the blows were not judged. The other game's Link's blows are its stand-in's contacts, listed above; a game
    # whose own player struck nothing records only those, as game B of the second camp play did, 2026-11-18)
    unjudged_blows = []
    for g in (0, 1):
        other = f'L{me_ids[1 - g]}' if me_ids[1 - g] is not None else None
        on_enemy = [e for e in blows[g] if not e['a'].startswith('L') and e['by'] != other]
        if on_enemy and (me_ids[g] is None or not any(e['by'] == f'L{me_ids[g]}' for e in on_enemy)):
            unjudged_blows.append('AB'[g])
    if unjudged_blows:
        print(f"  NOT JUDGED: game {' and '.join(unjudged_blows)} recorded blows on enemies, none by its own Link "
              f"(its id: {[me_ids[0], me_ids[1]]}): the ids do not match, and its Link's blows were not judged")
    return unjudged_blows


def not_frozen_both(cop, fz_copy, fz_own, lag):
    """a copy's frames (rows as series() gives them) less those frozen by an element in both games: in its own game's
    freezes fz_copy at the frame's time, and in its owner's game's fz_own at that time less its delay `lag` (frozen_of).
    Its clip stands there as its owner's does, but clip_uneven's standing-clip skip takes only a clip that stood from
    its first steps, and a freeze stops one midway. The survey of 2026-12-18, Chuchu: a Zonau_Golem_Dark frozen 30 s
    half a second into its clip was 44.9 % "held" in B's copy and 0.0 % in its owner's, every held step in the freeze.
    A copy frozen alone, or still frozen after its owner thawed, stays judged"""
    return [x for x in cop if not (any(t0 <= x[0] <= t1 for t0, t1 in fz_copy) and any(t0 <= x[0] - lag <= t1 for t0, t1 in fz_own))]


def own_stands(own, ots, t0, t1):
    """whether the owner's clip stood over [t0, t1] (its frames, sorted, and their times): two frames or more there, one
    command, its clock moving less than 0.05 units in all. No frames there is no evidence it stood"""
    a, b = bisect.bisect_left(ots, t0), bisect.bisect_right(ots, t1)
    w = own[a:b]
    if len(w) < 2 or any(w[q][3] != w[0][3] for q in range(1, len(w))):
        return False
    return sum(abs(w[q][4] - w[q - 1][4]) for q in range(1, len(w))) < 0.05


def clip_uneven(rows, own=None, lag=0.0):
    """the share of a clip's frame steps that hold or jump (rows: one game's frames of an enemy, sorted). own: for a
    copy, its owner's frames, so a stretch where the copy's clip stands leaves the measure only where its owner's stood
    too over the same window at the copy's delay `lag` (s): a copy frozen after its first steps while its owner ran on
    stays measured (the lead's review of e2b4521c7; copy_frozen misses an owner thinned to under COPY_FROZEN_STEPS
    steps there). None: the rows are an owner's, judged alone"""
    ots = [x[0] for x in own] if own is not None else None
    n = bad = 0
    k = 1
    while k < len(rows):
        j = k   # (a stretch of one command, frame by frame)
        while j < len(rows) and rows[j][3] == rows[k - 1][3] and rows[j][3] != '00000000' and 0.008 <= rows[j][0] - rows[j - 1][0] <= 0.025:
            j += 1
        steps = [rows[q][4] - rows[q - 1][4] for q in range(k, j)]
        # (a clip running on: its mean step above 0; the step it should make, the median of its steps that moved. A
        # thinned owner's median step is 0, its clock moving one frame in 3 to 7: research R47, which the first
        # version of this measure, keyed on the median of all steps, left out)
        mov = sorted(x for x in steps if x > 1e-4)
        # (a standing clip entered late: it moves in its first 2 * COPY_FROZEN_STEPS steps at most, and less than 0.05
        # units in all after them. Its owner holds it at its first frame and is left out by the mean step; the copy, a
        # frame or two late, runs on a unit or so in its first two to six steps and then stands, drifting 0.001 to 0.004
        # now and then, and those moves let the mean through, so every held step after them counted. The Lynel's
        # 7baf43ae in build/beh-night-lynel-own-gear: the owner at 0.000 for 50 to 816 frames, the copy at 0.5 to 1.5,
        # most of its 46 % and 40 % "held" from it alone. A copy standing while its owner moves is copy_frozen's)
        stands = len(steps) > 4 * COPY_FROZEN_STEPS and sum(abs(x) for x in steps[2 * COPY_FROZEN_STEPS:]) < 0.05
        if stands and own is not None:
            stands = own_stands(own, ots, rows[k - 1 + 2 * COPY_FROZEN_STEPS][0] - lag, rows[j - 1][0] - lag)
        if len(steps) >= 20 and mov and not stands and sum(steps) / len(steps) > 1e-3:
            ref = mov[len(mov) // 2]
            n += len(steps)
            # (a drift under COPY_DRIFT, or a fifth of the clip's own step if that is less, is a held step: a slow clip's
            # own steps are not)
            hold = min(COPY_DRIFT, 0.2 * ref)
            bad += sum(1 for x in steps if abs(x) < hold or x > CLIP_JUMP * ref or x < -1e-3)
        k = j + 1
    return (bad / n, n) if n >= 60 else (None, n)


COPY_FROZEN_STEPS = 4   # a copy's clip standing this many frame steps while its owner's clip moves is a finding
COPY_DRIFT = 0.01   # a clock step under this is standing: a stuck copy's clock drifts 0.001 to 0.004 now and then (the
# lead's review of 6069030e5: such a copy escaped copy_frozen's exact zero and clip_uneven's standing-clip skip)


def copy_frozen(cop, own, lag):
    """the stretches a copy's clip stood while its owner's moved (the lead's rule of 2026-11-25: a frozen enemy or animal
    on that player's screen, which clip_uneven leaves out, as it skips a stretch whose clip never moves): runs of
    COPY_FROZEN_STEPS or more frame steps of one command (frames 8 to 25 ms apart) whose clock did not step, where the
    owner's frames over the same window moved back by `lag` (the copy's delay), one frame trimmed at each end for the
    delay's jitter, stepped the owner's clock COPY_FROZEN_STEPS times or more (a step of one command's clock, or a new
    command). cop: the copy's frames judged (seen_cop), own: the owner's while it ran the enemy, both sorted, rows as
    series() gives them. A hit-stop, a clip held at its end, or a stand of the owner's own leaves the owner still too,
    and is not one. Returns [(start, frames, seconds)]"""
    ots = [x[0] for x in own]
    out = []
    k = 1
    while k < len(cop):
        if not (cop[k][3] == cop[k - 1][3] and cop[k][3] != '00000000' and 0.008 <= cop[k][0] - cop[k - 1][0] <= 0.025 and abs(cop[k][4] - cop[k - 1][4]) < COPY_DRIFT):
            k += 1
            continue
        j = k
        while j < len(cop) and cop[j][3] == cop[k - 1][3] and 0.008 <= cop[j][0] - cop[j - 1][0] <= 0.025 and abs(cop[j][4] - cop[j - 1][4]) < COPY_DRIFT:
            j += 1
        steps = j - k   # (zero steps from cop[k - 1] to cop[j - 1])
        if steps >= COPY_FROZEN_STEPS:
            t0, t1 = cop[k - 1][0] - lag, cop[j - 1][0] - lag
            a, b = bisect.bisect_left(ots, t0), bisect.bisect_right(ots, t1)
            ow = own[a + 1:b - 1] if b - a > 2 else []
            # (the owner's step must be more than twice the copy's largest in the run, so a slow clip stepping under
            # COPY_DRIFT on both sides is no freeze)
            cmax = max(abs(cop[q][4] - cop[q - 1][4]) for q in range(k, j))
            moved = sum(1 for q in range(1, len(ow)) if 0 < ow[q][0] - ow[q - 1][0] <= 0.05 and
                        ((ow[q][3] == ow[q - 1][3] and ow[q][4] - ow[q - 1][4] > max(1e-3, 2 * cmax)) or ow[q][3] != ow[q - 1][3]))
            if moved >= COPY_FROZEN_STEPS:
                out.append((cop[k - 1][0], steps + 1, cop[j - 1][0] - cop[k - 1][0]))
        k = j + 1
    return out


COPY_OVERRUN_STEPS = 3   # a copy's clip past its owner's play's end by more than this many of its frame steps is a finding


def copy_overrun(cop, own, lag):
    """the plays a copy's clip ran past its owner's (the lead's rule of 2026-11-25: a copy showing an action finishing
    that its owner did not): each play of the owner's (frames of one command, 50 ms apart at most, its clock not falling)
    that ended, by a new command, a new play of the same one or its clock standing its last COPY_FROZEN_STEPS steps or
    more, its last clock L; the copy's frames of that command over the play's window moved on by `lag` (and 0.15 s past
    its end, as the copy shows the end late); a copy clock over L by more than COPY_OVERRUN_STEPS of the play's frame
    steps (the median of its moving steps) is one. A play cut by the window's end (a hand-over, the record's end) with
    its clock still moving is not judged, nor frames in either game's stand (the caller's seen_cop): Bokoblin_Middle
    dfd5a7b4's copy in build/beh-p4-unarmed-bokoblin ran 0.94 past its owner's 16.000 while both worlds stood. cop: the
    copy's judged frames, own: the owner's while it ran the enemy, both sorted. Returns [(the copy's first frame over,
    its clock over L, L)]"""
    out = []
    k = 0
    while k < len(own):
        j = k + 1
        # (a play ends at a new command, a gap, or its clock falling: a new play of the same command, as an insect's
        # Wait looping from 50 back to 0)
        while j < len(own) and own[j][3] == own[k][3] and own[j][0] - own[j - 1][0] <= 0.05 and own[j][4] >= own[j - 1][4] - 1e-3:
            j += 1
        play = own[k:j]
        cmd = own[k][3]
        nxt_other = j < len(own) and own[j][0] - own[j - 1][0] <= 0.05 and (own[j][3] != cmd or own[j][4] < own[j - 1][4] - 1e-3)
        held = len(play) > COPY_FROZEN_STEPS and all(abs(play[q][4] - play[q - 1][4]) < 1e-4 for q in range(len(play) - COPY_FROZEN_STEPS, len(play)))
        mov = sorted(play[q][4] - play[q - 1][4] for q in range(1, len(play)) if play[q][4] - play[q - 1][4] > 1e-4)
        if cmd != '00000000' and (nxt_other or held) and mov and len(play) > COPY_FROZEN_STEPS:
            step, last, first = mov[len(mov) // 2], play[-1][4], play[0][4]
            t0, t1 = play[0][0] + lag, play[-1][0] + lag + 0.15
            win = [x for x in cop if t0 <= x[0] <= t1 and x[3] == cmd]
            # (only a copy that was in this play: one of its frames there inside the owner's clock range, and after it a
            # clock over the end by more than COPY_OVERRUN_STEPS steps. A copy runs on at its pace past its newest state
            # until the next comes (en_copy_phase0), so at a loop's restart or a command's end it shows one to three frames
            # more: in build/beh-p4-unarmed-bokoblin and build/beh-p4-spear 0.96 to 1.47 units at 0.5 a frame, insects'
            # loops and one Bokoblin_Middle play, with every other play within a frame; a copy at 78 against a play of 0 to
            # 2 never joined it, a skipped or restarted play, which another measure judges)
            q = next((n for n, x in enumerate(win) if first - 1e-3 <= x[4] <= last + 1e-3), None)
            over = [x for x in win[q:] if x[4] > last + COPY_OVERRUN_STEPS * step] if q is not None else []
            if over:
                out.append((over[0][0], max(x[4] for x in over), last))
        k = j
    return out


MOTION_OF = {}   # (id, owner game 0/1) -> report_motion's result, for rides_judged


def report_motion(i, who, r, names, fail):
    MOTION_OF[(i, who)] = r
    tag = f"{names.get(i, '?')} {i} (run by {'AB'[who]})"
    if r.get('lag_ms') is None:
        # (the stutter needs 2 s of its owner moving, the lag over 20 of the copy's frames paired with its owner moving
        # at the usual lag: one may be measured without the other, and a stutter measured is judged below, so it is said.
        # Animal_Fish_L 8b4f2885 run by A in build/survey-2026-12-18/Gloom-hold read "too little for lag and stutter"
        # and failed "stutter over 1.5x")
        st = r.get('stutter')
        if r.get('paired'):
            print(f"  {tag}: it moved {r['moved_s']:.1f} s, too little for lag" + (f" (stutter {st:.2f}x)" if st is not None else " and stutter")
                  + f"; error p95 {r['err_p95']:.2f} m")
        else:
            # (no copy frame had its owner's frames on both sides within 0.25 s (at()), so there is no error to give: the
            # coverage pass's Bubbulfrog, run by A, printed "error p95 nan m". Said with what the record had instead)
            print(f"  {tag}: it moved {r['moved_s']:.1f} s, too little for lag" + (f" (stutter {st:.2f}x)" if st is not None else " and stutter")
                  + f"; no copy frame paired with its owner's "
                  f"({r.get('copy_frames', 0)} copy frames, the owner's frames up to {r.get('own_gap', 0):.2f} s apart): no place error")
    else:
        lf = '' if r.get('lag_fit_ms') is None else f" (least error at {r['lag_fit_ms']:.0f})"
        print(f"  {tag}: lag {r['lag_ms']} ms{lf}, error p50 {r['err_p50']:.2f} p95 {r['err_p95']:.2f} max {r['err_max']:.2f} m, "
              f"{place_judged(r)}, " + (f"stutter {r['stutter']:.2f}x" if r['stutter'] is not None else 'stutter not measured'))
    cs = r.get('cmd_share')
    ph = r.get('phase_p95')
    if r.get('pose_p95') is not None:
        print(f"      drawn pose (three bones in the root frame, the copy at its lag against its owner): p50 {r['pose_p50']:.3f} p95 {r['pose_p95']:.3f} m over {r['pose_n']} frames")
        if r.get('pose_steps'):
            print('        its probe bones\' largest step from one frame to the next, p99: ' + '; '.join(f'{k} {v[1]:.3f} m over {v[0]} frames' for k, v in r['pose_steps'].items()))
            if r.get('pose_steps_own'):
                n, pm, po, mm, mo = r['pose_steps_own']
                print(f"        the streamed of them with their owner's steps between the same two moments: {n}, the copy's p99 {pm:.3f} m (max {mm:.2f}), its owner's {po:.3f} m (max {mo:.2f})")
                if n >= 300 and pm > STEP_OVER * po and pm - po > STEP_OVER_M:
                    fail.append(f"{names.get(i, '?')} {i} (run by {'AB'[who]}): the copy's largest step from one frame to the next, p99 {pm:.2f} m, over {STEP_OVER:g} times its owner's {po:.2f} between the same moments")
        if r.get('pose_flip'):
            print('        the flip test, streamed frames: ' + '; '.join(
                f"option {w}: {n} frames, {k} over {POSE_P95} m, p95 " + (f'{p:.3f} m' if p is not None else '-')
                for w, (n, p, k) in zip(('on', 'off'), r['pose_flip'])))
            if r.get('pose_flip_u'):
                print('        the flip test, frames not streamed: ' + '; '.join(f"option {w}: {u} of {n} ({u / n * 100 if n else 0:.1f} %)" for w, (n, u) in zip(('on', 'off'), r['pose_flip_u'])))
        if r.get('pose_b0'):
            n, p50, p95 = r['pose_b0']
            print(f"        bone 0 against its own model (root frame, at the copy's lag): p50 {p50:.3f} p95 {p95:.3f} m over {n} frames; the model's own place is the root's error above")
        if r.get('shape_gap'):
            n, p, mx = r['shape_gap']
            print(f"        its shapes' bone targets read in its model phase: {n} frames, the gap from the drawn bone p95 {p:.4f} max {mx:.4f} m")
            if r.get('shape_flip'):
                print("        the flip test's shapes: " + '; '.join(f"option {w}: {n} frames, " + (f"gap p95 {p:.4f} max {mx:.4f} m" if p is not None else 'too few')
                                                             for w, (n, p, mx) in zip(('on', 'off'), r['shape_flip'])))
            if p > SHAPE_GAP:
                fail.append(f"{names.get(i, '?')} {i} (run by {'AB'[who]}): its shapes' bone targets p95 {p:.3f} m off its drawn bones (over {SHAPE_GAP} m): a blow comes from where it is not drawn")
        if r.get('pose_split'):
            print('        ' + '; '.join(f"{w}: p95 {p:.3f} m" if p is not None else f"{w}: p95 -"
                                       for w, (_, p, _) in zip(('streamed (its owner\'s pose put on it the frame before)', 'not streamed'), r['pose_split']))
                  + ''.join(f"; {w} {n} frames, {k} over {POSE_P95} m" for w, (n, _, k) in zip(('streamed', 'not streamed'), r['pose_split'])))
        if r.get('pose_exact'):
            (n, p, k, pn, kn), dl, (d5, d50, nst) = r['pose_exact']
            print(f"        streamed frames paired at the moment its root shows (T), its owner blended there: {n} frames, p95 {pn:.3f} m, {kn} over {POSE_P95} m; the old pairing of the same frames (the nearest frame at the fitted lag): p95 {p:.3f} m, {k} over {POSE_P95} m; T's lag less the fitted lag p50 {dl:.0f} ms; the drawn pose's moment against T p5 {d5:.0f} p50 {d50:.0f} ms, {nst} frames over 33 ms stale")
        if r.get('pose_ownview'):
            print('        streamed, by the owner\'s view: ' + '; '.join(f"{w}: {n} frames, {k} over {POSE_P95} m, p95 " + (f'{p:.3f} m' if p is not None else '-')
                                                                  for w, (n, p, k) in zip(('owner drawing it (view 3)', 'owner not drawing it (view 1)'), r['pose_ownview'])))
        bones = r.get('pose_bones') or []
        print('        by bone (n/4, n/2, 3n/4): ' + ', '.join(f'{x:.2f}' if x is not None else '-' for x in bones)
              + '; the worst commands: ' + ', '.join(f'{c} p95 {v:.2f} m ({n})' for v, c, n in r.get('pose_cmds', [])))
        for n, p50, mx, k in r.get('pose_tail', []):
            print(f'        over {POSE_P95} m: {n} frames, p50 {p50:.2f} max {mx:.2f} m: {k}')
        for n, t0, t1, mx, played in r.get('pose_runs', []):
            print(f'        the stretch {t0:.1f} to {t1:.1f}: {n} frames over {POSE_P95} m, max {mx:.2f} m, the copy playing {", ".join(played)}')
        if r['pose_p95'] > POSE_P95:
            fail.append(f"{names.get(i, '?')} {i} (run by {'AB'[who]}): drawn pose p95 {r['pose_p95']:.2f} m over {POSE_P95} m")
    cu, ou = r.get('clip_uneven'), r.get('own_uneven')
    if cu is not None or ou is not None:
        print(f"      clip steps held or jumped: the copy {cu * 100:.1f} %" if cu is not None else '      clip steps: the copy not measured',
              f", the owner {ou * 100:.1f} %" if ou is not None else ', the owner not measured', f"({r.get('clip_steps', 0)} copy steps)"
              + (f"; owner frames left out: {r['own_left'][0]} in its own game's stands, {r['own_left'][1]} frozen by an element" if r.get('own_left') and any(r['own_left']) else '')
              + (f"; copy frames left out: {r['cop_frozen']} frozen by an element in both games" if r.get('cop_frozen') else ''))
        if cu is not None and cu > (ou or 0) + CLIP_UNEVEN:
            fail.append(f"{names.get(i, '?')} {i} (run by {'AB'[who]}): the copy's clip held or jumped in {cu * 100:.0f} % of its frame steps, its owner's in {(ou or 0) * 100:.0f} %")
        if ou is not None and ou > CLIP_UNEVEN_OWN:
            fail.append(f"{names.get(i, '?')} {i} (run by {'AB'[who]}): the owner's clip held or jumped in {ou * 100:.0f} % of its frame steps")
    cf = r.get('copy_frozen') or []
    if cf:
        print(f"      the copy's clip stood while its owner's moved: {len(cf)} times: "
              + '; '.join(f'from {t:.2f}, {n} frames ({s:.2f} s)' for t, n, s in cf[:8]) + (' ...' if len(cf) > 8 else ''))
        t, n, s = max(cf, key=lambda x: x[1])
        fail.append(f"{names.get(i, '?')} {i} (run by {'AB'[who]}): the copy's clip stood while its owner's moved, {len(cf)} times, "
                    f"the longest {n} frames ({s:.2f} s) from {t:.2f}")
    co = r.get('copy_overrun') or []
    if co:
        print(f"      the copy's clip ran past its owner's end: {len(co)} plays: "
              + '; '.join(f'from {t:.2f}, to {m:.3f} against {l:.3f}' for t, m, l in co[:8]) + (' ...' if len(co) > 8 else ''))
        t, m, l = max(co, key=lambda x: x[1] - x[2])
        fail.append(f"{names.get(i, '?')} {i} (run by {'AB'[who]}): the copy's clip ran past its owner's end in {len(co)} plays, "
                    f"the most {m - l:.2f} units ({m:.3f} against {l:.3f}) from {t:.2f}")
    print(f"      command same {cs * 100:.0f} % of frames" if cs is not None else '      command: none played',
          f", phase p95 {ph:.3f} s (clock {r['clock_rate']:.1f}/s)" if ph is not None else ', phase not measured',
          f"; {r['stand_left']} copy frames left out (either game stood)" if r.get('stand_left') else '')
    af, ax, left, oleft = r.get('arm_found'), r.get('arm_extra'), r.get('arm_left', 0), r.get('arm_own_left', 0)
    if af is not None or ax is not None or left:
        print((f"      attacks armed: {r['arm_need']} owner frames armed, the copy too in {af * 100:.0f} %" if af is not None else '      attacks armed: the owner none')
              + (f"; the copy armed without the owner {ax * 100:.0f} % of its armed frames" if ax is not None else '')
              + (f", {left} owner frames left out (a clip through this game's stand)" if left else '')
              + (f", {oleft} copy frames left out (its owner's game stood)" if oleft else ''))
    if r.get('arm_flip'):
        (fn, ff) = r['arm_flip']
        print('        the flip test, attacks armed (half a second about each turn left out): ' + '; '.join(
            f"option {w}: {fn[k]} owner frames armed, the copy too in {ff[k] / fn[k] * 100:.0f} %" if fn[k] else f"option {w}: none"
            for k, w in ((1, 'on'), (0, 'off'))))
    for v, ok, msg in ((af, lambda v: v >= TARGET['arm_found'], f"attacks armed with the owner under {TARGET['arm_found'] * 100:.0f} %"),
                       (ax, lambda v: v <= TARGET['arm_extra'], f"attacks armed without the owner over {TARGET['arm_extra'] * 100:.0f} %")):
        if v is not None and not ok(v):
            fail.append(f"{names.get(i, '?')} {i} (run by {'AB'[who]}): {msg}")
    checks = [('lag_ms', r.get('lag_ms'), lambda v: v <= TARGET['lag_ms'], f"lag over {TARGET['lag_ms']} ms"),
              ('err_judged', r.get('err_judged') if r.get('lag_ms') is not None else None, lambda v: v <= TARGET['err_p95'], f"error p95 over {TARGET['err_p95']} m"),
              ('stutter', r.get('stutter'), lambda v: v <= TARGET['stutter'], f"stutter over {TARGET['stutter']}x"),
              ('cmd_share', cs, lambda v: v >= TARGET['cmd_share'], f"command same under {TARGET['cmd_share'] * 100:.0f} %"),
              ('phase_p95', ph, lambda v: v <= TARGET['phase_p95'], f"phase p95 over {TARGET['phase_p95']} s")]
    for _, v, ok, msg in checks:
        if v is not None and not (isinstance(v, float) and math.isnan(v)) and not ok(v):
            fail.append(f'{tag}: {msg}')


if __name__ == '__main__':
    sys.exit(main())
