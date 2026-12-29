# Build 006.9 — editor workflow

Status: **sections 1 and 2 are built** ([quickstart](../TRACK_VISUALS_QUICKSTART.md), German); section 3 (terrain) is a proposal for part B, nothing of it is implemented. No new window and no new tab. The full rework of the interface stays in [006.10](../BUILD006_10_UI_REQUIREMENTS.md).

## 1. Range

A range is part of one track, from station to station. Today there is none; only whole tracks, sections and segments can be selected.

`Range (m)`: *From*, *To*, *Whole Track* in Route Properties, beside *Marked Place*. Set by selecting neighbouring segments, by numbers, or by dragging in the station band of the Height Profile. Used by construction **and** terrain. Empty means the whole track.

## 2. Construction (Route Properties)

| Control | Tooltip |
|---|---|
| *Track Construction* | How the track looks in the range above. Geometry and gauge do not change. |
| *Transition Length (m)* | 0: real change of construction. Larger: the ballast changes its shape over this length, half before and half behind the place. |
| *Make Own Copy* | Copy this construction into the project, so that you can change it. The original stays. |
| *Construction Values* (collapsed) | sleeper spacing, ballast width, shoulder, slope and depth, choice of rail, sleeper, fastener and materials |

- Note beside the values: "Used by {0} tracks. A change is shown on all of them."
- Constructions of the plugin cannot be changed: "'{0}' belongs to the plugin. Press Make Own Copy."
- The list shows the gauge and marks synthetic examples.
- No separate preview: the real result appears at once and one Undo takes it back.
- Two weaknesses are corrected: the warning about a sleeper that is too long is shown when the construction is chosen, and "does not fit" explains the reason instead of a field name.

## 3. Terrain Fitting (Route Properties and Generate Landscape)

Route Properties, collapsed group *Terrain Fitting*: *Terrain* (Keep Terrain, Cut, Fill, Cut and Fill), *Cut Slope (1 : n)*, *Fill Slope (1 : n)*, *Largest Depth*, *Largest Height*, *Largest Width*, *End at Keep Terrain* (Slope, Abutment), button *Fit Terrain...*

*Fit Terrain...* opens the **existing** window Generate Landscape with a section *Fit Terrain to Tracks*: affected tracks and tiles, volume of cut and fill, largest depth and height, places that need a wall, and exceeded limits. *Apply* starts the run; progress, Stop and report exist already. Text beside it: "This cannot be undone with Ctrl + Z and clears the Undo history. To go back, change the settings and apply again."

**Preview before Apply:** lines in the viewport for formation, slopes and toes, and the formation line in the Height Profile. Colours as in the profile (fill orange, cut blue). It comes from the same calculation as the result and does not touch the Landscape. A coloured surface is possible later.

**Out of date:** shown in the Terrain row of the Route Outliner and in Check Route: "The terrain does not fit '{0}' any more. Press Fit Terrain, then Apply."

**Refusals** say what to do, for example: "From {0} to {1} m the cut is deeper than {2} m. Increase Largest Depth, change the heights, or choose Keep Terrain for a tunnel."

## 4. Clicks

Route open, *Select Track* active, Route Properties visible. Typing of values not counted.

| Task | Today | Proposal |
|---|---|---|
| construction of a whole track | 3 | 3 |
| construction of a range | 7, with two splits | 4 |
| own construction | several assets by hand | 3 |
| fit terrain | JSON by hand | 5 |
| update after a change of the track | – | 2 |
| remove fitting | – | 5 |
| keep terrain at a bridge or tunnel | – | 4, plus 2 if already fitted |

## 5. Requirements of 006.10

| No. | Result |
|---|---|
| W1, W2, W4 | no new window or tab |
| W3 | a window opens only with *Fit Terrain...* |
| W5 | no additional area over the viewport; new groups start collapsed |
| L1, L4 | one word for one thing (*Construction*, *Range*, *Terrain Fitting*); unit and effect in tooltips; refusals with advice |
| L3 | range fields only in one place; *Split Track Here* gets no third place |
| H1, H2 | no new group in the Height Profile, only one line under *View* |

Risk: Route Properties becomes longer. The new controls stand in the scrolling part, so *Apply* and *Cancel* stay visible.
