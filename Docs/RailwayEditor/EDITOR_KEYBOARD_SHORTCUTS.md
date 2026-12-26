# RailwayEditor — mouse and keys

Status: implemented in Build 006.7. The keys act only in the Railway Mode, while the tool runs and the viewport has the focus. They are fixed and not listed in Editor Preferences.

| Input | Lay Track | Select Track |
|---|---|---|
| left click | set start, confirm segment | select |
| Ctrl + click | — | add or remove |
| Shift + click | as a click | all segments up to here on the same track |
| drag left | — | rectangle; with Ctrl or Shift it adds |
| Ctrl + wheel | radius | — |
| Shift + wheel | gradient | — |
| Alt + wheel | elevation; with Snap to Terrain the offset | — |
| Enter | Finish Track | — |
| Esc | drop preview and leave the chain; again: end the tool | select nothing; again: end the tool |
| C | connect offered ends | — |
| Del | — | delete selected track |
| Ctrl+Z, Ctrl+Y | undo, redo of Unreal | same |
| right and middle button, plain wheel, Alt + buttons | camera, unchanged | same |

Steps of the wheel are set under *Mouse Wheel* in the window Track Placement.

## Conflicts

- The wheel is taken only with exactly one modifier. Without modifier, or with several, Unreal gets it.
- Esc, Enter and Del go to the running tool first. Without a tool they do what Unreal does.
- 1/2/3 (camera bookmarks), X and Tab of the old proposal would have replaced functions of Unreal and were left out. Geometry is chosen in the window.
