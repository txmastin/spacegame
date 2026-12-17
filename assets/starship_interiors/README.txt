STARSHIP INTERIORS - 16x16 TOP-DOWN PIXEL ART TILESET  v1.3
by bubbabba  -  https://bubbabba.itch.io

The inside of a spaceship for a top-down (3/4 view) game: bridge, crew quarters,
medbay, science lab, hydroponics, engine room, mess hall and cargo bay.

WHAT IS INSIDE
  tileset/starship_interiors_tiles_16.png  254 tiles on a 16x16 grid (12 columns)
  tileset/starship_interiors_tiles_32.png  the same atlas at 2x, for 32x32 projects
  tileset/tiles/                           every tile as its own PNG, named
  props/                                   172 static props: bridge consoles and crew chairs,
                                           a holo table and star map, beds, bunks, lockers and
                                           desks, the medbay (beds, surgery table, scanner arch,
                                           cryo pods), hydroponic planters and grow racks,
                                           generators, pipes, valves and gas canisters, the
                                           galley and mess tables, crates, containers and a
                                           cargo loader mech, lab benches and specimen tanks,
                                           an armoury and EVA suits, signs and small clutter
  animated/*_strip.png                     46 animated props as horizontal frame strips
                                           (live consoles, a spinning holo planet and ship,
                                           alarm beacons, a star-field viewport, sliding door,
                                           the reactor core, generators, server racks, a
                                           turbine, steam vents, a leaking pipe, welding
                                           sparks, a working robot arm, centrifuge, teleporter
                                           pad, cryo pods, bubbling specimen tanks, a hologram
                                           crewman, robot sweeper, drone and butler, a coffee
                                           machine, a sleeping ship's cat...)
  animated/frames/                         the same animations, one PNG per frame
  animated/gif/                            previews
  animated/frames.txt                      frame counts, sizes and suggested speeds
  glow/                                    light pools (screen cyan, alert red, amber, grow
                                           light; 32/64/128 px) as alpha overlays
  characters/                              15 crew (captain, pilot, engineer, medic,
                                           scientist, security, android, two aliens, cook,
                                           cadet, botanist, mechanic, admiral, spacewalker),
                                           16x32, facing down, up and side, each with a
                                           4-frame idle and a 6-frame walk
  scenes/                                  the example decks from the store page, lit and
                                           with the ship's lights down
  tiled/                                   Tiled tilesets (.tsx) with terrain sets for the wall
                                           tops, and the six decks as maps (.tmx), with prop
                                           animations and characters set up

THE TILES
  deck_*, deck_dark_*, deck_clean_*   riveted deck plates      grate_*    grating over pipes
  tread_*    diamond tread plate      corridor_*   deck with a light strip
  hex_*      clean-room hex tiles     carpet_*, rubber_*, checker_*, soil_*
      Every floor repeats every 2 tiles and comes in four pieces, _0 to _3.
      Pick by position: _(x%2 + 2*(y%2)). Any piece works; the right one hides the repeat.

  top_hull_*, top_white_*    the tops of walls, seen from above: 47 pieces each.
                             The suffix is which neighbours are also wall, in the order
                             n e s w ne se sw nw (1 = wall). In Tiled, use the terrain
                             sets "walls_hull" / "walls_white" and just paint.
  face_<style>_<row><end>    the front of a wall, 2 tiles tall (row 0 on top, row 1 at the
                             floor). end: l / r at the corners, m and m2 alternating along
                             the run, s for a wall only one tile wide. Styles: bulkhead
                             (conduit and a hazard kick plate), clean (white with a teal
                             band), quarters (padded panels), engine (pipes and a vent),
                             hydro (a long grow window), cargo (corrugated, hazard band)
  viewport, viewport_planet, viewport_earth, airlock, vent_wall, door_slide, door_blue,
  door_hazard, door_open, screen_text, screen_map, screen_graph   (each _0 and _1)
                             drawn over a wall face (rows 0 and 1)
  hazard_*, pad_*, mat_*     9-slice floor marks (tl t tr / l c r / bl b br), any size:
                             a hazard-striped zone, a glowing landing pad, a blue mat
  shadow_n / w / e / nw / ne soft shadow for the floor tiles along a wall

BUILDING A ROOM
  A wall is a row of wall tops with a 2-tile face underneath:
      ##########      # = top_*       (the wall seen from above)
      #==V==D==#      = = face row 0, V = viewport, D = door
      #==V==D==#      = = face row 1
      #........#      . = floor
      ##########      the bottom wall shows only its top
  Side walls and partitions are just a column of tops. Where a partition ends,
  put a 2-tall face under it.

PROPS AND DEPTH
  Sort props and characters by the bottom row of their sprite: the lower one
  is drawn later. Wall pieces (posters, screens, gauges, signs) hang on a wall
  face and go under everything; drones go over everything. The Tiled maps have
  these as separate object layers (props_floor, props_wall, props, characters,
  props_top).

CHARACTERS
  characters/<name>_<anim>_strip.png, anims idle_down, idle_up, idle_side,
  walk_down, walk_up, walk_side. 16x32 frames; _side faces right, flip it for left.

COLOUR VARIANTS - 4 PALETTES
  variants/derelict/, variants/military/ and variants/luxury/ hold the whole pack in
  another palette: tileset (16 and 32 px atlases + single tiles), props, animated
  strips and GIFs, and the example decks.
    derelict   a hulk adrift for a century: rust-brown plates, yellowed plastics,
               sick green screens
    military   a warship: olive drab plates, khaki fittings, amber tactical screens
    luxury     a star liner: warm cream and bronze, rose-violet screens, plum carpet
  Every atlas has the same layout as the fleet-grey one, so a Tiled map switches palette
  by pointing its tileset at the other image. Characters are shared by all four.

HOW IT WAS MADE
  Every tile, prop and character is drawn procedurally by custom Python code
  on a strict 16 px grid - no image-generation models. The tooling was built with
  help from an AI coding assistant.

LICENSE - see LICENSE.txt

CHANGES
  v1.3  walk pass: side walks redrawn - knees bend, feet lift heel-first and
        reach forward, both feet swing from one point under the body, and the
        planted foot stays flat on the ground in every frame; boots and shoes
        have a shaped cuff, toe cap and a solid flat sole.
  v1.2  fix pass: the aquarium fish stay inside the tank and loop without being
        cut off; the reactor core no longer clips at its bottom edge.
