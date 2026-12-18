"""Compares what two co-op games show, from their logs/audit.jsonl (runtime/coop_players.c, audit_tick).

    python tools/coop/sync_audit.py build/v143/logs/audit.jsonl build/v143b/logs/audit.jsonl [--all]
    python tools/coop/sync_audit.py --loot-logs A/totk.log B/totk.log   (loot-missing alone, from two logs: below)

Each game writes one snapshot a second, at the turn of a second of the PC's performance counter, so the two games'
lines pair by time (both games on one PC). For each pair, both ways (the owner's game against the other's):
  link        the owner's Link shown in the other game: there at all, its place (not when the owner is over 200 m
              from that game's own Link, where that game has not loaded the world), life, gear, hands, fused
              materials, dyes
  link-still  the owner's Link shown standing in the other game while its owner moved more than 3 m since it last
              moved there: the stand-in held (its placement not run, or its body kept)
  A game in a menu or a load (its record's "menu") pauses its world, so nothing in it follows its owners then:
  places (link-place, link-still, object-place) are not judged in that game's snapshots, and the count left out is
  printed (the third camp play: game A sat in its pouch for its last 33 s, and its stand-in was reported 1.6 to 19 m
  off).
  object      each object the owner sends: shown in the other game (a copy, or its own placed one held at the
              report), and at its place. Not one its owner's game lists as unloaded (COOP_OBJ_AWAY): no game makes
              a copy of that anew, and in the tester's follow play of 2026-12-18 both games fast-travelled, each
              unloading the other's drops' copies while its owner still listed them for 2 s
  stale      a copy shown of an object its owner no longer sends
  ghost       the owner sends an effect or an arrow whose own actor there is asleep (state 6) or ran no calc in the
              last second, in more than 2 snapshots in a row, while the other game shows a live copy of it: a copy
              outliving its owner's actor (the first camp play's shock dome was sent 63 s after it ended). Only
              things that never rest: a loose object at rest runs no calc and is sent on purpose (coop_objects.c
              report_props; the first play sent dropped loot that way for two minutes). Needs the sent entries' "st"
              and "live" (2026-11-18 on); an older record is not judged for it, and says so
  long-lived-effect
              an effect actor of the kinds no game should send (ElectricWaterBall, Expand*, IceWall_Piece,
              SmokeBomb_Smoke: they live a few seconds) sent for more than 10 s
  attack-effect-missing
              an attack effect a Link made (PlayerBeam, PlayerAttackGrave the Earthwake shockwave, PlayerShockWave,
              PurificationWave*, Expand*Field_Player: the record's "fx") with nothing of that name within 6 m of its
              stand-in in the other game within 1 s (that game's "fx_near"); while the other game shows that Link,
              within 200 m of its own. Counted at once, not over two snapshots: each is a moment. An older record
              without "fx" is not judged for it, and says so
  loot-missing
              an enemy's drop its owner's game noted, or a weapon one let go of (the record's "loot", its events
              "letgo", coop_enemy_loot.c), that the other game never showed: one given up unsent (with the owner's
              reason: its name never sent, no object of it seen, ...); one made as an object but not sent within 5 s
              while a Link was within 100 m of it (one the other game showed within those 5 s was sent); one sent in 3
              snapshots or more with no copy of it in the other game while it was sent or 10 s after (not while that
              game's Link was over 200 m off). A reserved drop whose item went while it slept, or a let-go weapon that went
              away still in its enemy's slot, unmoved ("unreleased"), was never in the world: counted and printed, not judged, as is a reserved one ("resv") still waiting at the record's end. Counted
              at once. Only drops whose dropper is an Enemy_, a horse or an animal (synced_dropper); the others (a
              tree's, a pot's) are counted and printed. An older record without "loot" is judged by counts from the two
              logs beside the records (totk.log): each name asked for by a drop against the objects of that name the
              owner sent as made (its audit, else its "I made" lines) and the copies the other game showed (its audit,
              else its "a copy of object" lines), and says so. The tester's Hinox play (2026-11-20) and the thirteenth
              survey's Keese, Zombie_Boss, Zonau_Golem, Moriblin_Bone and Chuchu records fail it that way.
  dup / dead  two copies of one object; a copy whose actor is gone
  time        the time of day: the guest follows the host's (within 180 game seconds, 3 s of real time); not while
              the host's clock stands (its map or a menu: the guest keeps its own then) nor for 5 s after; nor while
              the guest's own clock stands (its menu or a load: it is set to the host's only once it runs) nor for 5 s
              after, which is counted and printed
  weather     as the guest follows the host (coop_hostworld.c follow_host_weather): within 300 m (level, in x and z) the guest is set to the
              host's weather, and shows it once that set has had its fade (WEATHER_FADE_S). Judged: a guest within
              300 m set to another weather than the host's, or showing another one a fade after it was set to the
              host's. An older record without the guest's "wx_forced" compares the two within 300 m
  weather-state
              the weather's state (the records' "wx": the forecast climate object's from and to types and its fade, and
              the rainfall), the host's against a guest's within 300 m that is set to it: the from or the to type
              differing, the fade more than WX_FADE_TOL apart, or the rain more than WX_RAIN_TOL, once WX_STATE_S has
              passed since the guest was set (it is pinned to the host's state once a second, coop_players.c "The
              weather's state"). In such records "weather" allows WX_STATE_S too, not the 20 s fade: the tester's Talus
              play (2026-11-20) had the host fading into rain at 0.625 with none falling while the guest, set to type 2,
              showed full rain, and both read "weather 2". Both judge the guest's field (records from 2026-11-22 on:
              "wxk", "wxa", "wxl"): the climate object its own place shows, the Depths' below-height one or an area's,
              against the host's state of that same object, not what the host's own place shows (coop_players.c "The
              weather's fields"); a rain type in the Depths' object reads as 9, CaveRain
Nothing is checked in the first 10 s after both games have an id (the Links are being made). A mismatch is counted
when it holds in two snapshots in a row (one-off timing is not), except attack-effect-missing. Places allow for
movement: 0.75 m plus a quarter second of the owner's speed. Prints each kind with its first time and example, then
what is not checked here, and exits 1 when there is any. --all prints every occurrence. Enemies are compared by
tools/coop/check.py (the mismatch checker).
"""
import record
import math
import os
import re
import sys
from collections import Counter, defaultdict




def dist(a, b):
    return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))


def speed(prev, cur, getp):
    """m/s of a thing between two snapshots of the same game (0 when unknown)"""
    if not prev:
        return 0.0
    a, b = getp(prev), getp(cur)
    dt = cur['t'] - prev['t']
    return dist(a, b) / dt if a and b and dt > 0 else 0.0


def sent_by_id(snap):
    return {o['id']: o for o in snap.get('sent', [])} if snap else {}


# s a guest set to the host's weather may still show another: the set fades at the host's own rate. In the camp plays
# the host's fade to heavy rain took 21 s, its rain came 15 s to 33 s in (PLAN 4a item 1), and a guest set to it
# read the rain 16 to 17 s after the set (the third step 4a runs)
WEATHER_FADE_S = 20.0
JOIN_GRACE = 10.0   # s after both games first have an id: the other's Link is still being made and given its gear
joined_at = {}
GHOST_SNAPS = 2      # snapshots in a row the owner's own actor may be asleep or out of the live list before its copy
LONG_EFFECT_S = 10.0  # an effect of the kinds below lives a few seconds
FX_MATCH_S = 1.0     # an attack effect's showing about the stand-in, before or after the owner's
INSTANT = {'attack-effect-missing', 'loot-missing'}   # counted at once (a moment), not over two snapshots
_ghost = defaultdict(int)   # (owner, id) -> snapshots in a row its own actor was asleep or out of the live list
_first_sent = {}            # (owner, id) -> when it was first sent, in this run of sending
_has = {'st': False, 'fx': False, 'sent': False, 'loot': False}   # whether the record has the 2026-11-18 fields (sent: any object sent)
_still = {}   # (owner, viewer) -> (where the viewer last showed the owner's Link move, the owner then, when)
_in_menu = defaultdict(int)   # viewer id -> snapshots its places were not judged in (a menu or a load)
STILL_M = 3.0   # the owner moved this far while its Link stood in the other game: link-still
OBJ_AWAY = 128  # a sent entry's flag: its owner's game has unloaded it (runtime/coop_state.h COOP_OBJ_AWAY)


def effect_kind(name):   # the effect actors no game sends (coop_players.c deny_pre, is_shot_effect)
    return name == 'ElectricWaterBall' or name.startswith('Expand') or name in ('IceWall_Piece', 'SmokeBomb_Smoke')


def never_rests(name):   # what is sent only while it acts: effects, a Link's attack effects, shot arrows (a bundle of
    # arrows lying there is a drop, sent at rest: coop_objects.c arrow_bundle)
    return (effect_kind(name) or ('Arrow' in name and not name.startswith('Obj_ArrowBundle')) or name.startswith('PurificationWave')
            or name in ('PlayerBeam', 'PlayerAttackGrave', 'PlayerShockWave', 'LightningStrike'))


def check_way(own, own_prev, view, view_prev, report):
    """own: the owner's snapshot; view: the other game's at the same time"""
    oid, t = own['id'], own['t']
    if oid <= 0 or view['id'] <= 0:
        return
    if t - joined_at.setdefault((oid, view['id']), t) < JOIN_GRACE:
        return
    me = own['me']
    links = [l for l in view.get('links', []) if l['owner'] == oid]
    if not links:
        report('link', f'{oid}', t, f"player {oid}'s Link is not shown in player {view['id']}'s game")
        return
    link = links[0]
    v = speed(own_prev, own, lambda s: s['me']['p'])
    tol = 0.75 + v * 0.25
    d = dist(link['p'], me['p'])
    far = dist(view['me']['p'], me['p']) > 200   # the viewer's world is not loaded about the owner: its Link stands
    frozen = view.get('menu', 0) == 1   # the viewer sits in a menu or a load: its world does not move (see above)
    if frozen:
        _in_menu[view['id']] += 1
        _still.pop((oid, view['id']), None)
    if d > tol and not far and not frozen:
        report('link-place', f'{oid}', t, f"player {oid}'s Link is {d:.2f} m off in player {view['id']}'s game (allowed {tol:.2f}, moving {v:.1f} m/s)")
    if not frozen and not far:
        k = (oid, view['id'])
        was = _still.get(k)
        if not was or dist(was[0], link['p']) > 0.05:
            _still[k] = (link['p'], me['p'], t)
        elif dist(was[1], me['p']) > STILL_M:
            report('link-still', f'{oid}', t, f"player {oid}'s Link has stood in player {view['id']}'s game for {t - was[2]:.0f} s "
                   f"while its owner moved {dist(was[1], me['p']):.1f} m")
    if me['life'] > 0 and link['life'] >= 0 and link['life'] != me['life']:
        report('link-life', f'{oid}', t, f"player {oid}'s life {me['life']}, its Link there {link['life']}")
    for k, (a, b) in enumerate(zip(me['gear'], link['gear'])):
        if a and b and a != b:
            report('link-gear', f'{oid}/{k}', t, f"player {oid}'s gear slot {k} is {a}, its Link there has {b}")
    if link['gear'] and any(link['gear']) and me['hands'] != link['hands']:
        report('link-hands', f'{oid}', t, f"player {oid} holds {me['hands']:03b} (weapon, bow, shield), its Link there {link['hands']:03b}")
    for k in range(3):
        a, b = me['fuse'][k], link['fuse'][k]
        if me['gear'][k] not in ('', '-') and a != b:
            report('link-fuse', f'{oid}/{k}', t, f"player {oid}'s slot {k} fused with '{a}', its Link there '{b}'")
    for k in range(3, 6):
        a, b = me['dye'][k], link['dye'][k]
        if a >= 0 and a != b:
            report('link-dye', f'{oid}/{k}', t, f"player {oid}'s armor slot {k} dye {a}, its Link there {b}")
    # objects
    prev_sent = sent_by_id(own_prev)
    copies = defaultdict(list)
    for c in view.get('copies', []):
        if c['owner'] == oid:
            copies[c['id']].append(c)
    held = {h['id']: h for h in view.get('held', []) if h['owner'] == oid}
    live_copy = {c['id'] for c in view.get('copies', []) if c['owner'] == oid and c['alive']}
    for o in own.get('sent', []):
        key = (oid, o['id'])
        if o['id'] not in prev_sent or key not in _first_sent:
            _first_sent[key] = t
        if effect_kind(o['name']) and t - _first_sent[key] > LONG_EFFECT_S:
            report('long-lived-effect', f"{oid}/{o['id']}", t, f"player {oid} has sent {o['name']} ({o['id']:#x}) for "
                   f"{t - _first_sent[key]:.0f} s (an effect of a few seconds)")
        _has['sent'] = True
        if 'st' in o:
            _has['st'] = True
            gone = never_rests(o['name']) and (o['st'] == 6 or o['live'] == 0)
            _ghost[key] = _ghost[key] + 1 if gone else 0
            if _ghost[key] > GHOST_SNAPS and o['id'] in live_copy:
                report('ghost', f"{oid}/{o['id']}", t, f"player {oid} sends {o['name']} ({o['id']:#x}) whose own actor is "
                       + ('asleep' if o['st'] == 6 else 'out of the live list') + f" ({_ghost[key]} snapshots), and player "
                       f"{view['id']}'s game shows a live copy")
        if o['id'] not in prev_sent:
            continue   # new this second: its copy may still be being made
        ov = speed({'t': own_prev['t'], 'p': prev_sent[o['id']]['p']}, {'t': t, 'p': o['p']}, lambda s: s['p'])
        otol = 1.0 + ov * 0.25
        keyed = o['id'] & 0x80000000
        shown = copies.get(o['id']) or ([held[o['id']]] if o['id'] in held else [])
        if not shown:
            # a keyed one at rest needs no hold: the other game has its own, where the map put it. One its owner's game
            # has unloaded (COOP_OBJ_AWAY) is listed on only for a player beside it to take over, and no game makes a copy
            # of it anew (coop_objects.c arrow_copies: a WANTED entry with COOP_OBJ_AWAY is passed over); a copy the other game unloaded itself stays gone
            if not keyed and not o.get('flags', 0) & OBJ_AWAY:
                report('object', f"{oid}/{o['id']}", t, f"player {oid}'s {o['name']} ({o['id']:#x}) is not shown in player {view['id']}'s game")
            continue
        d = dist(shown[0]['p'], o['p'])
        if d > otol and not frozen:
            report('object-place', f"{oid}/{o['id']}", t, f"player {oid}'s {o['name']} ({o['id']:#x}) is {d:.2f} m off there (allowed {otol:.2f})")
    view_prev_copies = {(c['owner'], c['id']) for c in (view_prev or {}).get('copies', [])}
    sent_now = sent_by_id(own)
    for cid, cs in copies.items():
        if len(cs) > 1:
            report('dup', f'{oid}/{cid}', t, f"player {view['id']}'s game shows {len(cs)} copies of player {oid}'s {cs[0]['name']} ({cid:#x})")
        for c in cs:
            if not c['alive']:
                report('dead', f'{oid}/{cid}', t, f"player {view['id']}'s copy of {c['name']} ({cid:#x}) has no live actor")
            if cid not in sent_now and cid not in prev_sent and not c['blowing'] and (oid, cid) in view_prev_copies:
                report('stale', f'{oid}/{cid}', t, f"player {view['id']}'s game still shows a copy of {c['name']} ({cid:#x}); player {oid} no longer sends it")


_clock = {'stood_until': -1.0, 'guest_stood_until': -1.0}
_tod_guest_stood = []   # the snapshot times the time of day was not judged since the guest's own clock stood
WX_STATE_S = 3.0    # s from a guest's set to its showing the host's state: pinned once a second, the records a second apart
WX_FADE_TOL = 0.1   # the fade (0 to 1) of a guest pinned to the host's, a second's change of a 21 s fade apart from it
WX_RAIN_TOL = 0.25  # the rainfall (0 to 2), not pinned: made by each game from its climate objects [guess]
_wx_fading = []   # the snapshot times a guest showed another weather than the host's while its set to it still faded


def check_pair(a, a_prev, b, b_prev, report):
    check_way(a, a_prev, b, b_prev, report)
    check_way(b, b_prev, a, a_prev, report)
    if a['id'] <= 0 or b['id'] <= 0:
        return
    host, guest = (a, b) if a['id'] < b['id'] else (b, a)
    host_prev = a_prev if host is a else b_prev
    guest_prev = b_prev if host is a else a_prev
    t = a['t']
    if host_prev and host['tod'] >= 0 and host['tod'] == host_prev['tod']:
        _clock['stood_until'] = t + 5   # the host's clock stands (coop_hostworld.c follow_host_time: not followed)
    # (the guest's own clock stands too, in its menu or load: follow_host_time sets it only once it has moved again,
    # since sets all through a load hung it. The host's clock runs on meanwhile, and the guest's is set to it within
    # a second or two of running: in the tester's replay, build/play5, B's 36 s and 12 s in its menus were 46 of these
    # snapshots, and each set came at its first second out, 27234 to 29406 and 29415 to 30202)
    if guest.get('menu', 0) == 1 or (guest_prev and guest['tod'] >= 0 and guest['tod'] == guest_prev['tod']):
        _clock['guest_stood_until'] = t + 5
    # time of day and weather
    if host['tod'] >= 0 and guest['tod'] >= 0 and t > _clock['stood_until']:
        dt = abs(host['tod'] - guest['tod'])
        dt = min(dt, 86400 - dt)
        if dt > 180 and t <= _clock['guest_stood_until']:
            _tod_guest_stood.append(t)
        elif dt > 180:   # game time runs 60 times as fast: snapshots up to 0.5 s apart and a follower set every few seconds
            report('time', 'tod', t, f"time of day {host['tod']:.0f} s on the host, {guest['tod']:.0f} s on the guest")
    # (level, in x and z, as the runtime measures "the place's" weather: a Link in the Depths below the host is followed)
    apart = math.hypot(host['me']['p'][0] - guest['me']['p'][0], host['me']['p'][2] - guest['me']['p'][2])
    if apart < 300 and host['weather'] >= 0 and 'wx_forced' in guest:
        # (the runtime's rule: within 300 m the guest is set to the host's weather, and its fade is let run)
        f, since = guest['wx_forced'], guest['world'] - guest.get('wx_forced_at', -1)
        fade_s = WX_STATE_S if 'wx' in host and 'wx' in guest else WEATHER_FADE_S   # (pinned to the host's state: no fade to wait out)
        # (the field: the climate object the guest's own place shows, the Depths' below-height one, an area's or the
        # forecast's, and the host's state of that same object; coop_hostworld.c "The weather's fields". The cave's is each
        # game's own and its forecast's is compared. Records without the fields: the forecast's and the host's shown type)
        k = guest.get('wxk', -1)
        fld = 'wxl' if k == 2 else 'wxa' if k == 0 else 'wx'
        fields = fld != 'wx' and fld in host and fld in guest
        where = {'wxl': ' (the guest in the Depths: the host\'s below-height climate)', 'wxa': " (the guest in an area: the host's area climate)"}.get(fld, '') if fields else ''
        if 'wx' in host and 'wx' in guest and f >= 0 and since >= WX_STATE_S:
            if fields:
                (hf, ht, hd), (gf, gt, gd) = host[fld], guest[fld]
                hr = gr = -1
            else:
                (hf, ht, hd, hr), (gf, gt, gd, gr) = host['wx'], guest['wx']
            if hf != gf or ht != gt or abs(hd - gd) > WX_FADE_TOL or (hr >= 0 and gr >= 0 and abs(hr - gr) > WX_RAIN_TOL):
                report('weather-state', 'w', t, f"the host's weather {hf}>{ht} at {hd:.3f}, rain {hr:.2f}; the guest's {gf}>{gt} at "
                       f"{gd:.3f}, rain {gr:.2f} ({'pinned' if guest.get('wx_pinned') else 'set to the type only'}, {since:.0f} s after its set, "
                       f"{apart:.0f} m apart){where}")
        # (what the guest is to be set to: the host's type of the guest's field; with no fields, what the host shows)
        want = host[fld][1] if fields else host['weather']
        # (a set that lags while both games show one weather is not reported: the tester's dive into the Depths of
        # 2026-12-18, both showing 0 from 164 s while the guest's set stayed the surface's 7 until 169 s)
        if f != want and guest['weather'] != host['weather']:
            report('weather', 'w', t, f"the host shows weather {host['weather']}{f' ({want} in the guest' + chr(39) + 's field)' if want != host['weather'] else ''}, "
                   f"the guest is set to {'its own forecast' if f < 0 else f}, {apart:.0f} m apart{where}")
        elif guest['weather'] >= 0 and guest['weather'] != f and guest['weather'] != host['weather'] and since >= fade_s and not (k == 2 and guest['weather'] == 9 and f in (2, 3, 7, 8)):
            # (a rain type in the Depths' below-height object reads as 9, CaveRain: research weather/W1 section 0, main+0x22e384)
            report('weather', 'w', t, f"weather {host['weather']} on the host, {guest['weather']} on the guest {since:.0f} s "
                   f"after it was set to the host's, {apart:.0f} m apart{where}")
        elif guest['weather'] >= 0 and guest['weather'] != f:
            _wx_fading.append(t)   # (not judged: said in the report, with its longest stretch)
    elif apart < 300 and host['weather'] >= 0 and guest['weather'] >= 0 and host['weather'] != guest['weather']:
        report('weather', 'w', t, f"weather {host['weather']} on the host, {guest['weather']} on the guest, {apart:.0f} m apart"
               " (an older record: the guest's set not recorded)")


def attack_effects(A, B, add):
    """each game's own Link's attack effects ("fx") against what the other game showed about that Link's stand-in
    ("fx_near"), within FX_MATCH_S"""
    for X, Y in ((A, B), (B, A)):
        near = [(e['t'], e['owner'], e['name']) for y in Y for e in y.get('fx_near', [])]
        ts = [y['t'] for y in Y]
        for x in X:
            if 'fx' in x:
                _has['fx'] = True
            for e in x.get('fx', []):
                xid, t = x['id'], e['t']
                j = min(range(len(Y)), key=lambda i: abs(ts[i] - t)) if Y else None
                if j is None or xid <= 0 or Y[j]['id'] <= 0 or abs(ts[j] - t) > 1.5:
                    continue
                y = Y[j]
                if t - joined_at.get((xid, y['id']), t) < JOIN_GRACE or not any(l['owner'] == xid for l in y.get('links', [])):
                    continue   # (joining, or that game does not show the Link: "link" says so)
                if dist(y['me']['p'], x['me']['p']) > 200:
                    continue   # (that game has not loaded the world about this Link)
                if any(o == xid and n == e['name'] and abs(tn - t) <= FX_MATCH_S for tn, o, n in near):
                    continue
                add('attack-effect-missing', f"{xid}/{e['name']}/{t:.3f}", t,
                    f"player {xid}'s {e['name']} at {e['p'][0]:.1f} {e['p'][1]:.1f} {e['p'][2]:.1f} is not shown about its "
                    f"stand-in in player {y['id']}'s game")


# (a noted drop or a weapon an enemy let go of (its events marked "letgo"), made as an object, is sent within
# LOOT_SEND_S while a Link of either game is within LOOT_REACH_M of it: the mirror sends a drop wherever it lies within
# that, not only within 20 m of a Link (coop_players.c LOOT_SEND_M; history/PLAN.md "Drops in both games wherever they lie":
# an archer's bow let go 35 m from both Links was never sent, and nothing judged it). The bound, from the records of
# the three days to 2026-11-22 (1026 audits): of 708 enemy drops made and sent, 706 went within 2 s of being made (p95
# 1.1 s); the two later, 13.2 and 34.6 s, had a Link within 3 m of them. A drop an enemy held once more after it was
# made (the record's "held" event: a let-go weapon picked up again, or a dying enemy's slot still listing it) is not
# sent while held, rightly: its sending is not judged by this bound, only its showing once sent)
LOOT_SEND_S = 5.0
LOOT_REACH_M = 100.0
LOOT_SHOW_S = 10.0   # and shown in the other game while it is sent, or this long after
LOOT_LATE_S = 260.0  # a note with no end this long after it (coop_enemy_loot.c gives one up after 4 min at most)
_loot_notes = []     # what loot_drops did not judge, said in the report


def _first_id(X):
    return next((x['id'] for x in reversed(X) if x.get('id', 0) > 0), 0)


def synced_dropper(name):
    """a dropper the enemy sync runs: an Enemy_, and since history/PLAN.md "Animals: one world" a horse or an animal (an Animal_
    or GameRomHorse actor but tack), whose drops (a deer's meat, a rupee rabbit's rupees) go to the other game as an
    enemy's do (coop_enemy_loot.c, the same entries)"""
    if name.startswith(('Enemy_', 'Animal_')):
        return True
    return name.startswith('GameRomHorse') and not name.startswith(('GameRomHorseSaddle', 'GameRomHorseReins'))


def loot_drops(A, B, add, logs):
    """each game's noted drops ("loot") against the copies the other game showed; an older record by counts (above)"""
    for X, Y, lx, ly in ((A, B, logs[0], logs[1]), (B, A, logs[1], logs[0])):
        xid, yid = _first_id(X), _first_id(Y)
        if not any('loot' in x for x in X):
            loot_by_counts(X, Y, lx, ly, xid, yid, add)
            continue
        _has['loot'] = True
        evs = sorted(((e['t'], e) for x in X for e in x.get('loot', [])), key=lambda v: v[0])
        # ("unreleased": a reserved drop, made asleep, whose item went while it slept: never in the world, so no loss;
        # coop_enemy_loot.c "Reserved drops". A Kokko reserves its egg when it loads, the tester's play of 2026-12-18)
        ends = {e['n'] for _, e in evs if e['ev'] in ('made', 'lost', 'unreleased')}
        # (and a let-go weapon that went away still in its enemy's slot, unmoved, where the drop request left it: a Yiga
        # rider's bow put away on its vehicle, the enemy tour of 2026-12-18; coop_enemy_loot.c "A let-go never released")
        unreleased = sum(1 for _, e in evs if e['ev'] == 'unreleased' and not e.get('letgo'))
        unreleased_lg = [e for _, e in evs if e['ev'] == 'unreleased' and e.get('letgo')]
        asleep = 0   # (reserved notes with no end: their item may sleep as long as its dropper is there)
        held = {e['id'] for _, e in evs if e['ev'] == 'held'}   # (made drops an enemy held again: their numbers)
        others = 0
        for t, e in evs:
            if e['ev'] == 'held':
                continue
            if not synced_dropper(e.get('by', '')):
                others += e['ev'] == 'noted'
                continue
            what = f"player {xid}'s {e['by']} {'let go of' if e.get('letgo') else 'dropped'} {e['name']} at {e['p'][0]:.1f} {e['p'][1]:.1f} {e['p'][2]:.1f}"
            subj = f"{xid}/{e['n']}"
            if e['ev'] == 'lost':
                add('loot-missing', subj, t, f"{what}: never sent ({e.get('why', '?')}), so player {yid}'s game has none")
            elif e['ev'] == 'noted' and e['n'] not in ends and e.get('resv'):
                asleep += 1
            elif e['ev'] == 'noted' and e['n'] not in ends and X[-1]['t'] - t > LOOT_LATE_S:
                add('loot-missing', subj, t, f"{what}: noted, and neither made nor given up by the record's end")
            elif e['ev'] == 'made':
                sent = [x for x in X if t - 1 <= x['t'] and any(o['id'] == e['id'] for o in x.get('sent', []))]
                # (shown by the other game within LOOT_SEND_S: sent, though no snapshot of this game's caught it in its list.
                # The record is one snapshot a second, and a drop that goes within a second of being made is in none: the
                # tester's play of 2026-12-18, a Bokoblin's BokoblinPipe made 5 ms after one snapshot of game 1's and gone
                # before the next, while game 2's snapshot between showed its copy)
                if any(c['owner'] == xid and c['id'] == e['id'] for y in Y if t - 1 <= y['t'] <= t + LOOT_SEND_S
                       for c in y.get('copies', []) + y.get('held', [])):
                    continue
                # (excused for a let-go weapon only: an enemy takes a weapon up again, and a dying enemy's slot lists its
                # let-go weapon a moment, rightly unsent. A noted item listed as held was the boss's horn in drops-far2 and
                # drops-far3, held by the one archer that had fused an ElectricalFruit to its arrow, in a slot or fused
                # by its links, and never picked up [guess: a link left to the fruit, whose memory the horn took]: the
                # other game never showed it, so it is judged)
                if (not sent or sent[0]['t'] - t > LOOT_SEND_S) and e['id'] in held and e.get('letgo'):
                    _loot_notes.append(f"{what}: made as object {e['id']}, held by an enemy again, "
                                       + (f"sent {sent[0]['t'] - t:.0f} s after it was made" if sent else "never sent") + " (its sending not judged)")
                    if not sent:
                        continue
                elif not sent or sent[0]['t'] - t > LOOT_SEND_S:
                    near = [x for x in X if t <= x['t'] <= t + LOOT_SEND_S]
                    yn = [y for y in Y if t <= y['t'] <= t + LOOT_SEND_S]
                    if any(dist(x['me']['p'], e['p']) < LOOT_REACH_M for x in near) or any(dist(y['me']['p'], e['p']) < LOOT_REACH_M for y in yn):
                        add('loot-missing', subj, t, f"{what}: made as its object {e['id']}, not sent within {LOOT_SEND_S:.0f} s "
                            f"though a Link was within {LOOT_REACH_M:.0f} m of it")
                    else:
                        _loot_notes.append(f"{what}: made as object {e['id']}, not sent while both Links were over {LOOT_REACH_M:.0f} m off (not judged)")
                    continue
                t0, t1 = sent[0]['t'], sent[-1]['t'] + LOOT_SHOW_S
                shown = any((c['owner'] == xid and c['id'] == e['id']) for y in Y if t0 - 1 <= y['t'] <= t1
                            for c in y.get('copies', []) + y.get('held', []))
                if shown:
                    continue
                if len(sent) < 3:
                    _loot_notes.append(f"{what}: sent as object {e['id']} in {len(sent)} snapshot(s) only (not judged)")
                    continue
                if all(dist(y['me']['p'], e['p']) > 200 for y in Y if t0 <= y['t'] <= t1):
                    _loot_notes.append(f"{what}: player {yid}'s Link over 200 m off while it was sent (not judged)")
                    continue
                add('loot-missing', subj, t, f"{what}: sent as its object {e['id']} for {sent[-1]['t'] - t0:.0f} s, and "
                    f"player {yid}'s game never showed a copy of it")
        if others:
            _loot_notes.append(f"player {xid}: {others} noted drop(s) of droppers that are not enemies (not judged)")
        if asleep:
            _loot_notes.append(f"player {xid}: {asleep} reserved drop(s) still waiting at the record's end, their item asleep or never bound (not judged)")
        if unreleased:
            _loot_notes.append(f"player {xid}: {unreleased} reserved drop(s) whose item went before it was released (never in the world, not judged)")
        for e in unreleased_lg:
            _loot_notes.append(f"player {xid}'s {e['by']} let go of {e['name']} at {e['p'][0]:.1f} {e['p'][1]:.1f} {e['p'][2]:.1f}, which went "
                               f"away still in its slot ({e.get('why', '?')}): never in the world, not judged")


ASK_RE = re.compile(r"coop: en: loot: (?:a dying enemy's drop|(\S+)'s drop) asks for (\S+?)[: ]")
MADE_RE = re.compile(r"coop: I made (\S+) \(number ([0-9a-f]+)\)")
COPY_RE = re.compile(r"coop: slot \d+: a copy of object (\d+) \((\S+)\) is here")


def _log_lines(path):
    if not path or not os.path.exists(path):
        return []
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.readlines()


def loot_by_counts(X, Y, lx, ly, xid, yid, add):
    """an older record: each name a drop asked for (X's log) against the objects of it X sent as made (its audit, else
    its "I made" lines) and the copies Y showed (its audit, else its "a copy of object" lines). The log lines are capped
    (40 asks, 60 makes, 20 copies), so counts can miss, never invent, a drop"""
    lines = _log_lines(lx)
    asks = Counter()
    for ln in lines:
        m = ASK_RE.search(ln)
        if m and (m.group(1) is None or synced_dropper(m.group(1))):
            asks[m.group(2)] += 1
    if not asks:
        return
    made = {}
    for x in X:
        for o in x.get('sent', []):
            if not o['id'] & 0x80000000:
                made.setdefault(o['id'], o['name'])
    src = 'its audit'
    if not X:
        src = 'its log'
        for ln in lines:
            m = MADE_RE.search(ln)
            if m:
                made.setdefault(int(m.group(2), 16), m.group(1))
    shown = {c['id'] for y in Y for c in y.get('copies', []) + y.get('held', []) if c['owner'] == xid}
    if not Y:
        shown = {int(m.group(1)) for m in (COPY_RE.search(ln) for ln in _log_lines(ly)) if m}
    t = X[0]['t'] if X else 0.0
    mc = Counter(made.values())
    for name, n in sorted(asks.items()):
        if n > mc.get(name, 0):
            add('loot-missing', f"{xid}/{name}/asked", t, f"player {xid}'s game asked for {n} {name} by enemies' drops and sent "
                f"{mc.get(name, 0)} as made objects ({src}; an older record: by counts from the log)")
        lost = sum(1 for i, nm in made.items() if nm == name and i not in shown)
        if lost:
            add('loot-missing', f"{xid}/{name}/shown", t, f"player {xid}'s game sent {lost} {name} as made objects that player "
                f"{yid}'s game never showed ({'its audit' if Y else 'its log'}; an older record: by counts)")


NOT_CHECKED = ('Not checked here: enemies and their blows (tools/coop/check.py); the effect actors no game sends (a '
               'fused material\'s fields and the element system\'s products: each game makes its own or none) beyond '
               '"long-lived-effect"; a loose object\'s copy outliving its owner\'s actor (ghost is judged for effects '
               'and arrows only); attack effects other than the names under attack-effect-missing, and how one plays '
               'out once shown; the animations and ride a Link sends against what its stand-in plays (recorded, not '
               'compared); an object\'s rotation; fire, wetness and the other element state (coop_elem.c); Zonai '
               'contraptions (the record\'s "ents", "loose" and "bonds" are not compared); a guest\'s weather in the '
               f'{WEATHER_FADE_S:.0f} s after it is set to the host\'s, while it fades, in a record without the weather\'s '
               'state (counted above); sounds; what a '
               'player sees on screen (the pictures are for that).')


def loot_logs_only(la, lb):
    """--loot-logs: loot-missing from two games' logs alone (a play whose audit is gone), by counts"""
    found = []
    add = lambda kind, subj, t, text: found.append(text)
    loot_by_counts([], [], la, lb, 'A', 'B', add)
    loot_by_counts([], [], lb, la, 'B', 'A', add)
    for text in found:
        print(f'loot-missing: {text}')
    print('no mismatches' if not found else f'{len(found)} loot-missing')
    return 1 if found else 0


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    show_all = '--all' in sys.argv
    if '--loot-logs' in sys.argv and len(args) == 2:
        return loot_logs_only(args[0], args[1])
    if len(args) != 2:
        print(__doc__)
        return 2
    A, B = list(record.rows(args[0])), list(record.rows(args[1]))
    if not A or not B:
        print(f'no snapshots: {len(A)} in {args[0]}, {len(B)} in {args[1]}')
        return 2
    seen = defaultdict(list)   # (kind, subject) -> [(t, text)] per pair index
    pairs = 0
    joined = 0   # pairs in which both games had joined (an id): the only ones check_way compares
    bi = 0
    prev = (None, None)
    for ai, a in enumerate(A):
        while bi + 1 < len(B) and abs(B[bi + 1]['t'] - a['t']) <= abs(B[bi]['t'] - a['t']):
            bi += 1
        b = B[bi]
        if abs(b['t'] - a['t']) > 0.5:
            continue
        found = []
        check_pair(a, prev[0], b, prev[1], lambda kind, subj, t, text: found.append((kind, subj, t, text)))
        for kind, subj, t, text in found:
            seen[(kind, subj)].append((pairs, t, text))
        prev = (a, b)
        pairs += 1
        joined += a.get('id', 0) > 0 and b.get('id', 0) > 0
    attack_effects(A, B, lambda kind, subj, t, text: seen[(kind, subj)].append((-1, t, text)))
    loot_drops(A, B, lambda kind, subj, t, text: seen[(kind, subj)].append((-1, t, text)),
               [os.path.join(os.path.dirname(os.path.abspath(a)), 'totk.log') for a in args])
    # held for two pairs in a row
    kinds = defaultdict(list)
    for (kind, subj), hits in seen.items():
        runs = hits if kind in INSTANT else [h for i, h in enumerate(hits) if (i > 0 and hits[i - 1][0] == h[0] - 1) or
                                             (i + 1 < len(hits) and hits[i + 1][0] == h[0] + 1)]
        if runs:
            kinds[kind].append((subj, runs))
    t0 = min(A[0]['t'], B[0]['t'])
    print(f'{pairs} paired snapshots ({len(A)} and {len(B)}), players {A[-1]["id"]} and {B[-1]["id"]}')
    failures = 0
    order = ['link', 'link-place', 'link-still', 'link-life', 'link-gear', 'link-hands', 'link-fuse', 'link-dye', 'object', 'object-place', 'stale', 'dup', 'dead',
             'ghost', 'long-lived-effect', 'attack-effect-missing', 'loot-missing', 'time', 'weather', 'weather-state']
    for kind in order:
        if kind not in kinds:
            continue
        items = kinds[kind]
        n = sum(len(r) for _, r in items)
        failures += 1
        print(f'{kind}: {len(items)} subject(s), {n} snapshot(s)')
        for subj, runs in sorted(items, key=lambda x: x[1][0][1]):
            for i, (_, t, text) in enumerate(runs if show_all else runs[:1]):
                print(f'  {t - t0:7.1f} s  {text}' + ('' if show_all or len(runs) == 1 else f'  (x{len(runs)})'))
    if _wx_fading:   # (stretches: snapshots under 1.5 s apart)
        runs, start, last = [], _wx_fading[0], _wx_fading[0]
        for t in _wx_fading[1:]:
            if t - last > 1.5:
                runs.append(last - start)
                start = t
            last = t
        runs.append(last - start)
        print(f'weather not judged in {len(_wx_fading)} snapshot(s): the guest, set to the host\'s, still faded to it '
              f'(under {WEATHER_FADE_S:.0f} s; the longest stretch {max(runs) + 1:.0f} s)')
    if _tod_guest_stood:
        print(f"time not judged in {len(_tod_guest_stood)} snapshot(s) more than 180 game seconds apart: the guest's "
              "own clock stood (its menu or a load) or ran again under 5 s before (it is set to the host's only once it "
              "runs)")
    for vid, n in sorted(_in_menu.items()):
        print(f'places not judged in {n} snapshot(s) of player {vid}\'s game: it sat in a menu or a load (its world paused)')
    if not _has['st']:
        # (a record whose games sent no object at all says so: the eleventh survey's six runs with this line, Giant,
        # Golem, Golem_Fort, Golem_Little, LikeLike and Sandworm, sent none, and "an older record" was read as ghosts)
        if _has['sent']:
            print('ghost: not judged (an older record: its sent objects carry no actor state)')
        else:
            print('ghost: not judged (neither game sent an effect, an arrow or any other object)')
    if not _has['fx']:
        print('attack-effect-missing: not judged (an older record: no attack effects recorded)')
    if not _has['loot']:
        print('loot-missing: an older record (no noted drops recorded): judged by counts from the logs beside it')
    for note in _loot_notes[:20]:
        print(f'loot-missing: {note}')
    print()
    print(NOT_CHECKED)
    # Nothing compared is not a pass: two audits that never met in time, or games that never joined, printed
    # "no mismatches" and exited 0 (code review, 2026-11-17).
    if joined < 10:
        print(f'not judged: only {joined} paired snapshots with both games joined (10 needed)')
        return 2
    print('no mismatches' if not failures else f'{failures} kind(s) of mismatch')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
