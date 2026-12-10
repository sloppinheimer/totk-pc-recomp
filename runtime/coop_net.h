// Co-op networking (coop_net.c): this player's state out, the other players' states in.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define COOP_MAX_PLAYERS 8
#define COOP_NET_VERSION 59   // packet header version: games and relays of another version ignore each other
                              // (29: CTR packets, routed by header byte 7; 31: HELLO carries the session code;
                              // 32: NetState without the fields nothing read; 51: STATE packed, the gear part
                              // only on a change and once a second, only the used animation slots and masks;
                              // 52: the Link's POSE keyed, deltas against a key pose; 53: each STATE says
                              // which of the others' pose keys it holds, the deltas told against those;
                              // 56: the fused materials' names whole (COOP_FUSE_NAME), an object with what is fused
                              // to it and its lives, eight objects to a packet)
// The packet header (COOP_PKT_HEADER bytes): "TKCO", COOP_NET_VERSION, kind, the sender's id, the addressee (0 all).
// The relay (coop_relay.c, server/coop_relay.py) reads it and the kinds below; server/coop_relay.py keeps its own copy.
enum { COOP_PKT_HELLO = 1, COOP_PKT_WELCOME = 2, COOP_PKT_STATE = 3, COOP_PKT_LEAVE = 4, COOP_PKT_BYE = 5, COOP_PKT_WORLD = 6,
       COOP_PKT_HIT = 7, COOP_PKT_POSE = 8, COOP_PKT_OBJS = 9, COOP_PKT_EPOSE = 10, COOP_PKT_CTR = 11, COOP_PKT_HEADER = 8 };
// A player the relay has not heard from in this long has left (server/coop_relay.py TIMEOUT too); a game gives the
// relay one second more before it calls a player gone itself.
#define COOP_RELAY_SILENCE_NS 5000000000ull
#define COOP_PEER_SILENCE_NS (COOP_RELAY_SILENCE_NS + 1000000000ull)
#define COOP_CODE_LEN 8       // the host's session code (coop_relay.c), at most this many characters
#define COOP_NAME_SIZE 17     // a player's name: HELLO's 16 bytes and a NUL
#define COOP_HELLO_LEN (COOP_NAME_SIZE - 1 + COOP_CODE_LEN)   // HELLO's payload: the name, then the code
void coop_name_clean(char *s, int n);   // control bytes of a name from the network become '?'

// A fused material's actor name, with its ending 0: 31 letters cut Obj_BalloonEnvelope_Capsule_A_01 short, and a stand-in's
// weapon made with the cut name had nothing on it.
#define COOP_FUSE_NAME 48

// One player's state, sent about 30 times a second. Positions and directions are world space.
// A world object the player shot, made or moved (coop_players.c, "world objects"). Its own (arrows, fused materials,
// dropped and made objects): shown in the other games as a copy, by the owner's number. One every game has (a
// placed rock it moves): COOP_OBJ_KEYED | its key, and the other games move their own to match.
// Sent in OBJS packets of their own (coop_net_objs_send): one when it changes, again once a second, and once with an
// empty name when it is gone. COOP_OBJS a player at most; COOP_OBJS_PER_PACKET in one packet.
#define COOP_OBJS 256
#define COOP_OBJS_PER_PACKET 8   // (a packet under 1200 bytes)
#define COOP_OBJ_KEYED 0x80000000u
typedef struct {
    uint32_t id;                      // the owner's number for it, or COOP_OBJ_KEYED | key (0: an empty entry)
    char name[47];                    // its actor name (NormalArrow, SpObj_LiftGeneratorWing_A_01...)
    uint8_t flags;                    // COOP_OBJ_AUTOBUILT: a device made by the owner's autobuild; COOP_OBJ_LOCAL:
                                      // pos and q are in the frame of the owner's bow's model (a nocked arrow)
    float pos[3], q[4];               // world position, rotation as a quaternion x y z w
    char att[COOP_FUSE_NAME];         // a weapon or shield: the actor name of what is fused to it ("" nothing)
    int32_t life, att_life;           // a weapon or shield: its life, and with att the material's, as the owner's have them (0 not known)
    int32_t ex;                       // ... its modifier: its type << 24 | its value (0 none; coop_players.c weapon_ex)
} CoopObj;
#define COOP_OBJ_AUTOBUILT 1
#define COOP_OBJ_LOCAL 2
#define COOP_OBJ_FUSED 4   // a material fused to one of the owner's arrows. In the gone log and its catch-up (ENM_GONELOG):
                           // the thing was fused away, so it is deleted where it stands, never set off; never with
                           // COOP_OBJ_CUT. In a destroy notice (OBJS kind 3) it is refused: a fuse is told by kind 7
#define COOP_OBJ_ONLINK 8  // pos and q are in the owner's Link's frame (its paraglider)
#define COOP_OBJ_ONENEMY 16 // an object fixed to an enemy (a fort Talus's board): pos and q in that enemy's frame, the id
                            // COOP_OBJ_KEYED | the enemy's identity folded, shifted by 1 | the object's side (coop_players.c)
#define COOP_OBJ_DROP 64     // in a listing (kind 0): what an enemy, a broken thing or a dragon of its owner's game left. It stays
                             // when its owner's player leaves (coop_players.c "What a leaving player's enemies dropped"), or
                             // travels away ("A drop whose owner goes away")
#define COOP_OBJ_STAYS 32    // in a listing, without ONENEMY: an item or weapon its owner's player put there. It stays when its owner's
                             // game unloads it ("A drop whose owner goes away"), and goes when its owner's player leaves
#define COOP_OBJ_AWAY 128    // in a listing: its owner's game has unloaded it (a travel, out of range). Kept, never made anew, until
                             // the player its owner names has it, at most some seconds
#define COOP_OBJ_CUT 64      // a destroy notice (kind 3): a tree cut there, its pieces in the entries after it (coop_players.c "A tree's cut")
#define COOP_OBJ_CUTPIECE 128 // a destroy notice (kind 3): a piece that tree's cut made there (its stump, its trunk), the tree's id; made here by name
#define COOP_OBJ_ONDECK 32  // with ONENEMY: pos and q in the frame of that enemy's deck body (a fort Talus's RigidBody_Fort), not its actor's
// One slot of a Link's animation player (TotK Online sends seven to its stand-in; read for behaviour only; sixteen
// here: a two-handed weapon's hold, clip 459 at weight 1 on the upper-body mask, moves between slots 7 and 10 as other
// layers come and go, and with seven or ten the stand-in lost it and its left hand left the stick; a play session,
// 2026-11-08): the clip
// (0xffff none), its weight * 65535, its frame, how many frames a second it moves, and its body mask: where in the
// animation graph the mask's layer is (bind, an offset, 0 none; coop_world.c anim_bind_off).
#define COOP_ANIM_SLOTS 16
typedef struct { uint16_t idx, weight; float frame, rate; uint16_t bind, pad; } CoopAnim;
// A body mask's state as the owner's animation graph set it (TotK Online sends a slot's partial-bind flags; read for
// behaviour only): where it is (CoopAnim.bind, 0 none), its u16 at +0x1c, its byte flags ([+0x10], nb of them) and
// its word flags ([+0x28], nw), at most 16 each (coop_world.c, coop_anim_pack).
#define COOP_ANIM_MASKS 4
typedef struct { uint16_t off, c1c; uint8_t nb, nw, pad[2]; uint8_t b[16]; uint32_t w[16]; } CoopMask;
typedef struct {
    uint32_t seq, flags;              // (bit 25: this game follows its leader, follow mode, F9 off)
                                      // flags bits 8..10: weapon, bow, shield in hand (puppet mode draws them);
                                      // bit 11: the shield is placed as shield_pos / shield_q say (a shield surf)
                                      // bit 12: lightning is about to strike this Link (its sparks; coop_players.c)
                                      // bit 13: its weapon's attack is on; bit 14: its model hidden by its eaten
                                      // reaction (a Like Like's swallow; the stand-in hidden the same)
                                      // bits 20, 21: the Zonai device fused to its weapon, its shield is on (net version 56)
                                      // bit 19, bits 24, 26..29: follow mode's (coop_follow.c)
                                      // bits 15..16: its map layer as its own minimap shows it, 0 not known, 1 the
                                      // surface, 2 the Depths, 3 the sky (coop_markers.c coop_markers_my_layer)
                                      // bits 17..18: the event it is in, 0 none, 1 a talk, 2 a cutscene (its
                                      // stand-in hidden), 3 another (coop_story.c coop_story_owner)
    float pos[3], rot[9];
    uint64_t buttons;                 // Switch buttons (input_map.h B_*)
    float day_seconds;                // time of day, 0..86400 (-1 unknown): the host's is followed
    int32_t weather;                  // weather type at the player (-1 unknown): the host's is followed
    uint8_t ride_owner;               // riding: the player whose object this Link stands on (0 none), or
                                      // COOP_RIDE_MOUNT (a horse: no longer sent; a rider so stated rides nothing)
                                      // or 0xfb, a placed lift the game moves (coop_story.c, "Lifts")
    uint8_t earthwake;                // this Link's Earthwake, counters mod 4 (coop_players.c, "The Earthwake"):
                                      // bits 0-1 its grave woke (a charge), 2-3 the burst message, 4-5 the end message
                                      // sent to it; bits 6-7 the charge ratio (EquipmentUser +0x4614) at the burst
    uint32_t ride_id;                 // riding: that object's id as its owner sends it (CoopObj.id)
    float ride_off[3];                // riding: where this Link is in the object's frame
    float shield_pos[3], shield_q[4]; // with flags bit 11: the shield in this Link's frame (rotation as x y z w)
    float shield_fuse_scale[3];       // the scale (actor +0x2e4) of the actor fused to the shield (0: none or unknown)
    int64_t world_us;                 // the owner's world clock (frame_step_world_us) at this state, -1 none: the
                                      // stand-in is replayed on it (coop_players.c, owner_smoothed)
    uint8_t blur_on, blur_hand;       // the sword trail (coop_world.c, coop_blur_pack): 1 while this Link's animation
    uint16_t blur_serial;             // graph has a WeaponBlur event on, its hand (game::WeaponBlurType), a number that
    float blur_frame, blur_start;     // changes for each new event, the event's frame and first frame, and its
    float blur_param;                 // parameter (event +0x10, +0xc); played on the stand-in's SwordBlur update
    uint8_t earthwake_as;             // this Link's Earthwake AS command (coop_players.c, ew_as_code): 0 none,
                                      // 1 DotonCharge, 2 DotonHoming, 3 DotonSpike
    uint8_t wave_n, wave_type, pad2;  // this Link's PlayerShockWave shots (coop_players.c, "The shockwave"): their
    uint32_t wave_key;                // count mod 256, and the latest one's attack type (the shot request's +0x1924),
    float wave_pos[3], wave_scale;    // its Shooter row key (+0x1928), where (+0x1964) and how large (+0x193c)
    int8_t wx_from, wx_to;            // the weather as it stands at the player (coop_players.c, "The weather's state"):
    uint8_t wx_have, pad4;            // its forecast climate object's from and to types and the fade between them,
    float wx_fade, wx_rain;           // and its rainfall (+0x2b8); wx_have 0: not read (the host's is followed)
    int8_t wx_a_from, wx_a_to;        // its area and below-height climate objects' ([W+0x240], [W+0x250], the Depths')
    int8_t wx_l_from, wx_l_to;        // from and to types and fades, as the forecast's above (-1: not read). A guest is
    float wx_a_fade, wx_l_fade;       // pinned to the one its own place shows (coop_players.c, "The weather's fields")
    uint16_t map;                     // the map this Link is in (coop_notices.c coop_map_here): 0 the world (surface,
                                      // sky and Depths share its coordinates), 1 + n shrine Dungeon<n>, 0xffff a shrine
                                      // not known; pos and rot are in that map's frame. An older game sends 0.
    uint8_t pad5[2];
    uint64_t frame_ns;                // this game's frame stamp (coop_sess_frame_ns) of the frame pos and rot were read
                                      // in, at phase 0 (coop_players.c, coop_players_phase0); 0 none. The stand-in is
                                      // shown at its owner's T on it (owner_smoothed), as the enemy copies are
    float cam_pos[3], cam_dirz[3];    // this game's camera, as its own camera queries answer (coop_enemy_copy.c
    float cam_look[3][3];             // coop_cam_pack; two-player-fight.md section 11): QueryCameraGetGameCameraWorldPosition's
    uint32_t cam_have;                // Position and DIrZ, QueryCameraGetCameraWorldDirectionVector's three vectors
                                      // (LookVector first); cam_have bit 0 the first two, bit 1 the three, 0 none.
                                      // Added in net version 50 before any play of it, so with no new version.
    uint32_t pose_keys[COOP_MAX_PLAYERS];   // [id - 1]: the newest of player id's Link pose keys this game holds (low 16
                                      // bits, 0 none) and bit 16 + j: the key j + 1 before it held too (net version 53;
                                      // coop_standin_pose.c coop_link_pose_held): its deltas are told against those
    // The gear part (net version 51): sent when it changes, for the next few states after, and once a second
    // (coop_net.c state_pack); a state without it leaves the receiver's last one (state_unpack). From gear to char_mod.
    char gear[6][32];                 // equipped actor names: weapon, bow, shield, head, body, legs ("" unknown, "-" none)
    char fuse[3][COOP_FUSE_NAME];     // weapon, bow, shield: the fused material's actor name ("" none; the weapon
                                      // create's 7th argument, e.g. AsbObj_RockParts_C_S_01)
    char character[24];               // this Link's character (coop_chars.h): "Link", "gb:<GameBanana file id>", or the
                                      // character mod's folder name; the others show its stand-in set
    int8_t dye[6];                    // per gear slot: the armor's dye colour (the create's 4th argument; -1 none)
    int8_t dye_pad[2];
    uint32_t char_mod;                // its GameBanana mod id (0 none): where another game can fetch it
    // The animation: only the used slots (idx not 0xffff) and the first masks with their nb and nw entries are sent.
    CoopAnim anim[COOP_ANIM_SLOTS];   // this Link's animation player's first slots (coop_world.c, coop_anim_pack)
    CoopMask mask[COOP_ANIM_MASKS];   // the masks those slots use, as the owner's graph set them
} NetState;
// NetState.flags (comments at the field say what each means); follow mode's bits 19, 24, 26..29 are coop_follow.c's.
#define COOP_ST_HAND_SHIFT 8               // 3 bits: weapon, bow, shield in hand
#define COOP_ST_SHIELD_PLACED (1u << 11)   // shield_pos / shield_q are set
#define COOP_ST_LIGHTNING (1u << 12)
#define COOP_ST_ATTACK (1u << 13)
#define COOP_ST_EATEN (1u << 14)
#define COOP_ST_LAYER_SHIFT 15             // 2 bits: map layer
#define COOP_ST_EVENT_SHIFT 17             // 2 bits: event kind
#define COOP_ST_FUSEDEV_SHIFT 20           // 2 bits: fused Zonai device, its shield on
#define COOP_ST_FOLLOWS_AWAY (1u << 25)
#define COOP_RIDE_MOUNT 0xfe   // NetState.ride_owner for a horse (no player has this id; an older game rides nothing)
// The STATE packet (net version 51) is not the struct: a u8 of parts (bit 0 the gear part), a u16 of the used slots
// (bit i: anim[i] sent) and a u8 count of masks, then the core (the struct up to gear), the gear part (gear up to
// anim) if sent, the used slots, and each mask's first 8 bytes with its nb bytes and nw words (coop_net.c).
#define COOP_STATE_CORE offsetof(NetState, gear)
#define COOP_STATE_GEAR (offsetof(NetState, anim) - offsetof(NetState, gear))
_Static_assert(offsetof(NetState, mask) == offsetof(NetState, anim) + sizeof(CoopAnim) * COOP_ANIM_SLOTS, "anim then mask");
_Static_assert(sizeof(NetState) >= offsetof(NetState, mask) + sizeof(CoopMask) * COOP_ANIM_MASKS && sizeof(NetState) < offsetof(NetState, mask) + sizeof(CoopMask) * COOP_ANIM_MASKS + 8, "mask at the end");
#define COOP_GEAR_SLOTS 6

int coop_net_on(void);                                         // starts the thread once; 1 when networking is on
int coop_net_id(void);                                         // this player's id, 0 before the relay answered
void coop_net_publish(const NetState *st);                     // this player's latest state
int coop_net_remote(int id, NetState *out, uint64_t *age_ns);  // player id's latest state; 0 if not here

// The skeleton pose (POSE packets, coop_world.c packs and applies them): at most COOP_POSE_MAX bytes.
#define COOP_POSE_MAX 4000
void coop_net_pose_send(const void *data, int len, int key);   // key: it goes as a key pose (a keep-alive)
int coop_net_pose(int id, void *out, int max, uint64_t *age_ns);   // the latest from player id; its length (0 none)
// The Link pose on the wire (coop_standin_pose.c, "The Link's pose on the wire"; net version 52), in the net thread
typedef struct LinkPoseWire LinkPoseWire;   // (the net thread's keys and scratch)
// World objects (OBJS packets, coop_players.c): a u16 count, u16 0, then that many CoopObj. Queued both ways.
// An OBJS packet: u16 count, u16 kind, then count CoopObj. The kinds (coop_players.c objs_receive takes each):
enum { COOP_OBJS_LIST = 0, COOP_OBJS_TAKEN = 1, COOP_OBJS_HANDOVER = 2, COOP_OBJS_DESTROY = 3, COOP_OBJS_CHEST = 4,
       COOP_OBJS_WORN = 5, COOP_OBJS_WEAKPOINT = 6, COOP_OBJS_FUSE = 7, COOP_OBJS_FUSE_OFF = 8, COOP_OBJS_LEFT = 9 };
#define COOP_OBJS_PACKET_MAX (4 + COOP_OBJS_PER_PACKET * (int)sizeof(CoopObj))
void coop_net_objs_send(const void *data, int len);
int coop_net_objs_take(void *out, int max, int *from);             // the oldest received; its length, 0 when none
#define COOP_HIT_MAX 1024   // a hit on a Link carries the hit as delivered and its damage record's changed words (coop_world.c, link_hits_send)
void coop_net_hit_send(const void *data, int len);                 // up to COOP_HIT_MAX bytes
int coop_net_hit_take(void *out, int max, int *from);              // the oldest hit received; 0 when none

// Contraption traffic (CTR packets, coop_ctr.c): each one to one player (to = its id) or to every other (to = 0); the
// relay routes it by header byte 7. Queued both ways, COOP_CTR_QUEUE deep; a full queue drops the packet and counts it
// (coop_net_ctr_drops). At most COOP_CTR_MAX bytes each.
#define COOP_CTR_MAX 1200
#define COOP_CTR_QUEUE 256
int coop_net_ctr_send(int to, const void *data, int len);          // 1 queued, 0 dropped (full, too big, not joined)
int coop_net_ctr_take(void *out, int max, int *from);              // the oldest received; its length, 0 none
void coop_net_ctr_drops(uint32_t *out_dropped, uint32_t *in_dropped);
// Changes of who is here, for layers that keep per-player state: coop_net_session changes whenever this game's id
// changes (a join, a new WELCOME with another id, the session ending), coop_net_presence(id) whenever player id comes
// or goes (its first state, LEAVE, the session ending).
uint32_t coop_net_session(void);
uint32_t coop_net_presence(int id);
int coop_net_live(int id);                                         // player id is here (heard, not left)

// Joining and leaving while the game runs (the menu's Co-op tab; TOTK_COOP_RELAY joins at start).
void coop_net_join(const char *relay, const char *name);   // relay: host[:port], 41900 by default
void coop_net_leave(void);
const char *coop_net_target(void);                         // the relay joined or being joined, "" none
const char *coop_net_error(void);                          // why the last join failed, "" none
int coop_net_players(int *ids, char (*names)[COOP_NAME_SIZE], int max);   // the other players here

#define COOP_PORT 41900

// The router (coop_upnp.c): Host asks it to forward UDP COOP_PORT here (UPnP), Leave takes that back.
enum { COOP_UPNP_NONE, COOP_UPNP_WORKING, COOP_UPNP_OPEN, COOP_UPNP_OPEN_NOIP, COOP_UPNP_SHARED, COOP_UPNP_FAILED };

// ---- declared here by their owner, coop_net.c
// bytes and datagrams sent and received since the line before, by kind
void coop_net_rate_audit(FILE *f);

#ifdef __cplusplus
}
#endif
