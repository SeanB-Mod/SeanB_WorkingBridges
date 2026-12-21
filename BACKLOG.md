# Working Bridges backlog

## 1.2 release verification

- Environment isolation fix reproduced successfully against 1.1. The unused TerrainEditMode registration and eager load were removed. The combined build passes the Lua isolation fixture.
- The section registry grows from 128 to 256 to 512. Native and Lua fixtures cover capacity transitions, replacement, rejection of section 513, allocation failure and a connected ordinary path. A live 315-section park reloaded with 297 shared junctions and zero missing or split junctions.
- The original 1.2 candidate crashed because the ranger preparation callback exceeded a 128 KiB worker stack. Oversized workspaces now use shared storage with appropriate synchronization or heap staging. The 128 KiB worker regression test passes.
- Startup instrumentation and an ACSE-enabled launch without Working Bridges established that the long pre-menu delay also occurs when the mod is absent. The temporary startup timing callbacks have been removed.
- The installer opens thread handles before pausing and checks late thread notifications before writing. Thread creation during the final write remains a residual race.
- The native registry preserves its previous span snapshot if growth fails. Lua cannot confirm delivery from the game annotation API.

## Remaining live coverage

- Repeat the combined 1.2 Environment test with ACSE and Working Bridges alone.
- Exercise a live 512-section park, including replacement, the capacity warning, deletion and save reload. The limit was verified offline and the live test reached 315.
- Repeat guest, dinosaur, ranger and camera traversal in dense parks. Check RAM and frame times and investigate occasional guest deck-support losses. Worker caches still reserve maximum capacity.
- Improve allocation failure reporting and recovery across Lua/native publication.

## Investigate before changing behaviour

- Check whether camera jumps actually use the movement path that blocks deck moves over 16 units. Preserve edge checks for walking.
- Repeat steep switchback guest support checks on placement, multi-section replacement and reload. Compare ranger reachability on the same save and task if dispatch stalls.

## Future features

- General curved bridge sections
- Rounded bridge ends
- Optional kerbs
- Broader live coverage for complex junctions and dense parks

## Completed in 1.1

- First Person View follows verified bridge decks, including slopes and adjoining sections, and blocks unsafe lateral exits. Live checks passed through aviary and lagoon walls.
- Guests spawn and traverse verified lagoon and aviary routes. Raised and submerged lagoon crossings were checked in game.
- The resolver, transactional hook installer and separated camera module passed offline regression checks.
