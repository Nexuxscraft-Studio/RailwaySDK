# Review of Build 006.10 (user interface)

2026-12-29. Three independent read-only reviews by agents that had written none of the code: data and threads, usability against the [requirements](../BUILD006_10_UI_REQUIREMENTS.md), and a second one of the fixes. No critical finding. The fixes after the second review were not reviewed again; they are covered by tests.

## Usability

| Severity | Finding | Result |
|---|---|---|
| high | a grey *Apply* did not say why | reason beside it and in the tooltip |
| high | the height field was hidden without a selected point | always shown, disabled, with a hint |
| medium | the reason of a refused drag vanished on release with all panels closed; names in tabs cut off; the menu *Panels* closed a panel that was only behind another tab; number fields refused or changed input without a word; refusals did not name the track; *Route Validation* showed internal field names; *Go to* opened the Content Browser and did not select the track | fixed; names in tabs are still shortened in a small window, rare messages about definitions still use field names |
| medium | the bar could be missing after the layout changed or *Play* ended | fixed; without a viewport and during *Play* there is none (known limit) |
| low | *Whole Track* with two meanings, reset failed without a word, one thing with several names, missing tooltips, messages without a solution, two outdated quickstarts | fixed; *Elevation* and *Height*, *Distance to Terrain* and *Elevation Offset* remain side by side |

## Data and threads

No critical or high finding. Fixed: flat tiles with equal content were mixed up, an update of the elevation data in the same asset was not noticed, a corrected data folder was not tried again, copies for the other thread were kept in memory, the scale changed below the mouse while a point was dragged.

## Second review, of the fixes

| Severity | Finding | Result |
|---|---|---|
| high (tests only) | a height profile was copied together with its registration, which later wrote into freed memory | copying is forbidden; two places in tests corrected |
| medium | *Reset Railway Layout* closed the windows for a new route, geodata and Landscape without their questions, also while they work or roll back | refused while one of them is open; test |
| medium | the scale still changed when the panel changed its size during a drag | size counts after the drag; test |
| low | the test for copies in memory proved too little | compares all copies |
| low | an error stayed after the source file was restored | file time and size are compared; test |
| low | old heights after the origin of the route was changed | origin is compared |

The reviewer found no way in which a track changes a Landscape, track mathematics, saved data or IDs.

## Found by tests

| Severity | Finding | Result |
|---|---|---|
| **high** | **crash** when a marked place was dropped by an undo while Route Properties opened | fixed; regression test |
| **high** | **crash** when the layout was reset while Railway Mode was on | the reset runs in steps |
| medium | two threads that calculate the same tile: one waited about 5 s for the file and logged an error; heights were right | first file counts; test |
| test only | `Change.Tour` clicked controls that were not in view and depended on the size of the window | reworked, not run with a renderer since: [flaky](../BUILD006_10_VALIDATION.md#flaky-test-changetour) |
| low | the line below the height profile ran out of a narrow window | wraps |
