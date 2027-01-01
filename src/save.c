#include "save.h"
#include "ship.h"
#include "world.h"
#include "gear.h"
#include "scrap.h"
#include "home.h"
#include <stddef.h>
#include <stdlib.h>
#include "clock.h"
#include "cave.h"
#include "session.h"

#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>

/* File layout: a magic tag, the record's version and size, a few facts for
   the start menu, then the record. The size check catches a layout change
   someone forgot to version. */
static const char SAVE_MAGIC[4] = { 'S', 'P', 'G', 'S' };

typedef struct {
    char     magic[4];
    unsigned version;
    unsigned size;
    char     name[24];
    int      day, station, credits;
} SaveHeader;

static int slot = 0;

static const char* slot_path(int s) {
    static char path[1024];
    char* dir = SDL_GetPrefPath("txmastin", "spacegame");
    snprintf(path, sizeof(path), "%sslot%d.sav", dir ? dir : "", s + 1);
    SDL_free(dir);
    return path;
}

void save_use_slot(int s) { if (s >= 0 && s < SAVE_SLOTS) slot = s; }
int  save_current_slot(void) { return slot; }
const char* save_path(void) { return slot_path(slot); }

static int read_header(int s, SaveHeader* h) {
    FILE* f = fopen(slot_path(s), "rb");
    if (!f) return 0;
    int ok = fread(h, sizeof(*h), 1, f) == 1 && memcmp(h->magic, SAVE_MAGIC, sizeof(SAVE_MAGIC)) == 0;
    fclose(f);
    if (ok) h->name[sizeof(h->name) - 1] = '\0';
    return ok;
}

static size_t v35_gap(void);   // below, with the reading
static int    old_version_of(unsigned version, unsigned size);

void save_list(SaveInfo out[SAVE_SLOTS]) {
    for (int s = 0; s < SAVE_SLOTS; s++) {
        SaveHeader h;
        memset(&out[s], 0, sizeof(out[s]));
        if (!read_header(s, &h)) continue;
        out[s].used = 1;
        out[s].compatible = old_version_of(h.version, h.size) != 0;
        snprintf(out[s].name, sizeof(out[s].name), "%s", h.name[0] ? h.name : "Nameless");
        out[s].day = h.day;
        out[s].station = h.station;
        out[s].credits = h.credits;
    }
}

int save_free_slot(void) {
    SaveInfo info[SAVE_SLOTS];
    save_list(info);
    for (int s = 0; s < SAVE_SLOTS; s++) if (!info[s].used) return s;
    return -1;
}

int save_delete(int s) {
    if (s < 0 || s >= SAVE_SLOTS) return 0;
    return remove(slot_path(s)) == 0;
}

/* Writes a whole world to slot `s`, beside the real file and swapped in, so
   a crash mid-write cannot leave a half-written save behind. */
/* The finished file over the old one. Windows' rename() will not replace a
   file that is there already, so every save after a slot's first failed
   there: MoveFileEx, told to replace it. (Declared here, not from
   windows.h, whose macros clash with names of ours.) */
#ifdef _WIN32
__declspec(dllimport) int __stdcall MoveFileExA(const char* from, const char* to, unsigned long flags);
static int replace_file(const char* from, const char* to) {
    return MoveFileExA(from, to, 0x1 /* MOVEFILE_REPLACE_EXISTING */ | 0x8 /* MOVEFILE_WRITE_THROUGH */) ? 0 : -1;
}
#else
static int replace_file(const char* from, const char* to) { return rename(from, to); }
#endif

static int write_slot(int s, const SaveHeader* header, const World* w) {
    char path[1024], tmp[1100];
    snprintf(path, sizeof(path), "%s", slot_path(s));
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);

    FILE* f = fopen(tmp, "wb");
    if (!f) {
        SDL_Log("save: cannot open %s for writing", tmp);
        return 0;
    }
    int ok = fwrite(header, sizeof(*header), 1, f) == 1 &&
             fwrite(w, sizeof(*w), 1, f) == 1;
    ok = (fclose(f) == 0) && ok;

    if (!ok || replace_file(tmp, path) != 0) {
        SDL_Log("save: failed writing %s", path);
        remove(tmp);
        return 0;
    }
    return 1;
}

// Each visitor's own slot, while they visit (player 1's is -1: theirs is `slot`).
static int guest_slot[SESSION_PLAYERS] = { -1, -1, -1, -1 };

/* Versus is played on a world made up for the match: nothing of it is kept. */
static int writing = 1;
void save_set_writing(int on) { writing = on; }

/* Online, as a guest: the world is the host's, so only your character goes
   back to your own slot (online_slot). -1: not a guest. */
static int online_slot = -1;
static int write_character(int to_slot, int who);
void save_set_online_guest(int s) { online_slot = s; }

static int held[SESSION_PLAYERS];
void save_hold(int who, int on) { if (who >= 0 && who < SESSION_PLAYERS) held[who] = on; }

int save_blocked(void) { return !writing ? SAVE_BLOCKED_MATCH : held[0] ? SAVE_BLOCKED_FLYING : SAVE_OK_NOW; }

int save_write(void) {
    if (!writing || held[0]) return 0;
    if (online_slot >= 0) return write_character(online_slot, 0);
    /* Player 1's world, whoever is playing this moment: their character and
       their cave, out of the sessions (session.h). */
    static World out;
    session_gather(0, &world, sizeof(world), &out);

    SaveHeader header;
    memset(&header, 0, sizeof(header));
    memcpy(header.magic, SAVE_MAGIC, sizeof(SAVE_MAGIC));
    header.version = WORLD_VERSION;
    header.size = (unsigned)sizeof(World);
    snprintf(header.name, sizeof(header.name), "%s", out.player.name);
    header.day = clock_day();
    // Off the stations, say so: an asteroid, or the hideout you landed at.
    header.station = !out.cave.inside     ? out.player.station
                   : out.cave.bounty_id   ? SAVE_AT_HIDEOUT : SAVE_AT_ASTEROID;
    header.credits = out.player.credits;

    int ok = write_slot(slot, &header, &out);
    ok = save_write_guest() && ok;
    return ok;
}

/* Version 35 ended the player record at its food; 36 added the bag block
   after it. The old record's size is where that block starts, rounded up as
   the compiler rounds the record. */
static size_t player_v35_size(void) {
    struct probe { char c; PlayerRecord p; };
    size_t align = offsetof(struct probe, p);
    size_t end = offsetof(PlayerRecord, gear_version);
    return (end + align - 1) / align * align;
}

// How much bigger the world got: 0 if it cannot be carried over cleanly.
static size_t v35_gap(void) {
    size_t gap = sizeof(PlayerRecord) - player_v35_size();
    return gap % 8 == 0 ? gap : 0;   // a multiple of 8 keeps everything after in place
}

/* Version 37 added the scrap piles at the very end of the world, so a
   version-36 world is the new one cut short where they begin (rounded as the
   compiler rounds the whole). */
static size_t v36_size(void) {
    struct probe { char c; World w; };
    size_t align = offsetof(struct probe, w);
    return (offsetof(World, scrap) + align - 1) / align * align;
}

// Version 39 added the quick slots after the homes, the same way.
static size_t v38_size(void) {
    struct probe { char c; World w; };
    size_t align = offsetof(struct probe, w);
    return (offsetof(World, quick) + align - 1) / align * align;
}

// Version 40 added the ships' furniture after the quick slots, the same way.
static size_t v39_size(void) {
    struct probe { char c; World w; };
    size_t align = offsetof(struct probe, w);
    return (offsetof(World, ship_decor) + align - 1) / align * align;
}

// Version 38 added the homes after them, the same way.
static size_t v37_size(void) {
    struct probe { char c; World w; };
    size_t align = offsetof(struct probe, w);
    return (offsetof(World, homes) + align - 1) / align * align;
}

/* Version 41 put the turret mounts at the end of the fleet record, in the
   middle of the world: everything older has a gap opened there. A multiple
   of 8, so all after it keeps its alignment. */
static size_t fleet_gap(void) { return sizeof(((FleetRecord*)0)->turret_gun); }
typedef char fleet_gap_fits[sizeof(((FleetRecord*)0)->turret_gun) % 8 == 0 ? 1 : -1];
static size_t fleet_cut(void) { return offsetof(World, ships) + offsetof(FleetRecord, turret_gun); }

/* Which version a save of this version and size can be read as: the version
   itself, or 0 if it can't be carried forward. */
static int old_version_of(unsigned version, unsigned size) {
    size_t g = fleet_gap();
    if (version == WORLD_VERSION) return size == sizeof(World) ? WORLD_VERSION : 0;
    if (version == 40) return size == sizeof(World) - g ? 40 : 0;
    if (version == 39) return size == v39_size() - g ? 39 : 0;
    if (version == 38) return size == v38_size() - g ? 38 : 0;
    if (version == 37) return size == v37_size() - g ? 37 : 0;
    if (version == 36) return size == v36_size() - g ? 36 : 0;
    if (version == 35) return v35_gap() && size == v36_size() - v35_gap() - g ? 35 : 0;
    return 0;
}

// Moves everything from `at` on along by `gap` bytes and empties what it leaves.
static void open_gap(unsigned char* buf, size_t* len, size_t at, size_t gap) {
    memmove(buf + at + gap, buf + at, *len - at);
    memset(buf + at, 0, gap);
    *len += gap;
}

/* Reads slot `s`'s whole world into `out`, carried forward from an older
   version where it can be; `from` says which it was. 0 if it would not read. */
static int read_slot(int s, World* out, int* from_out, SaveHeader* header_out) {
    const char* path = slot_path(s);
    FILE* f = fopen(path, "rb");
    if (!f) return 0;

    SaveHeader header;
    int ok = fread(&header, sizeof(header), 1, f) == 1 &&
             memcmp(header.magic, SAVE_MAGIC, sizeof(SAVE_MAGIC)) == 0;

    // Versions back to 35 are carried forward; anything older is retired.
    int from = ok ? old_version_of(header.version, header.size) : 0;
    if (ok && !from) {
        SDL_Log("save: %s is from another version of the game", path);
        ok = 0;
    }

    if (ok) {
        memset(out, 0, sizeof(*out));
        ok = fread(out, header.size, 1, f) == 1;
    }
    fclose(f);
    size_t len = header.size;
    if (ok && from == 35) {   // the bag's gap in the player record, its new fields empty
        open_gap((unsigned char*)out, &len, offsetof(World, player) + player_v35_size(), v35_gap());
        size_t at = offsetof(World, player) + offsetof(PlayerRecord, gear_version);
        memset((unsigned char*)out + at, 0, offsetof(World, player) + sizeof(PlayerRecord) - at);
        SDL_Log("save: carried a version-35 save forward");
    }
    if (ok && from < 41) open_gap((unsigned char*)out, &len, fleet_cut(), fleet_gap());   // no turret mounts yet
    // Older than the scrap piles: none yet (laid out below).
    if (ok && from < 37) memset(&out->scrap, 0, sizeof(out->scrap));
    // Older than the homes: everything after the scrap piles starts empty
    // (home_sync, below, hands over the starter quarters).
    if (ok && from < 38) {
        size_t end = offsetof(World, scrap) + sizeof(out->scrap);
        memset((unsigned char*)out + end, 0, sizeof(*out) - end);
    }
    // Older than the quick slots: none yet (filled in from what you know, quick.c).
    if (ok && from < 39) {
        size_t end = offsetof(World, homes) + sizeof(out->homes);
        memset((unsigned char*)out + end, 0, sizeof(*out) - end);
    }
    // Older than the ships' furniture: every ship as its yard made it.
    if (ok && from < 40) {
        size_t end = offsetof(World, quick) + sizeof(out->quick);
        memset((unsigned char*)out + end, 0, sizeof(*out) - end);
    }
    if (ok) { *from_out = from; if (header_out) *header_out = header; }
    return ok;
}

int save_load(void) {
    // Read into a scratch copy so a short file cannot leave `world` half-loaded.
    static World loaded;
    int from = WORLD_VERSION;
    if (!read_slot(slot, &loaded, &from, NULL)) return 0;
    world = loaded;
    ship_after_load();   // ships from before the flight computer get theirs
    gear_after_load(from);   // and gear from before the bag, its bag
    scrap_generate();   // which containers hold salvage, from where they stand now
    home_sync();        // your homes' furniture, over the maps
    return 1;
}

/* Player 2, visiting: their character comes out of their own slot into their
   session, and only it goes back. Where they were in their own world (their
   station, where they stood) is left as it was there, so going home puts
   them back where they left. */
int save_load_guest(int s, int who) {
    static World theirs;
    int from = WORLD_VERSION;
    if (who <= 0 || who >= SESSION_PLAYERS || s < 0 || s >= SAVE_SLOTS || s == slot) return 0;
    for (int w = 1; w < SESSION_PLAYERS; w++) if (w != who && guest_slot[w] == s) return 0;   // in use already
    if (!read_slot(s, &theirs, &from, NULL)) return 0;
    int was = session_current();
    session_use(who);
    world.player = theirs.player;
    world.ships = theirs.ships;
    world.quick = theirs.quick;
    world.ship_decor = theirs.ship_decor;
    world.cave.inside = 0;
    ship_after_load();
    gear_after_load(from);
    session_use(was);
    guest_slot[who] = s;
    return 1;
}

int save_write_guest(void) {
    int ok = 1;
    for (int w = 1; w < SESSION_PLAYERS; w++) if (guest_slot[w] >= 0) ok = save_write_guest_for(w) && ok;
    return ok;
}

int save_write_guest_for(int who) {
    if (!writing) return 0;
    if (who > 0 && who < SESSION_PLAYERS && held[who]) return 1;
    if (who <= 0 || who >= SESSION_PLAYERS || guest_slot[who] < 0) return 1;
    return write_character(guest_slot[who], who);
}

/* Player `who`'s character into slot `to_slot`, over what is there; the rest
   of that slot's world, and where they were in it, left alone. */
static int write_character(int to_slot, int who) {
    static World theirs;
    SaveHeader header;
    int from = WORLD_VERSION;
    if (!read_slot(to_slot, &theirs, &from, &header)) return 0;
    const PlayerRecord* p = session_var_for(who, &world.player);
    const FleetRecord* fleet = session_var_for(who, &world.ships);
    PlayerRecord home = theirs.player;
    theirs.player = *p;
    // Where they are at home stays as it was.
    theirs.player.station = home.station;
    theirs.player.visited = home.visited;
    theirs.player.foot_x = home.foot_x;
    theirs.player.foot_y = home.foot_y;
    theirs.player.foot_facing = home.foot_facing;
    theirs.player.foot_valid = home.foot_valid;
    theirs.ships = *fleet;
    theirs.quick = *(const QuickRecord*)session_var_for(who, &world.quick);
    theirs.ship_decor = *(const ShipDecorRecord*)session_var_for(who, &world.ship_decor);
    header.version = WORLD_VERSION;
    header.size = (unsigned)sizeof(World);
    snprintf(header.name, sizeof(header.name), "%s", theirs.player.name);
    header.credits = theirs.player.credits;
    return write_slot(to_slot, &header, &theirs);
}

int save_read_ship_decor(int s, ShipDecorRecord* out) {
    static World theirs;
    int from = WORLD_VERSION;
    if (s < 0 || s >= SAVE_SLOTS || !read_slot(s, &theirs, &from, NULL)) return 0;
    *out = theirs.ship_decor;
    return 1;
}

int save_read_character(int s, PlayerRecord* player, FleetRecord* ships, QuickRecord* quick) {
    static World theirs;
    int from = WORLD_VERSION;
    if (s < 0 || s >= SAVE_SLOTS || !read_slot(s, &theirs, &from, NULL)) return 0;
    *player = theirs.player;
    *ships = theirs.ships;
    *quick = theirs.quick;
    return from;
}

int save_load_world_from(const World* w) {
    world = *w;
    ship_after_load();
    gear_after_load(WORLD_VERSION);
    scrap_generate();
    home_sync();
    return 1;
}

void save_end_guest(int who) { if (who > 0 && who < SESSION_PLAYERS) guest_slot[who] = -1; }
int  save_slot_visiting(int s) {
    for (int w = 1; w < SESSION_PLAYERS; w++) if (guest_slot[w] == s && s >= 0) return 1;
    return 0;
}
int  save_guest_slot(int who) { return who > 0 && who < SESSION_PLAYERS ? guest_slot[who] : -1; }
