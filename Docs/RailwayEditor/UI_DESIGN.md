# RailwayEditor — UI design

Status: layout approved in principle (ED-O01). The real workspace of 006.2 is shown in [WORKSPACE_QUICKSTART](WORKSPACE_QUICKSTART.md); the owner reviews the look there. Labels are shown in English like the rest of the SDK; all texts use `LOCTEXT`, so German can follow.

## 1. Principles

- The user sees the next step, not the internals. Asset names, hashes, block keys and CRS strings are in "Details".
- One value is entered once. Everything that can be derived is shown and can be changed.
- Every button that cannot run says why.
- Native widgets: `SDockTab`, details views, `SWizard`-like pages, `ToolMenus`. No own style except icons.
- Colour never carries the meaning alone; each state also has an icon and a word.

## 2. Workspace

```text
+--------------------------------------------------------------------------------------------------+
| Railway v | Select | Straight  Arc  Transition | Connect | Split | Delete | Profile | Imagery [x] 60% |
+----------------------+-----------------------------------------------------+---------------------+
| ROUTE OUTLINER       |                                                     | PROPERTIES          |
| Search...            |                                                     | Arc 7               |
| v Selketal (test)    |                                                     | Radius     180.000 m|
|   v Geo reference    |                                                     | Length      64.250 m|
|     KML main line    |              LEVEL VIEWPORT                         | Direction  right    |
|   v Terrain          |        Landscape + imagery overlay                  | Start  km 1+204.310 |
|     42 tiles  ok     |        track preview, snap marker                   | Heading  033.124 deg|
|     3 tiles missing !|                                                     |---------------------|
|   v Tracks           |                                                     | Gauge     1000 mm   |
|     Main line        |                                                     | Visual  M-MED       |
|       Straight 6     |                                                     | [Apply]  [Revert]   |
|       Arc 7       <  |                                                     |                     |
|   > Visuals          |  R 180.0 m  L 64.25 m  snapped: end of Arc 7        |                     |
+----------------------+-----------------------------------------------------+---------------------+
| HEIGHT PROFILE   terrain ----  track ====                                  | VALIDATION  2 ! 0 x |
|  320 |        ____----                                                     | ! Grade 4.1 % at    |
|  310 |===-----=========                                                    |   km 1+300 [Go to]  |
+--------------------------------------------------------------------------------------------------+
| Route: Selketal (test) | 51.7000 N 11.1000 E  H 312.40 m | Imagery: 12 loading | Terrain 60 % [x]|
+--------------------------------------------------------------------------------------------------+
```

## 3. Wizard page

```text
+-------------------------------------------------------------------------------+
| New route                                                                     |
|  1 General   > 2 Origin   3 Reference   4 Elevation   5 Level   6 Imagery  7 Create
|-------------------------------------------------------------------------------|
|  Region       [Germany, Saxony-Anhalt            v]                           |
|               ETRS89 / UTM zone 32N, heights DHHN2016 (NHN)       [Details]    |
|  Origin       Latitude [ 51.700000 ]  Longitude [ 11.100000 ]  [From KML start]|
|  Height       [ 312.40 ] m   source: DGM1 at this point          [Read again]  |
|  Direction    [ 33.00 ] deg from true north            [From reference line]   |
|                                                                               |
|  i The origin is only the zero point of the coordinates. It is not the start   |
|    of the line, not km 0 and not the player start.                             |
|-------------------------------------------------------------------------------|
|  [Save draft]                                      [Back]  [Next]   [Cancel]   |
+-------------------------------------------------------------------------------+
```

## 4. Elevation page

```text
|  Folder  [ ...\DGM1                                   ] [Choose folder...]     |
|  Found   4 GeoTIFF, 1 m, ETRS89 / UTM 32N, heights: not stated -> [DHHN2016 v] |
|  Corridor [ 3000 ] m on each side of the reference line                        |
|  +------------------+   42 tiles needed                                        |
|  | ##.. preview map |   38 complete   1 partial   3 missing                    |
|  +------------------+   [Show missing in viewport]  [Copy list of missing]     |
|  Source  Provider [        ]  Licence [        ]  Attribution [        ]        |
|  ! Licence data is required before anything is created.                        |
```

The preview is drawn with tile rectangles only. It is not a map module.

## 5. Imagery panel

```text
|  Aerial imagery  [on]   Opacity [======----] 60 %    Quality [Medium v]        |
|  Source [My ion asset: Orthophoto       v]   Laying track from it: allowed      |
|  Token  stored for this Windows user     [Test] [Change] [Remove]              |
|  Status 128 tiles, 210 MiB, 3 loading    (c) provider text         [ion logo]   |
```

A source where tracing is forbidden shows: "Viewing only. The provider does not allow drawing from this image."

## 6. Messages

| Bad (today) | New |
|---|---|
| `Data root 'None' is not mapped on this machine.` | "No data folder is selected. Choose the folder that contains your elevation files." [Choose folder] |
| `The file is not inside data root 'DGM1'.` | "Row 2 is empty." [Remove] or "'x.tif' is outside data folder 'DGM1'." [Add its folder] [Remove] |

Form: what, where, what next. One message per problem. Full texts of the path cases: [GEODATA_WORKFLOW §3](GEODATA_WORKFLOW.md).

## 7. Accessibility

Keyboard access to every command, focus order as shown, minimum text size of the editor style, tooltips with units, no information only by hover.
