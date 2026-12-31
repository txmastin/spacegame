#include "session.h"
#include "collision.h"
#include "damage.h"
#include "spawn.h"
#include "vfx.h"
#include "artifact.h"
#include "space_mode.h"
#include "mission.h"
#include "mining.h"
#include "fragment.h"
#include "cargo.h"
#include "credits.h"
#include <stdlib.h>
#include "ship.h"
#include "arms.h"
#include "shipfx.h"
#include "fleetart.h"
#include "npc.h"
#include "bounty.h"
#include "station.h"
#include <math.h>
#include <stdio.h>

/* The rocks sorted into a grid of cells as wide as two of the biggest can
   reach, so a rock is only tried against those in the 27 cells round it, not
   every rock in the field. Cells are hashed into GRID_BUCKETS lists; two cells
   sharing a list only cost a few more distance checks. */
#define GRID_BUCKETS 8192
#define GRID_ROCKS   (ASTEROID_COUNT + 64)
static int grid_head[GRID_BUCKETS], grid_next[GRID_ROCKS];
static float grid_cell = 100.0f;

static int grid_bucket(int cx, int cy, int cz) {
    unsigned h = (unsigned)cx * 73856093u ^ (unsigned)cy * 19349663u ^ (unsigned)cz * 83492791u;
    return (int)(h % GRID_BUCKETS);
}

static int grid_coord(float v) { return (int)floorf(v / grid_cell); }

static void rock_grid_build(const Asteroid asteroids[], int acount) {
    float biggest = 1.0f;
    for (int i = 0; i < acount; i++)
        if (asteroids[i].alive && asteroids[i].radius > biggest) biggest = asteroids[i].radius;
    grid_cell = 2.0f * ROCK_HIT(biggest) + 1.0f;
    for (int b = 0; b < GRID_BUCKETS; b++) grid_head[b] = -1;
    // Backwards, so each list runs in index order.
    for (int i = (acount < GRID_ROCKS ? acount : GRID_ROCKS) - 1; i >= 0; i--) {
        grid_next[i] = -1;
        if (!asteroids[i].alive) continue;
        int b = grid_bucket(grid_coord(asteroids[i].x), grid_coord(asteroids[i].y), grid_coord(asteroids[i].z));
        grid_next[i] = grid_head[b];
        grid_head[b] = i;
    }
}

// The lists of the 27 cells round a rock, each once.
static int rock_grid_near(const Asteroid* a, int out[27]) {
    int n = 0, cx = grid_coord(a->x), cy = grid_coord(a->y), cz = grid_coord(a->z);
    for (int dx = -1; dx <= 1; dx++)
        for (int dy = -1; dy <= 1; dy++)
            for (int dz = -1; dz <= 1; dz++) {
                int b = grid_bucket(cx + dx, cy + dy, cz + dz), seen = 0;
                for (int k = 0; k < n; k++) if (out[k] == b) seen = 1;
                if (!seen) out[n++] = b;
            }
    return n;
}

// Whether a point is inside a ball.
static int in_ball(float cx, float cy, float cz, float radius, float px, float py, float pz) {
    return dist2_3(cx, cy, cz, px, py, pz) <= radius * radius;
}

// A rock worked out: it breaks apart about as big as it was.
static void rock_breaks(const Asteroid* rock) {
    float size = rock->radius / 22.0f;
    vfx_height(rock->z, 0.0f);
    // A ring of shards flying out, in rock colours (the art is blue).
    vfx_spawn_tinted(VFX_SPACE, VFX_ROCK_SHARDS, rock->x, rock->y, 0.0f, size, 0,
                     (SDL_Color){ 230, 200, 170, 255 });
}

/* Bits of rock thrown off where a beam is cutting, a few a second rather
   than one a frame. Each beam keeps its own clock. */
static void beam_chips(Uint32* last, float x, float y, float z, Vfx kind, Uint32 now) {
    if (now - *last < 140) return;
    *last = now;
    vfx_height(z, 0.0f);
    vfx_spawn(VFX_SPACE, kind, x, y, (float)(rand() % 628) / 100.0f, 0.8f, 0);
}

// What destroying a hostile costs or credits you. Only actual pirates count
// toward kill contracts -- murdering civilians and police is not bounty work.
static void hostile_destroyed(Enemy* enemy, PlayerShip* player,
                              Fragment fragments[], int fcount,
                              int threat_level, Uint32 now) {
    // The hull breaks up as its pack drew it, with a smaller blast round it.
    shipfx_wreck(fleet_hull((FleetArt)enemy->fleet, enemy->art)->sheet.path, enemy->flashy,
                 enemy->x, enemy->y, enemy->z, enemy->vx, enemy->vy, enemy->vz, enemy->angle);
    vfx_height(enemy->z, enemy->vz * VFX_PER_FRAME);
    vfx_blast(VFX_SPACE, enemy->x, enemy->y, enemy->vx * VFX_PER_FRAME, enemy->vy * VFX_PER_FRAME, 0.6f);
    switch (enemy->faction) {
        case FACTION_POLICE:
            bounty_add(BOUNTY_POLICE_KILL);
            break;
        case FACTION_CIVILIAN:
            bounty_add(BOUNTY_CIVILIAN_FINISH);
            // It was still a prospector carrying a hold, however it died.
            npc_drop_loot_at(enemy->x, enemy->y, enemy->z, enemy->vx, enemy->vy, enemy->vz,
                             fragments, fcount, threat_level, now);
            credits_add(150 + rand() % 250);
            break;
        case FACTION_PIRATE:
        default:
            player->pirates_eliminated += 1;
            // What was aboard, or on their heads: more the deeper out they ran.
            credits_add((int)((40 + threat_level * 30 + rand() % (20 + threat_level * 10)) *
                              pirate_rank(enemy->rank)->pay));
            mission_report_kill(1);
            mission_report_bounty(enemy->bounty_id);
            // The crews working these lanes may have had something aboard.
            {
                int near = station_nearest(enemy->x, enemy->y);
                if (near >= 0) space_mode_artifact_recovered(artifact_pirate_drop(near));
            }
            break;
    }
    enemy->alive = 0;
}

// Everything that happens when a civilian hull is hit: it dies and pays out, or
// it breaks off and starts shooting back.
static void hit_civilian(NpcMiner* miner, int damage, int energy,
                         Enemy enemies[], int ecount,
                         Fragment fragments[], int fcount,
                         int threat_level, Uint32 now) {
    NpcMiner wreck = *miner;   // the loot needs its position after it is cleared

    if (miner->shield > 0) {   // its shield takes it: a ripple round the hull
        vfx_height(miner->z, 0.0f);
        vfx_spawn(VFX_SPACE, VFX_SHIELD_HIT, miner->x, miner->y, (float)(rand() % 628) / 100.0f, 0.9f, 0);
    }
    if (npc_take_damage(miner, damage, energy ? DAMAGE_ENERGY : DAMAGE_BALLISTIC, enemies, ecount)) {
        shipfx_wreck(fleet_hull((FleetArt)wreck.fleet, wreck.art)->sheet.path, wreck.flashy,
                     wreck.x, wreck.y, wreck.z, wreck.vx, wreck.vy, wreck.vz, wreck.angle);
        vfx_height(wreck.z, wreck.vz * VFX_PER_FRAME);
        vfx_blast(VFX_SPACE, wreck.x, wreck.y, wreck.vx * VFX_PER_FRAME, wreck.vy * VFX_PER_FRAME, 0.55f);
        npc_drop_loot(&wreck, fragments, fcount, threat_level, now);
        credits_add(150 + rand() % 250);   // salvage recovered on the spot
    }
}

/* Everything a hit needs to know to land, for the helpers below: set at the
   top of each frame's collisions. */
static struct {
    PlayerShip* player;
    Enemy* enemies;  int ecount;
    NpcMiner* miners; int ncount;
    Fragment* fragments; int fcount;
    int threat;
    Uint32 now;
} hit;

// When you last hurt a hostile ship (or a prospector): you are in a fight.
static Uint32 enemy_hurt_at = 0;

// Each beam's own clock: the auto-miner's and the hand laser's cuts and
// chips, its burns on a port, a prospector and a pirate, and the beam laser's.
static Uint32 last_auto_mine_time, last_manual_mine_time, auto_chips, hand_chips;
static Uint32 last_station_burn, last_civilian_burn, last_beam_damage_time, last_burn;

/* Split screen: collisions run once a frame for each ship out there, each in
   its player's session (session.h). A pass lands that player's own shots and
   whatever hits their ship; the rest (enemy rounds on rock, rock on rock,
   ships on rock) only in the first pass. A ship lost alone clears the field
   as it always did; with someone else still flying, it stays. */
static int pass_who = 0, pass_first = 1, pass_alone = 1;
/* Versus: a player's shots hit the other player's ship too. */
static int versus = 0;
void collision_set_versus(int on) { versus = on; }
static CollisionRewind rewind_fn = NULL;
void collision_set_rewind(CollisionRewind fn) { rewind_fn = fn; }

void collision_set_pass(int who, int first, int alone) {
    pass_who = who; pass_first = first; pass_alone = alone;
}
Uint32 collision_enemy_hurt_at(void) { return enemy_hurt_at; }

static void hurt_enemy(int j, int damage, int stun_ms, int energy) {
    Enemy* e = &hit.enemies[j];
    if (!e->alive) return;
    enemy_hurt_at = hit.now ? hit.now : 1;
    e->shield_hit_at = hit.now;
    if (e->max_shield > 0) e->shield_seen = 1;
    if (damage_take(&e->shield, &e->health, damage, energy ? DAMAGE_ENERGY : DAMAGE_BALLISTIC)) {
        vfx_height(e->z, 0.0f);
        vfx_spawn(VFX_SPACE, VFX_SHIELD_HIT, e->x, e->y, (float)(rand() % 628) / 100.0f, 0.9f, 0);
    }
    if (stun_ms > 0) e->stun_until = hit.now + (Uint32)stun_ms;
    if (e->health <= 0)
        hostile_destroyed(e, hit.player, hit.fragments, hit.fcount, hit.threat, hit.now);
}

static void hurt_miner(int j, int damage, int energy) {
    if (!hit.miners[j].alive) return;
    enemy_hurt_at = hit.now ? hit.now : 1;
    hit_civilian(&hit.miners[j], damage, energy, hit.enemies, hit.ecount, hit.fragments, hit.fcount,
                 hit.threat, hit.now);
}

/* A blast: everyone inside it takes the whole of it, bar `spare` (enemy j+1,
   miner -(j+1)), the one it struck, which has had its hit already. */
static void splash(float x, float y, float z, float radius, int damage, int spare, int energy) {
    for (int j = 0; j < hit.ecount; j++) {
        if (!hit.enemies[j].alive || spare == j + 1) continue;
        const Enemy* e = &hit.enemies[j];
        if (in_ball(x, y, z, radius, e->x, e->y, e->z)) hurt_enemy(j, damage, 0, energy);
    }
    for (int j = 0; j < hit.ncount; j++) {
        if (!hit.miners[j].alive || spare == -(j + 1)) continue;
        const NpcMiner* m = &hit.miners[j];
        if (in_ball(x, y, z, radius, m->x, m->y, m->z)) hurt_miner(j, damage, energy);
    }
}

// A shot of yours goes off where it is: its blast, and it is spent.
static void detonate(Projectile* p, int spare) {
    arms_shot_burst(p, p->x, p->y);
    if (p->splash > 0.0f) splash(p->x, p->y, p->z, p->splash, p->damage, spare, p->energy);
    p->alive = 0;
}

/* Your shot reaching a ship (`id`: enemy j+1, miner -(j+1)). Returns 1 if the
   shot is used up. A piercing shot remembers whom it is passing through, so
   it lands once on each. */
static int shot_lands(Projectile* p, int id) {
    for (int k = 0; k < 4; k++) if (p->hits[k] == id) return 0;
    for (int k = 3; k > 0; k--) p->hits[k] = p->hits[k - 1];
    p->hits[0] = id;
    if (p->kind == SHOT_ROUND) {
        vfx_height(p->z, 0.0f);
        vfx_spawn(VFX_SPACE, VFX_LASER_HIT, p->x, p->y, p->angle, 1.0f, 0);
    } else if (p->splash > 0.0f) {
        // A direct hit, and the blast round it catches whoever else is near.
        if (id > 0) hurt_enemy(id - 1, p->damage, p->stun_ms, p->energy);
        else        hurt_miner(-id - 1, p->damage, p->energy);
        detonate(p, id);
        return 1;
    } else {
        arms_shot_burst(p, p->x, p->y);
    }
    if (id > 0) hurt_enemy(id - 1, p->damage, p->stun_ms, p->energy);
    else        hurt_miner(-id - 1, p->damage, p->energy);
    if (p->pierce < 0) return 0;
    if (p->pierce > 0) { p->pierce--; return 0; }
    p->alive = 0;
    return 1;
}

void handle_collisions(
    PlayerShip* player,
    Projectile projectiles[], int pcount,
    Asteroid asteroids[], int acount,
    Enemy enemies[], int ecount,
    Fragment fragments[], int fcount,
    NpcMiner miners[], int ncount,
    int threat_level,
    Uint32 current_time
) {
    // The hull, as a ball about its middle.
    float hull_x = player->x + player->width / 2.0f;
    float hull_y = player->y + player->height / 2.0f;
    float hull_z = player->z;
    float hull_r = PLAYER_HIT_RADIUS;

    hit.player = player;
    hit.enemies = enemies;     hit.ecount = ecount;
    hit.miners = miners;       hit.ncount = ncount;
    hit.fragments = fragments; hit.fcount = fcount;
    hit.threat = threat_level;
    hit.now = current_time;

    // The railgun and the arc have already hit: land them.
    ArmsStrike strike;
    while (arms_take_strike(&strike)) {
        if (strike.target >= 0 && strike.target < ecount)
            hurt_enemy(strike.target, strike.damage, (int)strike.stun_ms, strike.energy);
        else if (strike.target < 0 && -strike.target - 1 < ncount)
            hurt_miner(-strike.target - 1, strike.damage, strike.energy);
    }

    // Projectile logic
    for (int i = 0; i < pcount; i++) {
        if (!projectiles[i].alive) continue;
        // The other player's shot: theirs to land, unless it's this ship it hits (versus).
        int foreign = projectiles[i].owner == 0 && projectiles[i].by != pass_who;
        if (foreign && !versus) continue;
        if (projectiles[i].detonate && !foreign) { detonate(&projectiles[i], 0); continue; }

        /* Player hit by projectile: shields first, then the hull. Another
           player's shot, fired from afar, is judged against this ship
           where they saw it (main.c's rewind), not where it is now. */
        float at_x = hull_x, at_y = hull_y, at_z = hull_z;
        if (foreign && rewind_fn) rewind_fn(pass_who, projectiles[i].by, &at_x, &at_y, &at_z);
        if ((projectiles[i].owner == 1 || foreign) &&
            in_ball(at_x, at_y, at_z, hull_r, projectiles[i].x, projectiles[i].y, projectiles[i].z)) {
            projectiles[i].alive = 0;

            // Shields take it as a ripple facing the shot; bare hull sparks.
            vfx_height(projectiles[i].z, 0.0f);
            if (ship_get() && ship_get()->shield > 0)
                vfx_spawn(VFX_SPACE, VFX_SHIELD_HIT,
                          player->x + player->width / 2.0f, player->y + player->height / 2.0f,
                          projectiles[i].angle + 3.14159265f, 0.9f, 0);
            else
                vfx_spawn(VFX_SPACE, VFX_BULLET_HIT, projectiles[i].x, projectiles[i].y,
                          projectiles[i].angle, 1.0f, 0);

            int shield_was = ship_get() ? ship_get()->shield : 0;
            // What each round does was set by the crew that fired it (its rank).
            int damage = arms_absorb(projectiles[i].damage, player->x + player->width / 2.0f,
                                     player->y + player->height / 2.0f, projectiles[i].angle + 3.14159265f);
            int lost = ship_take_damage(damage, current_time);
            vfx_height(hull_z, 0.0f);
            if (shield_was > 0 && ship_get() && ship_get()->shield == 0)   // the shield gives out
                vfx_spawn(VFX_SPACE, VFX_STATIC_BURST, player->x + player->width / 2.0f,
                          player->y + player->height / 2.0f, 0.0f, 0.8f, 0);
            if (lost) {
                // The hull is gone. Everything aboard goes with it.
                player->destroyed = 1;
                player->vx = player->vy = player->vz = player->ax = player->ay = 0;
                cargo_clear();
                if (pass_alone) for (int j = 0; j < pcount; j++) projectiles[j].alive = 0;
                if (pass_alone) for (int j = 0; j < ecount; j++) enemies[j].alive = 0;
                return;
            }
            continue;
        }
        if (foreign) continue;
        if (projectiles[i].owner == 1 && !pass_first) continue;   // on rock: once a frame

        // Projectiles hit asteroids (but don't damage them). A wave rolls on through.
        for (int j = 0; j < acount && projectiles[i].kind != SHOT_WAVE; j++) {
            if (!asteroids[j].alive) continue;

            if (in_ball(asteroids[j].x, asteroids[j].y, asteroids[j].z, ROCK_HIT(asteroids[j].radius),
                        projectiles[i].x, projectiles[i].y, projectiles[i].z)) {
                if (projectiles[i].owner == 0 && projectiles[i].splash > 0.0f) {
                    detonate(&projectiles[i], 0);
                    break;
                }
                projectiles[i].alive = 0;
                vfx_height(projectiles[i].z, 0.0f);
                vfx_spawn(VFX_SPACE, VFX_MINING_CHIP, projectiles[i].x, projectiles[i].y,
                          0.0f, 0.8f, 0);
                break;
            }
        }
    
        // Projectile hits a port itself
        int hit_port = 0;
        for (int s = 0; s < station_count() && projectiles[i].alive && projectiles[i].owner == 0; s++) {
            if (!station_is_alive(s)) continue;
            // Ports hang where the old plane was, at height 0.
            if (in_ball(station_x(s), station_y(s), 0.0f, STATION_RADIUS,
                        projectiles[i].x, projectiles[i].y, projectiles[i].z)) {
                if (projectiles[i].splash > 0.0f) arms_shot_burst(&projectiles[i], projectiles[i].x, projectiles[i].y);
                projectiles[i].alive = 0;
                vfx_height(projectiles[i].z, 0.0f);
                vfx_spawn(VFX_SPACE, VFX_BULLET_HIT, projectiles[i].x, projectiles[i].y,
                          projectiles[i].angle, 1.0f, 0);
                if (station_take_damage(s, projectiles[i].damage, fragments, fcount, current_time))
                    vfx_blast(VFX_SPACE, station_x(s), station_y(s), 0.0f, 0.0f, 2.0f);
                hit_port = 1;
            }
        }
        if (hit_port) continue;

        // Projectile hits a civilian prospector
        if (projectiles[i].alive && projectiles[i].owner == 0) {
            for (int j = 0; j < ncount; j++) {
                if (!miners[j].alive) continue;

                float reach = ENEMY_HIT_RADIUS + projectiles[i].reach;
                if (in_ball(miners[j].x, miners[j].y, miners[j].z, reach,
                            projectiles[i].x, projectiles[i].y, projectiles[i].z)) {
                    if (shot_lands(&projectiles[i], -(j + 1))) break;
                }
            }
        }

        // Projectile hits enemy
        
        if (projectiles[i].alive && projectiles[i].owner == 0) {
            for (int j = 0; j < ecount; j++) {
                if (!enemies[j].alive) continue;

                float reach = ENEMY_HIT_RADIUS + projectiles[i].reach;
                if (in_ball(enemies[j].x, enemies[j].y, enemies[j].z, reach,
                            projectiles[i].x, projectiles[i].y, projectiles[i].z)) {
                    if (shot_lands(&projectiles[i], j + 1)) break;
                }
            }
        }
    }

    // Mining beam logic. Two independent beams may be cutting at once: the
    // auto-miner works rock on its own, while the hand-aimed laser still fires
    // whenever its trigger is held and is the only one that will hit a pirate.
    if (pass_first)
        for (int i = 0; i < acount; i++)
            asteroids[i].being_mined = 0;

    if (player->mining_range > 0.0f) {
        if (player->mining_auto) {
            MiningBeam beam = mining_trace_auto(player, asteroids, acount);
            if (beam.hit) {
                Asteroid* target = &asteroids[beam.index];
                target->being_mined = 1;
                beam_chips(&auto_chips, beam.end_x, beam.end_y, beam.end_z, VFX_MINING_CHIP, current_time);

                if (current_time - last_auto_mine_time >=
                    (Uint32)(MINING_CUT_MS[player->mining_size & 3] * ship_auto_mine_pace())) {
                    last_auto_mine_time = current_time;
                    target->hits_taken++;
                    if (target->hits_taken >= target->hits_required) {
                        int yield = (int)(target->radius) / 2;
                        target->alive = 0;
                        rock_breaks(target);
                        fragments_burst(fragments, fcount, target->x, target->y, target->z,
                                        target->vx, target->vy, target->vz,
                                        target->composition, yield, current_time);
                    }
                }
            }
        }

        if (player->mining_manual) {
            MiningBeam beam = mining_trace_aimed(player, asteroids, acount,
                                                 enemies, ecount, miners, ncount);
            if (beam.hit)
                beam_chips(&hand_chips, beam.end_x, beam.end_y, beam.end_z,
                           beam.kind == BEAM_HIT_ASTEROID ? VFX_MINING_CHIP : VFX_HIT_SPARK,
                           current_time);

            if (beam.hit && beam.kind == BEAM_HIT_ASTEROID) {
                Asteroid* target = &asteroids[beam.index];
                target->being_mined = 1;

                if (current_time - last_manual_mine_time >= (Uint32)MINING_CUT_MS[player->mining_size & 3]) {
                    last_manual_mine_time = current_time;
                    target->hits_taken++;
                    if (target->hits_taken >= target->hits_required) {
                        int yield = (int)(target->radius) / 2;
                        target->alive = 0;
                        rock_breaks(target);
                        fragments_burst(fragments, fcount, target->x, target->y, target->z,
                                        target->vx, target->vy, target->vz,
                                        target->composition, yield, current_time);
                    }
                }
            } else if (beam.hit && beam.kind == BEAM_HIT_STATION) {
                if (current_time - last_station_burn >= MINING_BEAM_TICK_MS) {
                    last_station_burn = current_time;
                    if (station_take_damage(beam.index, MINING_BEAM_HURTS[player->mining_size & 3], fragments, fcount, current_time))
                        vfx_blast(VFX_SPACE, station_x(beam.index), station_y(beam.index), 0.0f, 0.0f, 2.0f);
                }
            } else if (beam.hit && beam.kind == BEAM_HIT_NPC) {
                if (current_time - last_civilian_burn >= MINING_BEAM_TICK_MS) {
                    last_civilian_burn = current_time;
                    hit_civilian(&miners[beam.index], MINING_BEAM_HURTS[player->mining_size & 3], 1,
                                 enemies, ecount, fragments, fcount,
                                 threat_level, current_time);
                }
            } else if (beam.hit && beam.kind == BEAM_HIT_ENEMY) {
                // Its own cadence, so burning a pirate never starves the rock
                // mining timer and vice versa.
                if (current_time - last_beam_damage_time >= MINING_BEAM_TICK_MS) {
                    last_beam_damage_time = current_time;

                    hurt_enemy(beam.index, MINING_BEAM_HURTS[player->mining_size & 3], 0, 1);
                }
            }
        }
    }

    /* A beam laser mid-burst burns whatever ship or port it reaches, a tick
       at a time. Rock only stops it: it is a weapon, not a mining tool. */
    if (player->beam_firing) {
        PlayerShip probe = *player;
        probe.mining_range = BEAM_LASER_RANGE[player->beam_size & 3];
        MiningBeam beam = mining_trace_aimed(&probe, asteroids, acount, enemies, ecount, miners, ncount);
        int hurt = BEAM_LASER_HURTS[player->beam_size & 3];
        if (beam.hit && current_time - last_burn >= BEAM_LASER_TICK_MS) {
            last_burn = current_time;
            vfx_height(beam.end_z, 0.0f);
            vfx_spawn(VFX_SPACE, beam.kind == BEAM_HIT_ASTEROID ? VFX_MINING_CHIP : VFX_HIT_SPARK,
                      beam.end_x, beam.end_y, (float)(rand() % 628) / 100.0f, 0.7f, 0);
            switch (beam.kind) {
                case BEAM_HIT_ENEMY: {
                    hurt_enemy(beam.index, hurt, 0, 1);
                    break;
                }
                case BEAM_HIT_NPC:
                    hit_civilian(&miners[beam.index], hurt, 1, enemies, ecount, fragments, fcount,
                                 threat_level, current_time);
                    break;
                case BEAM_HIT_STATION:
                    if (station_take_damage(beam.index, hurt, fragments, fcount, current_time))
                        vfx_blast(VFX_SPACE, station_x(beam.index), station_y(beam.index), 0.0f, 0.0f, 2.0f);
                    break;
                default:
                    break;
            }
        }
    }

    // Ramming a prospector: it takes the hit and so do you.
    for (int i = 0; i < ncount; i++) {
        if (!miners[i].alive) continue;

        float dx = hull_x - miners[i].x;
        float dy = hull_y - miners[i].y;
        float dz = hull_z - miners[i].z;
        float dist_sq = dx * dx + dy * dy + dz * dz;
        float min_dist = ENEMY_HIT_RADIUS + hull_r;
        if (dist_sq >= min_dist * min_dist) continue;

        float dist = sqrtf(dist_sq);
        if (dist < 0.01f) dist = 0.01f;
        float nx = dx / dist, ny = dy / dist, nz = dz / dist;

        float dot = (player->vx - miners[i].vx) * nx + (player->vy - miners[i].vy) * ny +
                    (player->vz - miners[i].vz) * nz;
        if (dot >= 0.0f) continue;   // already separating

        player->vx -= dot * nx;
        player->vy -= dot * ny;
        player->vz -= dot * nz;

        float closing = -dot;
        vfx_height(miners[i].z + nz * dist * 0.5f, 0.0f);
        vfx_spawn(VFX_SPACE, VFX_CLASH, miners[i].x + nx * dist * 0.5f, miners[i].y + ny * dist * 0.5f,
                  0.0f, 0.8f, 0);
        int damage = (closing > RAM_DAMAGE_THRESHOLD)
                   ? (int)((closing - RAM_DAMAGE_THRESHOLD) * RAM_DAMAGE_PER_SPEED)
                   : 1;   // even a nudge counts as an assault
        hit_civilian(&miners[i], damage, 0, enemies, ecount,
                     fragments, fcount, threat_level, current_time);

        if (ship_take_damage(damage, current_time)) {
            player->destroyed = 1;
            player->vx = player->vy = player->vz = player->ax = player->ay = 0;
            cargo_clear();
            if (pass_alone) for (int j = 0; j < pcount; j++) projectiles[j].alive = 0;
            if (pass_alone) for (int j = 0; j < ecount; j++) enemies[j].alive = 0;
            return;
        }
    }

    // Asteroid logic
    if (pass_first) rock_grid_build(asteroids, acount);
    for (int i = 0; i < acount; i++) {
        if (!asteroids[i].alive) continue;

        // Player-asteroid elastic collision
        float dx = hull_x - asteroids[i].x;
        float dy = hull_y - asteroids[i].y;
        float dz = hull_z - asteroids[i].z;
        float dist_sq = dx * dx + dy * dy + dz * dz;
        float min_dist = ROCK_HIT(asteroids[i].radius) + hull_r;

        /* At speed the hull can enter a rock deep, or clear it outright, in
           one frame. So test the whole stretch flown (against the rock's own
           drift): if it started outside and touched the rock along the way,
           put the hull back where it first touched. */
        {
            float mx = player->vx - asteroids[i].vx, my = player->vy - asteroids[i].vy,
                  mz = player->vz - asteroids[i].vz;
            float run = mx * mx + my * my + mz * mz;
            float bx = dx - mx, by = dy - my, bz = dz - mz;   // where the hull was
            float r2 = min_dist * min_dist;
            if (run > 1.0f && bx * bx + by * by + bz * bz >= r2) {
                float b2 = bx * mx + by * my + bz * mz;
                float disc = b2 * b2 - run * (bx * bx + by * by + bz * bz - r2 * 0.98f);
                float enter = disc > 0.0f ? (-b2 - sqrtf(disc)) / run : 2.0f;   // 0..1 along the stretch
                if (enter >= 0.0f && enter < 1.0f) {
                    float back = 1.0f - enter;
                    player->x -= mx * back; player->y -= my * back; player->z -= mz * back;
                    hull_x -= mx * back; hull_y -= my * back; hull_z -= mz * back;
                    dx = hull_x - asteroids[i].x;
                    dy = hull_y - asteroids[i].y;
                    dz = hull_z - asteroids[i].z;
                    dist_sq = dx * dx + dy * dy + dz * dz;
                }
            }
        }

        if (dist_sq < min_dist * min_dist) {
            float dist = sqrtf(dist_sq);
            if (dist == 0) dist = 0.01f; // avoid division by zero

            float nx = dx / dist;
            float ny = dy / dist;
            float nz = dz / dist;

            float relative_vx = player->vx - asteroids[i].vx;
            float relative_vy = player->vy - asteroids[i].vy;
            float relative_vz = player->vz - asteroids[i].vz;
            float dot = relative_vx * nx + relative_vy * ny + relative_vz * nz;

            if (dot < 0) {
                float impulse = 1.0f * dot;  // rescalable to tune feeling

                player->vx -= impulse * nx;
                player->vy -= impulse * ny;
                player->vz -= impulse * nz;

                // Asteroid gains a small amount of motion
                asteroids[i].vx += 0.1f * impulse * nx;
                asteroids[i].vy += 0.1f * impulse * ny;
                asteroids[i].vz += 0.1f * impulse * nz;

                // Hitting rock hurts, in proportion to how hard you hit it. The
                // impulse above flips the approach into a separation, so a given
                // impact can only be charged once.
                float closing = -dot;
                if (closing > RAM_DAMAGE_THRESHOLD) {
                    vfx_height(asteroids[i].z + nz * asteroids[i].radius, 0.0f);
                    vfx_spawn(VFX_SPACE, VFX_CLASH, asteroids[i].x + nx * asteroids[i].radius,
                              asteroids[i].y + ny * asteroids[i].radius, 0.0f, 0.8f, 0);
                }
                if (closing > RAM_DAMAGE_THRESHOLD) {
                    int damage = (int)((closing - RAM_DAMAGE_THRESHOLD) * RAM_DAMAGE_PER_SPEED);
                    if (damage > 0 && ship_take_damage(damage, current_time)) {
                        player->destroyed = 1;
                        player->vx = player->vy = player->vz = player->ax = player->ay = 0;
                        cargo_clear();
                        if (pass_alone) for (int j = 0; j < pcount; j++) projectiles[j].alive = 0;
                        if (pass_alone) for (int j = 0; j < ecount; j++) enemies[j].alive = 0;
                        return;
                    }
                }
            }
        }
         
        if (!pass_first) continue;   // the rest is the field's own, once a frame

        // Enemy-asteroid elastic collision
        for(int j = 0; j < ecount; j++) {
            if (!enemies[j].alive) continue;

            // Enemy positions are their centers, and their bodies are the
            // same size the guns see, so rocks stop at the visible hull.
            float dx = enemies[j].x - asteroids[i].x;
            float dy = enemies[j].y - asteroids[i].y;
            float dz = enemies[j].z - asteroids[i].z;
            float dist_sq = dx * dx + dy * dy + dz * dz;

            float min_dist = ROCK_HIT(asteroids[i].radius) + ENEMY_HIT_RADIUS;

            if (dist_sq < min_dist * min_dist) {
                float dist = sqrtf(dist_sq);
                if (dist == 0) dist = 0.01f; // avoid division by zero

                float nx = dx / dist;
                float ny = dy / dist;
                float nz = dz / dist;

                float relative_vx = enemies[j].vx - asteroids[i].vx;
                float relative_vy = enemies[j].vy - asteroids[i].vy;
                float relative_vz = enemies[j].vz - asteroids[i].vz;
                float dot = relative_vx * nx + relative_vy * ny + relative_vz * nz;

                if (dot < 0) {
                    float impulse = 1.0f * dot;  

                    enemies[j].vx -= impulse * nx;
                    enemies[j].vy -= impulse * ny;
                    enemies[j].vz -= impulse * nz;

                    // Asteroid gains a small amount of motion
                    asteroids[i].vx += 0.1f * impulse * nx;
                    asteroids[i].vy += 0.1f * impulse * ny;
                    asteroids[i].vz += 0.1f * impulse * nz;
                }
            }
        }

        // collision between asteroids: only those in the cells round this one
        int cells[27];
        int ncells = rock_grid_near(&asteroids[i], cells);
        for (int c = 0; c < ncells; c++)
        for (int j = grid_head[cells[c]]; j >= 0; j = grid_next[j]) {
            if (j <= i || !asteroids[j].alive) continue;

            float dx = asteroids[j].x - asteroids[i].x;
            float dy = asteroids[j].y - asteroids[i].y;
            float dz = asteroids[j].z - asteroids[i].z;
            float dist2 = dx * dx + dy * dy + dz * dz;
            float rsum = ROCK_HIT(asteroids[i].radius) + ROCK_HIT(asteroids[j].radius);

            if (dist2 < rsum * rsum && dist2 > 0.01f) {
                float dist = sqrtf(dist2);
                float nx = dx / dist;
                float ny = dy / dist;
                float nz = dz / dist;

                // Simple elastic velocity exchange along normal
                float dvx = asteroids[j].vx - asteroids[i].vx;
                float dvy = asteroids[j].vy - asteroids[i].vy;
                float dvz = asteroids[j].vz - asteroids[i].vz;
                float dot = dvx * nx + dvy * ny + dvz * nz;

                if (dot < 0) {
                    // --- Mass-based elastic impulse ---
                    float mass_i = asteroids[i].radius;
                    float mass_j = asteroids[j].radius;
                    float total_mass = mass_i + mass_j;

                    // Classic elastic collision response
                    float impulse = (-0.01f * dot) / total_mass;

                    asteroids[i].vx -= impulse * mass_j * nx;
                    asteroids[i].vy -= impulse * mass_j * ny;
                    asteroids[i].vz -= impulse * mass_j * nz;
                    asteroids[j].vx += impulse * mass_i * nx;
                    asteroids[j].vy += impulse * mass_i * ny;
                    asteroids[j].vz += impulse * mass_i * nz;
                }
                if (rsum - dist > 1.0f) {
                    float overlap = 0.1f * (rsum - dist);  // even smaller push
                    asteroids[i].x -= nx * overlap;
                    asteroids[i].y -= ny * overlap;
                    asteroids[i].z -= nz * overlap;
                    asteroids[j].x += nx * overlap;
                    asteroids[j].y += ny * overlap;
                    asteroids[j].z += nz * overlap;
                }
            }
        }
    }
}

/* Split screen: one player's beams' clocks, and when they last hurt a ship
   (session.h). */
SESSION_STATE(collision,
    SESSION_VAR(enemy_hurt_at)
    SESSION_VAR(last_auto_mine_time) SESSION_VAR(last_manual_mine_time) SESSION_VAR(auto_chips)
    SESSION_VAR(hand_chips) SESSION_VAR(last_station_burn) SESSION_VAR(last_civilian_burn)
    SESSION_VAR(last_beam_damage_time) SESSION_VAR(last_burn))
