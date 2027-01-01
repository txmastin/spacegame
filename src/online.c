#include "online.h"
#include "net.h"
#include "session.h"
#include "station_mode.h"
#include "station_map.h"
#include "space_mode.h"
#include "geo.h"
#include "save.h"
#include "combat.h"
#include "people.h"
#include "deep.h"
#include "loot.h"
#include "skills.h"
#include "ship.h"
#include "spawn.h"
#include "camera.h"
#include "vfx.h"
#include "input.h"
#include "ship_wear.h"

#include <SDL2/SDL.h>
#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* docs/online-plan.md has the whole of it. In short: the host's game owns
   the world, a guest's game owns its player's own movement, and the two keep
   each other told. */

#define PROTO 6
enum {
    MSG_HELLO = 1, MSG_WELCOME, MSG_REFUSE, MSG_WORLD, MSG_AVATAR, MSG_SNAP, MSG_BYE,
    // a guest's asking: something done in a fight, the floors below, its character, flying, a vote
    MSG_ASK, MSG_DEEP_ASK, MSG_CHAR, MSG_FLIGHT, MSG_VOTE_START, MSG_VOTE_ANSWER,
    // either way: the world's shared bytes that changed
    MSG_CHUNKS,
    // the host's telling: fights, people, something to say, space, a flier's character, votes
    MSG_FIGHTS, MSG_PEOPLE, MSG_NOTICE, MSG_SPACE, MSG_ROCKS, MSG_CHAR_DOWN, MSG_VOTE_ASK, MSG_VOTE_RESULT,
    // versus: the match, and where you start each round; a guest's panel mended
    MSG_VERSUS, MSG_REPAIR, MSG_FORFEIT,
    // crew: where a guest is in a ship (theirs or someone's), and everyone's ships, to everyone
    MSG_RIDE, MSG_CREW
};

#define AVATAR_EVERY_MS 33    // a guest's whereabouts (and flying, its ship), about 30 a second
#define SNAP_EVERY_MS   50    // the host's, 20 a second
#define SHOW_BEHIND_MS 100    // the others drawn this far back, smoothed between what came
#define FIGHTS_EVERY_MS 33    // fights, about 30 a second
#define WORLD_EVERY_MS 100    // the world's changed bytes, and people
#define CHAR_EVERY_MS  250    // a character, when it changes
#define SPACE_EVERY_MS  50    // ships, shots, pirates round a guest flying
#define ROCKS_EVERY_MS 100    // and the rocks
#define ROCKS_AT_ONCE  400    // at most, a message
#define ROCKS_REFRESH   60    // near ones sent again each time, round and round, to keep them true
#define CREW_EVERY_MS  250    // everyone's ships, when they change (and every few seconds anyway)
#define CREW_REFRESH_MS 3000

/* ---- on the wire (both ends are this same build, so plain structs) ---- */

typedef struct {
    char     magic[8];        // "KBONLINE"
    uint32_t proto;
    uint32_t build;           // the world's layout and the station layouts: must match
    char     code[16];
    PlayerRecord player;
    FleetRecord  ships;
    QuickRecord  quick;
} Hello;

typedef struct {
    int16_t  map;
    uint8_t  facing, moving, deck, flying;
    uint8_t  pad[2];
    float    x, y;
} Avatar;

typedef struct {
    uint32_t stamp;
    Avatar   a;
    float    aim, fatigue, psi;
    uint8_t  aiming, free, pad[2];
} AvatarMsg;

typedef struct { uint8_t seat, ride, pad[2]; uint32_t stamp; } Welcome;   // ride: aboard that seat's ship + 1 (joined in flight), or 0

typedef struct { uint32_t stamp, minutes; uint8_t count, pad[3]; } SnapHead;
typedef struct {
    uint8_t seat, pad;
    int16_t sat_map;          // sat in a ship: its inside (STATION_MAP_SHIP + the host's seat of whose), else -1
    int8_t  sat_chair, pad2[3];   // -1 its helm, else the passenger chair
    Avatar a; Appearance look; char name[sizeof(((PlayerRecord*)0)->name)];
} SnapEntry;

typedef struct { uint8_t kind, pad[3]; int32_t a, b; } DeepAsk;

typedef struct {
    PlayerRecord player;
    FleetRecord  ships;
    QuickRecord  quick;
    uint16_t     wear, pad;    // down, flying: the panels broken in the hull you fly (ship_wear.h)
    ShipDecorRecord decor;     // up: your ships' insides, for anyone to board
} CharMsg;

/* Someone's hands on a ship's controls: their own flight, or at the helm of
   another's for them. */
typedef struct {
    float pitch, yaw, roll, lift, fly_forward, throttle, fly_strafe, look_dx, look_dy;
    int32_t boost, brake, target;
    int32_t hardpoint[HARDPOINT_MAX];
    int32_t ability[4];
} Hands;

static void hands_from(Hands* h, const InputState* in) {
    memset(h, 0, sizeof(*h));
    if (!in) return;
    h->pitch = in->pitch; h->yaw = in->yaw; h->roll = in->roll; h->lift = in->lift;
    h->fly_forward = in->fly_forward; h->throttle = in->throttle; h->fly_strafe = in->fly_strafe;
    h->look_dx = in->look_dx; h->look_dy = in->look_dy;
    h->boost = in->boost; h->brake = in->brake; h->target = in->target;
    for (int k = 0; k < HARDPOINT_MAX; k++) h->hardpoint[k] = in->hardpoint[k];
    for (int k = 0; k < 4; k++) h->ability[k] = in->ability[k];
}
static void hands_to(InputState* in, const Hands* h) {
    memset(in, 0, sizeof(*in));
    in->pitch = h->pitch; in->yaw = h->yaw; in->roll = h->roll; in->lift = h->lift;
    in->fly_forward = h->fly_forward; in->throttle = h->throttle; in->fly_strafe = h->fly_strafe;
    in->look_dx = h->look_dx; in->look_dy = h->look_dy;
    in->boost = h->boost; in->brake = h->brake; in->target = h->target;
    for (int k = 0; k < HARDPOINT_MAX; k++) in->hardpoint[k] = h->hardpoint[k];
    for (int k = 0; k < 4; k++) in->ability[k] = h->ability[k];
}

/* A guest in a ship, as their game has it (about 30 a second): whose (the
   host's seat; 255 none, their own if it is theirs), walking about inside or
   sat, at the helm, in their own passenger seat; their hands at the helm, and
   at a turret where it points and whether it fires. */
typedef struct {
    uint8_t pilot, aboard, driving, own_seat;
    Hands   hands;
    float   turret_dir[3];
    uint8_t turret_fire, pad[3];
} RideMsg;

// Someone's ships, to every other player: to see them on their pads, board them, and know what's in their mounts.
typedef struct {
    uint8_t seat, pad[3];
    int32_t station;
    FleetRecord     ships;
    ShipDecorRecord decor;
} CrewMsg;

typedef struct { uint8_t region, pad[3]; uint32_t count, seq; } ChunksHead;   // seq: the guest's; the host's ack
typedef struct { uint32_t index; } ChunkEntry;                                 // + CHUNK bytes

typedef struct {
    uint32_t stamp;
    uint8_t  mask, pad[3];
    int32_t  result, credits;                 // the guest's own, in theirs
    unsigned char  skill[SKILL_COUNT];        // and what they have learned in it
    unsigned short skill_uses[SKILL_COUNT];
} FightsHead;                                 // + a fight for each bit of mask, in order

typedef struct { uint8_t index, facing, moving, pad; float x, y; } PeopleAt;

// Flying: the ship as the guest's game has it, and what is held and pressed.
typedef struct {
    uint32_t   stamp;
    PlayerShip ship;
    float pitch, yaw, roll, lift, fly_forward, throttle, fly_strafe, look_dx, look_dy;
    int32_t boost, brake, target;
    int32_t hardpoint[HARDPOINT_MAX];
    int32_t ability[4];
    uint32_t echo;            // the last space word's stamp, and how long ago it came: the way there and back
    uint16_t held;
    uint8_t  round, pad;      // versus: the last start of a round taken up (the host waits on it)
} FlightMsg;

/* Versus: the match, to every guest; `place` for one in it, where their
   round starts (and `round`, which their flight says back once it has). */
typedef struct {
    uint8_t on, who[2], score[2];
    int8_t  winner;
    uint8_t round, place;
    float   x, y, angle;
} VersusMsg;

typedef struct {
    uint32_t stamp;
    uint8_t  destroyed, ships, driven, pad;
    int8_t   chair, pad2[3];  // the passenger chair you are in, as the host counts them (-1 none)
    uint16_t enemies, npcs, frags, shots;
    Hands    drive;           // driven: someone else at your ship's helm, and their hands
} SpaceHead;
typedef struct { uint8_t seat, pad[3]; int32_t look; PlayerShip ship; } ShipEntry;
typedef struct { uint16_t index, pad; } IndexEntry;   // + the thing

typedef struct { int32_t kind, minutes; char what[64]; } VoteStart;

/* Everything the two games have to agree on to share a world: the record's
   layout, and the decorated stations. A mismatch is a different build. */
static uint32_t fnv(uint32_t h, const void* p, size_t n) {
    const unsigned char* c = p;
    for (size_t i = 0; i < n; i++) { h ^= c[i]; h *= 16777619u; }
    return h;
}
static uint32_t build_print(void) {
    uint32_t h = 2166136261u;
    size_t sizes[] = { sizeof(World), sizeof(PlayerRecord), sizeof(FleetRecord), sizeof(QuickRecord),
                       sizeof(Appearance), offsetof(World, player), offsetof(World, ships),
                       offsetof(World, scrap), offsetof(World, homes), offsetof(World, quick), offsetof(World, ship_decor), WORLD_VERSION,
                       sizeof(PlayerShip), sizeof(Asteroid), sizeof(Enemy), sizeof(Projectile), sizeof(InputState),
                       sizeof(NpcMiner), sizeof(Fragment), sizeof(CombatRequest), combat_fight_size(), deep_state_size() };
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        uint32_t v = (uint32_t)sizes[i];
        h = fnv(h, &v, sizeof(v));
    }
    for (int st = 0; st < GEO_STATION_COUNT; st++) {
        char path[96];
        station_map_layout_path(st, path, sizeof(path));
        FILE* f = fopen(path, "rb");
        if (!f) { h = fnv(h, "none", 4); continue; }
        // Line endings left out: Git on Windows checks text out with CRLF.
        int ch;
        while ((ch = fgetc(f)) != EOF) {
            if (ch == '\r') continue;
            unsigned char c = (unsigned char)ch;
            h = fnv(h, &c, 1);
        }
        fclose(f);
    }
    return h;
}

/* ---- someone's walker, smoothed ----

   Each sample carries the sender's own clock. The receiver keeps the
   smallest gap seen between that and its own (the quickest delivery), and
   shows the sender's time SHOW_BEHIND_MS before now on that reckoning,
   between the two samples either side of it. */

#define SAMPLES 16
typedef struct {
    Avatar   at[SAMPLES];
    uint32_t stamp[SAMPLES];
    int      count, next;
    int      have_offset;
    double   offset;          // our clock minus theirs
} Track;

static void track_reset(Track* t) { memset(t, 0, sizeof(*t)); }

static void track_add(Track* t, uint32_t stamp, const Avatar* a) {
    if (t->count > 0) {
        uint32_t newest = t->stamp[(t->next + SAMPLES - 1) % SAMPLES];
        if ((int32_t)(stamp - newest) <= 0) return;   // late, or the same again
    }
    t->at[t->next] = *a;
    t->stamp[t->next] = stamp;
    t->next = (t->next + 1) % SAMPLES;
    if (t->count < SAMPLES) t->count++;
    double gap = (double)SDL_GetTicks() - (double)stamp;
    if (!t->have_offset || gap < t->offset) { t->offset = gap; t->have_offset = 1; }
    else t->offset += (gap - t->offset) * 0.002;   // the clocks drift: let it creep up
}

// Where they are to be shown now. 0 if nothing has come yet.
static int track_now(const Track* t, Avatar* out) {
    if (t->count == 0) return 0;
    double want = (double)SDL_GetTicks() - t->offset - SHOW_BEHIND_MS;
    int newest = (t->next + SAMPLES - 1) % SAMPLES;
    for (int k = 0; k < t->count - 1; k++) {
        int b = (newest - k + SAMPLES) % SAMPLES, a = (b + SAMPLES - 1) % SAMPLES;
        double ta = (double)t->stamp[a], tb = (double)t->stamp[b];
        if (want < ta) continue;
        const Avatar *pa = &t->at[a], *pb = &t->at[b];
        *out = *pb;
        if (want >= tb || pa->map != pb->map || pa->deck != pb->deck) return 1;
        float f = (float)((want - ta) / (tb - ta));
        out->x = pa->x + (pb->x - pa->x) * f;
        out->y = pa->y + (pb->y - pa->y) * f;
        out->facing = f < 0.5f ? pa->facing : pb->facing;
        return 1;
    }
    *out = t->at[(t->next + SAMPLES - t->count) % SAMPLES];   // older than all we have: the oldest
    return 1;
}

static void puppet_from(int who, const Avatar* a) {
    station_mode_puppet(who, a->map, a->x, a->y, a->facing, a->moving, a->deck);
}

/* ---- the world's shared bytes ----

   The world record (less what is each player's own: their record, ships,
   quick slots, whether they are in a cave), the loot on the floor, and the
   floors below, cut into chunks. Each end sends the chunks that changed:
   the host whatever differs from what it last sent that guest; a guest
   whatever its own frame changed (a body searched, something bought, a job
   taken). A guest takes the host's copy of a chunk only once the host has
   had its own last change to it (`seq`, the host's ack). */

#define CHUNK 64
enum { R_WORLD, R_DROPS, R_BODIES, R_DEEP, REGIONS };
typedef struct { unsigned char* base; size_t size; int from_guest; } Region;

static unsigned char deep_buf[64];
static unsigned char world_mask[sizeof(World)];   // 1: everyone's
static unsigned char guest_mask[sizeof(World)];   // ...and a guest's to change (not the clock)
static int masks_made = 0;

static void make_masks(void) {
    if (masks_made) return;
    memset(world_mask, 1, sizeof(world_mask));
    struct { size_t at, n; } own[] = {
        { offsetof(World, player), sizeof(world.player) },
        { offsetof(World, ships), sizeof(world.ships) },
        { offsetof(World, quick), sizeof(world.quick) },
        { offsetof(World, ship_decor), sizeof(world.ship_decor) },
        { offsetof(World, cave) + offsetof(CaveRecord, inside), sizeof(world.cave.inside) },
    };
    for (size_t k = 0; k < sizeof(own) / sizeof(own[0]); k++) memset(world_mask + own[k].at, 0, own[k].n);
    memcpy(guest_mask, world_mask, sizeof(guest_mask));
    memset(guest_mask + offsetof(World, time), 0, sizeof(world.time));   // the host's clock is the clock
    masks_made = 1;
}

static int region_get(int id, Region* r) {
    memset(r, 0, sizeof(*r));
    int n;
    size_t elem;
    switch (id) {
        case R_WORLD:  r->base = (unsigned char*)&world; r->size = sizeof(World); r->from_guest = 1; return 1;
        case R_DROPS:  r->base = loot_drop_table(&elem, &n); r->size = elem * (size_t)n; r->from_guest = 1; return 1;
        case R_BODIES: r->base = loot_body_table(&elem, &n); r->size = elem * (size_t)n; r->from_guest = 1; return 1;
        case R_DEEP:
            if (deep_state_size() > sizeof(deep_buf)) return 0;
            r->base = deep_buf; r->size = deep_state_size();
            return 1;
    }
    return 0;
}
static size_t chunk_count(const Region* r) { return (r->size + CHUNK - 1) / CHUNK; }
static size_t chunk_len(const Region* r, size_t k) { size_t at = k * CHUNK; return r->size - at < CHUNK ? r->size - at : CHUNK; }

// Whether a chunk of `a` and `b` differs, in the bytes that are shared (mask NULL: all of them).
static int chunk_differs(const unsigned char* a, const unsigned char* b, size_t at, size_t n, const unsigned char* mask) {
    if (!mask) return memcmp(a + at, b + at, n) != 0;
    for (size_t i = at; i < at + n; i++) if (mask[i] && a[i] != b[i]) return 1;
    return 0;
}
static void chunk_copy(unsigned char* to, const unsigned char* from, size_t at, size_t n, const unsigned char* mask) {
    if (!mask) { memcpy(to + at, from + at, n); return; }
    for (size_t i = at; i < at + n; i++) if (mask[i]) to[i] = from[i];
}

/* Every chunk of region `id` where it differs from `was`: sent, and `was`
   brought up to date (if `keep`). */
static void send_chunks(NetConn* c, int id, const Region* r, unsigned char* was, const unsigned char* mask,
                        uint32_t seq, int keep) {
    size_t n = chunk_count(r), count = 0;
    unsigned char* buf = NULL;
    size_t at = sizeof(ChunksHead);
    for (size_t k = 0; k < n; k++) {
        size_t off = k * CHUNK, len = chunk_len(r, k);
        if (!chunk_differs(r->base, was, off, len, mask)) continue;
        if (!buf && !(buf = malloc(sizeof(ChunksHead) + n * (sizeof(ChunkEntry) + CHUNK)))) return;
        ChunkEntry e = { (uint32_t)k };
        memcpy(buf + at, &e, sizeof(e));
        memset(buf + at + sizeof(e), 0, CHUNK);
        memcpy(buf + at + sizeof(e), r->base + off, len);
        at += sizeof(e) + CHUNK;
        count++;
        if (keep) chunk_copy(was, r->base, off, len, mask);
    }
    if (!count) return;
    ChunksHead h = { .region = (uint8_t)id, .count = (uint32_t)count, .seq = seq };
    memcpy(buf, &h, sizeof(h));
    net_send(c, MSG_CHUNKS, buf, at);
    free(buf);
}

/* ---- hosting ---- */

enum { LINE_NONE, LINE_HELLO, LINE_ASKING, LINE_OFFERED, LINE_SEATED };
#define LINES 6
typedef struct {
    NetConn* conn;
    int      state, seat;
    Uint32   since;
    Hello    hello;
    Track    track;
    AvatarMsg latest;            // what they last sent, as it came
    int      have_latest;
    FlightMsg flight;            // flying: their ship and controls, as last sent
    int flight_new;              // and not yet taken up: where their ship is, put here once
    int      have_flight;
    unsigned char* shadow[REGIONS];   // what they have been sent of each
    uint32_t ack;                // the last of their changes taken
    int      fights_mask;        // what they were last sent
    uint32_t* rock_sig;          // what each rock was when they were last told of it
    int      rock_next;          // the round of near rocks sent again
    int      vote_asked;         // a question of someone else's put to them
    Uint32   last_char;
    float    lag;                // there and back, ms (smoothed): how far behind what they see is
    uint8_t  round;              // versus: their latest start of a round, till their flight takes it up
    VersusMsg told;              // the match as they were last told
    int      forfeit;            // they gave the match up
    RideMsg  ride;               // where they are in a ship, as last sent
    int      have_ride;
    const PlayerShip* view_ship; // the ship they are out in, theirs or someone's (main.c, each frame)
    int      chair;              // their passenger chair there (-1)
    int      driven;             // someone at their own ship's helm...
    Hands    drive;              // ...with these hands on it
    uint32_t crew_sig[SESSION_PLAYERS];   // each player's ships as they were last sent them
    Uint32   crew_at[SESSION_PLAYERS];
    Uint32   last_crew;
} Line;

static NetListener* listener = NULL;
static Line  lines[LINES];
static int   host_port = 0;
static char  host_code[16];
static Uint32 last_snap = 0, last_fights = 0, last_world = 0, last_space = 0, last_rocks = 0;
static int   leaving[SESSION_PLAYERS], leaving_count = 0;
// Every ship out there this frame (main.c): for the guests flying to see.
static PlayerShip* host_ships[SESSION_PLAYERS];
static int host_ship_who[SESSION_PLAYERS], host_ship_count = 0;
static VersusMsg host_versus;   // the match as it is (main.c)

int online_host_open(int port, const char* code) {
    if (listener) return 1;
    if (!net_init()) return 0;
    listener = net_listen(port);
    if (!listener) { SDL_Log("online: could not listen on port %d", port); return 0; }
    host_port = port;
    snprintf(host_code, sizeof(host_code), "%s", code);
    memset(lines, 0, sizeof(lines));
    make_masks();
    SDL_Log("online: open on port %d, %s", port, host_code[0] ? "with a password" : "no password");
    return 1;
}

static void line_drop(Line* l) {
    if (l->state == LINE_SEATED && leaving_count < SESSION_PLAYERS) leaving[leaving_count++] = l->seat;
    net_close(l->conn);
    for (int r = 0; r < REGIONS; r++) free(l->shadow[r]);
    free(l->rock_sig);
    memset(l, 0, sizeof(*l));
}

void online_host_close(void) {
    for (int i = 0; i < LINES; i++) if (lines[i].conn) { net_send(lines[i].conn, MSG_BYE, NULL, 0); net_pump(lines[i].conn); line_drop(&lines[i]); }
    net_listen_close(listener);
    listener = NULL;
}

int online_hosting(void) { return listener != NULL; }
int online_host_port(void) { return host_port; }
const char* online_host_code(void) { return host_code; }
int online_host_guests(void) {
    int n = 0;
    for (int i = 0; i < LINES; i++) n += lines[i].state == LINE_SEATED;
    return n;
}

static Line* line_of_seat(int seat) {
    for (int i = 0; i < LINES; i++) if (lines[i].state == LINE_SEATED && lines[i].seat == seat) return &lines[i];
    return NULL;
}

// The password as the host set it, exactly; with none set, anyone's in.
static int same_code(const char* given, const char* host) {
    return !host[0] || !strcmp(given, host);
}

static void refuse(Line* l, const char* why) {
    char msg[96];
    snprintf(msg, sizeof(msg), "%s", why);
    net_send(l->conn, MSG_REFUSE, msg, strlen(msg) + 1);
    net_pump(l->conn);
    SDL_Log("online: %s refused: %s", net_peer(l->conn), why);
    line_drop(l);
}

static void tell(Line* l, const char* text) {
    net_send(l->conn, MSG_NOTICE, text, strlen(text) + 1);
}

// Something a guest did in a fight (or to start one), done as them.
static void serve_ask(Line* l, const CombatRequest* q) {
    int was = session_current();
    session_use(l->seat);
    if (q->kind == COMBAT_ASK_START) {
        if (!combat_active()) combat_start_with(q->foe, q->x, q->y, (Facing)q->facing);
        if (combat_active()) {
            CombatRequest then = *q;
            then.kind = q->arg;
            then.arg = q->arg2;
            session_use(was);
            if (then.kind && then.kind != COMBAT_ASK_START) serve_ask(l, &then);
            return;
        }
    } else if (combat_active()) {
        combat_place_me(q->x, q->y, q->facing);
        combat_player_aim(q->aiming, q->aim);
        combat_serving(1);
        switch (q->kind) {
            case COMBAT_ASK_ATTACK:   if (q->arg == 1) combat_player_heavy(); else combat_player_attack(); break;
            case COMBAT_ASK_TECH:     if (q->arg >= 0 && q->arg < TECH_COUNT && combat_can_use((Technique)q->arg) == TECH_OK)
                                          combat_player_technique((Technique)q->arg);
                                      break;
            case COMBAT_ASK_CAST:     if (q->arg >= 0 && q->arg < ABILITY_COUNT) combat_player_cast((Ability)q->arg); break;
            case COMBAT_ASK_CAST_NOW: if (q->arg >= 0 && q->arg < ABILITY_COUNT) combat_player_cast_now((Ability)q->arg); break;
            case COMBAT_ASK_EAT:      if (q->arg >= 0 && q->arg < FOOD_COUNT) combat_player_eat((Food)q->arg); break;
            case COMBAT_ASK_CHOOSE:   combat_player_choose(q->arg); break;
        }
        combat_serving(0);
    }
    session_use(was);
}

// The floors below, for a guest: opened, or made further down.
static void serve_deep(Line* l, const DeepAsk* d) {
    int was = session_current();
    session_use(l->seat);
    if (d->kind == 1) {
        if (!deep_host_open(d->a, d->b)) tell(l, "Sealed from the other side. Someone's down another way.");
    } else if (d->kind == 2) {
        deep_host_make(d->a);
    }
    session_use(was);
}

// A guest's changed chunks, into the world (only the bytes that are theirs to change).
static void take_chunks(Line* l, const uint8_t* data, size_t len) {
    ChunksHead h;
    memcpy(&h, data, sizeof(h));
    Region r;
    if (h.region >= REGIONS || !region_get(h.region, &r) || !r.from_guest) return;
    if (len != sizeof(h) + (size_t)h.count * (sizeof(ChunkEntry) + CHUNK)) return;
    size_t drop_elem = 0;
    int drop_n = 0;
    if (h.region == R_DROPS) loot_drop_table(&drop_elem, &drop_n);
    const uint8_t* at = data + sizeof(h);
    for (uint32_t k = 0; k < h.count; k++, at += sizeof(ChunkEntry) + CHUNK) {
        ChunkEntry e;
        memcpy(&e, at, sizeof(e));
        if (e.index >= chunk_count(&r)) continue;
        size_t off = (size_t)e.index * CHUNK, n = chunk_len(&r, e.index);
        const unsigned char* mask = h.region == R_WORLD ? guest_mask : NULL;
        for (size_t i = 0; i < n; i++)
            if (!mask || mask[off + i]) r.base[off + i] = at[sizeof(e) + i];
        // A drop of theirs: theirs to step off, not ours.
        if (h.region == R_DROPS && drop_elem)
            for (size_t s = off / drop_elem; s <= (off + n - 1) / drop_elem; s++) loot_clear_own((int)s);
    }
    l->ack = h.seq;
}

void online_host_frame(void) {
    if (!listener) return;
    NetConn* c;
    while ((c = net_accept(listener)) != NULL) {
        int put = 0;
        for (int i = 0; i < LINES && !put; i++)
            if (lines[i].state == LINE_NONE) {
                lines[i] = (Line){ .conn = c, .state = LINE_HELLO, .since = SDL_GetTicks() };
                SDL_Log("online: %s connected", net_peer(c));
                put = 1;
            }
        if (!put) net_close(c);
    }
    for (int i = 0; i < LINES; i++) {
        Line* l = &lines[i];
        if (l->state == LINE_NONE) continue;
        net_pump(l->conn);
        if (net_failed(l->conn)) { SDL_Log("online: %s gone", net_peer(l->conn)); line_drop(l); continue; }
        if (l->state == LINE_HELLO && SDL_GetTicks() - l->since > 10000) { refuse(l, "No hello in time."); continue; }
        uint8_t type;
        const uint8_t* data;
        size_t len;
        while (l->state != LINE_NONE && net_next(l->conn, &type, &data, &len)) {
            int seated = l->state == LINE_SEATED;
            if (type == MSG_HELLO && l->state == LINE_HELLO) {
                Hello h;
                if (len != sizeof(h)) { refuse(l, "That isn't this game."); break; }
                memcpy(&h, data, sizeof(h));
                h.code[sizeof(h.code) - 1] = 0;
                if (memcmp(h.magic, "KBONLINE", 8) != 0 || h.proto != PROTO) { refuse(l, "That isn't this version of the game."); break; }
                if (h.build != build_print()) { refuse(l, "Your game's files differ from the host's: update to the same version."); break; }
                if (!same_code(h.code, host_code)) { refuse(l, h.code[0] ? "Wrong password." : "This game needs a password."); break; }
                h.player.name[sizeof(h.player.name) - 1] = 0;
                l->hello = h;
                l->state = LINE_ASKING;
            } else if (type == MSG_AVATAR && seated && len == sizeof(AvatarMsg)) {
                AvatarMsg m;
                memcpy(&m, data, sizeof(m));
                if (m.a.map < 0 || m.a.map >= STATION_MAP_COUNT) continue;
                track_add(&l->track, m.stamp, &m.a);
                if (!m.a.flying) l->have_flight = 0;   // the next flight's own word, before it counts
                l->latest = m;
                l->have_latest = 1;
            } else if (type == MSG_FLIGHT && seated && len == sizeof(FlightMsg)) {
                FlightMsg f;
                memcpy(&f, data, sizeof(f));
                // What was pressed (not held) since the last is kept till it has been used once.
                if (l->have_flight) {
                    if (l->flight.target) f.target = 1;
                    for (int k = 0; k < 4; k++) if (l->flight.ability[k]) f.ability[k] = 1;
                }
                if (f.echo) {   // there and back: from the host's word to this, less their wait to send
                    Uint32 now = SDL_GetTicks();
                    float rtt = (float)(int32_t)(now - f.echo - f.held);
                    if (rtt >= 0.0f && rtt < 2000.0f) l->lag = l->lag > 0.0f ? l->lag * 0.85f + rtt * 0.15f : rtt;
                }
                l->flight = f;
                l->have_flight = 1;
                l->flight_new = 1;
            } else if (type == MSG_ASK && seated && len == sizeof(CombatRequest)) {
                CombatRequest q;
                memcpy(&q, data, sizeof(q));
                serve_ask(l, &q);
            } else if (type == MSG_DEEP_ASK && seated && len == sizeof(DeepAsk)) {
                DeepAsk d;
                memcpy(&d, data, sizeof(d));
                serve_deep(l, &d);
            } else if (type == MSG_CHAR && seated && len == sizeof(CharMsg)) {
                /* Their character as their game has it, unless they are flying (the
                   host's then). In a fight here, what the fight has of it stays the
                   fight's: their health, and what they have learned in it. */
                if (l->have_latest && l->latest.a.flying) continue;
                CharMsg cm;
                memcpy(&cm, data, sizeof(cm));
                cm.player.name[sizeof(cm.player.name) - 1] = 0;
                PlayerRecord* had = session_var_for(l->seat, &world.player);
                if (combat_fight_of(l->seat) >= 0) {
                    cm.player.health = had->health;
                    for (int k = 0; k < SKILL_COUNT; k++)
                        if (had->skill[k] > cm.player.skill[k] ||
                            (had->skill[k] == cm.player.skill[k] && had->skill_uses[k] > cm.player.skill_uses[k])) {
                            cm.player.skill[k] = had->skill[k];
                            cm.player.skill_uses[k] = had->skill_uses[k];
                        }
                }
                *had = cm.player;
                *(FleetRecord*)session_var_for(l->seat, &world.ships) = cm.ships;
                *(QuickRecord*)session_var_for(l->seat, &world.quick) = cm.quick;
                *(ShipDecorRecord*)session_var_for(l->seat, &world.ship_decor) = cm.decor;
            } else if (type == MSG_CHUNKS && seated && len >= sizeof(ChunksHead)) {
                take_chunks(l, data, len);
            } else if (type == MSG_VOTE_START && seated && len == sizeof(VoteStart)) {
                VoteStart v;
                memcpy(&v, data, sizeof(v));
                v.what[sizeof(v.what) - 1] = 0;
                int was = session_current();
                session_use(l->seat);
                station_mode_remote_ask(v.kind, v.minutes, v.what);
                session_use(was);
            } else if (type == MSG_FORFEIT && seated) {
                l->forfeit = 1;
            } else if (type == MSG_RIDE && seated && len == sizeof(RideMsg)) {
                memcpy(&l->ride, data, sizeof(RideMsg));
                l->have_ride = 1;
            } else if (type == MSG_REPAIR && seated && len == 2) {
                // A panel they mended in a ship out there (theirs, or someone's): the host's to keep while it flies.
                int whose = data[0] < SESSION_PLAYERS && session_present(data[0]) ? data[0] : l->seat;
                int was = session_current();
                session_use(whose);
                // Her inside, as the mender's game has it: which panels can be reached (its pilot may never have left the helm).
                if (!station_map_ship_made(STATION_MAP_SHIP + whose)) station_mode_make_ship();
                ship_wear_repair(whose, data[1]);
                session_use(was);
                l->last_char = 0;   // and back down to them straight away
                for (int k = 0; k < LINES; k++) if (lines[k].state == LINE_SEATED && lines[k].seat == whose) lines[k].last_char = 0;
                for (int k = 0; k < LINES; k++) lines[k].crew_sig[whose] = 0;   // the panel mended, to everyone
            } else if (type == MSG_VOTE_ANSWER && seated && len == 1) {
                // 0 no, 1 yes; a yes to a challenge says which ship: 2 + its slot.
                if (data[0] >= 2) station_versus_set_ship(l->seat, data[0] - 2);
                station_skip_answer_by(l->seat, data[0] != 0);
            } else if (type == MSG_BYE) {
                SDL_Log("online: %s left", net_peer(l->conn));
                line_drop(l);
            }
        }
    }
}

int online_host_take_join(OnlineJoin* out) {
    for (int i = 0; i < LINES; i++) {
        if (lines[i].state != LINE_ASKING) continue;
        lines[i].state = LINE_OFFERED;
        out->id = i;
        out->player = lines[i].hello.player;
        out->ships = lines[i].hello.ships;
        out->quick = lines[i].hello.quick;
        return 1;
    }
    return 0;
}

void online_host_seat(int id, int seat, int ride) {
    if (id < 0 || id >= LINES || lines[id].state != LINE_OFFERED) return;
    Line* l = &lines[id];
    Welcome w = { .seat = (uint8_t)seat, .ride = (uint8_t)(ride >= 0 ? ride + 1 : 0), .stamp = SDL_GetTicks() };
    net_send(l->conn, MSG_WELCOME, &w, sizeof(w));
    static World out;   // player 1's world, whoever's session is in
    session_gather(0, &world, sizeof(world), &out);
    net_send(l->conn, MSG_WORLD, &out, sizeof(out));
    l->state = LINE_SEATED;
    l->seat = seat;
    track_reset(&l->track);
    l->have_latest = l->have_flight = l->have_ride = 0;
    l->view_ship = NULL;
    l->chair = -1;
    l->driven = 0;
    memset(l->crew_sig, 0, sizeof(l->crew_sig));
    memset(l->crew_at, 0, sizeof(l->crew_at));
    l->ack = 0;
    l->fights_mask = 0;
    l->vote_asked = 0;
    /* What they have of everything: nothing yet, so the first round sends the
       lot (their game may have tidied things away on loading). */
    for (int r = 0; r < REGIONS; r++) {
        Region rg;
        free(l->shadow[r]);
        l->shadow[r] = region_get(r, &rg) ? calloc(1, rg.size) : NULL;
    }
    free(l->rock_sig);
    l->rock_sig = calloc(ASTEROID_COUNT, sizeof(uint32_t));
    l->rock_next = 0;
    SDL_Log("online: %s (%s) takes seat %d", net_peer(l->conn), l->hello.player.name, seat + 1);
}

void online_host_refuse(int id, const char* why) {
    if (id >= 0 && id < LINES && lines[id].state == LINE_OFFERED) refuse(&lines[id], why);
}

int online_host_take_leave(void) {
    if (leaving_count == 0) return -1;
    int s = leaving[0];
    memmove(leaving, leaving + 1, (size_t)(--leaving_count) * sizeof(leaving[0]));
    return s;
}

int online_host_seat_remote(int seat) { return line_of_seat(seat) != NULL; }

int online_host_seat_free(int seat) {
    Line* l = line_of_seat(seat);
    return l && l->have_latest && l->latest.free;
}

int online_host_seat_flying(int seat) {
    Line* l = line_of_seat(seat);
    if (!l || !l->have_latest) return -1;
    return l->latest.a.flying && l->have_flight;
}

void online_host_apply(void) {
    int was = session_current();
    for (int i = 0; i < LINES; i++) {
        Line* l = &lines[i];
        Avatar a;
        if (l->state != LINE_SEATED) continue;
        if (track_now(&l->track, &a) && !a.flying) puppet_from(l->seat, &a);
        if (!l->have_latest) continue;
        // In a fight, where they are this moment (not smoothed): what foes go for.
        session_use(l->seat);
        if (combat_active()) {
            combat_place_me(l->latest.a.x, l->latest.a.y, l->latest.a.facing);
            combat_player_aim(l->latest.aiming, l->latest.aim);
        } else if (!l->latest.a.flying) {
            combat_set_pools(l->latest.fatigue, l->latest.psi);
        }
        session_use(was);
    }
}

// The ship's own movement, from the guest's game: everything but what the host decides (its wreck).
static void put_pose(PlayerShip* to, const PlayerShip* from) {
    int destroyed = to->destroyed;
    int pirates = to->pirates_eliminated;
    *to = *from;
    to->destroyed = destroyed;
    to->pirates_eliminated = pirates;
}

int online_host_flight(int seat, InputState* in, PlayerShip* ship) {
    Line* l = line_of_seat(seat);
    memset(in, 0, sizeof(*in));
    if (!l || !l->have_flight) return 0;
    const FlightMsg* f = &l->flight;
    in->pitch = f->pitch; in->yaw = f->yaw; in->roll = f->roll; in->lift = f->lift;
    in->fly_forward = f->fly_forward; in->throttle = f->throttle; in->fly_strafe = f->fly_strafe;
    in->boost = f->boost; in->brake = f->brake; in->target = f->target;
    for (int k = 0; k < HARDPOINT_MAX; k++) in->hardpoint[k] = f->hardpoint[k];
    for (int k = 0; k < 4; k++) in->ability[k] = f->ability[k];
    // Pressed once, used once.
    l->flight.target = 0;
    for (int k = 0; k < 4; k++) l->flight.ability[k] = 0;
    // Put somewhere new for a round, it is where the host put it till their game has it there too.
    // Only as it comes: between words it flies on here, not back to the last word each frame.
    if (l->flight_new && f->round == l->round) put_pose(ship, &f->ship);
    l->flight_new = 0;
    return 1;
}

int online_host_ride(int seat, OnlineRide* out) {
    Line* l = line_of_seat(seat);
    memset(out, 0, sizeof(*out));
    out->pilot = -1;
    if (!l || !l->have_ride) return 0;
    const RideMsg* r = &l->ride;
    out->pilot = r->pilot < SESSION_PLAYERS ? r->pilot : -1;
    out->aboard = r->aboard != 0;
    out->driving = r->driving != 0;
    out->own_seat = r->own_seat != 0;
    hands_to(&out->hands, &r->hands);
    Vec3 d = v3(r->turret_dir[0], r->turret_dir[1], r->turret_dir[2]);
    float n = v3len(d);
    out->turret_dir = n > 0.5f && n < 1.5f ? v3scale(d, 1.0f / n) : v3(0.0f, 0.0f, 1.0f);
    out->turret_fire = r->turret_fire != 0;
    return 1;
}

int online_host_avatar_map(int seat) {
    Line* l = line_of_seat(seat);
    return l && l->have_latest ? l->latest.a.map : -1;
}

void online_host_crew(int seat, const PlayerShip* view, int chair, const InputState* drive) {
    Line* l = line_of_seat(seat);
    if (!l) return;
    l->view_ship = view;
    l->chair = chair;
    l->driven = drive != NULL;
    hands_from(&l->drive, drive);
}

void online_host_ship_pose(int seat, PlayerShip* ship) {
    /* Between their words it flies on here as they last steered it, smooth;
       online_host_flight puts it where they say as each word comes. */
    (void)seat; (void)ship;
}

int online_host_take_forfeit(int seat) {
    Line* l = line_of_seat(seat);
    if (!l || !l->forfeit) return 0;
    l->forfeit = 0;
    return 1;
}

void online_host_tell(int seat, const char* text) {
    Line* l = line_of_seat(seat);
    if (l) tell(l, text);
}

int online_host_view_lag(int seat) {
    Line* l = line_of_seat(seat);
    return l ? (int)(l->lag + 0.5f) : 0;
}

void online_host_versus(int on, const int who[2], const int score[2], int winner) {
    host_versus.on = (uint8_t)(on != 0);
    for (int k = 0; k < 2; k++) {
        host_versus.who[k] = (uint8_t)(who ? who[k] : 0);
        host_versus.score[k] = (uint8_t)(score ? score[k] : 0);
    }
    host_versus.winner = (int8_t)winner;
    host_versus.place = 0;
    for (int i = 0; i < LINES; i++) {
        Line* l = &lines[i];
        if (!l->conn || l->state != LINE_SEATED) continue;
        VersusMsg m = host_versus;
        m.round = l->round;
        if (!memcmp(&m, &l->told, sizeof(m))) continue;
        l->told = m;
        net_send(l->conn, MSG_VERSUS, &m, sizeof(m));
    }
}

void online_host_versus_place(int seat, float x, float y, float angle) {
    Line* l = line_of_seat(seat);
    if (!l) return;
    l->round = (uint8_t)(l->round == 255 ? 1 : l->round + 1);   // never 0: that is no round yet
    VersusMsg m = host_versus;
    m.round = l->round;
    m.place = 1;
    m.x = x; m.y = y; m.angle = angle;
    l->told = m;
    l->told.place = 0;
    net_send(l->conn, MSG_VERSUS, &m, sizeof(m));
}

void online_host_set_ships(PlayerShip* const ships[], const int who[], int n) {
    if (n > SESSION_PLAYERS) n = SESSION_PLAYERS;
    for (int i = 0; i < n; i++) { host_ships[i] = ships[i]; host_ship_who[i] = who[i]; }
    host_ship_count = n;
}

static uint32_t hash_of(const void* p, size_t n) { return fnv(2166136261u, p, n); }

// The fights a guest sees: theirs, and any on the map they are on.
static void send_fights(Line* l) {
    static unsigned char buf[sizeof(FightsHead) + SESSION_PLAYERS * 65536];
    size_t fs = combat_fight_size();
    if (fs > 65536) return;
    FightsHead h;
    memset(&h, 0, sizeof(h));
    h.stamp = SDL_GetTicks();
    int mine = combat_fight_of(l->seat);
    int was = session_current();
    session_use(l->seat);
    int here = station_map_current();
    int r, c;
    combat_outcome_of(l->seat, &r, &c);
    h.result = r; h.credits = c;
    memcpy(h.skill, world.player.skill, sizeof(h.skill));
    memcpy(h.skill_uses, world.player.skill_uses, sizeof(h.skill_uses));
    session_use(was);
    size_t at = sizeof(h);
    for (int k = 0; k < SESSION_PLAYERS; k++) {
        if (k != mine && combat_fight_map(k) != here) continue;
        if (!combat_fight_get(k, buf + at)) continue;
        h.mask |= (uint8_t)(1u << k);
        at += fs;
    }
    if (!h.mask && !l->fights_mask) return;
    l->fights_mask = h.mask;
    memcpy(buf, &h, sizeof(h));
    net_send(l->conn, MSG_FIGHTS, buf, at);
}

// The world's bytes that changed since they were last told, and the people on their station.
static void send_world(Line* l) {
    for (int id = 0; id < REGIONS; id++) {
        Region r;
        if (!l->shadow[id] || !region_get(id, &r)) continue;
        send_chunks(l->conn, id, &r, l->shadow[id], id == R_WORLD ? world_mask : NULL, l->ack, 1);
    }
    int was = session_current();
    session_use(l->seat);
    int st = station_map_current();
    session_use(was);
    if (st < 0 || st >= GEO_STATION_COUNT) return;
    static unsigned char buf[4 + PEOPLE_MAX * sizeof(PeopleAt)];
    uint32_t n = 0;
    for (int i = 0; i < world.people_count && i < PEOPLE_MAX && i < 256; i++) {
        if (world.people[i].station != st || !world.people[i].alive) continue;
        float x, y;
        Facing f;
        int moving;
        if (!people_draw_spot(i, &x, &y, &f, &moving)) continue;
        PeopleAt p = { (uint8_t)i, (uint8_t)f, (uint8_t)moving, 0, x, y };
        memcpy(buf + 4 + n * sizeof(p), &p, sizeof(p));
        n++;
    }
    memcpy(buf, &n, 4);
    net_send(l->conn, MSG_PEOPLE, buf, 4 + n * sizeof(PeopleAt));
}

/* Everyone else's ships, to a guest: when they change, and every few
   seconds anyway. Its own it has. */
static void send_crew(Line* l) {
    Uint32 now = SDL_GetTicks();
    static CrewMsg m;
    for (int s = 0; s < SESSION_PLAYERS; s++) {
        if (s == l->seat || !session_present(s)) continue;
        memset(&m, 0, sizeof(m));
        m.seat = (uint8_t)s;
        m.station = *(const int*)session_var_for(s, &world.player.station);
        m.ships = *(const FleetRecord*)session_var_for(s, &world.ships);
        m.decor = *(const ShipDecorRecord*)session_var_for(s, &world.ship_decor);
        uint32_t sig = hash_of(&m, sizeof(m)) | 1u;
        if (sig == l->crew_sig[s] && now - l->crew_at[s] < CREW_REFRESH_MS) continue;
        l->crew_sig[s] = sig;
        l->crew_at[s] = now;
        net_send(l->conn, MSG_CREW, &m, sizeof(m));
    }
}

static float far2(float x, float y, float z, const PlayerShip* s) {
    float dx = x - (s->x + s->width / 2.0f), dy = y - (s->y + s->height / 2.0f), dz = z - s->z;
    return dx * dx + dy * dy + dz * dz;
}

static PlayerShip* ship_of_seat(int seat) {
    for (int i = 0; i < host_ship_count; i++) if (host_ship_who[i] == seat) return host_ships[i];
    return NULL;
}

// Round a guest flying: the other ships, the hostiles and prospectors, debris, and shots.
static void send_space(Line* l) {
    PlayerShip* own = ship_of_seat(l->seat);
    const PlayerShip* mine = l->view_ship ? l->view_ship : own;
    if (!mine) return;
    SpaceTables t;
    space_mode_tables(&t);
    static unsigned char* buf = NULL;
    size_t cap = sizeof(SpaceHead) + SESSION_PLAYERS * sizeof(ShipEntry) +
                 (size_t)t.enemy_count * (sizeof(IndexEntry) + sizeof(Enemy)) +
                 (size_t)t.npc_count * (sizeof(IndexEntry) + sizeof(NpcMiner)) +
                 (size_t)t.frag_count * (sizeof(IndexEntry) + sizeof(Fragment)) +
                 (size_t)t.shot_count * (sizeof(IndexEntry) + sizeof(Projectile));
    if (!buf && !(buf = malloc(cap))) return;
    SpaceHead h;
    memset(&h, 0, sizeof(h));
    h.stamp = SDL_GetTicks();
    h.destroyed = (uint8_t)(own && own->destroyed);
    h.chair = (int8_t)l->chair;
    h.driven = (uint8_t)l->driven;
    h.drive = l->drive;
    size_t at = sizeof(h);
    int was = session_current();
    for (int i = 0; i < host_ship_count; i++) {
        if (host_ship_who[i] == l->seat || host_ships[i]->destroyed) continue;
        ShipEntry e;
        memset(&e, 0, sizeof(e));
        e.seat = (uint8_t)host_ship_who[i];
        session_use(host_ship_who[i]);
        e.look = ship_is_owned() ? ship_look_of(ship_get()) : -1;
        e.ship = *host_ships[i];
        memcpy(buf + at, &e, sizeof(e));
        at += sizeof(e);
        h.ships++;
    }
    session_use(was);
    const float R2 = DESPAWN_PROJECTILE_RADIUS * DESPAWN_PROJECTILE_RADIUS;
    #define PUT(table, count, type, counter, near_only) \
        for (int i = 0; i < (count); i++) { \
            if (!(table)[i].alive) continue; \
            if ((near_only) && far2((table)[i].x, (table)[i].y, (table)[i].z, mine) > R2) continue; \
            IndexEntry e = { (uint16_t)i, 0 }; \
            memcpy(buf + at, &e, sizeof(e)); \
            memcpy(buf + at + sizeof(e), &(table)[i], sizeof(type)); \
            at += sizeof(e) + sizeof(type); \
            h.counter++; \
        }
    PUT(t.enemies, t.enemy_count, Enemy, enemies, 0)
    PUT(t.npcs, t.npc_count, NpcMiner, npcs, 0)
    PUT(t.frags, t.frag_count, Fragment, frags, 1)
    PUT(t.shots, t.shot_count, Projectile, shots, 1)
    #undef PUT
    memcpy(buf, &h, sizeof(h));
    net_send(l->conn, MSG_SPACE, buf, at);
}

/* The rocks round a guest flying: any that changed since they were told
   (new, broken, chipped), and a few near ones again each time. In between
   their game moves them on as they were going. */
static uint32_t rock_sig(const Asteroid* a) {
    if (!a->alive) return 0;
    struct { int hits, alive, verts, art; float r, vx, vy; } k = { a->hits_taken, a->alive, a->vertex_count, a->art,
                                                                   a->radius, a->vx, a->vy };
    return hash_of(&k, sizeof(k)) | 1u;
}
static void send_rocks(Line* l) {
    const PlayerShip* mine = l->view_ship ? l->view_ship : ship_of_seat(l->seat);
    if (!mine || !l->rock_sig) return;
    SpaceTables t;
    space_mode_tables(&t);
    static unsigned char buf[sizeof(uint32_t) + ROCKS_AT_ONCE * (sizeof(IndexEntry) + sizeof(Asteroid))];
    uint32_t n = 0;
    size_t at = sizeof(n);
    const float R2 = DESPAWN_ASTEROID_RADIUS * DESPAWN_ASTEROID_RADIUS;
    #define ROCK(i) do { \
        IndexEntry e = { (uint16_t)(i), 0 }; \
        memcpy(buf + at, &e, sizeof(e)); \
        memcpy(buf + at + sizeof(e), &t.rocks[i], sizeof(Asteroid)); \
        at += sizeof(e) + sizeof(Asteroid); \
        l->rock_sig[i] = rock_sig(&t.rocks[i]); \
        n++; \
    } while (0)
    for (int i = 0; i < t.rock_count && n < ROCKS_AT_ONCE; i++) {
        uint32_t s = rock_sig(&t.rocks[i]);
        if (s == l->rock_sig[i]) continue;
        // Gone, of one they know; or new or changed, near them.
        if (s == 0 || far2(t.rocks[i].x, t.rocks[i].y, t.rocks[i].z, mine) <= R2) ROCK(i);
    }
    for (int k = 0, sent = 0; k < t.rock_count && sent < ROCKS_REFRESH && n < ROCKS_AT_ONCE; k++) {
        int i = (l->rock_next + k) % t.rock_count;
        if (!t.rocks[i].alive || far2(t.rocks[i].x, t.rocks[i].y, t.rocks[i].z, mine) > R2) continue;
        ROCK(i);
        sent++;
        l->rock_next = (i + 1) % t.rock_count;
    }
    #undef ROCK
    if (!n) return;
    memcpy(buf, &n, sizeof(n));
    net_send(l->conn, MSG_ROCKS, buf, at);
}

// Flying, their character is the host's to keep (what they earn, mine and lose): sent back to them.
static void send_char_down(Line* l) {
    CharMsg c;
    memset(&c, 0, sizeof(c));
    c.player = *(PlayerRecord*)session_var_for(l->seat, &world.player);
    c.ships = *(FleetRecord*)session_var_for(l->seat, &world.ships);
    c.quick = *(QuickRecord*)session_var_for(l->seat, &world.quick);
    int active = c.ships.active;
    if (active >= 0 && active < FLEET_MAX)
        c.wear = ((ShipDecorRecord*)session_var_for(l->seat, &world.ship_decor))->broken[active];
    net_send(l->conn, MSG_CHAR_DOWN, &c, sizeof(c));
}

// A question of waiting or sleeping, put to a guest; and the answer to theirs.
static void send_votes(Line* l) {
    int was = session_current();
    session_use(l->seat);
    int answer = station_mode_remote_vote();
    session_use(was);
    if (answer) {
        uint8_t a = answer > 0;
        net_send(l->conn, MSG_VOTE_RESULT, &a, 1);
    }
    int asked = station_skip_waiting_on(l->seat);
    if (asked && !l->vote_asked) {
        const char* q = station_skip_question();
        net_send(l->conn, MSG_VOTE_ASK, q, strlen(q) + 1);
    } else if (!asked && l->vote_asked) {
        net_send(l->conn, MSG_VOTE_ASK, "", 1);
    }
    l->vote_asked = asked;
}

void online_host_send(void) {
    if (!listener || online_host_guests() == 0) return;
    Uint32 now = SDL_GetTicks();
    // Only once their game is playing (its first whereabouts in): before, it is still loading the world.
    #define EACH_READY(i) for (int i = 0; i < LINES; i++) \
        if (lines[i].state == LINE_SEATED && lines[i].have_latest && net_pending(lines[i].conn) < 768 * 1024)
    for (int i = 0; i < LINES; i++) if (lines[i].state == LINE_SEATED && lines[i].have_latest) send_votes(&lines[i]);
    if (now - last_fights >= FIGHTS_EVERY_MS) {
        last_fights = now;
        EACH_READY(i) send_fights(&lines[i]);
    }
    if (now - last_world >= WORLD_EVERY_MS) {
        last_world = now;
        deep_state_get(deep_buf);
        EACH_READY(i) send_world(&lines[i]);
    }
    if (now - last_space >= SPACE_EVERY_MS) {
        last_space = now;
        EACH_READY(i) if (lines[i].latest.a.flying || lines[i].view_ship) send_space(&lines[i]);
    }
    if (now - last_rocks >= ROCKS_EVERY_MS) {
        last_rocks = now;
        EACH_READY(i) if (lines[i].latest.a.flying || lines[i].view_ship) send_rocks(&lines[i]);
    }
    EACH_READY(i) if (now - lines[i].last_crew >= CREW_EVERY_MS) {
        lines[i].last_crew = now;
        send_crew(&lines[i]);
    }
    EACH_READY(i) if (lines[i].latest.a.flying && ship_of_seat(lines[i].seat) && now - lines[i].last_char >= CHAR_EVERY_MS) {
        lines[i].last_char = now;
        send_char_down(&lines[i]);
    }
    #undef EACH_READY
    for (int i = 0; i < LINES; i++) if (lines[i].state == LINE_SEATED) net_pump(lines[i].conn);
    if (now - last_snap < SNAP_EVERY_MS) return;
    last_snap = now;
    unsigned char buf[sizeof(SnapHead) + SESSION_PLAYERS * sizeof(SnapEntry)];
    SnapHead head = { .stamp = now, .minutes = world.time.minutes };
    int was = session_current();
    for (int who = 0; who < SESSION_PLAYERS; who++) {
        if (!session_present(who)) continue;
        SnapEntry e;
        memset(&e, 0, sizeof(e));
        session_use(who);
        int map, facing, moving;
        e.seat = (uint8_t)who;
        e.a.deck = (uint8_t)station_mode_avatar(&map, &e.a.x, &e.a.y, &facing, &moving);
        e.a.map = (int16_t)map;
        e.a.facing = (uint8_t)facing;
        e.a.moving = (uint8_t)moving;
        e.a.flying = ship_of_seat(who) != NULL;
        int chair = -1;
        e.sat_map = (int16_t)station_mode_seated_of(who, &chair);
        e.sat_chair = (int8_t)chair;
        if (e.a.flying || e.sat_map >= 0) e.a.deck = 0;   // not walking about: at a helm or in a chair
        e.look = world.player.look;
        memcpy(e.name, world.player.name, sizeof(e.name));
        memcpy(buf + sizeof(SnapHead) + head.count * sizeof(SnapEntry), &e, sizeof(e));
        head.count++;
    }
    session_use(was);
    memcpy(buf, &head, sizeof(head));
    size_t len = sizeof(SnapHead) + head.count * sizeof(SnapEntry);
    for (int i = 0; i < LINES; i++) {
        if (lines[i].state != LINE_SEATED) continue;
        if (net_pending(lines[i].conn) > 256 * 1024) continue;   // a slow line: skip this one, the next is newer
        net_send(lines[i].conn, MSG_SNAP, buf, len);
        net_pump(lines[i].conn);
    }
}

/* ---- joining ---- */

static NetConn* line = NULL;
static int   join_state = ONLINE_OFF, my_seat = -1, my_slot = -1;
static char  join_error[128];
static Hello my_hello;
static World host_world;
static int   have_world = 0;
static Uint32 last_avatar = 0, join_started = 0;
static Track others[SESSION_PLAYERS];      // by the host's seat
static Appearance other_look[SESSION_PLAYERS];
static char  other_name[SESSION_PLAYERS][sizeof(((PlayerRecord*)0)->name)];
static int   other_here[SESSION_PLAYERS];
static uint32_t my_seq = 0;                 // our changes sent
static uint32_t* pending[REGIONS];          // the seq of our last change to each chunk
static unsigned char* shadow[REGIONS];      // each region as the host has it, as far as we know
static unsigned char host_skill[SKILL_COUNT];
static unsigned short host_skill_uses[SKILL_COUNT];
static int have_host_skill = 0, was_fighting = 0;
static Uint32 last_char = 0, last_apply = 0;
static CharMsg char_sent;
static int char_ever = 0;
static Uint32 char_sent_at = 0;
// Flying: our ship (main.c says), what we pressed since the last send, and everyone else's.
static PlayerShip* my_ship = NULL;
static OnlineCrewSelf my_crew = { .pilot = -1 };   // online_guest_set_crew
static int  host_chair = -1, host_driven = 0;     // from the last space word
static Hands host_drive;
static int  joined_ride = -1;                      // joined while the host flew: aboard theirs (the host's seat)
static Uint32 last_ride = 0;
static int  other_flying[SESSION_PLAYERS];         // by the host's seat: out in their ship, their snaps say
static int  other_sat_map[SESSION_PLAYERS], other_sat_chair[SESSION_PLAYERS];
static int  other_ship_dead[SESSION_PLAYERS];      // their ship's last word: wrecked
static Uint32 other_ship_seen[SESSION_PLAYERS];
static const InputState* my_controls = NULL;   // walking about inside her: what she flies on (main.c), else NULL
static int  pressed_target = 0, pressed_ability[4];
static PlayerShip other_ship[SESSION_PLAYERS];
static int  other_ship_look[SESSION_PLAYERS], other_ship_on[SESSION_PLAYERS];
/* Drawn smooth between the host's words: the way it was turning, a frame's
   worth, for a few frames on; and how far a word put it from where it was
   drawn, taken up over the next frames instead of a jump. */
static Vec3 other_turn_fwd[SESSION_PLAYERS], other_turn_up[SESSION_PLAYERS], other_was_fwd[SESSION_PLAYERS], other_was_up[SESSION_PLAYERS];
static Vec3 other_err[SESSION_PLAYERS];
static int  other_turn_frames[SESSION_PLAYERS];
static char vote_question[96];

static void mirrors(int on);
static void join_fail(const char* why) {
    if (join_state == ONLINE_PLAYING) mirrors(0);
    snprintf(join_error, sizeof(join_error), "%s", why);
    join_state = ONLINE_FAILED;
    SDL_Log("online: %s", why);
}

int online_join(const char* host, int port, const char* code, int slot) {
    memset(&my_hello, 0, sizeof(my_hello));
    if (!save_read_character(slot, &my_hello.player, &my_hello.ships, &my_hello.quick)) {
        join_fail("That save slot won't read.");
        return 0;
    }
    if (!net_init()) { join_fail("The network won't start."); return 0; }
    make_masks();
    memcpy(my_hello.magic, "KBONLINE", 8);
    my_hello.proto = PROTO;
    my_hello.build = build_print();
    snprintf(my_hello.code, sizeof(my_hello.code), "%s", code);
    line = net_connect(host, port);
    if (!line) { join_fail("Couldn't find that host."); return 0; }
    my_slot = slot;
    my_seat = -1;
    have_world = 0;
    join_state = ONLINE_CONNECTING;
    join_started = SDL_GetTicks();
    memset(others, 0, sizeof(others));
    memset(other_here, 0, sizeof(other_here));
    joined_ride = -1;
    SDL_Log("online: joining %s port %d", host, port);
    return 1;
}

int online_join_state(void) { return join_state; }
const char* online_join_error(void) { return join_error; }
int online_guest(void) { return join_state == ONLINE_PLAYING; }
int online_guest_slot(void) { return my_slot; }

const World* online_join_world(int* seat) { *seat = my_seat; return have_world ? &host_world : NULL; }
void online_join_character(PlayerRecord* player, FleetRecord* ships, QuickRecord* quick) {
    *player = my_hello.player;
    *ships = my_hello.ships;
    *quick = my_hello.quick;
}

// Playing as a guest: fights, people, the floors below and the field in space are the host's.
static void mirrors(int on) {
    combat_set_mirror(on);
    people_set_remote(on);
    deep_set_mirror(on);
    space_mode_set_mirror(on);
    for (int r = 0; r < REGIONS; r++) {
        free(shadow[r]); shadow[r] = NULL;
        free(pending[r]); pending[r] = NULL;
        Region rg;
        if (!on || !region_get(r, &rg)) continue;
        pending[r] = calloc(chunk_count(&rg), sizeof(uint32_t));
        // As loaded, it is the host's: anything different from this later is this player's doing.
        if (rg.from_guest && (shadow[r] = malloc(rg.size)) != NULL) memcpy(shadow[r], rg.base, rg.size);
    }
    memset(deep_buf, 0, sizeof(deep_buf));
    my_seq = 0;
    have_host_skill = was_fighting = 0;
    char_ever = 0;
    my_ship = NULL;
    memset(other_ship_on, 0, sizeof(other_ship_on));
    memset(other_flying, 0, sizeof(other_flying));
    memset(other_ship_dead, 0, sizeof(other_ship_dead));
    for (int s = 0; s < SESSION_PLAYERS; s++) other_sat_map[s] = -1;
    my_crew = (OnlineCrewSelf){ .pilot = -1 };
    host_chair = -1;
    host_driven = 0;
    vote_question[0] = 0;
}

void online_join_playing(void) {
    if (join_state != ONLINE_READY) return;
    join_state = ONLINE_PLAYING;
    mirrors(1);
}

// Their seat on the host, as a session here: the ones after this player's own.
static int local_of(int seat) { return seat < my_seat ? seat + 1 : seat; }
// ...and back: this game's session `s` as the host numbers its seat.
static int seat_of_local(int s) {
    if (s == 0) return my_seat;
    return s <= my_seat ? s - 1 : s;
}

// The host's changed chunks, into ours: not those we have changed since it last heard from us.
static void apply_chunks(const uint8_t* data, size_t len) {
    ChunksHead h;
    memcpy(&h, data, sizeof(h));
    Region r;
    if (h.region >= REGIONS || !region_get(h.region, &r) || !pending[h.region]) return;
    if (len != sizeof(h) + (size_t)h.count * (sizeof(ChunkEntry) + CHUNK)) return;
    unsigned char* was = NULL;
    if (h.region == R_DROPS && (was = malloc(r.size)) != NULL) memcpy(was, r.base, r.size);
    const uint8_t* at = data + sizeof(h);
    for (uint32_t k = 0; k < h.count; k++, at += sizeof(ChunkEntry) + CHUNK) {
        ChunkEntry e;
        memcpy(&e, at, sizeof(e));
        if (e.index >= chunk_count(&r)) continue;
        if ((int32_t)(pending[h.region][e.index] - h.seq) > 0) continue;   // ours is newer: it will come back
        size_t off = (size_t)e.index * CHUNK, n = chunk_len(&r, e.index);
        const unsigned char* mask = h.region == R_WORLD ? world_mask : NULL;
        for (size_t i = 0; i < n; i++)
            if (!mask || mask[off + i]) {
                r.base[off + i] = at[sizeof(e) + i];
                if (shadow[h.region]) shadow[h.region][off + i] = at[sizeof(e) + i];
            }
    }
    if (was) { loot_keep_own(was); free(was); }
    if (h.region == R_DEEP) deep_mirror_take(deep_buf);
}

/* ---- versus, as a guest ---- */

static VersusMsg guest_vs;              // the match as the host last said
static int    vs_start, vs_end, vs_place;   // to do (online_guest_versus_event)
static float  vs_x, vs_y, vs_angle;
static uint8_t vs_round_pending, vs_round_taken;
static uint32_t space_echo;             // the last space word's stamp, and when it came
static Uint32 space_echo_at;

static void take_versus(const VersusMsg* m) {
    int was_on = guest_vs.on && (guest_vs.who[0] == my_seat || guest_vs.who[1] == my_seat);
    guest_vs = *m;
    int on = m->on && (m->who[0] == my_seat || m->who[1] == my_seat);
    if (on && !was_on) { vs_start = 1; vs_end = 0; }
    if (!on && was_on) { vs_end = 1; vs_start = vs_place = 0; }
    if (on && m->place) { vs_place = 1; vs_x = m->x; vs_y = m->y; vs_angle = m->angle; vs_round_pending = m->round; }
}

static void apply_space(const uint8_t* data, size_t len) {
    SpaceHead h;
    memcpy(&h, data, sizeof(h));
    SpaceTables t;
    space_mode_tables(&t);
    size_t need = sizeof(h) + h.ships * sizeof(ShipEntry) +
                  h.enemies * (sizeof(IndexEntry) + sizeof(Enemy)) + h.npcs * (sizeof(IndexEntry) + sizeof(NpcMiner)) +
                  h.frags * (sizeof(IndexEntry) + sizeof(Fragment)) + h.shots * (sizeof(IndexEntry) + sizeof(Projectile));
    if (len != need) return;
    if (h.destroyed && my_ship && !my_ship->destroyed) my_ship->destroyed = 1;
    host_chair = h.chair;
    host_driven = h.driven;
    host_drive = h.drive;
    space_echo = h.stamp;
    space_echo_at = SDL_GetTicks();
    size_t at = sizeof(h);
    int seen[SESSION_PLAYERS] = { 0 };
    for (int k = 0; k < h.ships; k++, at += sizeof(ShipEntry)) {
        ShipEntry e;
        memcpy(&e, data + at, sizeof(e));
        if (e.seat >= SESSION_PLAYERS || e.seat == my_seat) continue;
        {
            int s = e.seat;
            Uint32 gap = SDL_GetTicks() - other_ship_seen[s];
            PlayerShip* o = &other_ship[s];
            Vec3 drawn = v3(o->x, o->y, o->z), now = v3(e.ship.x, e.ship.y, e.ship.z);
            int carry = other_ship_on[s] && !o->destroyed && !e.ship.destroyed && gap < 250 && v3len(v3sub(drawn, now)) < 400.0f;
            other_err[s] = carry ? v3sub(drawn, now) : v3(0.0f, 0.0f, 0.0f);
            if (carry && gap >= 8) {
                float per = (1000.0f / 60.0f) / (float)gap;   // a frame's share of the turn since the last word
                other_turn_fwd[s] = v3scale(v3sub(e.ship.fwd, other_was_fwd[s]), per);
                other_turn_up[s] = v3scale(v3sub(e.ship.up, other_was_up[s]), per);
                other_turn_frames[s] = 6;   // no word for 100 ms: it stops turning, not spins on
            } else {
                other_turn_frames[s] = 0;
            }
            other_was_fwd[s] = e.ship.fwd;
            other_was_up[s] = e.ship.up;
        }
        other_ship[e.seat] = e.ship;
        other_ship[e.seat].x += other_err[e.seat].x;
        other_ship[e.seat].y += other_err[e.seat].y;
        other_ship[e.seat].z += other_err[e.seat].z;
        other_ship_look[e.seat] = e.look;
        other_ship_on[e.seat] = 1;
        other_ship_dead[e.seat] = e.ship.destroyed;
        other_ship_seen[e.seat] = SDL_GetTicks();
        seen[e.seat] = 1;
    }
    for (int s = 0; s < SESSION_PLAYERS; s++) if (!seen[s]) other_ship_on[s] = 0;
    // A hostile gone since the last word: it went up.
    static Enemy keep[64];
    int ne = t.enemy_count < 64 ? t.enemy_count : 64;
    for (int i = 0; i < ne; i++) keep[i] = t.enemies[i];
    #define TAKE(table, count, type, n) do { \
        for (int i = 0; i < (count); i++) (table)[i].alive = 0; \
        for (int k = 0; k < (n); k++) { \
            IndexEntry e; \
            memcpy(&e, data + at, sizeof(e)); \
            if (e.index < (count)) memcpy(&(table)[e.index], data + at + sizeof(e), sizeof(type)); \
            at += sizeof(e) + sizeof(type); \
        } \
    } while (0)
    TAKE(t.enemies, t.enemy_count, Enemy, h.enemies);
    for (int i = 0; i < ne; i++)
        if (keep[i].alive && !t.enemies[i].alive) vfx_blast(VFX_SPACE, keep[i].x, keep[i].y, 0.0f, 0.0f, 1.0f);
    TAKE(t.npcs, t.npc_count, NpcMiner, h.npcs);
    TAKE(t.frags, t.frag_count, Fragment, h.frags);
    TAKE(t.shots, t.shot_count, Projectile, h.shots);
    #undef TAKE
}

static void apply_rocks(const uint8_t* data, size_t len) {
    uint32_t n;
    memcpy(&n, data, sizeof(n));
    if (len != sizeof(n) + (size_t)n * (sizeof(IndexEntry) + sizeof(Asteroid))) return;
    SpaceTables t;
    space_mode_tables(&t);
    size_t at = sizeof(n);
    for (uint32_t k = 0; k < n; k++, at += sizeof(IndexEntry) + sizeof(Asteroid)) {
        IndexEntry e;
        memcpy(&e, data + at, sizeof(e));
        if (e.index >= t.rock_count) continue;
        Asteroid a;
        memcpy(&a, data + at + sizeof(e), sizeof(a));
        // Broken up since: a puff where it was.
        if (t.rocks[e.index].alive && !a.alive && t.rocks[e.index].hits_taken + 1 >= t.rocks[e.index].hits_required)
            vfx_blast(VFX_SPACE, t.rocks[e.index].x, t.rocks[e.index].y, 0.0f, 0.0f, 0.5f);
        t.rocks[e.index] = a;
    }
}

void online_guest_frame(void) {
    if (!line || join_state == ONLINE_OFF || join_state == ONLINE_FAILED) return;
    net_pump(line);
    if (net_failed(line)) {
        // Turned away, and the line closed straight after: why, if it came.
        uint8_t type;
        const uint8_t* data;
        size_t len;
        while (net_next(line, &type, &data, &len)) {
            if (type != MSG_REFUSE) continue;
            char why[100];
            snprintf(why, sizeof(why), "%.*s", (int)(len < 99 ? len : 99), (const char*)data);
            join_fail(why);
            return;
        }
        join_fail(join_state == ONLINE_CONNECTING ? "Couldn't reach the host." : "Lost the host.");
        return;
    }
    if (join_state == ONLINE_CONNECTING) {
        if (!net_connected(line)) {
            if (SDL_GetTicks() - join_started > 10000) join_fail("Couldn't reach the host.");
            return;
        }
        net_send(line, MSG_HELLO, &my_hello, sizeof(my_hello));
        join_state = ONLINE_WAITING;
    }
    uint8_t type;
    const uint8_t* data;
    size_t len;
    while (join_state != ONLINE_FAILED && net_next(line, &type, &data, &len)) {
        int playing = join_state == ONLINE_PLAYING;
        if (type == MSG_REFUSE) {
            char why[100];
            snprintf(why, sizeof(why), "%.*s", (int)(len < 99 ? len : 99), (const char*)data);
            join_fail(why);
        } else if (type == MSG_WELCOME && len == sizeof(Welcome)) {
            Welcome w;
            memcpy(&w, data, sizeof(w));
            if (w.seat >= 1 && w.seat < SESSION_PLAYERS) my_seat = w.seat;
            joined_ride = w.ride > 0 && w.ride <= SESSION_PLAYERS ? w.ride - 1 : -1;
        } else if (type == MSG_WORLD && len == sizeof(World) && my_seat > 0) {
            memcpy(&host_world, data, sizeof(World));
            have_world = 1;
            join_state = ONLINE_READY;
        } else if (type == MSG_SNAP && playing && len >= sizeof(SnapHead)) {
            SnapHead h;
            memcpy(&h, data, sizeof(h));
            if (len != sizeof(SnapHead) + (size_t)h.count * sizeof(SnapEntry) || h.count > SESSION_PLAYERS) continue;
            world.time.minutes = h.minutes;   // the host's clock is the clock
            int seen[SESSION_PLAYERS] = { 0 };
            for (int k = 0; k < h.count; k++) {
                SnapEntry e;
                memcpy(&e, data + sizeof(SnapHead) + (size_t)k * sizeof(SnapEntry), sizeof(e));
                if (e.seat >= SESSION_PLAYERS || e.seat == my_seat) continue;
                if (e.a.map < 0 || e.a.map >= STATION_MAP_COUNT) continue;
                if (e.a.map >= STATION_MAP_SHIP) {   // inside someone's ship: theirs, in this game's numbers
                    int whose = e.a.map - STATION_MAP_SHIP;
                    e.a.map = (int16_t)(STATION_MAP_SHIP + (whose == my_seat ? 0 : local_of(whose)));
                }
                track_add(&others[e.seat], h.stamp, &e.a);
                other_flying[e.seat] = e.a.flying;
                other_sat_map[e.seat] = e.sat_map >= STATION_MAP_SHIP && e.sat_map < STATION_MAP_COUNT ? e.sat_map : -1;
                if (other_sat_map[e.seat] >= 0) {
                    int whose = other_sat_map[e.seat] - STATION_MAP_SHIP;
                    other_sat_map[e.seat] = STATION_MAP_SHIP + (whose == my_seat ? 0 : local_of(whose));
                }
                other_sat_chair[e.seat] = e.sat_chair;
                other_look[e.seat] = e.look;
                memcpy(other_name[e.seat], e.name, sizeof(e.name));
                other_name[e.seat][sizeof(e.name) - 1] = 0;
                seen[e.seat] = 1;
            }
            for (int s = 0; s < SESSION_PLAYERS; s++) {
                if (s == my_seat) continue;
                if (other_here[s] != seen[s]) {
                    other_here[s] = seen[s];
                    session_set_present(local_of(s), seen[s]);
                    if (!seen[s]) { track_reset(&others[s]); station_mode_puppet(local_of(s), 0, 0, 0, 0, 0, 0); }
                }
            }
        } else if (type == MSG_FIGHTS && playing && len >= sizeof(FightsHead)) {
            FightsHead h;
            memcpy(&h, data, sizeof(h));
            size_t fs = combat_fight_size(), at = sizeof(h);
            int n = 0;
            for (int k = 0; k < 8; k++) n += (h.mask >> k) & 1;
            if (len != sizeof(h) + (size_t)n * fs) continue;
            int session_of[SESSION_PLAYERS];
            for (int seat = 0; seat < SESSION_PLAYERS; seat++) session_of[seat] = seat == my_seat ? 0 : local_of(seat);
            for (int k = 0; k < SESSION_PLAYERS; k++) {
                if (!((h.mask >> k) & 1)) { combat_mirror_drop(k); continue; }
                // Theirs if they are in it, and not out of it already.
                const unsigned char* f = data + at;
                int mine = combat_blob_holds(f, my_seat);
                combat_mirror_take(k, f, session_of, mine, h.result, h.credits);
                at += fs;
                if (mine) {
                    memcpy(host_skill, h.skill, sizeof(host_skill));
                    memcpy(host_skill_uses, h.skill_uses, sizeof(host_skill_uses));
                    have_host_skill = 1;
                }
            }
        } else if (type == MSG_CHUNKS && playing && len >= sizeof(ChunksHead)) {
            apply_chunks(data, len);
        } else if (type == MSG_PEOPLE && playing && len >= 4) {
            uint32_t n;
            memcpy(&n, data, 4);
            if (n > PEOPLE_MAX || len != 4 + n * sizeof(PeopleAt)) continue;
            for (uint32_t k = 0; k < n; k++) {
                PeopleAt p;
                memcpy(&p, data + 4 + k * sizeof(p), sizeof(p));
                people_remote_spot(p.index, p.x, p.y, p.facing, p.moving);
            }
        } else if (type == MSG_SPACE && playing && len >= sizeof(SpaceHead)) {
            if (my_ship || my_crew.pilot >= 0) apply_space(data, len);
        } else if (type == MSG_ROCKS && playing && len >= sizeof(uint32_t)) {
            if (my_ship || my_crew.pilot >= 0) apply_rocks(data, len);
        } else if (type == MSG_CREW && playing && len == sizeof(CrewMsg)) {
            // Someone's ships: to see at their pads and board, as they have them.
            static CrewMsg c;
            memcpy(&c, data, sizeof(c));
            if (c.seat >= SESSION_PLAYERS || c.seat == my_seat) continue;
            int who = local_of(c.seat);
            *(FleetRecord*)session_var_for(who, &world.ships) = c.ships;
            *(ShipDecorRecord*)session_var_for(who, &world.ship_decor) = c.decor;
            if (c.station >= 0 && c.station < GEO_STATION_COUNT) *(int*)session_var_for(who, &world.player.station) = c.station;
        } else if (type == MSG_CHAR_DOWN && playing && len == sizeof(CharMsg)) {
            // Flying, what the host has of you: your pay, your hold, your hull.
            if (!my_ship) continue;
            CharMsg c;
            memcpy(&c, data, sizeof(c));
            int station = world.player.station;
            world.player = c.player;
            world.player.station = station;   // where you dock is yours to say
            world.ships = c.ships;
            world.quick = c.quick;
            if (c.ships.active >= 0 && c.ships.active < FLEET_MAX) world.ship_decor.broken[c.ships.active] = c.wear;
        } else if (type == MSG_VERSUS && playing && len == sizeof(VersusMsg)) {
            VersusMsg m;
            memcpy(&m, data, sizeof(m));
            take_versus(&m);
        } else if (type == MSG_VOTE_ASK && playing) {
            snprintf(vote_question, sizeof(vote_question), "%.*s", (int)(len < 95 ? len : 95), (const char*)data);
        } else if (type == MSG_VOTE_RESULT && playing && len == 1) {
            station_mode_vote_result(data[0] ? 1 : -1);
        } else if (type == MSG_NOTICE && playing) {
            char text[160];
            snprintf(text, sizeof(text), "%.*s", (int)(len < 159 ? len : 159), (const char*)data);
            station_mode_notice(text);
        } else if (type == MSG_BYE) {
            join_fail("The host closed the game.");
        }
    }
    if (join_state == ONLINE_PLAYING && SDL_GetTicks() - last_avatar >= AVATAR_EVERY_MS) {
        last_avatar = SDL_GetTicks();
        AvatarMsg m;
        memset(&m, 0, sizeof(m));
        int was = session_current(), map, facing, moving;
        session_use(0);
        m.a.deck = (uint8_t)station_mode_avatar(&map, &m.a.x, &m.a.y, &facing, &moving);
        // A ship's inside goes by whose it is: on the wire, the host's seat numbers.
        if (map >= STATION_MAP_SHIP) map = STATION_MAP_SHIP + seat_of_local(map - STATION_MAP_SHIP);
        m.a.map = (int16_t)map;
        m.a.facing = (uint8_t)facing;
        m.a.moving = (uint8_t)moving;
        m.a.flying = my_ship != NULL;
        if (my_ship) m.a.deck = 0;
        m.stamp = SDL_GetTicks();
        m.aim = combat_player_aim_angle();
        m.aiming = (uint8_t)(combat_active() && combat_fighter(0) && combat_fighter(0)->aiming);
        m.free = (uint8_t)station_mode_free_to_fight();
        combat_get_pools(&m.fatigue, &m.psi);
        session_use(was);
        if (net_pending(line) < 64 * 1024) net_send(line, MSG_AVATAR, &m, sizeof(m));
        if (my_ship && net_pending(line) < 128 * 1024) {
            const InputState* in = my_controls ? my_controls : input_get_for(0);
            FlightMsg f;
            memset(&f, 0, sizeof(f));
            f.stamp = m.stamp;
            f.ship = *my_ship;
            f.pitch = in->pitch; f.yaw = in->yaw; f.roll = in->roll; f.lift = in->lift;
            f.fly_forward = in->fly_forward; f.throttle = in->throttle; f.fly_strafe = in->fly_strafe;
            f.look_dx = in->look_dx; f.look_dy = in->look_dy;
            f.boost = in->boost; f.brake = in->brake;
            f.target = pressed_target || in->target;
            for (int k = 0; k < HARDPOINT_MAX; k++) f.hardpoint[k] = in->hardpoint[k];
            for (int k = 0; k < 4; k++) f.ability[k] = pressed_ability[k] || in->ability[k];
            pressed_target = 0;
            memset(pressed_ability, 0, sizeof(pressed_ability));
            f.echo = space_echo;
            f.held = (uint16_t)(space_echo ? SDL_min(SDL_GetTicks() - space_echo_at, 60000u) : 0);
            f.round = vs_round_taken;
            net_send(line, MSG_FLIGHT, &f, sizeof(f));
        }
        net_pump(line);
    }
    // Where you are in a ship (yours, or someone's), about 30 a second; and once more when you're out of it.
    if (join_state == ONLINE_PLAYING && SDL_GetTicks() - last_ride >= 33) {
        static int was_in = 0;
        int in = my_crew.pilot >= 0 || my_crew.own_seat || my_crew.aboard;
        if (in || was_in) {
            last_ride = SDL_GetTicks();
            RideMsg r;
            memset(&r, 0, sizeof(r));
            r.pilot = (uint8_t)(my_crew.pilot >= 0 ? seat_of_local(my_crew.pilot) : 255);
            r.aboard = (uint8_t)my_crew.aboard;
            r.driving = (uint8_t)my_crew.driving;
            r.own_seat = (uint8_t)my_crew.own_seat;
            hands_from(&r.hands, my_crew.driving ? &my_crew.hands : NULL);
            r.turret_dir[0] = my_crew.turret_dir.x; r.turret_dir[1] = my_crew.turret_dir.y; r.turret_dir[2] = my_crew.turret_dir.z;
            r.turret_fire = (uint8_t)my_crew.turret_fire;
            if (net_pending(line) < 128 * 1024) net_send(line, MSG_RIDE, &r, sizeof(r));
        }
        was_in = in;
    }
}

void online_guest_set_crew(const OnlineCrewSelf* c) {
    my_crew = *c;
    if (join_state != ONLINE_PLAYING) return;
    // A press between sends kept for the next, as for your own flight.
    if (c->driving) {
        if (c->hands.target) pressed_target = 1;
    }
}

int online_local_of_seat(int seat) {
    if (join_state != ONLINE_PLAYING || my_seat <= 0 || seat < 0 || seat >= SESSION_PLAYERS) return seat;
    return seat == my_seat ? 0 : local_of(seat);
}

/* The number a player goes by, the same in every game: the host's seats
   in order, counting only those filled (the host is player 1, whoever
   else is in 2, and so on: no gaps for empty seats). */
int online_player_number(int who) {
    int guest = join_state == ONLINE_PLAYING && my_seat > 0;
    int seat = guest && who >= 0 && who < SESSION_PLAYERS ? seat_of_local(who) : who;
    int n = 1;
    for (int s = 0; s < seat && s < SESSION_PLAYERS; s++)
        if (session_present(guest ? (s == my_seat ? 0 : local_of(s)) : s)) n++;
    return n;
}

int online_guest_chair(void) { return join_state == ONLINE_PLAYING ? host_chair : -1; }

int online_guest_driven(InputState* hands) {
    if (join_state != ONLINE_PLAYING || !host_driven || !my_ship) return 0;
    hands_to(hands, &host_drive);
    return 1;
}

int online_guest_take_joined_ride(void) {
    if (joined_ride < 0 || joined_ride == my_seat) return -1;
    int who = local_of(joined_ride);
    if (!online_guest_other_flying(who, NULL, NULL)) return -1;   // not heard of them out there yet
    joined_ride = -1;
    return who;
}

int online_guest_other_flying(int who, PlayerShip* ship, int* look) {
    if (join_state != ONLINE_PLAYING || who <= 0) return 0;
    int s = seat_of_local(who);
    if (s < 0 || s >= SESSION_PLAYERS || !other_here[s]) return 0;
    if (ship && other_ship_on[s]) *ship = other_ship[s];
    if (look) *look = other_ship_look[s];
    // Out, as their snaps say; or their ship still in the last space word (the snaps lag a little).
    return other_flying[s] || (other_ship_on[s] && SDL_GetTicks() - other_ship_seen[s] < 400);
}

int online_guest_other_wrecked(int who) {
    if (join_state != ONLINE_PLAYING || who <= 0) return 0;
    int s = seat_of_local(who);
    return s >= 0 && s < SESSION_PLAYERS && other_ship_dead[s];
}

int online_guest_other_map(int who) {
    if (join_state != ONLINE_PLAYING || who <= 0) return -1;
    int s = seat_of_local(who);
    Avatar a;
    if (s < 0 || s >= SESSION_PLAYERS || !other_here[s] || !track_now(&others[s], &a)) return -1;
    return a.map;
}

int online_guest_other_seated(int who, int* chair) {
    *chair = -1;
    if (join_state != ONLINE_PLAYING || who <= 0) return -1;
    int s = seat_of_local(who);
    if (s < 0 || s >= SESSION_PLAYERS || !other_here[s]) return -1;
    *chair = other_sat_chair[s];
    return other_sat_map[s];
}

void online_guest_set_ship(PlayerShip* ship, const InputState* controls) {
    if (join_state != ONLINE_PLAYING) { my_ship = NULL; my_controls = NULL; return; }
    if (ship && !my_ship) { pressed_target = 0; memset(pressed_ability, 0, sizeof(pressed_ability)); }
    my_ship = ship;
    my_controls = ship ? controls : NULL;
    if (!my_ship || (my_controls && !host_driven)) return;
    // A press between sends is kept for the next.
    const InputState* in = input_get_for(0);
    if (in->target) pressed_target = 1;
    for (int k = 0; k < 4; k++) if (in->ability[k]) pressed_ability[k] = 1;
}

/* ---- versus, as a guest (the rest) ---- */

int online_guest_versus(OnlineVersus* out) {
    memset(out, 0, sizeof(*out));
    if (join_state != ONLINE_PLAYING || !guest_vs.on) return 0;
    out->on = 1;
    int me = guest_vs.who[1] == my_seat;
    out->mine = guest_vs.who[0] == my_seat || guest_vs.who[1] == my_seat;
    out->me_score = guest_vs.score[me];
    out->them_score = guest_vs.score[1 - me];
    out->winner = guest_vs.winner < 0 ? -1 : out->mine ? (guest_vs.winner == me ? 0 : 1) : 2;
    out->winner_seat = guest_vs.winner < 0 ? -1 : local_of(guest_vs.who[guest_vs.winner]);
    out->foe = out->mine ? local_of(guest_vs.who[1 - me]) : -1;
    return 1;
}

int online_guest_versus_event(float* x, float* y, float* angle) {
    if (vs_end) { vs_end = 0; return VERSUS_EVENT_END; }
    if (vs_start) { vs_start = 0; return VERSUS_EVENT_START; }
    if (vs_place) {
        vs_place = 0;
        *x = vs_x; *y = vs_y; *angle = vs_angle;
        vs_round_taken = vs_round_pending;   // the flight says so from now on
        return VERSUS_EVENT_PLACE;
    }
    return VERSUS_EVENT_NONE;
}

void online_guest_forfeit(void) {
    if (line && join_state == ONLINE_PLAYING) net_send(line, MSG_FORFEIT, NULL, 0);
}

void online_guest_repair(int whose, int spot) {
    if (!line || join_state != ONLINE_PLAYING) return;
    uint8_t b[2] = { (uint8_t)(whose <= 0 ? my_seat : seat_of_local(whose)), (uint8_t)spot };
    net_send(line, MSG_REPAIR, b, 2);
}

int online_guest_flying(void) { return join_state == ONLINE_PLAYING && my_ship != NULL; }

// Flying as a guest: the others' ships drift on between words, and the field with them.
void online_guest_space(PlayerShip* mine, int riding) {
    if (join_state != ONLINE_PLAYING) return;
    PlayerShip* ships[SESSION_PLAYERS];
    int looks[SESSION_PLAYERS], who[SESSION_PLAYERS], n = 0;
    for (int s = 0; s < SESSION_PLAYERS; s++) {
        if (!other_ship_on[s] || s == my_seat) continue;
        PlayerShip* o = &other_ship[s];
        // On as it was going, the last word's miss taken up a little a frame.
        Vec3 take = v3scale(other_err[s], 0.2f);
        other_err[s] = v3sub(other_err[s], take);
        o->x += o->vx - take.x; o->y += o->vy - take.y; o->z += o->vz - take.z;
        if (other_turn_frames[s] > 0 && !o->destroyed) {
            other_turn_frames[s]--;
            Vec3 f = v3norm(v3add(o->fwd, other_turn_fwd[s]));
            Vec3 u = v3add(o->up, other_turn_up[s]);
            u = v3norm(v3sub(u, v3scale(f, v3dot(u, f))));
            if (v3len(f) > 0.5f && v3len(u) > 0.5f) { o->fwd = f; o->up = u; o->angle = atan2f(f.y, f.x); }
        }
        if (local_of(s) == riding) continue;   // the one you're aboard is `mine`
        ships[n] = o; looks[n] = other_ship_look[s]; who[n] = local_of(s); n++;
    }
    space_mode_mirror_tick(mine, ships, looks, who, n);
}

const char* online_guest_vote_question(void) {
    return join_state == ONLINE_PLAYING && vote_question[0] ? vote_question : NULL;
}

void online_guest_vote_answer(int yes) {
    if (!line || !vote_question[0]) return;
    uint8_t a = (uint8_t)(yes != 0);
    net_send(line, MSG_VOTE_ANSWER, &a, 1);
    vote_question[0] = 0;
}

void online_guest_vote_answer_ship(int slot) {
    if (!line || !vote_question[0]) return;
    uint8_t a = (uint8_t)(slot >= 0 && slot < FLEET_MAX ? 2 + slot : 1);
    net_send(line, MSG_VOTE_ANSWER, &a, 1);
    vote_question[0] = 0;
}
int online_guest_vote_is_versus(void) {
    return online_guest_vote_question() && strstr(vote_question, VERSUS_QUESTION_MARK) != NULL;
}

void online_guest_vote_start(int kind, int minutes, const char* what) {
    if (!line || join_state != ONLINE_PLAYING) return;
    VoteStart v;
    memset(&v, 0, sizeof(v));
    v.kind = kind;
    v.minutes = minutes;
    snprintf(v.what, sizeof(v.what), "%s", what);
    net_send(line, MSG_VOTE_START, &v, sizeof(v));
}

void online_guest_apply(void) {
    if (join_state != ONLINE_PLAYING) return;
    Uint32 now = SDL_GetTicks();
    float dt = last_apply ? (now - last_apply) / 1000.0f : 0.0f;
    if (dt > 0.1f) dt = 0.1f;
    last_apply = now;
    people_remote_smooth(dt);
    combat_mirror_smooth(dt);
    for (int s = 0; s < SESSION_PLAYERS; s++) {
        if (s == my_seat || !other_here[s]) continue;
        Avatar a;
        if (!track_now(&others[s], &a)) continue;
        int who = local_of(s);
        puppet_from(who, &a);
        *(Appearance*)session_var_for(who, &world.player.look) = other_look[s];
        memcpy(session_var_for(who, world.player.name), other_name[s], sizeof(other_name[s]));
    }
    // A fight of yours over: what you learned in it, as the host had it.
    int fighting = combat_active();
    if (was_fighting && !fighting && have_host_skill) {
        for (int k = 0; k < SKILL_COUNT; k++) {
            if (host_skill[k] > world.player.skill[k] ||
                (host_skill[k] == world.player.skill[k] && host_skill_uses[k] > world.player.skill_uses[k])) {
                world.player.skill[k] = host_skill[k];
                world.player.skill_uses[k] = host_skill_uses[k];
            }
        }
        have_host_skill = 0;
        last_char = 0;   // and the character goes back to the host straight away
    }
    was_fighting = fighting;
}

/* After this frame's update, as a guest: what you did in a fight, what you
   need of the floors below, what you changed of the world, and your
   character when it changes (not in a fight or flying: the host has it then). */
void online_guest_send(void) {
    if (join_state != ONLINE_PLAYING || !line) return;
    int was = session_current();
    session_use(0);
    CombatRequest q;
    while (combat_take_request(&q)) net_send(line, MSG_ASK, &q, sizeof(q));
    int a, b, k = deep_take_ask(&a, &b);
    if (k) {
        DeepAsk d = { .kind = (uint8_t)k, .a = a, .b = b };
        net_send(line, MSG_DEEP_ASK, &d, sizeof(d));
    }
    for (int r = 0; r < REGIONS; r++) {
        Region rg;
        if (!shadow[r] || !pending[r] || !region_get(r, &rg) || !rg.from_guest) continue;
        const unsigned char* mask = r == R_WORLD ? guest_mask : NULL;
        uint32_t seq = my_seq + 1;
        int any = 0;
        for (size_t c = 0; c < chunk_count(&rg); c++)
            if (chunk_differs(rg.base, shadow[r], c * CHUNK, chunk_len(&rg, c), mask)) { pending[r][c] = seq; any = 1; }
        if (!any) continue;
        my_seq = seq;
        send_chunks(line, r, &rg, shadow[r], mask, seq, 1);
    }
    Uint32 now = SDL_GetTicks();
    if (!combat_active() && !my_ship && now - last_char >= CHAR_EVERY_MS) {
        last_char = now;
        CharMsg c;
        memset(&c, 0, sizeof(c));
        c.player = world.player;
        c.ships = world.ships;
        c.quick = world.quick;
        c.decor = world.ship_decor;
        /* When it changes; and again now and then, as the host may have let one
           go by (it keeps its own while a fight of yours is still winding up). */
        if (!char_ever || memcmp(&c, &char_sent, sizeof(c)) != 0 || now - char_sent_at >= 1000) {
            net_send(line, MSG_CHAR, &c, sizeof(c));
            char_sent = c;
            char_sent_at = now;
            char_ever = 1;
        }
    }
    session_use(was);
    net_pump(line);
}

void online_guest_leave(void) {
    if (!line) return;
    net_send(line, MSG_BYE, NULL, 0);
    for (int k = 0; k < 20 && net_pending(line) > 0 && !net_failed(line); k++) { net_pump(line); SDL_Delay(5); }
    net_close(line);
    line = NULL;
    for (int s = 0; s < SESSION_PLAYERS; s++) if (s != my_seat && other_here[s]) session_set_present(local_of(s), 0);
    memset(other_here, 0, sizeof(other_here));
    if (join_state == ONLINE_PLAYING) mirrors(0);
    join_state = ONLINE_OFF;
}

void online_shutdown(void) {
    online_guest_leave();
    online_host_close();
    net_shutdown();
}
