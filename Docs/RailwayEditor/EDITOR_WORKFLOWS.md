# RailwayEditor — workflows

Status: specification, except §0 (006.3), §0a (006.4) and §0b (006.5), which work. Step details are in the linked documents.

## 0. New route today (006.3)

1. Railway Mode > **New Route** (or Tools > Railway > New Route). Enter the name and choose the default gauge. Place and author are optional.
2. Enter latitude, longitude, height and where the height comes from. A synthetic route needs none of them.
3. Reference, elevation, level and imagery can be left as they are.
4. Check the summary and press **Create Route**. The route opens in the workspace.
5. Terrain: §0b.

The default gauge chosen there is a preset for new tracks, not a limit of the route.

Details: [WIZARD_QUICKSTART](WIZARD_QUICKSTART.md).

## 0a. Geodata today (006.4)

New route: choose the line on page Reference and the folder on page Elevation; both are checked and imported with the route.
Existing route: open it, then Tools > Railway > **Import Geodata**. Then generate the terrain, §0b.

Details: [GEODATA_QUICKSTART](GEODATA_QUICKSTART.md).

## 0b. Terrain today (006.5)

New route: choose line and folder, keep **Together with the route**, confirm gaps if there are any, **Create Route**. The route opens with Landscape, light and sky.
Existing route: open it, then **Generate Landscape**; **Add Light and Sky** works without geodata.

Details: [LANDSCAPE_QUICKSTART](LANDSCAPE_QUICKSTART.md), [ENVIRONMENT_SETUP](ENVIRONMENT_SETUP.md).

## 1. New route with official data (target of 006)

1. Railway > New route. Name, real route, gauge.
2. Choose the KML. The line appears as reference.
3. Region Germany; origin from the KML start; direction from the line.
4. Choose the folder with DGM1 tiles. The wizard finds the files, asks once for missing height system and licence.
5. Coverage is shown. Missing tiles are listed; continue or add another folder.
6. New level, summary, Create.
7. The workspace opens on the route with terrain and reference line.

Target: fewer than 20 inputs and no internal key ([VALIDATION_AND_TESTS §4](VALIDATION_AND_TESTS.md)). Since 006.5 no second window is needed; origin and direction are still typed.

## 2. Lay the first track

1. Track Placement > Straight. Move the mouse: the start snaps to the reference line or is free.
2. Click start, click end. The preview shows length and heading.
3. The next element starts at the end with the same heading. Choose arc; the radius follows the mouse, `Tab` allows exact numbers.
4. Transitions are added with the default length of the rule; without a rule the user enters one.
5. Enter accepts. One undo step. The saved asset changes, then the final mesh is built.

Details: [TRACK_EDITING](TRACK_EDITING.md).

## 3. Close a gap

Select two track ends > Connect. The tool shows up to five solutions with radius, transition length and total length, or the reason why none exists. The user picks one.

## 4. Set heights

Open the height profile. "From terrain" proposes a profile with the grade limit. Move points, check cut and fill, apply. [TRACK_PROFILE_EDITOR](TRACK_PROFILE_EDITOR.md)

## 5. Fit terrain

Track finished > Terrain > Fit to track. Preview of cut and fill, limits, then one batch run. [TERRAIN_CONFORMANCE](TERRAIN_CONFORMANCE.md)

## 6. Extend the corridor

Change the reference line or width > Update plan. New tiles are listed as "to do", unchanged tiles are skipped, tiles outside are kept as "retired" and never deleted by themselves. [LANDSCAPE_WORKFLOW](LANDSCAPE_WORKFLOW.md)

## 7. Imagery

Imagery tab > source, token once, on. Move the slider. Off shows the unchanged Landscape. If the network fails, the overlay shows the last loaded tiles or nothing; all other tools continue. [NATIVE_LANDSCAPE_IMAGERY_PROJECTION](NATIVE_LANDSCAPE_IMAGERY_PROJECTION.md)

## 8. Common errors

| Situation | Reaction |
|---|---|
| Folder moved | "The folder of data source 'DGM1' was not found" with [Choose folder]; assets keep the key |
| File changed after import | tile state "out of date", update offered |
| Two people edit the same track asset | source control checkout is requested before the first change; without it the tool is read-only |
| Edit breaks a limit | red element, value and limit; accept is off for geometry errors, allowed with a warning for rule limits |
| Editor closes during generation | next start offers Continue |
