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
