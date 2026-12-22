#include <math.h>
#include "anim.h"
#include "arms.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#include "projectile.h"
#include "fleetart.h"

void turn_player_ship(PlayerShip* player, float turn) {
    player->spin = 0.0f;                  // no rotational momentum in this mode
    player->angle += turn * RATE_TURN_SPEED;

    if (player->angle >  (float)M_PI * 2.0f) player->angle -= (float)M_PI * 2.0f;
    if (player->angle < -(float)M_PI * 2.0f) player->angle += (float)M_PI * 2.0f;
}

void ship_local_axes(const PlayerShip* player, float forward, float strafe,
                     float* world_x, float* world_y) {
    // The nose points along `angle`; the starboard beam is a quarter turn off.
    float nose_x = cosf(player->angle), nose_y = sinf(player->angle);
    *world_x = nose_x * forward + -nose_y * strafe;
    *world_y = nose_y * forward +  nose_x * strafe;
}

void move_player_ship_simple(PlayerShip* player, float dir_x, float dir_y, int boost) {
    float speed = SIMPLE_SPEED;
    if (boost) speed *= 1.5f;

    // The stick is a velocity to settle into rather than one to hold exactly:
    // easing toward it gives the hull a little weight without asking the player
    // to fly it off again afterwards.
    float target_vx = dir_x * speed;
    float target_vy = dir_y * speed;

    // Stronger thrusters, or a lighter hull, settle into it sooner.
    float response = SIMPLE_RESPONSE * player->thrust / SIMPLE_BASE_THRUST;
    if (response > 0.3f) response = 0.3f;
    player->ax = (target_vx - player->vx) * response;
    player->ay = (target_vy - player->vy) * response;

    player->vx += player->ax;
    player->vy += player->ay;
    player->spin = 0.0f;

    player->x += player->vx;
    player->y += player->vy;
}

void move_player_ship(PlayerShip* player, float move_x, float move_y, int boost, int brake) {
    float thrust = player->thrust;
    float damping = 1.0f; // no damping unless brake is held

    if (boost) thrust *= 1.5f;
    if (brake) damping = player->damping;

    // Axes are already deadzoned and clamped to -1..1, so an analog stick gives
    // proportional thrust while a key gives the full amount.
    player->ax = move_x * thrust;
    player->ay = move_y * thrust;

    player->vx += player->ax;
    player->vy += player->ay;

    player->vx *= damping;
    player->vy *= damping;

    player->x += player->vx;
    player->y += player->vy;

    // Open space: nothing to clamp against.
}

void move_player_ship_newtonian(PlayerShip* player, float forward, float strafe,
                                float turn, int boost, int brake) {
    float thrust = player->thrust;
    if (boost) thrust *= 1.5f;

    // Thrust is applied in ship-local axes, not screen axes, so where the hull
    // is pointing is what decides where the burn takes you.
    float dir_x, dir_y;
    ship_local_axes(player, forward, strafe, &dir_x, &dir_y);

    player->ax = dir_x * thrust;
    player->ay = dir_y * thrust;

    player->vx += player->ax;
    player->vy += player->ay;

    // The rudder is torque. Letting go holds the rate; only the opposite input
    // or the brake takes it back out.
    player->spin += turn * PLAYER_TURN_THRUST;
    if (player->spin >  PLAYER_SPIN_MAX) player->spin =  PLAYER_SPIN_MAX;
    if (player->spin < -PLAYER_SPIN_MAX) player->spin = -PLAYER_SPIN_MAX;

    if (brake) {
        player->vx *= player->damping;
        player->vy *= player->damping;
        player->spin *= PLAYER_SPIN_BRAKE;
    }

    player->angle += player->spin;
    if (player->angle >  (float)M_PI * 2.0f) player->angle -= (float)M_PI * 2.0f;
    if (player->angle < -(float)M_PI * 2.0f) player->angle += (float)M_PI * 2.0f;

    player->x += player->vx;
    player->y += player->vy;
}

int out_of_range(float x, float y, float fx, float fy, float radius) {
    float dx = x - fx;
    float dy = y - fy;
    return (dx * dx + dy * dy) > (radius * radius);
}

void update_asteroids(Asteroid asteroids[], int count, float focus_x, float focus_y) {
    for (int i = 0; i < count; i++) {
        if (!asteroids[i].alive) continue;

        asteroids[i].x += asteroids[i].vx;
        asteroids[i].y += asteroids[i].vy;
        asteroids[i].angle += asteroids[i].spin;

        // Recycle rocks that have drifted well past the view, so the field
        // keeps regenerating ahead of wherever the ship is heading.
        if (out_of_range(asteroids[i].x, asteroids[i].y, focus_x, focus_y,
                         DESPAWN_ASTEROID_RADIUS))
            asteroids[i].alive = 0;
    }
}


/* Whose round a hostile fires: the line its hull comes from. */
static int enemy_fleet(const Enemy* enemy) {
    return enemy->fleet;   // their line's own rounds
}

void update_enemy(Enemy* enemy, const PlayerShip* player, Projectile projectiles[], int max_projectiles) {
    if (!enemy->alive) return;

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
        enemy->x += enemy->vx;
        enemy->y += enemy->vy;
        enemy->angle += 0.01f;
        return;
    }

    if (enemy->type == ENEMY_CRIPPLED) {
        // Tumbling on what momentum it had, the odd thruster kicking it off line.
        enemy->vx = enemy->vx * CRIPPLED_DRAG + ((rand() % 21) - 10) * CRIPPLED_KICK;
        enemy->vy = enemy->vy * CRIPPLED_DRAG + ((rand() % 21) - 10) * CRIPPLED_KICK;
        enemy->x += enemy->vx;
        enemy->y += enemy->vy;
        enemy->angle += enemy->spin;

        // The trigger is jammed on and off: rounds go wherever the nose is.
        Uint32 now = SDL_GetTicks();
        Uint32 gap = CRIPPLED_SHOT_MIN_MS + (Uint32)(rand() % (CRIPPLED_SHOT_MAX_MS - CRIPPLED_SHOT_MIN_MS));
        if (now - enemy->last_shot_time >= gap) {
            float wobble = ((rand() % 61) - 30) * 0.01f;
            spawn_projectile(projectiles, enemy->x, enemy->y, enemy->angle + wobble,
                             enemy->vx, enemy->vy, 1, enemy_fleet(enemy));
            enemy->last_shot_time = now;
        }
        return;
    }


    // Where it thinks you are: nowhere while you are cloaked, and on the
    // decoy while one is up. Seeing nothing, it idles.
    float px, py;
    int sees = arms_enemy_target(player, &px, &py);
    if (!sees) { px = enemy->x + cosf(enemy->angle) * 6000.0f; py = enemy->y + sinf(enemy->angle) * 6000.0f; }
    float dx = px - enemy->x;
    float dy = py - enemy->y;
    float dist = sqrtf(dx * dx + dy * dy);

    float activation_radius = 5000.0f;

    // NOTE: at zero, the orbit/jitter blend computed below is always discarded
    // by the `dist > preferred_distance + 25` branch, so hostiles close straight
    // in and only evade via the projectile repulsion. That has been true since
    // the first commit. Raising this (~230) switches on the standoff-and-orbit
    // behaviour the blend was written for.
    float preferred_distance = 0.0f;
    float inertia = 0.8f;  // inertia factor (0.0 = twitchy, 1.0 = sluggish)
    
    // Repulsion from nearby player projectiles, and from the mining beam. The
    // beam is not a projectile, so without this a hostile will happily sit in it
    // and be cut apart without flinching.
    float repel_x = 0.0f, repel_y = 0.0f;

    if (player->mining_manual && player->mining_range > 0.0f) {
        float bx = cosf(player->angle);
        float by = sinf(player->angle);
        float lx = enemy->x - px;
        float ly = enemy->y - py;

        float along = lx * bx + ly * by;              // distance down the beam
        if (along > 0.0f && along < player->mining_range) {
            float perp = lx * -by + ly * bx;          // signed offset from the line
            float span = fabsf(perp);

            if (span < BEAM_AVOID_RADIUS) {
                // Slide out sideways, hardest when sitting right in the beam.
                float side = (perp >= 0.0f) ? 1.0f : -1.0f;
                float force = BEAM_AVOID_FORCE * (1.0f - span / BEAM_AVOID_RADIUS);

                repel_x += -by * side * force;
                repel_y +=  bx * side * force;
            }
        }
    }
    for (int i = 0; i < max_projectiles; i++) {
        if (!projectiles[i].alive || projectiles[i].owner != 0) continue;

        float dxp = enemy->x - projectiles[i].x;
        float dyp = enemy->y - projectiles[i].y;
        float dist2 = dxp * dxp + dyp * dyp;

        float repel_radius = 100.0f;
        if (dist2 < repel_radius * repel_radius && dist2 > 1.0f) {
            float force = 0.65 * (100000.0f / dist2); // stronger when closer
            repel_x += dxp * force;
            repel_y += dyp * force;
        }
    }


    if (dist < activation_radius) {
        // Nose stays on the player at all times; the thrusters do the dodging.
        float to_player = atan2f(dy, dx);
        enemy->angle = to_player;

        float fx = cosf(to_player), fy = sinf(to_player);   // forward axis
        float rx = -fy,             ry = fx;                // right axis

        // Hold range: close when too far, back off when too close.
        float forward = 0.0f;
        if (dist > preferred_distance + 25.0f)      forward =  1.0f;
        else if (dist < preferred_distance - 25.0f) forward = -1.0f;

        // A constant weave, so they are never a stationary target.
        enemy->jitter_angle += ENEMY_WEAVE_RATE + ((rand() % 20) - 10) * 0.002f;
        float strafe = sinf(enemy->jitter_angle) * ENEMY_WEAVE_STRAFE;

        if (forward >  ENEMY_THRUST_LIMIT) forward =  ENEMY_THRUST_LIMIT;
        if (forward < -ENEMY_THRUST_LIMIT) forward = -ENEMY_THRUST_LIMIT;
        if (strafe  >  ENEMY_THRUST_LIMIT) strafe  =  ENEMY_THRUST_LIMIT;
        if (strafe  < -ENEMY_THRUST_LIMIT) strafe  = -ENEMY_THRUST_LIMIT;

        // Cruise: range keeping and the idle weave, smoothed by inertia.
        float target_vx = (fx * forward + rx * strafe) * enemy->speed;
        float target_vy = (fy * forward + ry * strafe) * enemy->speed;

        enemy->vx = inertia * enemy->vx + (1.0f - inertia) * target_vx;
        enemy->vy = inertia * enemy->vy + (1.0f - inertia) * target_vy;

        // Evasion is a thruster burst, applied straight to velocity rather than
        // through the blend -- routed through the blend it becomes a slow
        // wallow instead of a jink. Resolved into the ship's own axes, so it
        // sidesteps or backs off and never turns its guns away.
        float dodge_f = (repel_x * fx + repel_y * fy) * ENEMY_EVADE_GAIN;
        float dodge_s = (repel_x * rx + repel_y * ry) * ENEMY_EVADE_GAIN;

        if (dodge_f >  ENEMY_EVADE_BURST) dodge_f =  ENEMY_EVADE_BURST;
        if (dodge_f < -ENEMY_EVADE_BURST) dodge_f = -ENEMY_EVADE_BURST;
        if (dodge_s >  ENEMY_EVADE_BURST) dodge_s =  ENEMY_EVADE_BURST;
        if (dodge_s < -ENEMY_EVADE_BURST) dodge_s = -ENEMY_EVADE_BURST;

        enemy->vx += fx * dodge_f + rx * dodge_s;
        enemy->vy += fy * dodge_f + ry * dodge_s;
    } else {
        // Outside activation radius = slow down
        enemy->vx *= 0.95f;
        enemy->vy *= 0.95f;
    }

    // Apply motion
    enemy->x += enemy->vx;
    enemy->y += enemy->vy;

    // Fire down the nose, which is on the player regardless of which way the
    // ship is currently sliding.
    Uint32 now = SDL_GetTicks();
    if (sees && dist < activation_radius && (now - enemy->last_shot_time) >= 900) {
        float spread = arms_enemy_spread();   // chaff in the air throws it off
        float off = spread > 0.0f ? ((rand() % 201) - 100) / 100.0f * spread : 0.0f;
        spawn_projectile(projectiles, enemy->x, enemy->y, enemy->angle + off,
                         enemy->vx, enemy->vy, 1, enemy_fleet(enemy));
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
        if (out_of_range(enemies[i].x, enemies[i].y, px, py, DESPAWN_ENEMY_RADIUS))
            enemies[i].alive = 0;
    }

    for (int i = 0; i < ecount; i++) {
        if (!enemies[i].alive) continue;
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
