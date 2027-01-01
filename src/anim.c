#include "field.h"
#include <math.h>
#include "anim.h"
#include "damage.h"
#include "spawn.h"
#include "difficulty.h"
#include "arms.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#include "projectile.h"
#include "fleetart.h"

/* Re-squares the hull's axes: rounding creeps in a turn at a time, and left
   alone forward and up would drift off right angles. */
static void square_axes(PlayerShip* player) {
    player->fwd = v3norm(player->fwd);
    Vec3 right = v3norm(v3cross(player->up, player->fwd));
    player->up = v3cross(player->fwd, right);
    player->angle = atan2f(player->fwd.y, player->fwd.x);
}

void player_reset_attitude(PlayerShip* player) {
    player->fwd = v3(0.0f, -1.0f, 0.0f);   // nose toward the old map's top
    player->up  = v3(0.0f, 0.0f, 1.0f);
    player->spin = 0.0f;
    square_axes(player);
}

Vec3 player_right(const PlayerShip* player) {
    return v3cross(player->up, player->fwd);
}

void player_turn(PlayerShip* player, float pitch, float yaw, float roll) {
    if (v3dot(player->fwd, player->fwd) < 0.5f) player_reset_attitude(player);
    Vec3 right = player_right(player);
    // Each about the hull's own axes: pitch tips the nose toward up, yaw
    // toward right, roll swings up toward right.
    if (pitch != 0.0f) v3turn_pair(&player->fwd, &player->up, pitch);
    if (yaw   != 0.0f) v3turn_pair(&player->fwd, &right, yaw);
    if (roll  != 0.0f) v3turn_pair(&player->up, &right, roll);
    player->spin = 0.0f;
    square_axes(player);
}

static float clampf(float v, float m) { return v > m ? m : v < -m ? -m : v; }

void player_turn_newtonian(PlayerShip* player, float pitch, float yaw, float roll,
                           float shove_pitch, float shove_yaw, int brake, float agility) {
    // A handier hull both spins up quicker and tops out faster.
    Vec3* w = &player->rot;
    w->x = clampf(w->x + (pitch * PLAYER_TURN_THRUST + shove_pitch) * agility, PLAYER_SPIN_MAX * agility);
    w->y = clampf(w->y + (yaw * PLAYER_TURN_THRUST + shove_yaw) * agility, PLAYER_SPIN_MAX * agility);
    w->z = clampf(w->z + roll * PLAYER_ROLL_THRUST * agility, PLAYER_ROLL_MAX * agility);
    if (brake) *w = v3scale(*w, PLAYER_SPIN_BRAKE);
    Vec3 keep = *w;
    player_turn(player, keep.x, keep.y, keep.z);   // which clears the 2D spin, not this
}


// Moves `v` toward `target` by at most `step`.
static float approach(float v, float target, float step) {
    if (v < target) return v + step < target ? v + step : target;
    return v - step > target ? v - step : target;
}

/* One axis of the flight computer, moving or turning: `v` on it, `push` what
   the stick burns this frame (as Newtonian), `damp` the computer's own
   damping. Let go, it damps. Pushed with the drift, a Newtonian burn. Pushed
   against it, the harder of the two -- so a full counter-burn is FA off's,
   and a gentle one never stops sooner than letting go would. */
static float assist_step(float v, float push, float damp) {
    if (push == 0.0f) return approach(v, 0.0f, damp);
    if (push * v < 0.0f && fabsf(push) < damp) return approach(v, 0.0f, damp);
    return v + push;
}

void player_turn_assisted(PlayerShip* player, float pitch, float yaw, float roll,
                          float shove_pitch, float shove_yaw, int brake, float agility) {
    Vec3* w = &player->rot;
    float push[3] = { (pitch * PLAYER_TURN_THRUST + shove_pitch) * agility,
                      (yaw * PLAYER_TURN_THRUST + shove_yaw) * agility,
                      roll * PLAYER_ROLL_THRUST * agility };
    float top[3]  = { PLAYER_SPIN_MAX * agility, PLAYER_SPIN_MAX * agility, PLAYER_ROLL_MAX * agility };
    float damp[3] = { PLAYER_TURN_THRUST * agility * ASSIST_TURN_DAMPING, PLAYER_TURN_THRUST * agility * ASSIST_TURN_DAMPING,
                      PLAYER_ROLL_THRUST * agility * ASSIST_TURN_DAMPING };
    float* rate[3] = { &w->x, &w->y, &w->z };
    for (int k = 0; k < 3; k++)
        *rate[k] = clampf(assist_step(*rate[k], push[k], damp[k]), top[k]);
    if (brake) *w = v3scale(*w, PLAYER_SPIN_BRAKE);   // the brake, as Newtonian
    Vec3 keep = *w;
    player_turn(player, keep.x, keep.y, keep.z);
}

static Vec3 local_to_world(const PlayerShip* player, float forward, float strafe, float lift) {
    return v3add(v3add(v3scale(player->fwd, forward), v3scale(player_right(player), strafe)),
                 v3scale(player->up, lift));
}

static void coast(PlayerShip* player) {
    player->x += player->vx;
    player->y += player->vy;
    player->z += player->vz;
}


/* One axis of assisted flight: `v` along it, the stick's `push` (-1..1) on
   thrusters of `thrust`. Pushed, a Newtonian burn; let go, the computer damps it. */
static float assist_axis(float v, float push, float thrust) {
    return assist_step(v, thrust * push, thrust * ASSIST_DAMPING);
}

void player_move_assisted(PlayerShip* player, float forward, float strafe, float lift,
                          float throttle, int boost, int brake) {
    /* The stick burns the same thrusters as Newtonian, just as hard, in the
       hull's axes. What the computer adds: on any axis you are not pushing
       it damps the drift away with ASSIST_DAMPING of those thrusters. There
       is no top speed, as Newtonian. A throttle lever asks it for a speed along the nose instead, and it
       burns to it at full and holds it. */
    float main = player->thrust * NEWTONIAN_THRUST_SHARE * (boost ? 1.5f : 1.0f);
    float side = main * LATERAL_SHARE;
    Vec3 v = v3(player->vx, player->vy, player->vz), rt = player_right(player);
    float along = v3dot(v, player->fwd), across = v3dot(v, rt), above = v3dot(v, player->up);

    float new_along;
    if (throttle > 0.0f && forward == 0.0f) {
        float want = throttle * ASSIST_LEVER_TOP;
        new_along = approach(along, want, along > want ? main * ASSIST_DAMPING : main);
    } else {
        new_along = assist_axis(along, forward, main);
    }
    float new_across = assist_axis(across, strafe, side);
    float new_above  = assist_axis(above,  lift,   side);

    Vec3 nv = v3add(v3add(v3scale(player->fwd, new_along), v3scale(rt, new_across)), v3scale(player->up, new_above));
    if (brake) nv = v3scale(nv, player->damping);   // the brake, as Newtonian
    player->ax = nv.x - player->vx;
    player->ay = nv.y - player->vy;
    player->vx = nv.x;
    player->vy = nv.y;
    player->vz = nv.z;
    coast(player);
}

void player_move_newtonian(PlayerShip* player, float forward, float strafe, float lift,
                           int boost, int brake) {
    float thrust = player->thrust * NEWTONIAN_THRUST_SHARE * (boost ? 1.5f : 1.0f);
    // Thrust is in the hull's axes: where it points is where the burn goes.
    Vec3 push = v3scale(local_to_world(player, forward, strafe * LATERAL_SHARE, lift * LATERAL_SHARE), thrust);
    player->ax = push.x;
    player->ay = push.y;
    player->vx += push.x;
    player->vy += push.y;
    player->vz += push.z;
    if (brake) {
        player->vx *= player->damping;
        player->vy *= player->damping;
        player->vz *= player->damping;
    }
    coast(player);
}

// Split screen: out of range of every ship out there (field.h).
int out_of_range(float x, float y, float z, float fx, float fy, float fz, float radius) {
    return field_far(x, y, z, fx, fy, fz, radius);
}

void update_asteroids(Asteroid asteroids[], int count, float focus_x, float focus_y, float focus_z) {
    for (int i = 0; i < count; i++) {
        if (!asteroids[i].alive) continue;

        asteroids[i].x += asteroids[i].vx;
        asteroids[i].y += asteroids[i].vy;
        asteroids[i].z += asteroids[i].vz;
        asteroids[i].angle += asteroids[i].spin;

        // Recycle rocks that have drifted well past the view, so the field
        // keeps regenerating ahead of wherever the ship is heading.
        if (out_of_range(asteroids[i].x, asteroids[i].y, asteroids[i].z,
                         focus_x, focus_y, focus_z, spawn_rock_despawn()))
            asteroids[i].alive = 0;
    }
}

// The way a heading and a pitch point.
Vec3 heading_dir(float angle, float pitch) {
    float c = cosf(pitch);
    return v3(cosf(angle) * c, sinf(angle) * c, sinf(pitch));
}

/* Whose round a hostile fires: the line its hull comes from. */
static int enemy_fleet(const Enemy* enemy) {
    return enemy->fleet;   // their line's own rounds
}

// A hostile's round, out of its nose along `dir`.
static void enemy_fires(const Enemy* enemy, Projectile projectiles[], Vec3 dir) {
    Projectile* p = spawn_projectile(projectiles, enemy->x, enemy->y, enemy->z, dir,
                                     enemy->vx, enemy->vy, enemy->vz, 1, enemy_fleet(enemy));
    // The worse the crew, the harder; and the further out, harder again.
    if (p) p->damage = (int)(pirate_rank(enemy->rank)->shot_damage * pirate_threat_damage(difficulty_level()) + 0.5f);
}

static float frand01(void) { return (float)(rand() % 10000) / 10000.0f; }

enum { ENEMY_AI_WANDER, ENEMY_AI_ATTACK, ENEMY_AI_EXTEND };

void update_enemy(Enemy* enemy, const PlayerShip* player, Projectile projectiles[], int max_projectiles) {
    if (!enemy->alive) return;
    if (enemy->max_shield > 0)
        damage_regen(&enemy->shield, enemy->max_shield, enemy->shield_hit_at, &enemy->shield_tick, SDL_GetTicks());

    // Shot down far enough, it loses control for good.
    if (enemy->type == ENEMY_BASIC &&
        enemy->health <= (int)(enemy->max_health * ENEMY_CRIPPLE_FRACTION)) {
        enemy->type = ENEMY_CRIPPLED;
        float rate = CRIPPLED_SPIN_MIN + (CRIPPLED_SPIN_MAX - CRIPPLED_SPIN_MIN) * (rand() % 100) / 100.0f;
        enemy->spin = (rand() % 2) ? rate : -rate;
        enemy->last_shot_time = SDL_GetTicks();
    }

    // Stalled by an ion pulse or an EMP: it drifts, guns quiet.
    if (enemy->stun_until && SDL_GetTicks() < enemy->stun_until) {
        enemy->vx *= 0.97f;
        enemy->vy *= 0.97f;
        enemy->vz *= 0.97f;
        enemy->x += enemy->vx;
        enemy->y += enemy->vy;
        enemy->z += enemy->vz;
        enemy->angle += 0.01f;
        return;
    }

    if (enemy->type == ENEMY_CRIPPLED) {
        // Tumbling on what momentum it had, the odd thruster kicking it off line.
        enemy->vx = enemy->vx * CRIPPLED_DRAG + ((rand() % 21) - 10) * CRIPPLED_KICK;
        enemy->vy = enemy->vy * CRIPPLED_DRAG + ((rand() % 21) - 10) * CRIPPLED_KICK;
        enemy->vz = enemy->vz * CRIPPLED_DRAG + ((rand() % 21) - 10) * CRIPPLED_KICK;
        enemy->x += enemy->vx;
        enemy->y += enemy->vy;
        enemy->z += enemy->vz;
        enemy->angle += enemy->spin;
        enemy->pitch = sinf(enemy->angle * 0.7f) * 1.2f;   // end over end, as well as round

        // The trigger is jammed on and off: rounds go wherever the nose is.
        Uint32 now = SDL_GetTicks();
        Uint32 gap = CRIPPLED_SHOT_MIN_MS + (Uint32)(rand() % (CRIPPLED_SHOT_MAX_MS - CRIPPLED_SHOT_MIN_MS));
        if (now - enemy->last_shot_time >= gap) {
            Vec3 dir = v3scatter(heading_dir(enemy->angle, enemy->pitch), 0.3f, frand01(), frand01());
            enemy_fires(enemy, projectiles, dir);
            enemy->last_shot_time = now;
        }
        return;
    }


    Uint32 now = SDL_GetTicks();
    Vec3 here = v3(enemy->x, enemy->y, enemy->z);
    Vec3 nose = heading_dir(enemy->angle, enemy->pitch);

    // How handy this one is: the faster, the tighter it turns too.
    float skill = enemy->speed;                         // 0.2 .. 1.2 from its spawn
    float k = (skill - 0.2f) > 0.0f ? (skill - 0.2f) : 0.0f;
    if (k > 1.0f) k = 1.0f;
    float cruise = ENEMY_CRUISE + ENEMY_CRUISE_SKILL * k;
    float turn_rate = ENEMY_TURN_RATE + ENEMY_TURN_SKILL * k;

    // Where it thinks you are: nowhere while you are cloaked, and on the
    // decoy while one is up.
    float px, py, pz;
    int sees = arms_enemy_target(player, &px, &py, &pz);
    Vec3 target = v3(px, py, pz);
    Vec3 to = v3sub(target, here);
    float dist = v3len(to);

    /* Where to point to meet you: where you will be by the time it, or its
       rounds, get there. Its own shots leave at its speed and then some. */
    Vec3 aim = target;
    if (sees) {
        float closing = cruise + 1.8f;
        float t = dist / closing;
        if (t > 90.0f) t = 90.0f;
        aim = v3add(target, v3scale(v3(player->vx, player->vy, player->vz), t));
    }
    Vec3 to_aim = v3sub(aim, here);
    float aim_dist = v3len(to_aim);
    Vec3 aim_dir = aim_dist > 0.01f ? v3scale(to_aim, 1.0f / aim_dist) : nose;

    // What it is doing: running you down, breaking off after a pass, or wandering.
    if (!sees) {
        enemy->ai_mode = ENEMY_AI_WANDER;
    } else if (enemy->ai_mode == ENEMY_AI_WANDER) {
        enemy->ai_mode = ENEMY_AI_ATTACK;
    }
    if (enemy->ai_mode == ENEMY_AI_ATTACK) {
        // Too close, or gone past you: break off, out to one side of its line.
        float ahead = dist > 0.01f ? v3dot(to, nose) / dist : 1.0f;
        if (dist < ENEMY_BREAK_RANGE || (dist < ENEMY_BREAK_RANGE * 2.2f && ahead < 0.2f)) {
            Vec3 side = v3perp(nose);
            float a = frand01() * 6.2831853f;
            side = v3add(v3scale(side, cosf(a)), v3scale(v3cross(nose, side), sinf(a)));
            enemy->ai_dir = v3norm(v3add(nose, v3scale(side, 0.35f)));   // on past, a little off its line
            enemy->ai_mode = ENEMY_AI_EXTEND;
            enemy->ai_until = now + 1400 + (Uint32)(rand() % 1400);
        }
    } else if (enemy->ai_mode == ENEMY_AI_EXTEND) {
        // Out far enough, or long enough: come round for another run.
        if (dist > ENEMY_EXTEND_RANGE || now >= enemy->ai_until) enemy->ai_mode = ENEMY_AI_ATTACK;
    }

    // The way it wants its nose.
    Vec3 want;
    if (enemy->ai_mode == ENEMY_AI_ATTACK) {
        want = aim_dir;
    } else if (enemy->ai_mode == ENEMY_AI_EXTEND) {
        want = enemy->ai_dir;
    } else {
        // Nobody to fight: a slow lazy curve.
        enemy->jitter_angle += 0.004f;
        Vec3 side = v3perp(nose);
        want = v3norm(v3add(nose, v3scale(side, 0.25f * sinf(enemy->jitter_angle))));
    }

    /* Your beam on it: it eases its nose off to the side, out of the line. */
    if (ENEMY_DODGE && player->mining_manual && player->mining_range > 0.0f) {
        Vec3 b = player->fwd;
        Vec3 l = v3sub(here, v3(player->x + player->width / 2.0f, player->y + player->height / 2.0f, player->z));
        float along = v3dot(l, b);
        if (along > 0.0f && along < player->mining_range) {
            Vec3 off = v3sub(l, v3scale(b, along));
            float span = v3len(off);
            if (span < BEAM_AVOID_RADIUS * 2.0f) {
                Vec3 side = span > 0.01f ? v3scale(off, 1.0f / span) : v3perp(b);
                want = v3norm(v3add(want, v3scale(side, 0.8f)));
            }
        }
    }

    /* A round that passes close may make it jink: one way, held a moment,
       then not again for a while -- a break you can see and follow, not a
       twitch with every shot. */
    if (ENEMY_DODGE && now >= enemy->jink_until + ENEMY_JINK_REST_MS) {
        for (int i = 0; i < max_projectiles; i++) {
            const Projectile* p = &projectiles[i];
            if (!p->alive || p->owner != 0) continue;
            Vec3 d = v3sub(here, v3(p->x, p->y, p->z));
            float d2 = v3dot(d, d);
            if (d2 > ENEMY_JINK_PASS * ENEMY_JINK_PASS * 4.0f) continue;
            Vec3 pv = v3(p->vx, p->vy, p->vz);
            float pl = v3len(pv);
            if (pl < 0.01f || v3dot(pv, d) <= 0.0f) continue;   // going away from it
            Vec3 pd = v3scale(pv, 1.0f / pl);
            Vec3 off = v3sub(d, v3scale(pd, v3dot(d, pd)));
            float miss = v3len(off);
            if (miss > ENEMY_JINK_PASS) continue;
            // Seen it: one roll of the dice for this rest, jink or not.
            enemy->jink_until = now;
            if (frand01() < ENEMY_JINK_CHANCE) {
                Vec3 side = miss > 0.01f ? v3scale(off, 1.0f / miss) : v3perp(pd);
                enemy->jink_dir = side;
                enemy->jink_until = now + ENEMY_JINK_MS;
            }
            break;
        }
    }
    if (ENEMY_DODGE && now < enemy->jink_until)
        want = v3norm(v3add(want, v3scale(enemy->jink_dir, 1.2f)));

    // Bring the nose round toward that, no faster than it can turn.
    float c = v3dot(nose, want);
    if (c > 1.0f) c = 1.0f;
    if (c < -1.0f) c = -1.0f;
    float gap = acosf(c);
    if (gap > 1e-4f) {
        Vec3 across = v3sub(want, v3scale(nose, c));
        if (v3len(across) < 1e-4f) across = v3perp(nose);   // dead astern: either way round
        across = v3norm(across);
        float step = gap < turn_rate ? gap : turn_rate;
        nose = v3norm(v3add(v3scale(nose, cosf(step)), v3scale(across, sinf(step))));
    }
    // Never straight up or down, where a heading means nothing.
    if (nose.z > 0.97f || nose.z < -0.97f) {
        nose.z = nose.z > 0.0f ? 0.97f : -0.97f;
        float flat = sqrtf(nose.x * nose.x + nose.y * nose.y);
        float keep = sqrtf(1.0f - 0.97f * 0.97f);
        if (flat > 1e-4f) { nose.x *= keep / flat; nose.y *= keep / flat; }
        else              { nose.x = keep; nose.y = 0.0f; }
    }
    enemy->angle = atan2f(nose.y, nose.x);
    enemy->pitch = asinf(nose.z);

    // Throttle: burners on to run down a far target, eased off close in.
    float throttle = cruise;
    if (enemy->ai_mode == ENEMY_AI_ATTACK && dist > ENEMY_EXTEND_RANGE * 1.5f) throttle *= ENEMY_BURNER;
    if (enemy->ai_mode == ENEMY_AI_WANDER) throttle *= 0.5f;

    // Momentum swings onto the nose a little at a time: it carries through turns.
    Vec3 v = v3(enemy->vx, enemy->vy, enemy->vz);
    v = v3add(v3scale(v, 1.0f - ENEMY_GRIP), v3scale(nose, throttle * ENEMY_GRIP));
    enemy->vx = v.x;
    enemy->vy = v.y;
    enemy->vz = v.z;
    enemy->x += enemy->vx;
    enemy->y += enemy->vy;
    enemy->z += enemy->vz;

    // Guns down the nose: only when it is pointing where you will be.
    if (sees && enemy->ai_mode == ENEMY_AI_ATTACK && dist < ENEMY_FIRE_RANGE &&
        v3dot(nose, aim_dir) > cosf(ENEMY_FIRE_CONE) &&
        (now - enemy->last_shot_time) >= pirate_rank(enemy->rank)->fire_ms) {
        float spread = arms_enemy_spread();   // chaff in the air throws it off
        Vec3 dir = spread > 0.0f ? v3scatter(nose, spread, frand01(), frand01()) : nose;
        enemy_fires(enemy, projectiles, dir);
        enemy->last_shot_time = now;
    }
}


void update_enemies(Enemy enemies[], int ecount, const PlayerShip* player, Projectile projectiles[], int max_projectiles) {
    float px = player->x + player->width / 2.0f;
    float py = player->y + player->height / 2.0f;

    // Pirates persist well past the edge of the view; they only give up once
    // they are far enough away to be irrelevant to the fight.
    for (int i = 0; i < ecount; i++) {
        if (!enemies[i].alive) continue;
        if (out_of_range(enemies[i].x, enemies[i].y, enemies[i].z, px, py, player->z,
                         spawn_enemy_despawn()))
            enemies[i].alive = 0;
    }

    // Split screen: each goes after the ship nearest it, in that ship's pass.
    for (int i = 0; i < ecount; i++) {
        if (!enemies[i].alive) continue;
        if (field_ship_count() > 1 &&
            field_nearest(enemies[i].x, enemies[i].y, enemies[i].z) != field_pass()) continue;
        update_enemy(&enemies[i], player, projectiles, max_projectiles);
    }
}

/* Streak stars are a parallax layer now: the renderer tiles and trails them
   from the camera's motion, so they no longer scroll under their own power. */



void track_jets(float vx, float vy, float angle, float last[3], float jet[3]) {
    const float reference = 0.05f;   // a change of speed this big a frame is a full burn
    float dvx = vx - last[0], dvy = vy - last[1];
    float da = angle - last[2];
    while (da >  3.1415927f) da -= 6.2831853f;
    while (da < -3.1415927f) da += 6.2831853f;
    last[0] = vx; last[1] = vy; last[2] = angle;

    float nx = cosf(angle), ny = sinf(angle);
    float now[3] = {
        (dvx * nx + dvy * ny) / reference,
        (dvx * -ny + dvy * nx) / reference,
        da * 25.0f,
    };
    // Cruising nose first takes a steady burn against drag, as far as the eye knows.
    float along = vx * nx + vy * ny;
    if (along > 0.3f && now[0] < 0.4f) now[0] = 0.4f;
    for (int i = 0; i < 3; i++) {
        float v = now[i] > 1.0f ? 1.0f : now[i] < -1.0f ? -1.0f : now[i];
        float faded = jet[i] * 0.85f;
        jet[i] = fabsf(v) >= fabsf(faded) ? v : faded;
    }
}
