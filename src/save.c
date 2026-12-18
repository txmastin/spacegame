#include "save.h"
#include "world.h"
#include "clock.h"
#include "cave.h"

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

void save_list(SaveInfo out[SAVE_SLOTS]) {
    for (int s = 0; s < SAVE_SLOTS; s++) {
        SaveHeader h;
        memset(&out[s], 0, sizeof(out[s]));
        if (!read_header(s, &h)) continue;
        out[s].used = 1;
        out[s].compatible = h.version == WORLD_VERSION && h.size == sizeof(World);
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

int save_write(void) {
    char path[1024], tmp[1100];
    snprintf(path, sizeof(path), "%s", save_path());

    // Write beside the real file and swap it in, so a crash mid-write cannot
    // leave a half-written save behind.
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);

    FILE* f = fopen(tmp, "wb");
    if (!f) {
        SDL_Log("save: cannot open %s for writing", tmp);
        return 0;
    }

    SaveHeader header;
    memset(&header, 0, sizeof(header));
    memcpy(header.magic, SAVE_MAGIC, sizeof(SAVE_MAGIC));
    header.version = WORLD_VERSION;
    header.size = (unsigned)sizeof(World);
    snprintf(header.name, sizeof(header.name), "%s", world.player.name);
    header.day = clock_day();
    // Off the stations, say so: an asteroid, or the hideout you landed at.
    header.station = !cave_is_inside()       ? world.player.station
                   : world.cave.bounty_id    ? SAVE_AT_HIDEOUT : SAVE_AT_ASTEROID;
    header.credits = world.player.credits;

    int ok = fwrite(&header, sizeof(header), 1, f) == 1 &&
             fwrite(&world, sizeof(world), 1, f) == 1;
    ok = (fclose(f) == 0) && ok;

    if (!ok || rename(tmp, path) != 0) {
        SDL_Log("save: failed writing %s", path);
        remove(tmp);
        return 0;
    }
    return 1;
}

int save_load(void) {
    const char* path = save_path();
    FILE* f = fopen(path, "rb");
    if (!f) return 0;

    SaveHeader header;
    int ok = fread(&header, sizeof(header), 1, f) == 1 &&
             memcmp(header.magic, SAVE_MAGIC, sizeof(SAVE_MAGIC)) == 0;

    if (ok && (header.version != WORLD_VERSION || header.size != sizeof(World))) {
        SDL_Log("save: %s is from another version of the game", path);
        ok = 0;
    }

    // Read into a scratch copy so a short file cannot leave `world` half-loaded.
    static World loaded;
    if (ok) ok = fread(&loaded, sizeof(loaded), 1, f) == 1;
    fclose(f);

    if (!ok) return 0;
    world = loaded;
    return 1;
}
