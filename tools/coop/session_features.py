"""The features new since net 48 in a closed play session: for each, did it act, did anything refuse or fail, or was it
never reached. One line each, by name, so a morning's judging reads one table.

    .venv\\Scripts\\python.exe tools\\coop\\session_features.py [build\\sessions\\<start time>]   (the newest when left out)
    .venv\\Scripts\\python.exe tools\\coop\\session_features.py --check-formats

Reads each game's totk.log in the session (1\\ and 2\\, as tools\\coop\\play_two.ps1 keeps them). Every feature is known
by its own count lines, whose format strings below are copied from the runtime's rt_log calls: --check-formats says
which of them no longer appear in runtime\\*.c, so a changed line is caught before a session is misread
(tests\\coop_static_check.py runs it, check 6). session_report.py prints this table after the census, and
session_findings.py writes it into the session's findings file.

Each field of a format is read as one of: act (the feature did its work), ref (a refusal: the feature turned something
away on purpose, by a rule), fail (it meant to and could not), info (shown, not judged: that its code was reached), or -
(not counted). A count line carries running totals
("so far") unless marked: sum (a count of the last second or ten, added over the session) or max (a level, its
highest). A field named in several lines is read as its highest last value. A feature with no count line in either game
was never reached: switched off, not in that session's exe, or nothing came to it (most count lines print only once
something did).
"""
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# (name, setting, [(format, [field spec per conversion])]); a spec is '-' or 'role:key' or 'role:key:sum|max'
FEATURES = [
    ('A real two-player fight', 'TOTK_COOP_EN_TWO_FIGHT', [
        ("coop: en: two: %u changes of the owner's choice, %u switches refused at the adopter, %u nearness offers held "
         "back, %u writes of slot 0, %u noticed by the other player only, %u calls of the adopter (%u on an enemy run here "
         "with a player parked), in all",
         ['act:choicechanges', 'ref:adopterrefused', 'ref:offersheld', 'act:slot0writes', 'act:noticedbyother',
          'info:adoptercalls', 'info:adoptercallsparked']),
        ("coop: en: two: together: %u of the game's switches taken as the choice (the two players within 2 m of each "
         "other), in all", ['info:takentogether'])]),
    ('The struck turn (two-player fight)', 'TOTK_COOP_EN_TWO_STRUCK', [
        ('coop: en: two: struck: %u turned to the other player who struck them, %u turned back to this game\'s Link that '
         'struck them, %u struck hand-over offers held back (the enemy fights its striker here), in all',
         ['act:turned', 'act:turnedback', 'ref:offersheld'])]),   # (an offer held by the rule, as the fight's own line reads it)
    ("The resident player's place asked by an enemy fighting the other player", 'TOTK_COOP_EN_TWO_PLAYERPOS', [
        ("coop: en: two: player place: %u asks of the resident player's place by enemies run here, %u answered with the "
         "other player's (the enemy's choice), in all",
         ['info:asked', 'act:answeredother'])]),
    ("The camera asked by an enemy fighting the other player", 'TOTK_COOP_EN_TWO_CAMERA', [
        ("coop: en: two: camera: %u asks of the camera by enemies run here, %u answered with the other player's camera "
         "(the enemy's choice), in all",
         ['info:asked', 'act:answeredother'])]),
    ("A place in any player's view (the Octorok's spring-out)", 'TOTK_COOP_EN_ANY_VIEW', [
        ("coop: en: view: place: %u asks whether a place is in view that this game's camera said no to, by enemies run "
         "here, %u answered yes by another player's camera, in all",
         ['info:asked', 'act:answeredyes'])]),
    ("An enemy's vehicle held up in the copy's game", 'TOTK_COOP_EN_CARRY_HOLD', [
        ("coop: en: carry: %llu messages sent, %llu taken, %llu refused; the root moved by speed %llu times, left at rest "
         "%llu, the build put at once %llu (its parts given their owner's speed %llu), the root driven while farther than "
         "%.1f m %llu; %llu loose part puts; %llu parts found by name; %llu cached parts let go of (gone or another actor); "
         "parts destroyed: told %llu, applied here %llu, none of the key here %llu; a copy's game's destroy applied to a "
         "part held here %llu",
         ['-', '-', 'ref:refused', '-', '-', 'info:putsatonce', 'act:stilled', '-', 'act:farspeed', '-', '-', '-', '-',
          '-', 'fail:nokey', '-'])]),
    ('Hit switches', 'TOTK_COOP_SWITCH', [
        ('coop: switch: %d hit switches here; sent %u, taken %u, already so %u; not taken: sender not in this map %u, '
         'switch or its blackboard not here within 10 s %u, queue full %u; AI-thread writes dropped as their slot changed '
         "hands %u; a switch's set-bool calls that write nothing (the node's gate) %u",
         ['-', 'act:sent', 'act:taken', '-', 'ref:notmap', 'fail:nobb', 'fail:full', 'fail:moved', 'info:gated'])]),
    ('Floor plates under a stand-in (watch)', 'TOTK_COOP_PLATE_WATCH', [
        ("coop: plate: %s %llx pressed by player %d's stand-in here: its button %.1f cm down (%u seconds a stand-in stood "
         "on a plate, %u down, %u up)", ['-', '-', '-', '-', '-', 'act:down', 'fail:up']),
        ("coop: plate: %s %llx: player %d's stand-in stands on it here but its button is not down (%.1f cm; %u seconds a "
         "stand-in stood on a plate, %u down, %u up)", ['-', '-', '-', '-', '-', 'act:down', 'fail:up'])]),
    ('Fuse a world object', 'TOTK_COOP_FUSE_TAKE', [
        ("coop: fuse: player %d's object %u (%s) is fused to this Link's gear here: its owner is told, as a pick-up, and it "
         "is no copy any more (%u so far)", ['-', '-', '-', 'act:pickup']),
        ("coop: fuse: my made %s (number %u) fused here went away: no longer listed, so every other game's copy goes (%u "
         "so far; %u kept as the attachment)", ['-', '-', 'act:mygone', 'act:mykept']),
        ("coop: fuse: my made %s (number %u) fused here is kept as the attachment: no longer listed, so every other game's "
         "copy goes (%u so far; %u went away)", ['-', '-', 'act:mykept', 'act:mygone']),
        ('coop: fuse: %s (key %08x) fused here: every game is told to take its own away (%u so far)', ['-', '-', 'act:told']),
        ('coop: fuse: player %d sent over 30 fused-object notices in a second: the rest dropped (%u so far)', ['-', 'ref:cap']),
        ('coop: fuse: player %d fused %s (key %08x): none of it here (%u so far)', ['-', '-', '-', 'fail:none']),
        ("coop: fuse: player %d fused %s (key %08x): its Link is over 40 m from this game's: refused (%u so far)",
         ['-', '-', '-', 'ref:far']),
        ("coop: fuse: player %d fused %s (key %08x): this game's taken away (%u so far; %u refused far, %u not here)",
         ['-', '-', '-', 'act:taken', 'ref:far', 'fail:none'])]),
    ('Gone log (late join: destroyed things)', 'TOTK_COOP_GONE_LOG', [
        ("coop: gone log: %u destroyed here, %u taken from a notice, %u heard in catch-ups (%u refused, %u of another life, "
         "%u past the inbox); %u applied, %u trees cut, %u not done here yet; %u back (dropped), %u guarded (dropped), %u "
         "entities (dropped), %u past a sender's cap, %u oldest dropped (log full); %u sent in %u messages, %u not sent (%u "
         "messages: a queue full)",
         ['act:destroyed', '-', '-', 'ref:refused', 'ref:life', 'fail:inbox', 'act:applied', 'act:cut', '-', '-', '-', '-',
          'ref:cap', 'fail:logfull', 'act:sent', '-', 'fail:notsent', '-'])]),
    ('Tree cuts', '', [
        ('coop: tree cut: %u cuts told (%u pieces), %u applied here (%u found by place, not key), %u not found; %u pieces '
         'made here, %u not made', ['act:told', '-', 'act:applied', '-', 'fail:notfound', '-', 'fail:notmade'])]),
    ("Animals' terror of a stand-in", 'TOTK_COOP_AN_STANDIN_TERROR', [
        ("coop: an: terror: %u given off by the other players' stand-ins in the last second, %u not (no emitter); animals "
         "run here targeting another player's stand-in now %d, this game's Link %d",
         ['act:given:sum', 'fail:noemit:sum', 'act:targeting:max', '-'])]),
    ('Disguised Yiga hidden by the other game', 'TOTK_COOP_STORY_DISGUISE', [
        ("coop: story: the disguised %s %llx stands within %.0f m of another game's revealed Yiga: hidden here (not drawn, "
         "not talked to, not touched; %u hidden, %u shown again so far)", ['-', '-', '-', 'act:hidden', 'act:shown']),
        ('coop: story: the disguised %s %llx shown again (no revealed Yiga beside it, no Link within %.0f m; talk %s; its '
         'game switched its talk on %u times while hidden; %u hidden, %u shown again, %u gone so far; %u contact pairs of '
         'hidden NPCs refused)', ['-', '-', '-', '-', '-', 'act:hidden', 'act:shown', '-', 'ref:contacts']),
        ('coop: story: the disguised %s %llx hidden here is gone (deleted, or another actor at its address): let go with '
         'nothing written (%u gone so far; %u contact pairs of hidden NPCs refused)', ['-', '-', '-', 'ref:contacts'])]),
    ('Recall (objects)', 'TOTK_COOP_RECALL', [
        ("coop: recall: %s %s rewound by this Link: this game's to move now, as a grab makes it (%u such here; all: %u, "
         "%u, %u, %u)", ['-', '-', 'act:rewound', '-', '-', '-', '-'])]),
    ("Recall (an enemy's projectile)", 'TOTK_COOP_RECALL', [
        ("coop: en: recall: this Link rewinds %s %llx, %s's projectile %08x/%d: stated to the others (%u recalls)",
         ['-', '-', '-', '-', '-', 'act:stated']),
        ("coop: en: recall: player %d rewinds %08x/%d of enemy %016llx: this game's %llx follows it (phase %u; %u "
         "followed, %u with none here)", ['-', '-', '-', '-', '-', '-', 'act:followed', 'fail:nonehere'])]),
    ('Slow motion', 'TOTK_COOP_EN_SLOW_ASK, TOTK_COOP_EN_SLOW_STATE', [
        ("coop: en: slow: asks sent %u; frames an owned enemy ran at another game's asked slow %u; asks refused: lookups "
         "from farther than 50 m %u, frames of an ask held past 15 s %u, rates outside 0.02..1 %u; calcs not scaled: its "
         "own step path (actor+0x5ac bit 0) %u, a step record not on the call's stack %u",
         ['act:asks', 'act:applied', 'ref:far', 'ref:long', 'ref:badrate', 'fail:ownpath', 'fail:notstack']),
        ("coop: en: slow: %u states of this game's slowed enemies (time rate under 1), %u frames a copy here played its "
         "owner's slow motion", ['act:states', 'act:played'])]),
    ('Boss phase flags', 'TOTK_COOP_BOSS_FLAGS', [
        ("coop: boss: phase flags sent %u, taken %u, already set here %u; not sent (no player in this fight) %u, not taken "
         "(this Link not in the sender's fight) %u; events after a phase flag %u",
         ['act:sent', 'act:taken', '-', '-', 'ref:notfight', '-'])]),
    ('Koroks found together', '', [
        ('coop: korok: %u found here and told (%u by IsChecked, %u by Appear); %u heard from another game, %u of them set '
         'here, %u appeared here already, %u not loaded here yet; %u dropped (queue full); %u turned found within 2 s of '
         'loading (not told); %u past the 2048 kept; %u messages refused (sender); discovery events played %u (wait %.1f s '
         'on average, %.1f s at most), not within 120 s %u; catch-up lists: %u sent (%u Koroks), %u heard (%u Koroks, %u '
         'new here); scans a heard Korok waited to settle %u; list hashes past a sender\'s cap %u, heard ones not relayed '
         '(not seen here) %u; scans Appear unreadable past 5 s, taken as none %u, scans with no IsChecked %u',
         ['act:told', '-', '-', '-', 'act:set', '-', '-', 'fail:dropped', '-', 'fail:past2048', 'ref:sender', 'act:events',
          '-', '-', 'fail:notwithin120', '-', '-', '-', '-', '-', '-', '-', '-', '-', '-'])]),
    ('Korok catch-up (late join)', '', [
        ('coop: korok: catch-up to player %d: %u Koroks (%d found here, %d heard of)', ['-', 'act:koroks:sum', '-', '-']),
        ('coop: korok: %u found here and told (%u by IsChecked, %u by Appear); %u heard from another game, %u of them set '
         'here, %u appeared here already, %u not loaded here yet; %u dropped (queue full); %u turned found within 2 s of '
         'loading (not told); %u past the 2048 kept; %u messages refused (sender); discovery events played %u (wait %.1f s '
         'on average, %.1f s at most), not within 120 s %u; catch-up lists: %u sent (%u Koroks), %u heard (%u Koroks, %u '
         'new here); scans a heard Korok waited to settle %u; list hashes past a sender\'s cap %u, heard ones not relayed '
         '(not seen here) %u; scans Appear unreadable past 5 s, taken as none %u, scans with no IsChecked %u',
         ['-'] * 15 + ['act:lists', '-', 'act:heard', '-', 'act:new', '-', 'ref:cap', '-', '-', '-'])]),
    ('Korok carried to its friend', '', [
        ('coop: korok: carry: %u carried here, %u cleared here (%u told), %u clears heard from another game, %u of them '
         'cleared here too, %u not within %.0f s',
         ['act:carried', 'act:cleared', '-', '-', 'act:clearedtoo', 'fail:notwithin', '-'])]),
    ("Quest props left to their story's game", 'TOTK_COOP_STORY_OBJ', [
        ("coop: %s made %.1f m from this Link while this game plays an event: its story's, left to this game until a player "
         "holds it (%u so far)", ['-', '-', 'act:left'])]),
    ("A copy in its game's story event", 'TOTK_COOP_EN_EVENT_COPY', [
        ('coop: en: event: the copy %s %llx %s (%u frames performing, %u event runs and %u ticks let through, %u resumes, '
         '%u given up at five minutes, %u deaths and drops of itself refused, %u of others let through so far)',
         ['-', '-', '-', 'act:frames', 'act:runs', '-', '-', 'fail:givenup', 'ref:deaths', '-']),
        ("coop: en: event: the copy %s %llx's event asked %s (main+%#llx, from main+%#llx): refused, its owner's decides "
         "(%u so far)", ['-', '-', '-', '-', '-', 'ref:asked'])]),
    ('Link groups (minions, the army)', 'TOTK_COOP_EN_LINK_GROUPS', [
        ('coop: en: own: %s %016llx is owned with %s %016llx: %s (%u linked minions, %u army members so far; %u mount pairs '
         'left out)', ['-', '-', '-', '-', '-', 'act:minions', 'act:army', '-'])]),
    ('Weak points broken', '', [
        ("coop: en: weak point: %s's %s (entry %d) broke here: the others are told (%u so far)", ['-', '-', '-', 'act:told']),
        ("coop: en: weak point: player %d's %s (entry %d) broke there: this game's broken too, its life taken (%u so far; "
         "%u told, %u not found, %u gone in an unload, %u refused far, %u refused for their index)",
         ['-', '-', '-', 'act:applied', 'act:told', 'fail:notfound', '-', 'ref:far', 'ref:index']),
        ("coop: en: weak point: player %d's break names entry %d of enemy %016llx, which has %u here: refused (%u so far)",
         ['-', '-', '-', '-', 'ref:index']),
        ("coop: en: weak point: player %d's break of %s (entry %d): its Link is not within 60 m of the enemy here: refused "
         "(%u so far)", ['-', '-', '-', 'ref:far'])]),
    ('Horses: taming, stables, own horse', '', [
        ("coop: spawn sync: %s made with its owner's coat %d and feet %d (%u so far)", ['-', '-', '-', 'act:coat']),
        ("coop: spawn sync: %s's stated coat %d and feet %d are out of the game's ranges (0..40, 0..2): made with its own "
         "(%u so far)", ['-', '-', '-', 'ref:range']),
        ("coop: an: left: %u horses the owned-horse manager removed here (a stable's register-and-leave, a put-away), "
         "ended in every game", ['act:left:sum']),
        ("coop: mount: %s %016llx is this game's player's own horse, run by another game with no one on it: taken back (%u "
         "so far)", ['-', '-', 'act:back'])]),
    ('Placed enemy one game skips (placed copy)', 'TOTK_COOP_EN_PLACED_COPY', [
        ('coop: en: placed: %016llx %s: %s (made %u, refused %u, by conditions %u, create-mask set %u, marks full %u, kept '
         '%u, its own again %u, flag not found %u, takes refused %u, set reads again %u, given up %u)',
         ['-', '-', '-', 'act:made', 'ref:refused', '-', '-', 'fail:marksfull', '-', '-', 'fail:noflag', 'ref:takes', '-',
          'fail:givenup'])]),
    ('Enemy gone near a Link, ended everywhere', 'TOTK_COOP_EN_GONE_NEAR', [
        ("coop: en: own: %s %016llx/%u epoch %u gone here: %s (reason %u, from main+%#llx; %.0f m from this game's Link): "
         "%s (ended: AI %u, near %u; offered: unload %u, far %u; notes not used: another entry's %u, an AI delete the actor "
         "outlived %u)", ['-'] * 9 + ['act:ai', 'act:near', '-', '-', '-', '-'])]),
    ("A copy's part woken with its owner's", 'TOTK_COOP_EN_PART_WAKE', [
        ("coop: en: part: the copy %s %llx (record %d/%d of %s %llx's Shooter) asleep while its owner's is awake: woken "
         "(reason 5): %s (%u woken, %u still asleep so far)", ['-'] * 7 + ['act:woken', 'fail:asleep'])]),
    ("A copy's warm-up (inert fallback)", 'TOTK_COOP_EN_WARM_INERT', [
        ('coop: en: warm: %s %llx (%s) left its warm-up at frame %u: its interrupt graph %s; %u runner entries turned away '
         'in it%s (all so far: %u started, %u not by 30 frames, %u frames, %u entries turned)',
         ['-'] * 7 + ['act:started', 'fail:late', '-', '-']),
        ("coop: en: warm: inert fallback, kind %s: %llx's interrupt graph had not started by frame %d of its warm-up (%u "
         "runner entries turned away): its runners pass again until it has (%u so far)",
         ['-', '-', '-', '-', 'fail:fallback'])]),
    ('Dropped weapons (copies, pick-ups)', 'TOTK_COOP_EN_DROP_OWN', [
        ("coop: en: drops: %u dropped by the copies, %u paired with their owner's object, %u taken by this Link first, %u "
         "picked up by a copy, %u let go to an enemy's hand by the mirror, %u never paired (deleted); %u looks at a weapon "
         "on a Shooter's list but in no hand (kept paired)",
         ['act:dropped', 'act:paired', 'act:taken', 'act:picked', '-', 'fail:neverpaired', '-'])]),
    ('Swarms (Keese, Bees, flocks)', 'TOTK_COOP_EN_FLOCK', [
        ("coop: en: flock: %llu messages sent, %llu taken, %llu refused, %llu member puts; this copy %d members, its "
         "owner's %u, at %.2f between its two newest; the swarm calc's turn rewrite turned off on a copy %llu times, put "
         "back %llu", ['act:sent', 'act:taken', 'ref:refused', 'act:puts', '-', '-', '-', '-', '-'])]),
    ('Birds, fish and insects', 'TOTK_COOP_AN_SMALL', [
        ("coop: an: small: %d birds, fish, insects and bird swarms run here, %d copies of another game's (table %d "
         "entries); all animals over 10 s: %u states, %u KB a second of the %u KB budget, %u frames of one dropped a tier "
         "by it; insects: %u taken in near a Link, %u asks far from every Link (asked again in half a second)",
         ['-', 'act:copies:max', '-', '-', '-', '-', 'fail:tierdrop:sum', 'act:insects:sum', '-'])]),
    ('An animal to the nearer player', 'TOTK_COOP_AN_NEARER', [
        ("coop: en: own: %s %016llx/%u epoch %u offered to player %d (its Link is %.1f m from it, this game's %.1f m; an "
         "animal %s; %u so offered)", ['-', '-', '-', '-', '-', '-', '-', '-', 'act:offered']),
        ("coop: en: own: %s %016llx/%u epoch %u kept: an animal this game no longer runs, %s (this game's Link %.1f m from "
         "it, the nearest other %.1f m; %u so kept)", ['-', '-', '-', '-', '-', '-', '-', 'ref:kept'])]),
    ('Dragons', '', [
        ("coop: dragon: %d here; %u states sent, %u frames following another game's (%u trimmed, %u put at once, %u not: a "
         "mode or mover off, %u not: another rail), %u owner changes, %u refused; shots: %u of this game's stated, %u of "
         "its own refused (it follows), %u of the owners' made here, %u dropped",
         # (each a count of the last second, taken with atomic_exchange: added over the session. The line prints only
         # with TOTK_COOP_DEBUG=1, as play_two.ps1 sets it)
         ['-', 'act:sent:sum', 'act:following:sum', '-', '-', 'fail:modeoff:sum', 'fail:rail:sum', '-', 'ref:refused:sum',
          '-', '-', 'act:shots:sum', 'fail:shotsdropped:sum'])]),
    ("The other players' arrow trails", '', [
        ("coop: arrow trail: the copy of player %d's %s %u: its flight's start run here, its trail made (%u made, %u with "
         "no flight object, %u ended)", ['-', '-', '-', 'act:made', 'fail:noflight', '-'])]),
    ('Water and lava waves (one host)', 'TOTK_COOP_WAVE', [
        ("coop: wave: %u statements sent as the host; %u nodes took the host's phases, %u put right since; %u without a "
         "placement, %u reads of a node no longer live skipped", ['act:sent', 'act:took', 'act:putright', 'fail:noplace', '-'])]),
    ('Temple stages and shrines as maps', '', [
        ('coop: map: this Link is now in %s (map %u; %u changes, %u temple stages entered): the others count it absent '
         'while in another map than theirs', ['-', '-', 'act:changes', 'act:stages'])]),
    ('Element sync by map and height', 'TOTK_COOP_ELEM_MAP, TOTK_COOP_ELEM_LAYER', [
        ('coop: elem: cells mine %d, copied %u, not shown %u; things mine %d, copied %d; requests %u, reactions dropped %u, '
         'contacts dropped %u, spread heat undone %u, mirrored projectiles made inert %u; strikes mine %u, shown %u, at '
         'another player not made %u, reactions from shown-only actors dropped %u; not taken: cells from another map %u, at '
         'another height %u, from another layer (no height) %u, strikes from another map %u',
         # (cells copied and things copied are levels, what is copied now: read as their highest, not their last)
         ['-', 'act:cells:max', '-', '-', 'act:things:max', '-', '-', '-', '-', '-', '-', 'act:strikes', '-', '-', 'ref:cellmap',
          'ref:cellheight', 'ref:celllayer', 'ref:strikemap'])]),
    ('Sages in the other game', '-', [
        ("coop: sage: %.0f bytes a second sent (%llu states); heard %u, refused as bad %u; copies here %d (made %u, deleted "
         "%u, gone and made again %u); runner calls turned away %u, nodes refused %u, brains emptied %u (record not found "
         "%u), follower registrations refused %u, copies found in a follower slot %u, offers taken back %u; slots rewritten between plays %u; "
         "effects and sounds told %u, made on copies %u (ended %u, aged %u, left no handle %u), copies' own refused %u, "
         "dropped %u, bad %u",
         ['-', 'act:states', 'act:heard', 'fail:bad', '-', 'act:made', '-', '-', '-', '-', '-', 'fail:norecord', '-', '-', 'info:offers',
          '-', '-', 'act:fx', '-', '-', '-', '-', 'fail:fxdropped', '-'])]),
    ("A holder child its owner's graph makes (a camp member's meal meat), on its copy", 'TOTK_COOP_EN_HOLDKID', [
        ("coop: en: holder child: %u keys noted at the create node, %u told live, %u told gone, %u not items; %u words "
         "taken, %u children made, %u makes failed, %u deleted, %u with no such key, %u words refused, %u asked again with no child, in all",
         ['info:noted', 'act:toldlive', 'act:toldgone', 'info:notitems', 'info:taken', 'act:made', 'fail:makefailed',
          'act:deleted', 'fail:nokey', 'ref:bad', 'info:reasked'])]),
    # (by state, 0 OnGround to 8: set the copies' counts in one game beside the enemies run here in the other)
    ("A copy's LiftableState slot, named by its owner's Liftable", 'TOTK_COOP_EN_LIFTXL', [
        ("coop: en: lift: LiftableState slots named by state 0 to 8: on enemies run here %u %u %u %u %u %u %u %u %u; on "
         "copies, by their owners' %u %u %u %u %u %u %u %u %u; copies' frames moved %u, in all",
         ['info:own0', 'info:own1', 'info:own2', 'info:own3', 'info:own4', 'info:own5', 'info:own6', 'info:own7', 'info:own8',
          'act:copy0', 'act:copy1', 'act:copy2', 'act:copy3', 'act:copy4', 'act:copy5', 'act:copy6', 'act:copy7', 'act:copy8',
          'info:moved'])]),
]
NOT_HERE = []

HEAD = "New features (each game's count lines; game 1 = A, game 2 = B; tools/coop/session_features.py)"
CONV = re.compile(r'%[-+ #0]*(?:\*|\d+)?(?:\.\d+)?(?:ll|l|h|z)?([diuxXfsc%])')


def compile_fmt(fmt):
    """a format's regex, one group per conversion (none for %%)"""
    out, pos, n = [], 0, 0
    for m in CONV.finditer(fmt):
        out.append(re.escape(fmt[pos:m.start()]))
        c = m.group(1)
        if c == '%':
            out.append('%')
        elif c in 'diu':
            out.append(r'(-?\d+)'); n += 1
        elif c == 's':
            out.append(r'(.*?)'); n += 1
        else:
            out.append(r'(\S+?)'); n += 1
        pos = m.end()
    out.append(re.escape(fmt[pos:]))
    return re.compile(''.join(out)), n, fmt[:CONV.search(fmt).start()] if CONV.search(fmt) else fmt


def probes():
    """[(feature index, regex, literal head, [(role, key, how) or None per group])]"""
    out = []
    for fi, (name, _, fmts) in enumerate(FEATURES):
        for fmt, spec in fmts:
            rx, n, head = compile_fmt(fmt)
            if n != len(spec):
                raise ValueError('%s: %d conversions, %d field specs in %r' % (name, n, len(spec), fmt[:60]))
            fields = []
            for s in spec:
                if s == '-':
                    fields.append(None)
                    continue
                p = s.split(':')
                fields.append((p[0], p[1], p[2] if len(p) > 2 else 'last'))
            out.append((fi, rx, head, fields))
    return out


def read_game(log, ps):
    """{feature index: {(role, key): value}} of one game's log, and the number of count lines read per feature"""
    vals, lines = {}, {}
    heads = sorted({h for _, _, h, _ in ps}, key=len, reverse=True)
    quick = re.compile('|'.join(re.escape(h) for h in heads))
    with open(log, encoding='utf-8', errors='replace') as fh:
        for line in fh:
            if 'coop: ' not in line or not quick.search(line):
                continue
            for fi, rx, head, fields in ps:
                if head not in line:
                    continue
                m = rx.search(line)
                if not m:
                    continue
                lines[fi] = lines.get(fi, 0) + 1
                v = vals.setdefault(fi, {})
                per = {}
                for f, g in zip(fields, m.groups()):
                    if f is None:
                        continue
                    try:
                        x = int(g)
                    except ValueError:
                        continue
                    role, key, how = f
                    k = (role, key)
                    if how == 'sum':
                        v[k] = v.get(k, 0) + x
                    elif how == 'max':
                        v[k] = max(v.get(k, 0), x)
                    else:   # (a running total: this line's value; the highest over the lines that carry it)
                        per[k] = max(per.get(k, 0), x)
                for k, x in per.items():
                    v[(k[0], k[1], 'last', id(rx))] = x
    out = {}
    for fi, v in vals.items():
        o = {}
        for k, x in v.items():
            kk = (k[0], k[1])
            o[kk] = max(o.get(kk, 0), x) if len(k) > 2 else x
        out[fi] = o
    return out, lines


def totals(v):
    t = {'act': 0, 'ref': 0, 'fail': 0, 'info': 0}
    for (role, _), x in v.items():
        t[role] += x
    return t


def detail(v, role):
    return ', '.join('%s %d' % (k, x) for (r, k), x in sorted(v.items()) if r == role and x)


def table(ses):
    """the section's lines for a session folder"""
    ps = probes()
    games = []
    pair = ('1', '2') if os.path.isdir(os.path.join(ses, '1')) else ('A', 'B')   # (a session, or a scripted run's pair)
    for g in pair:
        log = os.path.join(ses, g, 'totk.log')
        games.append(read_game(log, ps) if os.path.exists(log) else ({}, {}))
    out = [HEAD + ':']
    for fi, (name, setting, _) in enumerate(FEATURES):
        seen = [fi in lines for _, lines in games]
        if not any(seen):
            out.append('  %-44s never reached: no count line in either game (off%s, not in this exe, or nothing came to it)'
                       % (name, ' by ' + setting if setting else ''))
            continue
        parts, act = [], 0
        for gi, (vals, lines) in enumerate(games):
            if fi not in lines:
                parts.append('game %d: no line' % (gi + 1))
                continue
            v = vals.get(fi, {})
            t = totals(v)
            act += t['act']
            s = 'game %d: acted %d' % (gi + 1, t['act'])
            if t['act']:
                s += ' (%s)' % detail(v, 'act')
            if t['ref']:
                s += '; refused %d (%s)' % (t['ref'], detail(v, 'ref'))
            if t['fail']:
                s += '; FAILED %d (%s)' % (t['fail'], detail(v, 'fail'))
            if t['info']:
                s += '; seen %s' % detail(v, 'info')
            parts.append(s)
        tf = sum(totals(vals.get(fi, {}))['fail'] for vals, _ in games)
        verdict = ('acted, with failures' if act and tf else 'acted' if act else
                   'reached, failed only' if tf else 'reached, nothing done')
        out.append('  %-44s %s: %s' % (name, verdict, '; '.join(parts)))
    for n in NOT_HERE:
        out.append('  (not read: %s)' % n)
    return out


def check_formats():
    """the formats above not found verbatim in runtime/*.c (a changed line: fix its entry here)"""
    lits = set()
    for fn in glob.glob(os.path.join(ROOT, 'runtime', '*.c')):
        src = open(fn, encoding='utf-8', errors='replace').read()
        for m in re.finditer(r'rt_log\(\s*((?:"(?:[^"\\]|\\.)*"\s*)+)', src):
            lits.add(''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1))).replace('\\"', '"'))
    probes()   # (and each entry's field count)
    return [(name, fmt) for name, _, fmts in FEATURES for fmt, _ in fmts if fmt not in lits]


def newest():
    base = os.path.join(ROOT, 'build', 'sessions')
    stamps = sorted(d for d in os.listdir(base) if os.path.isdir(os.path.join(base, d))) if os.path.isdir(base) else []
    return os.path.join(base, stamps[-1]) if stamps else None


if __name__ == '__main__':
    if '--check-formats' in sys.argv:
        bad = check_formats()
        for name, fmt in bad:
            print('%s: not in runtime\\*.c: %s' % (name, fmt[:100]))
        print('%d formats of %d features: %d not found' % (sum(len(f) for _, _, f in FEATURES), len(FEATURES), len(bad)))
        sys.exit(1 if bad else 0)
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    ses = args[0] if args else newest()
    if not ses:
        sys.exit('no session in build\\sessions')
    print('\n'.join(table(ses)))
