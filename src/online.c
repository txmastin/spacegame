#include "online.h"
#include "net.h"
#include "session.h"
#include "station_mode.h"
#include "station_map.h"
#include "geo.h"
#include "save.h"

#include <SDL2/SDL.h>
#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define PROTO 1
enum { MSG_HELLO = 1, MSG_WELCOME, MSG_REFUSE, MSG_WORLD, MSG_AVATAR, MSG_SNAP, MSG_BYE };

#define AVATAR_EVERY_MS 33    // a guest's whereabouts, about 30 a second
#define SNAP_EVERY_MS   50    // the host's, 20 a second
#define SHOW_BEHIND_MS 100    // the others drawn this far back, smoothed between what came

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
    uint8_t  facing, moving, deck, pad;
    float    x, y;
} Avatar;

typedef struct { uint32_t stamp; Avatar a; } AvatarMsg;

typedef struct { uint8_t seat, pad[3]; uint32_t stamp; } Welcome;

typedef struct { uint32_t stamp, minutes; uint8_t count, pad[3]; } SnapHead;
typedef struct { uint8_t seat, pad[3]; Avatar a; Appearance look; } SnapEntry;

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
                       offsetof(World, scrap), offsetof(World, homes), offsetof(World, quick), WORLD_VERSION };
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

/* ---- hosting ---- */

enum { LINE_NONE, LINE_HELLO, LINE_ASKING, LINE_OFFERED, LINE_SEATED };
#define LINES 6
typedef struct {
    NetConn* conn;
    int      state, seat;
    Uint32   since;
    Hello    hello;
    Track    track;
} Line;

static NetListener* listener = NULL;
static Line  lines[LINES];
static int   host_port = 0;
static char  host_code[16];
static Uint32 last_snap = 0;
static int   leaving[SESSION_PLAYERS], leaving_count = 0;

int online_host_open(int port, const char* code) {
    if (listener) return 1;
    if (!net_init()) return 0;
    listener = net_listen(port);
    if (!listener) { SDL_Log("online: could not listen on port %d", port); return 0; }
    host_port = port;
    snprintf(host_code, sizeof(host_code), "%s", code);
    memset(lines, 0, sizeof(lines));
    SDL_Log("online: open on port %d, code %s", port, host_code);
    return 1;
}

static void line_drop(Line* l) {
    if (l->state == LINE_SEATED && leaving_count < SESSION_PLAYERS) leaving[leaving_count++] = l->seat;
    net_close(l->conn);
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

static int same_code(const char* a, const char* b) {
    for (; *a && *b; a++, b++) if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) return 0;
    return *a == *b;
}

static void refuse(Line* l, const char* why) {
    char msg[96];
    snprintf(msg, sizeof(msg), "%s", why);
    net_send(l->conn, MSG_REFUSE, msg, strlen(msg) + 1);
    net_pump(l->conn);
    SDL_Log("online: %s refused: %s", net_peer(l->conn), why);
    line_drop(l);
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
            if (type == MSG_HELLO && l->state == LINE_HELLO) {
                Hello h;
                if (len != sizeof(h)) { refuse(l, "That isn't this game."); break; }
                memcpy(&h, data, sizeof(h));
                h.code[sizeof(h.code) - 1] = 0;
                if (memcmp(h.magic, "KBONLINE", 8) != 0 || h.proto != PROTO) { refuse(l, "That isn't this version of the game."); break; }
                if (h.build != build_print()) { refuse(l, "Your game's files differ from the host's: update to the same version."); break; }
                if (!same_code(h.code, host_code)) { refuse(l, "Wrong code."); break; }
                h.player.name[sizeof(h.player.name) - 1] = 0;
                l->hello = h;
                l->state = LINE_ASKING;
            } else if (type == MSG_AVATAR && l->state == LINE_SEATED && len == sizeof(AvatarMsg)) {
                AvatarMsg m;
                memcpy(&m, data, sizeof(m));
                if (m.a.map < 0 || m.a.map >= STATION_MAP_COUNT) continue;
                track_add(&l->track, m.stamp, &m.a);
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

void online_host_seat(int id, int seat) {
    if (id < 0 || id >= LINES || lines[id].state != LINE_OFFERED) return;
    Line* l = &lines[id];
    Welcome w = { .seat = (uint8_t)seat, .stamp = SDL_GetTicks() };
    net_send(l->conn, MSG_WELCOME, &w, sizeof(w));
    static World out;   // player 1's world, whoever's session is in
    session_gather(0, &world, sizeof(world), &out);
    net_send(l->conn, MSG_WORLD, &out, sizeof(out));
    l->state = LINE_SEATED;
    l->seat = seat;
    track_reset(&l->track);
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

int online_host_seat_remote(int seat) {
    for (int i = 0; i < LINES; i++) if (lines[i].state == LINE_SEATED && lines[i].seat == seat) return 1;
    return 0;
}

void online_host_apply(void) {
    for (int i = 0; i < LINES; i++) {
        Avatar a;
        if (lines[i].state == LINE_SEATED && track_now(&lines[i].track, &a)) puppet_from(lines[i].seat, &a);
    }
}

void online_host_send(void) {
    if (!listener || online_host_guests() == 0) return;
    Uint32 now = SDL_GetTicks();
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
        e.look = world.player.look;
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
static int   other_here[SESSION_PLAYERS];

static void join_fail(const char* why) {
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
void online_join_playing(void) { if (join_state == ONLINE_READY) join_state = ONLINE_PLAYING; }

// Their seat on the host, as a session here: the ones after this player's own.
static int local_of(int seat) { return seat < my_seat ? seat + 1 : seat; }

void online_guest_frame(void) {
    if (!line || join_state == ONLINE_OFF || join_state == ONLINE_FAILED) return;
    net_pump(line);
    if (net_failed(line)) {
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
        if (type == MSG_REFUSE) {
            char why[100];
            snprintf(why, sizeof(why), "%.*s", (int)(len < 99 ? len : 99), (const char*)data);
            join_fail(why);
        } else if (type == MSG_WELCOME && len == sizeof(Welcome)) {
            Welcome w;
            memcpy(&w, data, sizeof(w));
            if (w.seat >= 1 && w.seat < SESSION_PLAYERS) my_seat = w.seat;
        } else if (type == MSG_WORLD && len == sizeof(World) && my_seat > 0) {
            memcpy(&host_world, data, sizeof(World));
            have_world = 1;
            join_state = ONLINE_READY;
        } else if (type == MSG_SNAP && join_state == ONLINE_PLAYING && len >= sizeof(SnapHead)) {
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
                track_add(&others[e.seat], h.stamp, &e.a);
                other_look[e.seat] = e.look;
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
        session_use(was);
        m.a.map = (int16_t)map;
        m.a.facing = (uint8_t)facing;
        m.a.moving = (uint8_t)moving;
        m.stamp = SDL_GetTicks();
        if (net_pending(line) < 64 * 1024) net_send(line, MSG_AVATAR, &m, sizeof(m));
        net_pump(line);
    }
}

void online_guest_apply(void) {
    if (join_state != ONLINE_PLAYING) return;
    for (int s = 0; s < SESSION_PLAYERS; s++) {
        if (s == my_seat || !other_here[s]) continue;
        Avatar a;
        if (!track_now(&others[s], &a)) continue;
        int who = local_of(s);
        puppet_from(who, &a);
        *(Appearance*)session_var_for(who, &world.player.look) = other_look[s];
    }
}

void online_guest_leave(void) {
    if (!line) return;
    net_send(line, MSG_BYE, NULL, 0);
    for (int k = 0; k < 20 && net_pending(line) > 0 && !net_failed(line); k++) { net_pump(line); SDL_Delay(5); }
    net_close(line);
    line = NULL;
    for (int s = 0; s < SESSION_PLAYERS; s++) if (s != my_seat && other_here[s]) session_set_present(local_of(s), 0);
    memset(other_here, 0, sizeof(other_here));
    join_state = ONLINE_OFF;
}

void online_shutdown(void) {
    online_guest_leave();
    online_host_close();
    net_shutdown();
}
