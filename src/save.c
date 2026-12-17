#include "save.h"
#include "world.h"

#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>

/* File layout: a magic tag, the record's version and size, then the record.
   The size check catches a layout change someone forgot to version. */
static const char SAVE_MAGIC[4] = { 'S', 'P', 'G', 'W' };

typedef struct {
    char     magic[4];
    unsigned version;
    unsigned size;
} SaveHeader;

const char* save_path(void) {
    static char path[1024];
    if (path[0]) return path;

    char* dir = SDL_GetPrefPath("txmastin", "spacegame");
    snprintf(path, sizeof(path), "%sworld.sav", dir ? dir : "");
    SDL_free(dir);
    return path;
}

int save_write(void) {
    const char* path = save_path();

    // Write beside the real file and swap it in, so a crash mid-write cannot
    // leave a half-written save behind.
    char tmp[1100];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);

    FILE* f = fopen(tmp, "wb");
    if (!f) {
        SDL_Log("save: cannot open %s for writing", tmp);
        return 0;
    }

    SaveHeader header;
    memcpy(header.magic, SAVE_MAGIC, sizeof(SAVE_MAGIC));
    header.version = WORLD_VERSION;
    header.size = (unsigned)sizeof(World);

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
        SDL_Log("save: %s is from another version of the game; starting fresh", path);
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
