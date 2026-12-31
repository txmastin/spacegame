# Online play: plan

Decided 2026-12-30:
- **Each guest's game runs and draws itself, kept in step with the host.**
  This replaces streaming video from the host (decided earlier the same
  day). The user wants a guest's own moves and responses to show at once on
  their own screen, not after a round trip to the host.
- **Over the internet.** The host forwards one port, or everyone uses a VPN
  like Tailscale or ZeroTier. There is a join password.
- **A couch pair plus online guests.** Up to 4 players in total: 1 or 2 at
  the host's screen, the rest online.
- **Windows too.** `make windows` builds it with llvm-mingw.

## The usual way, as it fits this game

This is a co-op game among friends, so each player's own game is trusted
with their own character. Cheating is not something to defend against.

- **The host owns the world:** the clock, foes and their AI, people, loot and
  bodies, scrap, fights and their outcomes, the field of rocks and ships in
  space, and what the shops have in stock.
- **Each guest owns their own avatar.**
  - On foot, their game moves their walker as they press, with no wait. It
    sends the position, facing and aim about 30 times a second.
  - Flying, the same for their ship: position, turn and speed.
  - The host takes these as they are, and shows the other players that
    avatar smoothed between updates.
- **Actions are asked for and played at once.** A swing, a shot, a spell, a
  special or eating is drawn straight away on the guest's own screen. The
  game sends it to the host, which works out what it hits and what that
  does, and sends back the result: damage numbers, a foe going down, the
  loot.
- **Everything else is drawn from the host's snapshots.** About 20 times a
  second the host sends what changed on the guest's map: foes, people,
  fighters, effects, drops and bodies. In space it sends the ships, shots and
  rocks near them, and the clock. The guest's game draws everything a
  little behind the latest snapshot, smoothed between two, so motion is
  even. (This is the usual "interpolation delay".)
- **Their character stays theirs.** Their inventory, credits, skills and
  ships live in the guest's own game, and are saved to the guest's own slot
  on the guest's machine. The host is told what it needs to show and work
  things out: look, health, gear and stats.
  - Buying: the host checks the stock and says yes or no, then the guest's
    game takes the money.
  - Loot and pay: the host sends "you got X" and the guest's game adds it.
- **Menus are drawn by the guest's own game,** in a full window of their own,
  with no lag at all.
- **Sound is the guest's own game playing it,** set off by the same events.
  No sound is streamed.

## What this costs

Every system that changes the shared world has to be split. Its state goes
in the snapshots, and its decisions are made only on the host. There are a
lot of these:
- on foot: foes, combat, loot, scrap, people, doors, story scenes;
- in space: the field, pirates, drones, mining, docking;
- the clock, the daily events, missions.

This is weeks of work rather than days. It goes in this order so that
something can be played early:

1. **Network.** A socket wrapper that also works with Winsock, TCP with
   Nagle's algorithm off to begin with, and length-framed messages with every
   size checked. The handshake checks the version and the password, then the
   host sends a copy of its world (as a save would hold it) and the guest's
   game loads it.
2. **Walking together.** A guest walks the host's station, and each sees the
   other moving smoothly. The guest's game runs none of the world's AI.
   People and foes come from snapshots.
3. **Fights.** Actions are sent as requests and played at once. The host
   resolves the hits; damage, downs and statuses come back in snapshots.
   Loot and bodies.
4. **The guest's character.** Pay and loot reach their game, purchases and
   stock are checked with the host, and their save is their own.
5. **Space.** Ship positions, shots and pirates as snapshots, mining and
   docking as requests.
6. **Time and the rest.** The clock, waiting and sleeping by vote, missions,
   story scenes.
7. **Menus and polish.** "Open to online" on the host, "Join online" in the
   start menu, drops handled cleanly, a lag readout, and a note on port
   forwarding.

## Progress

- **Step 1 of the earlier plan done (2026-12-30): four sessions.** This
  still stands, and it is the host's side of everything above.
  - SESSION_PLAYERS and INPUT_PLAYERS are 4. Seats 0 and 1 are at the
    screen; 2 and 3 are online.
  - Seats can be empty in between: main.c `seat[].used`, `FOR_SEATS`, and
    `session_present()`.
  - `join_player(who, slot)`, `leave_player(who)`, per-seat guest saves, the
    all-must-agree wait vote, and up to 4 fights.
- **Windows build (2026-12-30).** `make windows` builds build/win64/game.exe
  with SDL's DLLs, and `make windows-dist` copies the assets beside it.
  - The toolchain is llvm-mingw 20261215 (UCRT) in
    ~/.local/opt/llvm-mingw. SDL's MinGW packages are merged into
    ~/.local/opt/win64.
  - The game now finds its own folder if it is started from elsewhere.
  - Not yet run on Windows.
- **Steps 1 and 2 of the new plan: network, and walking together (2026-12-30).**
  - net.c is TCP with framed messages, never blocking, on POSIX and Winsock.
  - online.c does the handshake: magic, protocol, and a build fingerprint
    (the World layout and the layout files' hash), then the join code. The
    guest brings their character (record, ships, quick slots). The host
    seats them in 2 or 3 and sends its world.
  - The guest's game loads that world with its own character in it
    (`load_host_world`). save_write then writes only the character, back to
    the guest's own slot (`save_set_online_guest`).
  - The guest sends its walker about 30 times a second; the host sends
    everyone's, and the clock, 20 times a second. Each end draws the others
    100 ms behind, smoothed between samples by the sender's own clock
    (Track in online.c).
  - On a guest's game the clock, refiners and daily events are the host's
    to run. Fights, and launching to space, say "not ready yet". People
    still move by the guest's own game for now, out of step with the host's.
  - Command line: `--host [port] [code]`, `--join host[:port] code [slot]`,
    and `--load n` to go straight into a slot.
  - Tested as two processes on one machine: a guest walking a loop was
    seen by the host smoothly about 100 ms behind, and leaving freed the
    seat.
- **Steps 3 and 4 (most of them): people, foes, fights, loot, the underways (2026-12-30).**
  Protocol 2.
  - Fights are the host's. A guest's game mirrors them (`combat_set_mirror`):
    the host sends every fight on the guest's map about 30 times a second
    (MSG_FIGHTS, the Fight struct whole), with the guest's own outcome, pay
    and skills. The guest walks its own fighter; the others ease toward
    where the host has them. Attacks, specials, spells, eating and the list
    are sent as requests (MSG_ASK, `CombatRequest`) and carried out on the
    host in the guest's session. A guest starting a fight asks the host to
    start it, with what it opens with.
  - On the host, `station_mode_remote_step` runs the world round each
    online seat: its station's people, foes noticing it (only when the
    guest's screen is free), and its fight. The guest's fighter is placed
    where the guest's game last said, unsmoothed.
  - The world's shared parts go as sections when they change (MSG_SECTION):
    foes, people's records, scrap, drops, bodies, and the underway stack.
    What a guest's game changes itself (a body searched, coins picked up,
    a crate emptied) goes back element by element (MSG_SET, diffed against
    the frame before), and the host's next copy is only taken once it has
    had them (`ack`).
  - People's whereabouts on the guest's station, 10 times a second
    (MSG_PEOPLE); the guest runs no people of its own.
  - The underways: the floors are made on both ends from the host's seed.
    A guest asks the host to open the way down or make the next floor
    (MSG_DEEP_ASK), and its game waits at the hatch till it is.
  - The character: the guest's record and quick slots go to the host when
    they change (MSG_CHAR), except during a fight; fatigue and psi ride on
    the whereabouts. After a fight the guest takes the skills it learned
    from the host.
  - Player names now show over other players on a guest's game.
  - Tested as two processes: a guest fought alone and alongside the host
    on an underway floor (24 foes cleared together), picked up coins, and
    was knocked out and woke at the station, with both ends agreeing.
  - Still the guest's own: shop stock, jobs, missions, story scenes.
    Ambushes don't spring for guests. A guest's swing shows when the host's
    answer comes back (one round trip). Flying together is next (step 5).
- **Everything else: the whole world, flying, caves, waits and sleep (2026-12-30).**
  Protocol 3.
  - The world is shared whole. The World record, the drops, the bodies and
    the underway stack are cut into 64-byte chunks (MSG_CHUNKS). This
    replaces the sections and MSG_SET.
    - Each player's own parts are left out both ways: their record, ships,
      quick slots, and whether they are in a cave.
    - The clock is the host's only.
    - The host sends each guest whatever differs from what it last sent
      them.
    - A guest keeps a copy of the host's world as far as it knows, and
      sends whatever of its own differs from that, whenever it changed.
    - So shops, missions, jobs, story, the journal, rumors, homes and caves
      are one world for everyone.
    - A chunk a guest has changed isn't taken back from the host until the
      host has had it (`ack`).
  - The character goes up once a second even unchanged. During a fight on
    the host, the host keeps its own health and the higher skills.
  - Flying.
    - A guest flies its own ship in its own game. It sends where the ship
      is, and what is held and pressed, about 30 times a second
      (MSG_FLIGHT).
    - The host runs that ship in its field in the guest's session. It
      fires, mines, gets hit and is wrecked there, then is put back where
      the guest says.
    - The guest gets back, 20 times a second, the other ships, pirates,
      prospectors, debris and shots round it (MSG_SPACE). Rocks come 10
      times a second: changed ones, plus a round of near ones (MSG_ROCKS).
    - In between, its game moves them on as they were going
      (`space_mode_mirror_tick`).
    - While flying, the character is the host's (MSG_CHAR_DOWN, 4 a
      second): pay, hold, hull.
    - Docking, landing and the tow after a wreck are the guest's game's.
      The host follows from the flying flag.
  - Caves: whoever's game makes a cave makes its foes, and the world
    carries them to everyone. Another game makes the cave's rooms from
    its seed when someone is in it (`cave_puppet`).
  - Waits and sleep.
    - A guest's question goes to the host (MSG_VOTE_START) and is put to
      everyone there. On a yes the host moves the clock, and the guest is
      told the answer (MSG_VOTE_RESULT).
    - Questions from the host's side reach a guest (MSG_VOTE_ASK), and the
      guest answers with confirm or back.
  - Tested as two processes:
    - flying alone, and with the host out too;
    - docking back;
    - pay earned in flight;
    - a wreck and tow;
    - both kinds of vote, with the clock moving on both ends;
    - an underway fight, with credits agreeing;
    - both ends changing the same chunk;
    - a cave made by the guest, with the host following.
  - The structs that go over the wire were checked to be the same size on
    Linux and Windows.
- Ship interiors (same protocol 3, no new messages).
  - A guest walking about inside its own ship in flight still counts as
    flying. Its game flies the ship on, unpiloted, and sends the held
    controls in MSG_FLIGHT (`online_guest_set_ship`'s `controls`): no
    hands on anything, the throttle lever as it was. The host goes on
    flying it in the field as ever.
  - A ship's inside is map STATION_MAP_SHIP + seat. On the wire the seat
    is the host's numbering. A guest sends its own as STATION_MAP_SHIP +
    my_seat and turns the host's entries into its local sessions, so
    nobody is ever drawn inside someone else's ship.
  - Tested as two processes: the guest got up mid-flight, the host saw its
    ship coast on at the same speed, and it flew on again from the helm.
- Remote turrets (protocol 5).
  - A guest at a turret of its own ship (its passenger chair) sends that
    turret, its world-held aim and the trigger in MSG_FLIGHT
    (`online_guest_set_turret`). The host fires it as the guest's gunner
    (`online_host_turret`); unmanned, the host's game aims it on its own.
  - Sat in its own chair, a guest sends the held controls, as when walking
    about inside: the stick aims the turret, not the ship.
  - Tested as two processes: the guest's aim swung round, and the host
    fired along it, about 12 rounds a second.
- Crewing each other's ships (protocol 6): online now does what the couch does.
  - MSG_CREW: every player's fleet, ship insides and station, to every
    other game (when they change, and every 3 s). A guest sees the others'
    ships on the pads, boards them, and makes their insides from these.
    MSG_CHAR up now carries the guest's ship insides too.
  - MSG_RIDE, from a guest about 30 times a second while it is in a ship:
    whose (the host's seat), walking about inside, at the helm with its
    hands, in its own passenger seat, and a turret's aim and trigger. It
    replaces protocol 5's turret fields in MSG_FLIGHT.
  - The host mirrors a guest aboard someone's ship into its seat
    (`remote_crew` in main.c): riding, sat or walking, driving. So the
    pilot's ship flies on the guest's hands, and its turrets fire as the
    guest aims, as for a couch player. An online gunner's aim is their own
    game's; the host only takes it.
  - MSG_SPACE's head now says your passenger chair (as the host counts
    them, so turret k is the same everywhere), and whether someone else is
    at your own ship's helm, with their hands. Your game flies your ship on
    those (`online_guest_driven`), since a guest's ship pose stays its own.
  - MSG_SPACE and MSG_ROCKS go to a guest riding someone's ship, centred
    on that ship. SnapEntry says where each player sits (map and chair),
    so pilots see riders in their chairs and the helm counts as taken.
  - On a guest's game, the other players' ships are seats nobody plays
    (`guest_crew`): out or not, where, wrecked, turrets armed. Riding one
    is the couch code as it stands. Aboard one at its pad as it leaves, you
    go along; when it docks, lands or is towed, you get off with it.
  - A guest joining while the host flies comes aboard the host's ship, in
    a passenger chair (Welcome.ride).
  - MSG_REPAIR names whose ship the mended panel is in.
  - The pads on a guest's game go in the host's seat order, so everyone
    sees the same ship on the same pad.
  - Tested as two processes, both ways round. In the first, the host flew
    and the guest boarded at the pad, was carried out, sat down and took
    the helm (1.6 rad of turn on the guest's stick, the host walking about
    inside). From a chair it fired 23 rounds from the host's turret and got
    off on docking. The second was the same with the host riding the
    guest's ship. Joining while the host flew put the guest in a chair.
    Mending tested both ways: a guest mended the host's four broken panels
    one by one, as did the host's player in a guest's ship. Both games
    agreed on the hull at each step. On the way this turned up a bug: when
    the ship's inside had never been made on the host (its pilot never left
    the helm), one panel mended them all. The host now makes it before
    mending. Not yet tested: two guests crewing each other's ship (no host
    involved).
