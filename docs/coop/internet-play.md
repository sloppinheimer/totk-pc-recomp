# Internet play: two games over a slow link

Started 2026-11-25 (net-sim). PLAN's oldest gap: every run had both games on one PC, where nothing is late or lost.
The only measurement over a simulated internet link before this was the pose-stream study (work-log.md, "The pose
stream over an internet link", 2026-11-22). This page measures two games at internet conditions, with the test link
(`TOTK_COOP_TEST_NET`, runtime/coop_net.c net_send; docs/agents/running.md, "Over a slow link").

## The runs

- **Link settings.** Set in both games, so each direction gets the delay once:
  - 80 ms round trip: `-Net 40,20,1`;
  - 150 ms round trip: `-Net 75,20,1`;
  - LAN baseline: `-Net 0,0,0`, the same build and script.
  - 20 ms jitter each way and 1 % loss each way in both internet settings.
  - Order is kept, so a burst waits for the slowest delay drawn before it: the mean one-way time runs a few ms over
    the set delay.
- **Places.** `tools/coop/survey.ps1 -Families Bokoblin_Boss,Golem`, one pair at a time on slot 1:
  - the camp fight: Bokoblin_Boss, F-7, a Boss_Middle with four Middles and an Armor_Middle;
  - the Talus fight: Golem, J-2, a Golem_Junior alone.
  - Each run uses the survey's own script: both Links put by the group, a pause each, sword swings, an Earthwake
    each, and a second pause each. About 3 minutes a family.
- **Figures.** `tools/coop/net_summary.py <record folder>` reads them from what the run already writes:
  - owner changes a minute;
  - blows sent whole against added by the owner (lost, doubled);
  - the census's unpaired names;
  - each copy's root error p95 and lag, and its drawn pose p95;
  - each stand-in's error against its Link, at the same second and at the best-fitting delay;
  - fps;
  - the contraption channel's resends;
  - the enemy sync's reliable queue: the most messages waiting, and messages a second.
- **Ledger.** Every run goes in the run ledger as net-builder.

## Questions, written before the runs

Each run answers one question.

1. **LAN baseline** (build/inet-lan). The same build at 0,0,0. Its figures are the reference for runs 2 and 3.
2. **80 ms** (build/inet-80). At an 80 ms round trip with 20 ms jitter and 1 % loss, does each figure stay within
   these limits of the baseline?
   - Owner changes: at most 1.5 times the baseline's a minute.
   - Blows: none lost or doubled.
   - Census: no unpaired name the baseline lacks.
   - Copies: each copy's root error p95 within 0.1 m of the baseline's.
   - Stand-ins: error at the best-fitting delay within 0.3 m of the baseline's p95.
   - fps: within 2 of the baseline.
   - Reliable queue: the most waiting under 64, the window of one stream.
3. **150 ms** (build/inet-150). The same question at a 150 ms round trip.

What a run shows past these limits is read to its cause before it is called the network's. The worst such cause gets
a design fix, not a longer timeout, and the run that showed it is run again on the fix.

4. **The fix at 150 ms** (build/inet-150f), then at 80 ms (build/inet-80f), on the reliable channel's fix ("A lost
   message", below), same places and script. Question: does a lost reliable message stop holding its stream?
   - Pass: windows with a stall over 1.8 srtt fall from 9 to 14 of about 26 in each game to 3 or fewer.
   - Pass: each game's longest send-to-ACK is under 2.5 srtt.
   - And every other figure stays within question 2's limits of the baseline.

5. **The fix with ACKs sent twice, at 150 ms** (build/inet-150g), then at 80 ms (build/inet-80g). Each ACK now goes
   again DUP_NS later. The 5 s line also says how long messages the receiver kept waited behind an earlier one.
   Question: does a lost message or ACK still hold a stream?
   - Pass: windows with a sender-side stall over 1.8 srtt are 3 or fewer of about 25 in each game.
   - Pass: the receiver's longest hold is over srtt in 2 or fewer windows.
   - And the other figures stay within question 2's limits.

## Results

Runs on 2026-11-25, one pair at a time on slot 1, all logged in the run ledger as net-builder.

- "Before the fix" is 520fb58e9.
- "Fix" is the fix with each ACK sent twice, built on edf186439, a merge of main. So the builds before and after the
  fix also differ by that merge (23 files).

### Each place's figures

| Run | Place | fps (A, B) | Owner changes a minute | Blows sent / added | Census unpaired names (makes) | Copy root p95 median / worst, lag | Stand-in p50 (A in B, B in A) |
|---|---|---|---|---|---|---|---|
| LAN (inet-lan) | camp | 59.9, 59.9 | 11.4 | 11 / 11 | 4 (7) | 0.01 / 0.03 m, 80 ms | 0.03, 0.06 m |
| LAN | Talus | 59.9, 59.9 | 8.8 | life 20 / 20 | 2 (2) | 0.01 / 0.01 m, 85 ms | 0.08, 0.02 m |
| 80 ms (inet-80) | camp | 59.8, 59.9 | 13.1 | 10 / 10 | 2 (2) | 0.03 / 0.05 m, 130 ms | 0.08, 0.02 m |
| 80 ms | Talus | void: clash, another builder's pair ran without a slot | | | | | |
| 150 ms (inet-150) | camp | 59.9, 59.9 | 11.9 | 12 / 12 | 11 (27) | 0.02 / 0.03 m, 170 ms | 0.65, 0.35 m |
| 150 ms | Talus | 59.9, 59.9 | 14.0 | none landed | 1 (4) | 0.00 / 0.00 m, 160 ms | 0.12, 0.03 m |
| 150 ms, fix (inet-150g) | camp | 59.8, 59.9 | 13.0 | 3 / 3 | 10 (28) | 0.02 / 0.03 m, 160 ms | 0.14, 0.11 m |
| 80 ms, fix (inet-80g) | Talus | 59.9, 59.9 | 14.0 | none landed | 2 (3) | 0.00 / 0.00 m, 130 ms | 0.02, 0.11 m |
| 150 ms, fix (inet-150h, 279ee5f6c) | Talus | 59.8, 59.9 | 5.3 | none landed | 2 (5) | 0.01 / 0.01 m, 160 ms | (puts only) |

How to read the table:

- Owner changes include the script's four pauses. The distance hand-over made 0 to 5 of them in every run.
- No blow was lost or doubled in any run that landed one. At the Talus none landed over the link, so it is not
  tested there.
- The stand-in figure is indicative only.
  - It is measured once a second, only in seconds its Link moved over 1 m/s: 12 to 39 samples a run.
  - Its best-fitting delay came out 0 to 80 ms, short of the link's, so the samples do not resolve the delay.
  - Its p95 (0.4 to 28 m) is set by the script's puts, not the link, so it is left out of the table.
- The drawn pose was not recorded: `TOTK_COOP_EN_TEST_POSE` was not set.
- Two other runs were voided by a Link falling at its put: inet-150g's Talus and inet-80g's camp. Their channel
  figures are kept below.

### The reliable channel

| Run | Place | srtt | Sends again (A, B) | Most in flight | Windows with a sender-side stall over 1.8 srtt | Longest first send to ACK | Receiver's longest hold |
|---|---|---|---|---|---|---|---|
| 80 ms | camp | 121 ms | 18, 85 | 32, 64 | 10/25, 13/25 | 758, 360 ms | not measured |
| 150 ms | camp | 193 ms | 17, 17 | 36, 51 | 9/27, 10/26 | 530, 543 ms | not measured |
| 150 ms | Talus | 190 ms | 29, 27 | 26, 35 | 14/27, 12/25 | 544, 533 ms | not measured |
| 150 ms, early send and copies (inet-150f) | camp | 193 ms | 11, 8 | 42, 64 | 8/25, 5/25 | 541, 518 ms | not measured |
| 150 ms, early send and copies | Talus | 193 ms | 1, 6 | 22, 37 | 1/27, 4/21 | 484, 510 ms | not measured |
| 150 ms, fix | camp | 192 ms | 5, 3 | 41, 57 | 4/27, 2/27 | 462, 436 ms | 250, 267 ms |
| 150 ms, fix (void run) | Talus | 192 ms | 1, 2 | 55, 50 | 1/16, 2/15 | 417, 446 ms | 250, 222 ms |
| 80 ms, fix (void run) | camp | 122 ms | 1, 3 | 37, 45 | 1/16, 2/14 | 262, 296 ms | 166, 142 ms |
| 80 ms, fix | Talus | 121 ms | 0, 1 | 21, 35 | 0/27, 1/19 | 150, 254 ms | 144, 17 ms |
| 150 ms, fix (inet-150h) | Talus | 191 ms | 7, 2 | 36, 44 | 4/25, 1/20 | 461, 450 ms | 251, 243 ms |

- The enemy sync's own queue in front of the channel never held a message ("at most 0 waiting") in any run. The
  channel's window of 64 was full once, in inet-80's game B, during a burst.
- Before the fix, at 1 % loss, a stream stalled in 40 to 50 % of 5 s windows: 330 to 760 ms, 2.5 to 3 round trips.
  - This is the sender's wait for an ACK, which a lost ACK also lengthens. The receiver's hold was not measured before
    the fix.
  - With order kept, every message behind a lost one waits for its next send: the loss's timeout and a round trip.
- **How much of this a real link keeps.**
  - The test link loses packets independently, so a message's second send, 10 ms after its first, almost never dies
    with it. On a real link, which loses in bursts, both sends often die together.
  - What then remains is the early send: about 1.25 round trips to detect the loss and one round trip more. That is
    430 to 460 ms at 150 ms, against 530 to 545 before: about a fifth less.
  - So the copies' gain measured here is an upper bound.

### Verdicts

- **Question 2, 80 ms** (judged on the camp; the Talus run was void):
  - owner changes 13.1 against 11.4: within 1.5x;
  - no blow lost or doubled;
  - census 2 names against 4;
  - copies' root error within 0.02 m;
  - fps unchanged;
  - the enemy sync's queue never waited.
  - It passes on everything the lead asked for. It does not pass on the channel, which the question did not limit:
    10 and 13 of 25 windows stalled.
- **Question 3, 150 ms:**
  - Camp: passes like question 2 but for the census, which is not read. It listed 11 names against the baseline's 4,
    mostly weapons made in one game only, so by the question's limit it fails until it is read.
  - Talus: fails on owner changes, 14.0 a minute against 8.8: see "Open".
- **Question 4** (the early send and the copies, inet-150f): fails.
  - Stall windows fell from 9 to 14 to 1 to 8. The longest stayed about 500 ms.
  - Those were lost ACKs on streams that then went quiet, answered only by the timeout. So the ACK was made to go
    twice.
- **Question 5** (the fix):
  - 150 ms: stall windows 4 and 2 of 27 at the camp (game A over the limit of 3 by one). The receiver's longest hold
    was over srtt in 2 and 3 windows (game B over the limit of 2 by one), at most 267 ms, 1.4 round trips.
  - 80 ms: 0 to 2 stall windows and 0 to 2 holds over srtt in every game: passes.
  - What still holds a stream is a loss inside a burst of more than 16 in flight, which is sent once.
  - Other figures stay within question 2's limits, but for the Talus's owner changes. The fix is not separated from
    those: see "Open".

## The fix: a lost reliable message

`runtime/coop_ctr.c`, "A lost message"; [entity-sync.md](entity-sync.md), "A lost reliable message", has the rules;
`tests/coop_ctr_loss_test.c` checks each. On the wire:

- control messages go two or three times (since "Burst loss", below);
- ACKs go twice;
- the ACK grew from 12 to 16 bytes (`bits_hi`). Both directions read the other build's ACK.
- No new message type and no version change.

## Burst loss

A real link loses packets in bursts, and the test link loses them one at a time. Two stalls were left on a burst:

- a loss inside a burst of more than 16 messages held its stream about 1.4 round trips, as a burst was sent once;
- a burst of losses took both sends of a doubled message, 10 ms (one tick) apart.

`tests/coop_ctr_loss_test.c` case 7 measures them without a game.
- Both ends are `coop_ctr.c`: this game sends to itself as a third player.
- The link: a 150 ms round trip with up to 20 ms jitter, 1 % loss in each direction.
- Two loss models: bursts of 2 to 5 packets (Gilbert-Elliott), and outages of 5 to 60 ms.
- The traffic: a lone 120-byte message every 50 ms, and a burst of 40 every 2 s. A declaration is about 120 bytes.
- Each figure is the mean of 10 seeds of 300 s, with its range.

The fix (`coop_ctr.c` "A lost message"):
- every control message of up to 256 bytes gets a copy 20 ms after its first send, bursts included;
- it gets a third send at 40 ms while its stream has 16 or fewer in flight.

Messages that waited over a round trip more than the one-way delay, of 6000 of each kind a run:

| | Lone, by packet | Bursts, by packet | Lone, by time | Bursts, by time | Data sent |
|---|---|---|---|---|---|
| Before (one copy at 10 ms, 16 or fewer in flight) | 124 (78 to 162) | 406 (316 to 571) | 92 (73 to 105) | 92 (0 to 240) | 8.2 KiB/s |
| Fix | 54 (38 to 69) | 21 (0 to 80) | 11 (3 to 21) | 12 (0 to 80) | 13.8 KiB/s |

The p99 wait past one way:

| | Lone, by packet | Bursts, by packet | Lone, by time | Bursts, by time |
|---|---|---|---|---|
| Before | 216 ms | 261 ms | 203 ms | 157 ms |
| Fix | 133 ms | 101 ms | 43 ms | 51 ms |

- The case holds the fix under limits the code before it fails: lone 75 and bursts 60 by packet, lone 30 and bursts
  40 by time.
- What these were measured against:
  - Copying a burst alone took its stalls from 406 to about 95, by packet.
  - The copy at 20 ms, two ticks, over 10 ms took outage stalls of lone messages from about 90 to 37.
  - The third send took them to 11.
  - Sending again on 3 later ones taken, without waiting the quarter round trip, sent many needlessly on a link that
    reorders, and was left out.
- Cost: about 1.7 times the reliable data in this traffic. The games' own control traffic is 15 to 18 messages a
  second (inet-150h), a few KiB/s more.
- Not measured: a link with a capacity limit, where a burst's copies queue behind it. Nor any game run.
- What still waits over a round trip, by packet, is mostly a lone message all three of whose sends died, about 20 a
  run, and those behind it.
- On the wire: only more repeats of the same messages, which every build drops as repeats. No new message type, no
  version change.

## The send rate (2026-11-25, net-builder; the lead's ask)

No record had a net send rate: the only rate line was the pose wire's estimate. Each game's audit line (logs/audit.jsonl, once a second while the audit writes) now ends with "net": the seconds since the line before ("dt"), bytes and datagrams sent and received ("tx", "rx"), and the six kinds with the most bytes each way ("txk", "rxk": [kind, datagrams, bytes]). A kind is the net layer's packet kind, a CTR packet by its CtrHdr type, which is an enemy sync message's ENM number (runtime/coop_net.c coop_net_rate_audit). Counted in net_send and at the receive check: the UDP payload as the game hands it to the socket or to the test link, so 28 bytes more a datagram on the wire. check.py prints "Survey counts: net: ..." with each game's mean and p95 KB/s each way, datagrams a second, and the four kinds that sent the most (an ENM number by its name from runtime/coop_enemy.h); survey.ps1 puts the mean and p95 on the batch line's load part ("net: ...", or "net: ?" for a record from before). Proof: a planted audit (plant_good, 40 KB/s with about 5 % of seconds at three times that) gives A 46.3 KB/s mean, 117.2 p95; the first line, which counts from the start, is left out. Not yet seen in a game.

The first records with it (five survey runs on 615068732, 2026-11-25) sent about 300 KB/s a game, 85 % of it the Link's pose and state. Three cuts, each by its cause, took a game to 66 to 76 KB/s at the Talus place (build\pose-wire, survey -Families Golem):
- the pose went twice a frame, as the tick that sends it runs on each GetNpadStates call (3c51e3618): 182 to 89 KB/s;
- STATE went whole every 16 ms: now the gear part only on a change and once a second, and only the used animation slots and masks (net version 51): 72 to 25 KB/s;
- the Link's pose is keyed, a key pose every 6 and deltas against it (runtime/coop_standin_pose.c, "The Link's pose on the wire"; net version 52): 89 to 31 KB/s.

Over a test link of 40 ms each way, 20 ms jitter and 1.5 % loss (build\pose-wire-net), a lost key refused the 5 deltas told against it: 1.4 to 1.8 % of the poses, on top of the 1.5 % lost. Each STATE now says which of the others' keys it holds, and deltas are told against the newest held by all (net version 53): refused 0 and 0.13 % (build\pose-ack-net), for about 3 KB/s more of pose and 2 of state.

## Open

- **The Talus passed back and forth by the touch claim.**
  - Each change is one game's "taken over by this game (this game's Link stands on it)", in turn, with both Links on
    it. The Talus's five parts follow it.
  - The Talus changed owner 3 times on LAN. Over the link it was 5 at 150 ms, 7 and 2 in the two 150 ms runs on the
    fix, and about 5 at 80 ms.
  - So the place's owner changes run from 5.3 to 19.4 a minute, against 8.8 on LAN.
  - The spread from run to run is wider than any change from the fix. One LAN run is not enough to say the delay makes
    it worse.
  - The rule (`coop_enemy.c` own_pass): a game takes an enemy whose owner does not state its own Link's touch,
    EnState.gb bit 1. Until this fix that bit was read from `show_gb`, which holds what this game last played as a copy.
  - Cause, read in the code and the logs: `show_gb` is not cleared at a change of owner. So the game that has just
    lost the enemy judges the new owner's touch by the state of the owner before it. When that game had taken the
    enemy by touch, the bit was clear, so its own Link's touch took the enemy straight back.
    - In inet-150g's Talus run (void for a fall at a put; its logs still read), 6 of 12 changes were such a retake:
      "another game's now", then "taken over by this game (this game's Link stands on it)" in the same pass, in both
      games.
    - One more in inet-150. None in the LAN, 80 ms and inet-150h runs.
  - Fix (`coop_enemy.c` owner_touch): the touch is read from the newest state of the current owner and epoch. Until
    one comes, nothing is claimed by touch, for at most 1 s. Built, not run.
  - Not settled: the other half of the touch takes. Each touch take now logs how long ago the owner changed, the
    contact's length, and the age and touch bit of the owner's newest state ("touch take of").
  - What stays: a Link that lands after the other game's Link claims the enemy when the owner's bit has not reached its
    game 100 ms after the landing. The newest state is one way of the link old: 75 ms at 150 ms, plus jitter.
- The census at 150 ms: 10 to 11 names made in one game only, mostly weapons, against 4 on LAN. 7 of inet-150's 11
  are gone.
  - Most were the object mirror's copies, in game B, of weapons game A's enemies dropped, and the weapons made in B
    when a copy enemy took such a copy up. A made none: its weapons existed already.
  - The census now leaves both out, matched by name, time and place to the sync audit's list of the mirror's copies
    (`check.py` mirror_copies; docs/coop/census.md). It leaves out 13 of B's makes in inet-150, 9 in inet-150g, 3 on
    LAN and 1 at 80 ms.
  - Rows left, read (built, not run):
    - Weapon_Shield_004, 6 in B in inet-150, is a flicker of A's stand-in's shield in B. [read] A's shield fuse scan
      (`coop_players.c` shield_fuse_fn) took CameraXLinkControl, a helper at A's Link, for a fused material 3 times,
      with A's Link at 2 to 20 life. Each change sent A's gear, and B's stand-in deleted its shield and made it again.
      The scan now skips any camera, as `deny_name` already does for the object sync. Why that helper stood within
      0.8 m of the shield then is not read.
    - ElectricalFruit, 16 in A in inet-150g: B's copy of A's archer replayed all 16 shots, 14 as bare arrows with no
      fruit. [read] Each waited 30 frames on "a record still prepared". The game's test (main+0x1bfb340) counts a
      record as prepared by its +0xde being 1, or its +0xe0 set and its +0xdf 1. The copy's stale scan
      (`coop_enemy_shot.c` eu_prep_copy) read only +0xdf, so it never put the holding record to sleep. It now uses
      the game's test. [guess] Why only this run met such a record.
    - Item_Meat_01, in B in every run, LAN too: not a miss the copies could have shown. [read] B's Link reached the
      camp first and B claimed its Bokoblins. Their camp meal made the meat in hand, gone within 0.6 s as they saw the
      Link. A's copies of them appeared about 4 s later. The census no longer judges a thing made and gone before the
      other game listed its nearest enemy. Whether a copy shows its owner's meal meat is not tested.
    - Obj_BreakBoxIron, 2 in B in inet-150, and single rows below the finding limit: not read.
- Why game A's enemies dropped more weapons at 150 ms: a shock while wet, the game's own drop.
  - In both 150 ms runs, A's own Guard_Middle shot an ElectricalFruit at A's Link in the rain. Its water field shocked
    five wet enemies A ran, twice, and each dropped what it held: 10 shocks and 8 to 10 drops, against 2 shocks and 2
    drops on LAN and at 80 ms.
  - The fields woke 3 to 6 m from a Link in every run. The difference is how many enemies stood there.
    - At the first shock, 6 of A's camp enemies were within 7.4 m of A's Link in inet-150, and 4 within 9 m in
      inet-150g.
    - On LAN and at 80 ms it was 2 within 4.5 m, the rest 18 m or more off.
  - Why they gathered on A's Link at 150 ms is not in the logs. Two 150 ms runs against one each at LAN and 80 ms do
    not show that the delay causes it.

