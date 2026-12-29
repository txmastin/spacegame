# Local split-screen co-op: audit and plan

Written 2026-12-28. Nothing here is built yet. This is the map of what has to
change, in what order, and the questions still open.

## What was decided

- **Two players, one machine, split screen side by side**, in both station
  and space.
- **Fully independent:** each player can be anywhere: one docked and shopping
  while the other flies, on different stations, one in a cave.
- **Two players in one ship** as well. The passenger only rides along at
  first; passenger roles (gunner, scanner, ...) come later.
- **Separate characters:** player 2 brings a character from their own save
  slot into player 1's world, and takes what they earned back home.
- **Menus open in your own half** and the world keeps running. Sleeping and
  anything else that skips time needs both players.
- **Co-op first**, then local PvP dogfighting, which reuses most of it.
- **Between stations you fly.** No off-screen trips between stations.
- **One fight per player**, so up to two at once, and both players can be in
  the same fight.

## How the game is built today

One player, one mode, one screen, all the way down:

| What | Where | Today |
|---|---|---|
| Mode | `main.c` | One `current_mode`: menu, station or space. Only that mode is updated and drawn each frame. |
| Space | `space_mode.c` | Asteroids, enemies, projectiles and so on are file statics, **rebuilt from scratch at every launch** (`init_space_mode`). Nothing out there survives while you are docked. Update and drawing are one call (`update_space_mode` takes the renderer). |
| Player ship | `main.c` | One `PlayerShip player` local to `main`, passed by pointer. Good: 46 declarations in 13 headers already take a `PlayerShip*`. |
| On foot | `station_mode.c` | One `static Walker player`, plus 75 file statics: which screen is open, every menu cursor, fades, naps, travel. |
| Station maps | `station_map.c` | All stations' maps already live in `maps[]`. One `current` picks the one in use. |
| People | `people.c` | `people_motion_update(dt, player_x, player_y, ...)` moves the people of the current station around one player. |
| Fights on foot | `combat.c` | Real-time turns (each fighter has a turn timer), one fight at a time, joined by whoever is within `JOIN_RADIUS` of "you". |
| Clock | `clock.c`, `daily.c` | One world clock, ticked from `main.c`. Stopped while paused. Sleep, waiting, naps and travel between stations **jump** it forward. |
| Input | `input.c` | Keyboard, mouse and **every controller merged** into one `InputState`. Any pad's button counts as the player's. |
| Screen | `camera.h` | Everything draws to a fixed 1920 × 1080 (`VIEW_WIDTH`/`VIEW_HEIGHT`, 200 uses in 30 files). Some panels are 1760 and 1560 wide (`ui.c`). |
| Filters | `retro.c`, `pixelgrid.c` | Whole-frame passes into full-screen textures. The retro look also depends on the scene (station day, station night, plain). |
| Docking | `docking.c` | Its own full-screen layer texture. |
| Music | `music.c` | One song at a time, chosen in `main.c` from the one mode. |
| Save | `save.c`, `world.h` | One slot is one `World`, written whole. Saved on docking, landing, a wreck, and quitting. |
| Character | `world.h` | One `PlayerRecord` and one `FleetRecord` inside `World`. `world.player` is read 175 times, `world.ships` 39 times. |

File-level mutable state, by file (about 490 declarations in 60 files). The
biggest: `station_mode` 75, `decorate_mode` 26, `space_mode` 21, `talk` 20,
`retro` 19, `start_menu` 18, `render` 17, `home_deco` 16, `station_map` 14,
`combat` 14, `deck_art` 13, `view3d` 12, `music` 12, `hangar` 12,
`station_draw` 11, `docking` 11, `input` 10.

## The audit: whose is each piece of state

Every piece of state falls into one of four kinds. The work is mostly moving
things into the right kind.

### 1. World: one copy, shared, saved in player 1's slot

The clock and daily dice; people; factions' influence; rumors; artifacts;
foes; jobs; the cave; refiners; the mail; the broker; scrap; station ports;
the mission boards. Also the runtime worlds: the station maps
(`station_map.c`), the space field (asteroids, enemies, projectiles,
fragments, rovers, miners, traffic), and the fight in progress (`combat.c`).

These mostly stay as they are. The two changes:
- **Space must outlive a launch.** It is built when the first player
  launches and kept while anyone is out there. A second player launching
  joins the existing field near their own station.
- **More than one place runs at a time.** See "Two places at once" below.

### 2. Character: travels with player 2

From `PlayerRecord`: name, look, credits, bounty, cargo, raw ore,
reputation, health, skills, gear and the bag, food, known abilities.
From `FleetRecord`: their ships and stored parts.

`world.player` and `world.ships` become `world.players[2]` and
`world.fleets[2]`, or a `Character` struct with both. Every one of the 214
uses has to say *which* player. Most go through a few modules (`gear.c` 67,
`station_mode.c` 19, `cargo.c` 14, `skills.c` 12, `bounty.c` 12), so the
change is mostly "pass the player in" to those modules.

**Stays home, frozen:** things tied to player 2's own world's people and
places, which mean nothing in player 1's world. Their active missions, story
progress, journal, homes, refiner jobs and mail stay untouched in their own
save while they are away. See open question 4.

### 3. Per-player session: not saved, one per player

Their mode (menu, station, space, cave); their `Walker` on foot; their
`PlayerShip` in flight; which station or cave they are on; the screen they
have open and every cursor in it (most of `station_mode.c`'s 75 statics, and
`talk.c`, `inventory.c`, `barter.c`, `hangar.c`, `fitting.c`, `outfit.c`,
`contracts.c`, `journal_view.c`, `loot_view.c`); their fades, naps and
travel; their target lock; their combat music state; their wreck and tow.

These become fields of a `PlayerSession` struct, one per player. The
functions that use them take the session, or a "current player" is set
before each player's update and draw. The second is far less churn, see
step 4.

### 4. Per-view: drawing

The camera; the cockpit's screens; the retro filter's textures and scene;
the pixel grid; the docking layer; notices and HUD timers. Each player's half
of the screen needs its own.

### Leave as they are

Decorate mode (F2) and the home decorator are dev and building tools that
edit shared files. In co-op they stay player 1's only, or are switched off.
The debug views (F1, F3, F4) likewise.

## The hard problems, and proposed answers

### Two places at once

Player 1 can be on Kestrel Port while player 2 is on another station, in a
cave, or in space. The station maps are already all loaded (`maps[]`), which
helps a lot. What's missing:
- `station_map_current()` is global. It becomes per-player, set from the
  session before that player's update and draw.
- People, foes and fights update only around one player. People's motion
  should run for every station a player is on (people already have their
  hours and spots; off-screen stations can stay frozen as today).
- **Fights: one per player, so up to two at once, and both players can be in
  the same fight** (decided). `combat.c` holds exactly one fight in file
  statics: its fighters, turn timers, effects, result and its two flood
  fills (`ai_flood`, `your_reach`). That state moves into a `Fight` struct
  with two of them. A fight belongs to a place (a station map or the cave).
  - A player who runs into foes while the other is already fighting nearby
    (on the same map, within `JOIN_RADIUS`) joins that fight instead of
    starting a second one. Otherwise they start their own.
  - A fight has one or two player fighters. The foes' AI picks a target
    among them (today it chases "you"), and `your_reach` is worked out per
    player.
  - Each player's fight screen (`fight_draw.c`, the targeting cursor and
    ability menus in `station_mode.c`) draws in their own half, from their own
    fighter.
  - Today, losing a fight knocks you out and the clock jumps
    (`ARRIVE_KNOCKED_OUT`). In co-op that jump can't happen while the other
    player plays on. See open question 3.
- One cave at a time (`CaveRecord`). Both players can be in the same cave.
  Fine as it is.

### Space survives docking

`init_space_mode` rebuilds the field at every launch. It splits into
"build the field" (first launch) and "add a ship" (each launch). Enemies
choose a target among the ships out there instead of `the player`.
Spawning, police and traffic work around the nearest ship. When the last
ship docks, the field is dropped as today.

### Time

One world clock, so time skips need both players. Proposal:
- **Sleeping, waiting and napping:** you ask, the other player gets a prompt
  in their half ("Kestrel wants to sleep till morning"), and time jumps only
  when both say yes. Until then you lie there and the clock runs normally.
- **Between stations you fly** (decided), in co-op as in single player:
  the hangar's off-screen "set course" trip has already been taken out of
  the game. Some of its code is still there but unreachable (`row_course`
  and `course_minutes` in `hangar.c`, `ARRIVE_COURSE` in `station_mode.c`);
  step 4 can drop it instead of moving it into the session.
- **Trams** run between districts of one station (Kestrel Port's two,
  Meridian's three), 20 minutes and a fare, and also jump the clock. In
  co-op the ride arrives at once and the clock doesn't jump; the fare stays.
- **Pause:** the pause menu opens in your half and does not stop the world.
  A "pause both" option on it stops everything for both players.

### Screen layout

Side by side gives each player 960 × 1080; top and bottom gives 1920 × 540.
**Side by side** (decided): each player gets 960 × 1080.
- `VIEW_WIDTH`/`VIEW_HEIGHT` become the size of the view being drawn, set per
  half. The camera, the world drawing and the HUD mostly follow it.
- Wide screens don't fit. The columns screen (1760), the book (1560) and the
  pad (820) need a narrow layout. This is the biggest UI cost.
- Each half draws into its own texture, then both go to the window. The retro
  filter, the pixel grid and docking then work per half. The retro filter's
  per-pixel cost scales with area, so two halves cost the same as one full
  screen.
- With one player there is one full-size view, exactly as now.

### Input

- Each player gets their own device. **The mouse belongs to player 1** with
  the keyboard; player 2 uses a controller. Two controllers also works.
- `input.c` keeps one `InputState` per player, filled only from that
  player's devices. A join screen assigns devices ("press A to join").
- Flying captures the mouse only while player 1 is flying.

### Two players in one ship

A ship gets a crew list: a pilot and passengers. The passenger's half shows
the same cockpit, or a view of their own (later: a gunner's turret). When
the ship docks, both get off. If it is wrecked, both are towed.

### Music

One song for the room. Combat music when either player is in a fight; the
cave song or the game song otherwise. A fight beats the cave, the cave beats
the game.

### Saves

- Player 1's slot holds the world and player 1's character, as now.
- Player 2's slot: only the character part is read and written back. The
  rest of their world is untouched and does not move on in time.
- Saved when either player docks, lands or wrecks, and when player 2 leaves.

### The headless sim

`tools/sim.c` runs the world without a screen. Every step has to keep it
building and passing (`./sim 3`).

## The steps

Every step keeps single player working exactly as now: build clean,
`./sim 3` passes, the smoke run passes, and the game plays the same.

| # | Step | What it delivers | Size |
|---|---|---|---|
| 1 | **Views** | Each mode draws into a given rectangle and texture; `VIEW_WIDTH/HEIGHT` become the current view's size. Retro, pixel grid and docking per view. A dev key shows the same player twice, side by side, to test layout and frame rate. | Large |
| 2 | **Narrow UI** | Every screen fits 960 wide: the wide panels get narrow layouts. | Large |
| 3 | **Input per player** | One `InputState` per player from that player's own devices. A join screen. | Medium |
| 4 | **Sessions** | A `PlayerSession` per player, holding per-player state (mode, walker, ship, open screen, cursors, fades). Modules read "the current session", set before each player's update and draw, instead of their own statics. Still one player. | Very large |
| 5 | **Characters** | `world.player`/`world.ships` become per player. Save format: a character section that can be read and written on its own. | Large |
| 6 | **Independent modes** | Each player's mode runs on its own. Space persists while anyone flies; station maps per player; two fights at once, with both players able to share one; music from both. | Large |
| 7 | **Player 2 joins** | Join from the pause menu: pick a slot, load their character, the screen splits. Leaving writes it back. | Medium |
| 8 | **Time together** | Sleep, wait and nap prompts for both; instant trams in co-op; pause both. | Medium |
| 9 | **Shared ship** | Crew list, boarding as a passenger, both off at docking. | Medium |
| 10 | **PvP dogfight** | A "Versus" menu entry: two ships, damage between players, match rules. | Medium |

Step 4 is the riskiest and the largest. It touches most of
`station_mode.c` and the screen modules. It's worth doing in slices, one
module at a time, each its own commit.

Step 1 has a useful early milestone: two copies of the same view side by
side answers the frame-rate and layout questions before anything else is
built.

## Progress

**Step 1, first part (2026-12-28):**
- Space mode's update and drawing are separate (`update_space_mode`,
  `draw_space_mode`). `main.c` updates the mode, draws it, then applies any
  launch, dock or load, in the same order as before.
- `view.c`: views. `VIEW_WIDTH`/`VIEW_HEIGHT` are now the size of the view
  being drawn; `SCREEN_WIDTH`/`SCREEN_HEIGHT` are the window. The retro
  filter, pixel grid, docking shields and the 3D view all draw at the view's
  size and hand back to `view_target()`. Only the view with the mouse takes
  clicks (`tap.c`).
- DEV key **F9**: the same view twice, side by side. It logs the drawing time
  every 2 s.
- **The retro filter runs once per frame for the whole window**, not once
  per view. Each view's part is still filtered in its own look (station or
  space), with its own glow and brightness (`filter_views`). Text held back
  to be drawn sharp is placed and clipped to its own view.
- **The filter's pixel work is faster**: lookup tables in the inner loop,
  and the rows shared over up to 4 threads. Same pixels to the bit (checked
  against the old filter on 36 test frames). On its own: 5.3 ms before,
  1.3 to 1.9 ms after.
- Measured in a hidden window, drawing only and waiting for the GPU,
  noisy from run to run on this laptop: one view 12 to 17 ms, split about
  the same plus 0.3 to 1 ms. Filter off: 3.5 to 6.5 ms. What's left of the
  filter's cost is mostly waiting for the GPU to finish the frame before
  reading it back.
- Seen at 960 wide: the world views work as they are. Overlaps: the station's
  top bar (place name over credits), and the cockpit's dash screens, laid
  out for 1920. Those are step 2.

**Step 2, narrow UI (2026-12-28):** every screen fits a 960-wide view.
Below `UI_NARROW_BELOW` (1400) wide, `ui_narrow()` is true and screens take
a narrow layout; at full width nothing changed (checked by pixel diff).
- Station panels go full width down the left (`ui_panel_x`,
  `ui_panel_min_w`). Long intro lines and footers wrap. Board and hangar
  columns size to what is in them. Counter screens put the contracts, hold
  and ship preview under the panel.
- Top bar: the place and time on a second line.
- Barter: one side at a time, full width (Left/Right as before).
- Inventory: the grid (smaller cells, same 10 columns) or the figure, by
  where the cursor is. Outfit: no "carried" column (the inventory has it).
- Journal: one page at a time. Book and notepad sit lower.
- Bar, Order Hall, training: tighter rows; the chosen item's blurb above.
- Controls menu, fight grids (2 columns) and fight status (2 lines).
- Cockpit: the frame's measures across scale with the view; readouts close
  in on the radar; the two outer glass screens (contracts, hold) are left
  out for lack of room.
- **A player's update runs at their own view's size** (`view_set_size` in
  `main.c`), so cursor movement matches the narrow layout drawn.
- Layout caches (outfit, fitting) now key on the view size.
- DEV: `station_mode_dev_tour()` opens each station screen in turn, for
  test programs that capture them.

**Step 3, input per player (2026-12-28):**
- `input.c` keeps a `PlayerInput` per player: its `InputState`, the edges
  held last frame, the trigger bank, the target latch, the throttle lever.
  `input_get_for(who)`; the old calls are player 1's.
- Each controller has an owner. Player 1 has the keyboard, the mouse (and
  so the pointer and mouse flight) and every unclaimed controller.
  `input_set_players(2)` opens a second player; `input_claim_pad(1)` gives
  them the first of player 1's controllers to press A or Start, and that
  press counts for nobody. Back to one player, every controller returns.
- Flight bindings are shared: player 2 reads the controller column.
- DEV (F9): the split test now opens joining. The right half says "press A
  on a controller", then shows player 2's stick and last button live.
- The real join screen (pick a slot, load the character) is step 7.

**Step 4, sessions (2026-12-28, first pass):**
- `session.c`: each module lists its one-player statics at its end with
  `SESSION_STATE(module, SESSION_VAR(x) ...)`. These are registered before
  main runs. `session_use(who)` swaps them all in and out. With one player
  nothing swaps. `session_copy_current(to)` starts a player as a copy.
- Listed: station_mode (93), station_draw, ui, talk, inventory, outfit,
  barter, hangar, fitting, home_view, loot_view, journal_view,
  controls_menu, contracts, space_mode (not the field), camera, docking,
  lock, heat, view3d (dust), station_map (`current`), people (follower),
  story (scenes), ship (hit clocks), deck_art (doors), arms, home_deco,
  fabricator. Textures, fonts, caches and the world stay shared.
- Function-local per-player statics were moved to file scope: the talk
  lift, sprint steps, the sign being read, barter's narrow side, beam
  timers and the dust's first placing.
- Shared deck ticks (people walking, story_tick, health regen) run only
  in player 1's update, until step 6 gives the world its own update.
- DEV (F9): once player 2 has a controller, on a station, they walk and
  use menus in their own session (one character, shared). In space their
  half still shows player 1's view.
- A 6 px black bar is drawn between split views, over the filter.

**Step 5, characters (2026-12-28):**
- `world.player`, `world.ships` and `world.cave.inside` swap per player,
  like the step-4 state (`world.c`). Nothing else had to change to say
  whose: every use is the current player's.
- `save_write` always writes player 1's world (`session_gather`), then
  player 2's character home to their own slot (`save_write_guest`): their
  record and ships go back; their station and where they stood at home
  stay as they were. `save_load_guest(slot, who)` reads one in.
- Artifacts are the world's records, not the character's, so player 2's
  stay at home without anything special. One left as it is: an artifact
  either player holds in player 1's world shows as held by "you" to both.
- The cave: either player can be in it; the second lands into the same
  one, and it is only cleared when the last one leaves.

**Step 6, independent modes (2026-12-28):**
- `main.c` has a seat per player: their mode, ship and wreck. Each
  player's update and drawing run in their own session.
- Space: the field is built at the first launch and kept while anyone
  flies (`field.c`). Each ship's own update, then the field once a frame:
  a pass per ship, in its player's session. Enemies go after the nearest
  ship; rocks, enemies and police spawn round each; a pass lands that
  player's shots (`Projectile.by`), so kills and pay are theirs. Nothing
  despawns while near either ship. Each player sees the other's hull.
- A wreck with someone else still out leaves the field as it is, and the
  shared contracts are not lost.
- People move on every station a player is on, once a frame. Arriving
  where the other player already is does not reset everyone.
- Fights on foot: two at once (`combat.c` keeps a pool). Walking near the
  other's fight joins it. Foes go after the nearest player; blows, skill
  gains and kill pay are worked out as the player involved. Time stops
  while either of you chooses. Running away, or walking off, leaves only
  you out of it. Lost only with everyone down; a partner who wins gets you
  up at a quarter health. Knocked out in co-op, the clock doesn't jump.
- Each player sees the other on the same deck.
- Music: a fight if either is in one, else the cave if either is in one.

**Step 7, player 2 joins (2026-12-28):**
- Player 1's station pause menu has "Player 2: join" (docked, not in a
  fight or a cave): a list of the other saves. Player 2 comes aboard in
  the hangar by their ship; the screen splits; their half says "press A
  on a controller" until one is theirs. A controller player 1 is using
  (more recently than the keyboard) is never taken.
- Player 2's "Exit Game" (station and space) is "Leave": home to their
  slot. Docked, their character is written back; in flight, as for anyone,
  the run is not banked.
- The F9 dev split test is gone.

**Step 8, time together (2026-12-28):**
- Waiting and sleeping (a hostel bed, your own) ask the other player in
  their half; the clock jumps only on a yes. Asleep, you lie in bed till
  they answer, and B gets you up.
- Trams arrive at once in co-op (the fare stays).
- With two playing, the pause menu doesn't stop the world. "Pause both"
  on it does, for both, till whoever paused it resumes.

**Step 9, shared ship (2026-12-28):**
- On deck, face the other player and interact: "Ride with player N". When
  they launch from the same station, you come aboard as their passenger.
  Interact again to fly your own.
- A passenger sees the pilot's view (drawn in the pilot's session) with
  "Aboard player N's ship" over it. They have their own pause menu, and
  nothing else. No turrets yet.
- They get off with the pilot: docked at the pilot's port, down into the
  same cave, or towed in after a wreck.
- Player 1 can bring player 2 in mid-flight from the flight pause menu, as
  a passenger. Together, the same entry is "Pause both" in flight too.

**Step 10, versus (2026-12-28):**
- "Versus (two players)" on the start menu. The world is made up for the
  match and nothing is saved (`save_set_writing(0)`).
- Both fly the starter hull with a cannon on each hardpoint, full rounds.
  They start 1600 m apart, facing each other, out where the ports are
  furthest away. No pirates or police come.
- Players' shots hit each other (`collision_set_versus`). A lost ship
  scores for the other once its wreck has been seen. Both start the next
  round whole, with nothing left in flight. First to 3.
- The score is at the top of each half, then who won. Back to the start
  menu after that, or as soon as either picks Exit or Leave.
- Not yet: target lock on the other ship; a choice of hulls.

## Decided details

Settled on 2026-12-28, after the first draft:

1. **Knocked out:** you go down where you fell. If your partner is in the
   same fight and wins, they can revive you. Otherwise you come to in the
   hangar medbay when the fight ends, a quarter of your credits lighter (as
   now), but the clock doesn't jump.
2. **Player 2's own world:** their active missions, story, homes, refiners
   and mail stay frozen in their own save while they visit. They can take
   missions in player 1's world; unfinished ones are dropped when they leave.
3. **Artifacts** stay home while visiting. Player 2's artifacts are set
   aside on joining and given back on leaving, so none exist twice.
4. **Player 2's ship:** they arrive on player 1's current station, with
   their active ship in that station's hangar.
5. **Joining:** only while player 1 is docked, at first. Joining in flight
   can come later, as a passenger in player 1's ship once shared ships exist
   (step 9).

No open questions remain for now.
