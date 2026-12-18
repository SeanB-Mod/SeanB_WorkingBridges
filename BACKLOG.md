# Working Bridges backlog

## Next release: grow bridge capacity as needed

- Start at 128 registered bridge spans per park. Grow automatically to 256 and then 512 when placement or save loading requires it.
- Publish the bridge registry, persistence data and route topology as complete snapshots. Size ranger workspaces for the routes they actually evaluate, and keep independent ground-query budgets.
- Retain the current state if growth fails. Reject span 513 before committing its placement and show the limit in the path tool.
- Verify the 128-to-129 and 256-to-257 transitions and rejection at 512-to-513. Cover old saves, new saves above each threshold, replacements, deletions, connected ordinary paths and dense-park performance.
- Run guest, ranger, dinosaur and first-person checks on spans above 128. Document that saves over 128 spans need a build with the corresponding capacity.

## Future features

- General curved bridge sections
- Rounded bridge ends
- Optional kerbs
- Broader live coverage for complex junctions and dense parks

## Completed in 1.1

- First Person View follows verified bridge decks, including slopes and adjoining sections, and blocks unsafe lateral exits. Live checks passed through aviary and lagoon walls.
- Guests spawn and traverse verified lagoon and aviary routes. Raised and submerged lagoon crossings were checked in game.
- The resolver, transactional hook installer and separated camera module passed offline regression checks.
