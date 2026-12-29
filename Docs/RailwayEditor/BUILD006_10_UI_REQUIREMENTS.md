# Build 006.10 — requirements for the user interface

Set as binding by the project owner on 2026-12-28, after the first use of Build 006.8 by hand. **Implemented in Build 006.10; accepted by the owner after a check by hand on 2026-12-29.** [State of each requirement](#state), [validation](BUILD006_10_VALIDATION.md), [user guide (German)](EDITOR_USER_GUIDE.md).

**Goal:** a clear route editor that needs no code, without taking away any existing function.

## Limits of this work

- Every function of 006.8 stays available.
- Unusual gradients stay possible. No additional artificial limits for geometry. The zoom limit below concerns the view only.
- No change of the mathematics or of the saved track data.

## Windows and layout

| No. | Requirement | Done when |
|---|---|---|
| W1 | Every Railway window can be shown and hidden on its own | each window has its own entry with its present state; hiding one leaves the others |
| W2 | Tools that belong together share dockable tabs | the grouping is written down and approved by the owner before it is built |
| W3 | No window opens without need | opening a route, choosing a tool or selecting track opens nothing the user has closed, unless the user asks for it |
| W4 | The personal arrangement is saved and restored | position, size, docking and hidden windows are the same after a restart of the editor |
| W5 | As much room as possible for the 3D viewport | viewport share measured before and after at 1920 x 1080 and in a small window; it grows |

## Labels and controls

| No. | Requirement | Done when |
|---|---|---|
| L1 | Consistent, understandable labels and tooltips | one word for one thing in all windows; every field has a tooltip with its unit and effect |
| L2 | *Heights x* gets a name that cannot be taken for a height, for example *Vertical Exaggeration* | renamed in window and documentation |
| L3 | Fewer duplicate controls and messages: now *Keep Heights*, *Split Track Here* and the preview stand in Height Profile and in Route Properties | each stands in one place, or the reason for two is written down; no function is lost |
| L4 | A refusal also says what to do, for example to lower the end point | checked for every message of a refusal |

## Height Profile

| No. | Requirement | Done when |
|---|---|---|
| H1 | Three separate groups: *Selected Point* (height, gradient, vertical curve), *Heights from Terrain* (limits, *Suggest*), *View* (exaggeration, terrain, *Whole Track*; collapsed at first) | built like this |
| H2 | *Selected Point* is always visible, with a hint when nothing is selected | the height field can be found without knowing about the selection |
| H3 | Zooming out is limited, proposed to about twice the length of the track | the track never shrinks to a line by zooming |
| H4 | *Whole Track* always brings back the complete track | also with a large exaggeration, a very steep, a very short and a 100 km track |

## Taken over from the last review of 006.8

- Track Placement and Track Snapping stay usable in low windows.
- Preview, *Apply*, *Cancel* and the reason of a refusal stay visible in low Route Properties, also after scrolling.
- The cant band can be reached in a low window without searching for the scroll bar.
- An elevation tile that is not in the cache no longer stops the editor noticeably (now up to 0.75 s).

## Acceptance

Automated tests for W1, W3, W4, H3, H4 and the low windows, then a check by hand by the owner. The user interface is not finished before the owner has used it without help from the documentation.

## State

2026-12-29. *Met* means: built and checked by tests or in the real editor. The decision is the owner's.

| No. | State | How |
|---|---|---|
| W1 | met | menu *Panels*, one entry with a check mark for each of the six windows. A window behind another tab comes to the front first |
| W2 | met | [layout](Build006_10/LAYOUT_PROPOSAL.md) approved by the owner on 2026-12-29 before it was built, with two changes, both built |
| W3 | met | opening a route, tools and selecting open nothing that was closed. *Check Route* and buttons that name a window do |
| W4 | met | stored by Unreal for each user; checked with two starts of the editor. *Reset Railway Layout...* for a sensible start. Unreal does not remember the active mode |
| W5 | met | 1920 x 1080: about 21 % before, 50.0 % now, 32.3 % with Height Profile. 1286 x 726: 44.7 % and 28.8 %; not measured before the change |
| L1 | mostly met | tooltips with unit and effect, one word for most things. *Elevation* (Route Properties) and *Height* (Height Profile) remain, as do *Elevation Offset* (Track Placement) and *Distance to Terrain* |
| L2 | met | *Vertical Exaggeration* |
| L3 | met | *Keep Heights* and *Split Track Here* only in Route Properties. The preview stands in three places: bar in the viewport (always there), Route Properties (in full), Height Profile (short); the windows can be on another screen |
| L4 | met | refusals name cause, track and what to do; nothing is corrected by itself |
| H1 | met | *Selected Point*, *Heights from Terrain*, *View* (collapsed at first) |
| H2 | met | always there, with a hint and a disabled height field when nothing is selected |
| H3 | met | at most twice the length of the track; view only |
| H4 | met | 0.5 m, 120 m, 45 % gradient up and down, 100 km, exaggeration 1 to 1000, panels down to 220 x 90 |
| low windows | met | preview, reason, *Apply* and *Cancel* do not scroll in Route Properties and are also in the viewport |
| cant band | met | the drawing has its own visible scroll bar |
| elevation tiles | met | read on another thread; the profile says so until they are there |

Known limits: with four tabs in a narrow column Unreal shortens the titles (icon and tooltip stay). During *Play* and without a viewport there is no bar.
