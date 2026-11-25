# The Sages, seen from the other game

Each player's Sages follow them in their own game. This page says what the other game shows of them today, and what
each Sage's ability does there, from the code. It is a reading: nothing here was run. Marks: [code] read in our
runtime for this page, [inference] reasoned from that code, [unread] not read in the game yet.

## The Sages' actors (the 1.4.3 actor list)

| Sage | Its avatar | Its ability's own actors |
|---|---|---|
| Tulin (wind) | Npc_Tulin_Sage | not found by name [unread] |
| Riju (lightning) | Npc_Gerudo_Queen_Young [inference: the only Riju actor in the list] | LightningStrike_Sage |
| Yunobo (fire) | Npc_Goron_Yunbo_Sage (and _Puppet) | ExpandField_GoronSage, ExpandField_GoronYunboSagePuppet |
| Sidon (water) | Npc_Zora_Prince_Sage | not found by name [unread] |
| Mineru (spirit) | Npc_RaumiGolem_Sage (the construct) | not found by name [unread] |

Also in the list: Sage_Soul_Rito/_Gerudo/_Goron/_Zora/_Zonau, Sage_NormalArrow, SoulSage_NormalArrow,
Sage_EventStarter, SageUnsummonArea and SageTransOrderArea.

## What the other game shows today

- **No Sage avatar** [code]:
  - The object sync sends no actor whose name starts with "Npc" or "Sage_" (`coop_players.c` deny_pre).
  - No other game makes one on another game's word (`coop_game.c` coop_create_refused).
  - The enemy sync takes no Npc (`coop_enemy.c` kind_of).
  - So the other game shows the stand-in alone, with none of its owner's Sages around it.
- **The Sages are each player's own** [code]:
  - `PlayerStatus.*` stays out of the game-data share, the companions among it (`coop_gamedata.c`, personal names).
  - So does Mineru's construct.
  - A player who has woken a Sage has it in their own game only, and the other player's game keeps its own Sages.
  - There is no duplicate set: each game shows its own player's Sages and nothing of the other's [inference].

## What each ability does in the other game

A Sage's blow on an enemy is decided where it lands, in the game whose Sage it is (the Sage is there only).

- **On an enemy that game runs**, the hit is that game's own, and the enemy sync carries its life and death to the
  other game [code: `coop_enemy_hit.c`, a hit is a copy's life lost].
- **On a copy of an enemy the other game runs**, the life the copy lost is sent to its owner as a HIT, whatever
  struck it. A Sage's blow counts like the Link's [code].
- So in the other game, enemies react to the blows and die as they should, but with no visible striker [inference].

Per Sage:

- **Riju's lightning**:
  - The strike goes through the game's strike function main+0x21c43b4 with its "sage" argument. `coop_elem.c` sends
    every strike of this game's own, with that bit, and the other games make the same strike at the same place.
  - There the blast actor is inert, shown only (`coop_elem.c` strike_blast) [code].
  - So the other game sees Riju's lightning, without Riju, and its damage is the owner game's alone.
- **Yunobo's charge**:
  - Yunobo is not shown.
  - His blast field (ExpandField_*) is not sent: "Expand" is one of the denied shot-effect names (`coop_players.c`
    shot_effect_name) [code].
  - The other game sees the enemies hit and nothing else [inference].
- **Tulin's gust**:
  - Tulin is not shown.
  - The gust's effect on the Link (its glide pushed on) shows as the stand-in's motion, which follows its owner's
    place [code].
  - Whether the gust's own effect is an XLink event on the Link (which the Link effect carry would take to the
    stand-in) is not read [unread].
- **Sidon's water**:
  - Sidon is not shown.
  - Whether the water shield on the Link is an effect of the Link's own (carried by the Link effect carry) or an
    actor of its own is not read [unread].
- **Mineru's construct**:
  - The construct is an Npc, so it is not shown [code].
  - A Link riding it rides nothing the other game knows of (no ride kind for it, `coop_players.c` ride_objects).
  - So its stand-in is drawn in its riding pose at its owner's place, in the air beside nothing [inference].
  - The construct's own attacks are not shown [inference].

## What to read next (Ghidra, no runs)

1. How a Sage avatar is made and follows: the companion manager, what it reads to place each avatar, and whether an
   avatar made in a game without that Sage can be posed from outside (as the enemy copies are: AI off, the owner's
   animation and place) without its own AI pulling it to that game's Link.
2. Each ability's actors and effects:
   - Tulin's gust;
   - Sidon's shield;
   - Yunobo's ExpandField and its Puppet;
   - Mineru's construct's parts and attacks;
   - which of them are XLink events on the Link's own user, and so already go to the stand-in.
3. What Sage_Soul_* are (the vows that summon each Sage), and what the other game would need of them: nothing, if
   the avatars are shown as copies.
