# Online play: plan

Decided 2026-12-30:
- **Streamed from the host.** The host's game runs everything, as it already
  does for two players on the couch. An online guest's game only sends its
  controls and shows the video and sound the host sends back.
- **Over the internet.** The host forwards one port, or everyone uses a VPN
  like Tailscale or ZeroTier. There is a join password.
- **A couch pair plus online guests.** Up to 4 players in total: 1 or 2 at
  the host's screen, the rest online.

## How it works

- The host draws each online guest's view off screen, at the guest's size
  (720p to begin with), in that guest's session. It encodes the view as
  video and sends it to them.
- The host's own screen shows only the players sitting at it: one view, a
  merged view, or a split.
- Sound is the host's mix, sent as Opus. Guests hear what the host hears.
- A guest's game sends its raw controls about 120 times a second: keys and
  buttons held, sticks, and the mouse. The host works out presses from them,
  exactly as for its own controllers.
- A guest brings a character from one of their own save slots. The host
  sends it back with what they earned every few minutes and when they leave,
  and the guest's game writes it to that slot. This is the same rule as
  player 2 on the couch.

## Libraries (all installed already)

- **Video: AV1.** Encoded with SVT-AV1 in its real-time mode and decoded with
  dav1d. Both are BSD-licensed and royalty-free.
  - Not H.264 through x264: x264 is GPL, which would bind the game if it is
    ever sold.
  - Fallback: VP8 with libvpx, if AV1 proves too heavy on the CPU.
    libvpx is not installed yet.
- **Sound: Opus.** BSD-licensed.
- **Network:** plain sockets behind a small wrapper (POSIX now, Winsock later).
  - First version: TCP with Nagle's algorithm off (TCP_NODELAY), which is
    simple.
  - Switch to UDP if lost packets make the stream stall over the internet.

## Costs to watch

- **Reading the frame back from the GPU.** It took about 12 ms for a full
  1080p frame when I measured the night filter. A 720p view costs less, and
  can be read at 30 fps if needed.
- **Encoding.** Each guest needs about 1 to 2 of the 8 cores at 720p60.
- **Upload.** About 3 to 4 Mbit/s for each guest at 720p60.

## Steps

1. **Four sessions.** Raise SESSION_PLAYERS to 4. Go through every
   `[2]`-sized array, the seats, fights, input players, joining and leaving,
   and reviving a partner. Versus stays two-player. Single-player and couch
   play must still work.
2. **Off-screen views.** Draw a seat's view into a texture that is not shown,
   and read its pixels back.
3. **Input from anywhere.** Split input.c into a raw state (held keys and
   buttons, axes, mouse) and the code that builds InputState from it. Each
   player's raw state comes from a local device or from the network.
4. **Network.** The host listens; guests connect. The handshake checks the
   version and the password, and the guest uploads their character. Messages
   are framed, with sizes checked, and nothing from a guest is trusted.
5. **Video.** SVT-AV1 encoding on the host (low delay, a key frame when a
   guest asks for one); dav1d decoding on the guest, onto a streaming texture.
6. **Sound.** Capture the host's mix with Mix_SetPostMix and encode it as
   Opus. The guest plays it through an SDL audio queue.
7. **Menus.** On the host, the pause menu gets "Open to online" (port and
   password). The start menu gets "Join online" (address, password, which
   save slot).
8. **The guest's character.** It is sent back every few minutes and on
   leaving. A guest who drops is saved and taken out cleanly.
9. **Polish.** Bitrate and resolution settings, a lag readout, and a note
   on port forwarding and Tailscale.

## Progress

- **Step 1 done (2026-12-30).**
  - SESSION_PLAYERS and INPUT_PLAYERS are 4. Seats 0 and 1 are at the
    screen; 2 and 3 are online.
  - Seats can be empty in between: main.c `seat[].used`, `FOR_SEATS`, and
    `session_present()`. Player 1 is always present.
  - `join_player(who, slot)` and `leave_player(who)` work for any seat.
    Guest saves are kept per seat (`save_write_guest_for`,
    `save_end_guest(who)`), and a slot already in play can't be joined from.
  - A wait or a sleep needs a yes from everyone else (`station_skip_answer_by`).
    It's settled if the last player still to answer leaves.
  - Up to 4 fights at once. `input_set_remote(who, state)` feeds an online
    seat its input.
  - The online seats are updated each frame but not drawn yet (step 2).
  - Tested with player 1 plus guests in seats 2 and 3 and seat 1 empty:
    separate characters, walking, the wait vote, seat 3 leaving with its save
    written back, then seat 1 joining from the slot seat 3 freed. Couch co-op
    and the merged view still pass their tests.
