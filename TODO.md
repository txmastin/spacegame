# TODO

- a lot
- Retro filter, a faster frame: filter the *previous* frame's picture, so the
  CPU no longer sits idle while the GPU finishes drawing before the readback
  (`retro_end` in src/retro.c). Should save several ms a frame, single player
  too. The cost: the world picture runs one frame (~16 ms) behind. Either the
  sharp text leads the picture by a frame, or hold the text back a frame too
  (a frame more input lag). Measurements: docs/coop-plan.md, Progress.
