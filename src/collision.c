#include "collision.h"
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

static int check_collision_circle_rect(float cx, float cy, float radius, SDL_Rect rect) {
    float closestX = fmaxf(rect.x, fminf(cx, rect.x + rect.w));
    float closestY = fmaxf(rect.y, fminf(cy, rect.y + rect.h));
    float dx = cx - closestX;
    float dy = cy - closestY;
    return (dx * dx + dy * dy) < (radius * radius);
}

static int check_circle_point(float cx, float cy, float radius, float px, float py) {
    float dx = cx - px;
    float dy = cy - py;
    return (dx * dx + dy * dy) <= radius * radius;
}

// A rock worked out: it breaks apart about as big as it was.
static void rock_breaks(const Asteroid* rock) {
    float size = rock->radius / 22.0f;
    // A ring of shards flying out, in rock colours (the art is blue).
    vfx_spawn_tinted(VFX_SPACE, VFX_ROCK_SHARDS, rock->x, rock->y, 0.0f, size, 0,
                     (SDL_Color){ 230, 200, 170, 255 });
}

/* Bits of rock thrown off where a beam is cutting, a few a second rather
   than one a frame. Each beam keeps its own clock. */
static void beam_chips(Uint32* last, float x, float y, Vfx kind, Uint32 now) {
    if (now - *last < 140) return;
    *last = now;
    vfx_spawn(VFX_SPACE, kind, x, y, (float)(rand() % 628) / 100.0f, 0.8f, 0);
}

// What destroying a hostile costs or credits you. Only actual pirates count
// toward kill contracts -- murdering civilians and police is not bounty work.
static void hostile_destroyed(Enemy* enemy, PlayerShip* player,
                              Fragment fragments[], int fcount,
                              int threat_level, Uint32 now) {
    // The hull breaks up as its pack drew it, with a smaller blast round it.
    shipfx_wreck(fleet_hull((FleetArt)enemy->fleet, enemy->art)->sheet.path, enemy->flashy,
                 enemy->x, enemy->y, enemy->vx, enemy->vy, enemy->angle);
    vfx_blast(VFX_SPACE, enemy->x, enemy->y, enemy->vx * VFX_PER_FRAME, enemy->vy * VFX_PER_FRAME, 0.6f);
    switch (enemy->faction) {
        case FACTION_POLICE:
            bounty_add(BOUNTY_POLICE_KILL);
            break;
        case FACTION_CIVILIAN:
            bounty_add(BOUNTY_CIVILIAN_FINISH);
            // It was still a prospector carrying a hold, however it died.
            npc_drop_loot_at(enemy->x, enemy->y, enemy->vx, enemy->vy,
                             fragments, fcount, threat_level, now);
            credits_add(150 + rand() % 250);
            break;
        case FACTION_PIRATE:
        default:
            player->pirates_eliminated += 1;
            // What was aboard, or on their heads: more the deeper out they ran.
            credits_add(40 + threat_level * 30 + rand() % (20 + threat_level * 10));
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
static void hit_civilian(NpcMiner* miner, int damage,
                         Enemy enemies[], int ecount,
                         Fragment fragments[], int fcount,
                         int threat_level, Uint32 now) {
    NpcMiner wreck = *miner;   // the loot needs its position after it is cleared

    if (npc_take_damage(miner, damage, enemies, ecount)) {
        shipfx_wreck(fleet_hull((FleetArt)wreck.fleet, wreck.art)->sheet.path, wreck.flashy,
                     wreck.x, wreck.y, wreck.vx, wreck.vy, wreck.angle);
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

static void hurt_enemy(int j, int damage, int stun_ms) {
    Enemy* e = &hit.enemies[j];
    if (!e->alive) return;
    e->health -= damage;
    if (stun_ms > 0) e->stun_until = hit.now + (Uint32)stun_ms;
    if (e->health <= 0)
        hostile_destroyed(e, hit.player, hit.fragments, hit.fcount, hit.threat, hit.now);
}

static void hurt_miner(int j, int damage) {
    if (!hit.miners[j].alive) return;
    hit_civilian(&hit.miners[j], damage, hit.enemies, hit.ecount, hit.fragments, hit.fcount,
                 hit.threat, hit.now);
}

/* A blast: everyone inside it takes the whole of it, bar `spare` (enemy j+1,
   miner -(j+1)), the one it struck, which has had its hit already. */
static void splash(float x, float y, float radius, int damage, int spare) {
    float r2 = radius * radius;
    for (int j = 0; j < hit.ecount; j++) {
        if (!hit.enemies[j].alive || spare == j + 1) continue;
        float dx = hit.enemies[j].x - x, dy = hit.enemies[j].y - y;
        if (dx * dx + dy * dy < r2) hurt_enemy(j, damage, 0);
    }
    for (int j = 0; j < hit.ncount; j++) {
        if (!hit.miners[j].alive || spare == -(j + 1)) continue;
        float dx = hit.miners[j].x - x, dy = hit.miners[j].y - y;
        if (dx * dx + dy * dy < r2) hurt_miner(j, damage);
    }
}

// A shot of yours goes off where it is: its blast, and it is spent.
static void detonate(Projectile* p, int spare) {
    arms_shot_burst(p, p->x, p->y);
    if (p->splash > 0.0f) splash(p->x, p->y, p->splash, p->damage, spare);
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
        vfx_spawn(VFX_SPACE, VFX_LASER_HIT, p->x, p->y, p->angle, 1.0f, 0);
    } else if (p->splash > 0.0f) {
        // A direct hit, and the blast round it catches whoever else is near.
        if (id > 0) hurt_enemy(id - 1, p->damage, p->stun_ms);
        else        hurt_miner(-id - 1, p->damage);
        detonate(p, id);
        return 1;
    } else {
        arms_shot_burst(p, p->x, p->y);
    }
    if (id > 0) hurt_enemy(id - 1, p->damage, p->stun_ms);
    else        hurt_miner(-id - 1, p->damage);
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
    SDL_Rect player_rect = {
        (int)player->x,
        (int)player->y,
        player->width,
        player->height
    };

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
            hurt_enemy(strike.target, strike.damage, (int)strike.stun_ms);
        else if (strike.target < 0 && -strike.target - 1 < ncount)
            hurt_miner(-strike.target - 1, strike.damage);
    }

    // Projectile logic
    for (int i = 0; i < pcount; i++) {
        if (!projectiles[i].alive) continue;
        if (projectiles[i].detonate) { detonate(&projectiles[i], 0); continue; }

        // Player hit by projectile: shields first, then the hull.
        if (projectiles[i].owner == 1 && check_collision_circle_rect(projectiles[i].x, projectiles[i].y, 2.0f, player_rect)) {
            projectiles[i].alive = 0;

            // Shields take it as a ripple facing the shot; bare hull sparks.
            if (ship_get() && ship_get()->shield > 0)
                vfx_spawn(VFX_SPACE, VFX_SHIELD_HIT,
                          player->x + player->width / 2.0f, player->y + player->height / 2.0f,
                          projectiles[i].angle + 3.14159265f, 0.9f, 0);
            else
                vfx_spawn(VFX_SPACE, VFX_BULLET_HIT, projectiles[i].x, projectiles[i].y,
                          projectiles[i].angle, 1.0f, 0);

            int shield_was = ship_get() ? ship_get()->shield : 0;
            int damage = arms_absorb(ENEMY_SHOT_DAMAGE, player->x + player->width / 2.0f,
                                     player->y + player->height / 2.0f, projectiles[i].angle + 3.14159265f);
            int lost = ship_take_damage(damage, current_time);
            if (shield_was > 0 && ship_get() && ship_get()->shield == 0)   // the shield gives out
                vfx_spawn(VFX_SPACE, VFX_STATIC_BURST, player->x + player->width / 2.0f,
                          player->y + player->height / 2.0f, 0.0f, 0.8f, 0);
            if (lost) {
                // The hull is gone. Everything aboard goes with it.
                player->destroyed = 1;
                player->vx = player->vy = player->ax = player->ay = 0;
                cargo_clear();
                for (int j = 0; j < pcount; j++) projectiles[j].alive = 0;
                for (int j = 0; j < ecount; j++) enemies[j].alive = 0;
                return;
            }
            continue;
        }

        // Projectiles hit asteroids (but don't damage them). A wave rolls on through.
        for (int j = 0; j < acount && projectiles[i].kind != SHOT_WAVE; j++) {
            if (!asteroids[j].alive) continue;

            if (check_circle_point(
                asteroids[j].x, asteroids[j].y, asteroids[j].radius,
                projectiles[i].x, projectiles[i].y)) {
                if (projectiles[i].owner == 0 && projectiles[i].splash > 0.0f) {
                    detonate(&projectiles[i], 0);
                    break;
                }
                projectiles[i].alive = 0;
                vfx_spawn(VFX_SPACE, VFX_MINING_CHIP, projectiles[i].x, projectiles[i].y,
                          0.0f, 0.8f, 0);
                break;
            }
        }
    
        // Projectile hits a port itself
        int hit_port = 0;
        for (int s = 0; s < station_count() && projectiles[i].alive && projectiles[i].owner == 0; s++) {
            if (!station_is_alive(s)) continue;
            float dx = station_x(s) - projectiles[i].x;
            float dy = station_y(s) - projectiles[i].y;
            if (dx * dx + dy * dy < STATION_RADIUS * STATION_RADIUS) {
                if (projectiles[i].splash > 0.0f) arms_shot_burst(&projectiles[i], projectiles[i].x, projectiles[i].y);
                projectiles[i].alive = 0;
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

                float dx = miners[j].x - projectiles[i].x;
                float dy = miners[j].y - projectiles[i].y;
                float reach = ENEMY_HIT_RADIUS + projectiles[i].reach;
                if (dx * dx + dy * dy < reach * reach) {
                    if (shot_lands(&projectiles[i], -(j + 1))) break;
                }
            }
        }

        // Projectile hits enemy
        
        if (projectiles[i].alive && projectiles[i].owner == 0) {
            for (int j = 0; j < ecount; j++) {
                if (!enemies[j].alive) continue;

                float dx = enemies[j].x - projectiles[i].x;
                float dy = enemies[j].y - projectiles[i].y;
                float dist2 = dx * dx + dy * dy;
                float reach = ENEMY_HIT_RADIUS + projectiles[i].reach;

                if (dist2 < reach * reach) {
                    if (shot_lands(&projectiles[i], j + 1)) break;
                }
            }
        }
    }

    // Mining beam logic. Two independent beams may be cutting at once: the
    // auto-miner works rock on its own, while the hand-aimed laser still fires
    // whenever its trigger is held and is the only one that will hit a pirate.
    for (int i = 0; i < acount; i++)
        asteroids[i].being_mined = 0;

    static Uint32 last_auto_mine_time = 0;
    static Uint32 last_manual_mine_time = 0;

    if (player->mining_range > 0.0f) {
        if (player->mining_auto) {
            MiningBeam beam = mining_trace_auto(player, asteroids, acount);
            if (beam.hit) {
                Asteroid* target = &asteroids[beam.index];
                target->being_mined = 1;
                static Uint32 auto_chips = 0;
                beam_chips(&auto_chips, beam.end_x, beam.end_y, VFX_MINING_CHIP, current_time);

                if (current_time - last_auto_mine_time >= (Uint32)MINING_CUT_MS[player->mining_size & 3]) {
                    last_auto_mine_time = current_time;
                    target->hits_taken++;
                    if (target->hits_taken >= target->hits_required) {
                        int yield = (int)(target->radius) / 2;
                        target->alive = 0;
                        rock_breaks(target);
                        fragments_burst(fragments, fcount, target->x, target->y,
                                        target->vx, target->vy,
                                        target->composition, yield, current_time);
                    }
                }
            }
        }

        if (player->mining_manual) {
            MiningBeam beam = mining_trace_aimed(player, asteroids, acount,
                                                 enemies, ecount, miners, ncount);

            static Uint32 hand_chips = 0;
            if (beam.hit)
                beam_chips(&hand_chips, beam.end_x, beam.end_y,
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
                        fragments_burst(fragments, fcount, target->x, target->y,
                                        target->vx, target->vy,
                                        target->composition, yield, current_time);
                    }
                }
            } else if (beam.hit && beam.kind == BEAM_HIT_STATION) {
                static Uint32 last_station_burn = 0;
                if (current_time - last_station_burn >= MINING_BEAM_TICK_MS) {
                    last_station_burn = current_time;
                    if (station_take_damage(beam.index, MINING_BEAM_HURTS[player->mining_size & 3], fragments, fcount, current_time))
                        vfx_blast(VFX_SPACE, station_x(beam.index), station_y(beam.index), 0.0f, 0.0f, 2.0f);
                }
            } else if (beam.hit && beam.kind == BEAM_HIT_NPC) {
                static Uint32 last_civilian_burn = 0;
                if (current_time - last_civilian_burn >= MINING_BEAM_TICK_MS) {
                    last_civilian_burn = current_time;
                    hit_civilian(&miners[beam.index], MINING_BEAM_HURTS[player->mining_size & 3],
                                 enemies, ecount, fragments, fcount,
                                 threat_level, current_time);
                }
            } else if (beam.hit && beam.kind == BEAM_HIT_ENEMY) {
                // Its own cadence, so burning a pirate never starves the rock
                // mining timer and vice versa.
                static Uint32 last_beam_damage_time = 0;
                if (current_time - last_beam_damage_time >= MINING_BEAM_TICK_MS) {
                    last_beam_damage_time = current_time;

                    Enemy* target = &enemies[beam.index];
                    target->health -= MINING_BEAM_HURTS[player->mining_size & 3];
                    if (target->health <= 0)
                        hostile_destroyed(target, player, fragments, fcount,
                                          threat_level, current_time);
                }
            }
        }
    }

    /* A beam laser mid-burst burns whatever ship or port it reaches, a tick
       at a time. Rock only stops it: it is a weapon, not a mining tool. */
    if (player->beam_firing) {
        static Uint32 last_burn = 0;
        PlayerShip probe = *player;
        probe.mining_range = BEAM_LASER_RANGE[player->beam_size & 3];
        MiningBeam beam = mining_trace_aimed(&probe, asteroids, acount, enemies, ecount, miners, ncount);
        int hurt = BEAM_LASER_HURTS[player->beam_size & 3];
        if (beam.hit && current_time - last_burn >= BEAM_LASER_TICK_MS) {
            last_burn = current_time;
            vfx_spawn(VFX_SPACE, beam.kind == BEAM_HIT_ASTEROID ? VFX_MINING_CHIP : VFX_HIT_SPARK,
                      beam.end_x, beam.end_y, (float)(rand() % 628) / 100.0f, 0.7f, 0);
            switch (beam.kind) {
                case BEAM_HIT_ENEMY: {
                    Enemy* target = &enemies[beam.index];
                    target->health -= hurt;
                    if (target->health <= 0)
                        hostile_destroyed(target, player, fragments, fcount, threat_level, current_time);
                    break;
                }
                case BEAM_HIT_NPC:
                    hit_civilian(&miners[beam.index], hurt, enemies, ecount, fragments, fcount,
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

        float dx = (player->x + player->width / 2.0f) - miners[i].x;
        float dy = (player->y + player->height / 2.0f) - miners[i].y;
        float dist_sq = dx * dx + dy * dy;
        float min_dist = ENEMY_HIT_RADIUS + player->width / 2.0f;
        if (dist_sq >= min_dist * min_dist) continue;

        float dist = sqrtf(dist_sq);
        if (dist < 0.01f) dist = 0.01f;
        float nx = dx / dist, ny = dy / dist;

        float dot = (player->vx - miners[i].vx) * nx + (player->vy - miners[i].vy) * ny;
        if (dot >= 0.0f) continue;   // already separating

        player->vx -= dot * nx;
        player->vy -= dot * ny;

        float closing = -dot;
        vfx_spawn(VFX_SPACE, VFX_CLASH, miners[i].x + nx * dist * 0.5f, miners[i].y + ny * dist * 0.5f,
                  0.0f, 0.8f, 0);
        int damage = (closing > RAM_DAMAGE_THRESHOLD)
                   ? (int)((closing - RAM_DAMAGE_THRESHOLD) * RAM_DAMAGE_PER_SPEED)
                   : 1;   // even a nudge counts as an assault
        hit_civilian(&miners[i], damage, enemies, ecount,
                     fragments, fcount, threat_level, current_time);

        if (ship_take_damage(damage, current_time)) {
            player->destroyed = 1;
            player->vx = player->vy = player->ax = player->ay = 0;
            cargo_clear();
            for (int j = 0; j < pcount; j++) projectiles[j].alive = 0;
            for (int j = 0; j < ecount; j++) enemies[j].alive = 0;
            return;
        }
    }

    // Asteroid logic
    for (int i = 0; i < acount; i++) {
        if (!asteroids[i].alive) continue;

        // Player-asteroid elastic collision
        float dx = (player->x + player->width / 2.0f) - asteroids[i].x;
        float dy = (player->y + player->height / 2.0f) - asteroids[i].y;
        float dist_sq = dx * dx + dy * dy;
        float min_dist = asteroids[i].radius + player->width / 2.0f;

        if (dist_sq < min_dist * min_dist) {
            float dist = sqrtf(dist_sq);
            if (dist == 0) dist = 0.01f; // avoid division by zero

            float nx = dx / dist;
            float ny = dy / dist;

            float relative_vx = player->vx - asteroids[i].vx;
            float relative_vy = player->vy - asteroids[i].vy;
            float dot = relative_vx * nx + relative_vy * ny;

            if (dot < 0) {
                float impulse = 1.0f * dot;  // rescalable to tune feeling

                player->vx -= impulse * nx;
                player->vy -= impulse * ny;

                // Asteroid gains a small amount of motion
                asteroids[i].vx += 0.1f * impulse * nx;
                asteroids[i].vy += 0.1f * impulse * ny;

                // Hitting rock hurts, in proportion to how hard you hit it. The
                // impulse above flips the approach into a separation, so a given
                // impact can only be charged once.
                float closing = -dot;
                if (closing > RAM_DAMAGE_THRESHOLD)
                    vfx_spawn(VFX_SPACE, VFX_CLASH, asteroids[i].x + nx * asteroids[i].radius,
                              asteroids[i].y + ny * asteroids[i].radius, 0.0f, 0.8f, 0);
                if (closing > RAM_DAMAGE_THRESHOLD) {
                    int damage = (int)((closing - RAM_DAMAGE_THRESHOLD) * RAM_DAMAGE_PER_SPEED);
                    if (damage > 0 && ship_take_damage(damage, current_time)) {
                        player->destroyed = 1;
                        player->vx = player->vy = player->ax = player->ay = 0;
                        cargo_clear();
                        for (int j = 0; j < pcount; j++) projectiles[j].alive = 0;
                        for (int j = 0; j < ecount; j++) enemies[j].alive = 0;
                        return;
                    }
                }
            }
        }
         
        // Enemy-asteroid elastic collision
        for(int j = 0; j < ecount; j++) {
            if (!enemies[j].alive) continue;

            // Enemy positions are their centers, and their bodies are the
            // same size the guns see, so rocks stop at the visible hull.
            float dx = enemies[j].x - asteroids[i].x;
            float dy = enemies[j].y - asteroids[i].y;
            float dist_sq = dx * dx + dy * dy;

            float min_dist = asteroids[i].radius + ENEMY_HIT_RADIUS;

            if (dist_sq < min_dist * min_dist) {
                float dist = sqrtf(dist_sq);
                if (dist == 0) dist = 0.01f; // avoid division by zero

                float nx = dx / dist;
                float ny = dy / dist;

                float relative_vx = enemies[j].vx - asteroids[i].vx;
                float relative_vy = enemies[j].vy - asteroids[i].vy;
                float dot = relative_vx * nx + relative_vy * ny;

                if (dot < 0) {
                    float impulse = 1.0f * dot;  

                    enemies[j].vx -= impulse * nx;
                    enemies[j].vy -= impulse * ny;

                    // Asteroid gains a small amount of motion
                    asteroids[i].vx += 0.1f * impulse * nx;
                    asteroids[i].vy += 0.1f * impulse * ny;
                }
            }
        }

        // collision between asteroids 
        for (int j = i + 1; j < acount; j++) {
            if (!asteroids[j].alive) continue;

            float dx = asteroids[j].x - asteroids[i].x;
            float dy = asteroids[j].y - asteroids[i].y;
            float dist2 = dx * dx + dy * dy;
            float rsum = asteroids[i].radius + asteroids[j].radius;

            if (dist2 < rsum * rsum && dist2 > 0.01f) {
                float dist = sqrtf(dist2);
                float nx = dx / dist;
                float ny = dy / dist;

                // Simple elastic velocity exchange along normal
                float dvx = asteroids[j].vx - asteroids[i].vx;
                float dvy = asteroids[j].vy - asteroids[i].vy;
                float dot = dvx * nx + dvy * ny;

                if (dot < 0) {
                    // --- Mass-based elastic impulse ---
                    float mass_i = asteroids[i].radius;
                    float mass_j = asteroids[j].radius;
                    float total_mass = mass_i + mass_j;

                    // Classic elastic collision response
                    float impulse = (-0.01f * dot) / total_mass;

                    asteroids[i].vx -= impulse * mass_j * nx;
                    asteroids[i].vy -= impulse * mass_j * ny;
                    asteroids[j].vx += impulse * mass_i * nx;
                    asteroids[j].vy += impulse * mass_i * ny;
                }
                if (rsum - dist > 1.0f) {
                    float overlap = 0.1f * (rsum - dist);  // even smaller push
                    asteroids[i].x -= nx * overlap;
                    asteroids[i].y -= ny * overlap;
                    asteroids[j].x += nx * overlap;
                    asteroids[j].y += ny * overlap;
                }
            }
        }
        /* 
        // check if asteroids hit edge of screen
        if (asteroids[i].x - asteroids[i].radius < 0) {
            asteroids[i].x = asteroids[i].radius;
            asteroids[i].vx *= -1;
        } else if (asteroids[i].x + asteroids[i].radius > 1920) {
            asteroids[i].x = 1920 - asteroids[i].radius;
            asteroids[i].vx *= -1;
        }

        if (asteroids[i].y - asteroids[i].radius < 0) {
            asteroids[i].y = asteroids[i].radius;
            asteroids[i].vy *= -1;
        } else if (asteroids[i].y + asteroids[i].radius > 1080) {
            asteroids[i].y = 1080 - asteroids[i].radius;
            asteroids[i].vy *= -1;
        }
        */
    }
}

