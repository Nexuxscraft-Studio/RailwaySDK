# RailwayEditor — workspace and framework

Status: base implemented in 006.2 ([quickstart](WORKSPACE_QUICKSTART.md)); areas and tools follow in the sub-builds of §3.

## 1. Engine building blocks

Read in the UE 5.9 source; items marked M were compiled and linked in the probe.

| Need | Engine part | Use | Note |
|---|---|---|---|
| Mode | `UEdMode` (M) | Railway Mode with toolbar and tools | active mode takes over viewport input; leaving it cancels previews |
| Tools | Interactive Tools Framework: `UInteractiveTool`, click and hover behaviours (M) | all viewport tools | deprecated: old drag tools (5.8). Experimental: new "viewport interactions" (5.8). Both are avoided |
| Handles | combined transform gizmo of the framework | move an end or a point | parts of the gizmo element API are deprecated in 5.8; use only the combined gizmo |
| Panels | nomad tabs (`FGlobalTabmanager::RegisterNomadTabSpawner`) | outliner, properties, profile, validation, imagery | survive a map change |
| Toolbar, menus | `UToolMenus` | Railway toolbar, Tools > Railway | existing windows stay reachable as "Advanced" |
| Properties | `IStructureDetailsView` and details customisations | numeric editing on a copy, applied on commit | never binds directly to stored data |
| Outliner | own tree with `STreeView` | tracks and elements are data, not actors | `SSceneOutliner` shows actors and would not fit |
| Overlay drawing | mode `Render`/`DrawHUD`, tool `Render` | helper lines, labels, snap marker | `FComponentVisualizer` only for the anchor |
| State | `UEditorSubsystem` | route context | one per editor |
| Progress | `FAsyncTaskNotification`, `FScopedSlowTask` | background and blocking work | |
| Undo | `FScopedTransaction` | see [UNDO_REDO](UNDO_REDO_AND_TRANSACTIONS.md) | |
| Asset editor | none in 006 | details panel is enough | a full asset editor would double the workspace |

## 2. Layout

"Railway > Open workspace" activates the mode and opens the tabs in the level editor layout of [UI_DESIGN §2](UI_DESIGN.md). Tabs are normal dock tabs: the user can move or close them and Unreal stores the layout. The menu Panels shows and hides each one, at its last place. Since 006.10 *Panels > Reset Railway Layout...* arranges all windows of the level editor after a question; it ends Railway Mode, writes the layout, builds the main window again and starts the mode again, because the engine gives a module no way to reset only its tabs. The Route Outliner gets its own column next to the viewport, since the left column of a saved layout can be too narrow to read (found with a real layout in 006.2). Height Profile and Validation share one tab stack at the bottom. The Asset Browser is the Content Browser with a Railway filter, not a copy.

## 3. Areas and tools

| Area | First content | Sub-build |
|---|---|---|
| Route Management | new, open, summary, route settings | 006.2, 006.3 |
| Geodata | references, folders, sources, licences | 006.4 |
| Terrain | plan, coverage, generate, update | 006.5 |
| Imagery | source, opacity, status | 006.6 |
| Track Placement | straight, arc, transition, connect | 006.7 |
| Track Geometry | split, delete, numeric editing | 006.7, 006.8 |
| Track Profiles | height profile, cant | 006.8 |
| Track Visuals | group Construction in Route Properties | 006.9 |
| Infrastructure | empty, hidden until a module registers | later |
| Validation | all checks | 006.2, 006.10 |

Registration: [API_SPECIFICATION §4](API_SPECIFICATION.md).

## 4. Selection

One selection model for viewport, outliner, profile and validation. It holds stable IDs, never array indices. `Ctrl` adds, `Shift` extends along one track. Mixed selection shows shared properties; a value that differs shows "different". `Esc` steps back: current input, then tool, then selection.

Picking uses `FTrackAlignment::ProjectPoint` on the track closest to the cursor ray, with a pixel tolerance. Mesh collision is not used.

## 5. Shortcuts

The keys built in 006.7 are in [EDITOR_KEYBOARD_SHORTCUTS](EDITOR_KEYBOARD_SHORTCUTS.md). The table shows the older proposal; 1/2/3, X, Tab and I were not built.

| Key | Action |
|---|---|
| 1 / 2 / 3 | straight / arc / transition |
| C | connect |
| X | split at cursor |
| Tab | enter numbers for the current element |
| Enter | accept |
| Esc | cancel one step |
| F | frame selection |
| I | imagery on or off |
| Del | delete selection |

Conflicts with the engine defaults, read from the running editor in 006.2 (test `Railway.Editor.Mode`):

| Key | Used by the engine for | Consequence |
|---|---|---|
| 1, 2, 3 | jump to camera bookmark | not used |
| X | hold to switch snapping | not used |
| Tab | context menu in the viewport | not used |
| Del | delete actors | must delete the railway selection only if one exists |
| Esc | unselect all | a running tool has to take it first |
| F | frame selected actors | solved: frames the route only if a part of it and no actor is selected |
| C, I, Enter | free | — |

## 6. Validation center

One list with severity, text, place and two actions, "Go to" and "Fix" where an automatic fix is safe. Sources: field checks of the definitions, `FTrackBuildReport`, geo and visual validators, terrain state, registered checks. Cheap checks run after each change; expensive ones only on demand. Results are never saved.

## 7. Failure behaviour

- No route open: tabs show "Open or create a route".
- Level without anchor, or two anchors with the same route: tools are off with the reason.
- PIE: read-only.
- A wrong registration (missing name, used ID, nothing to run) is refused and named in the log. A crash inside an extension cannot be caught, because Unreal modules are built without C++ exceptions.
