# Build 006.9 part A — stored data, upgrade and downgrade

Status: built and tested with a real build of 006.8 (`8921f6f`). Results: [validation](../BUILD006_09_A_VALIDATION.md).

## What changed

| Asset | New fields | `SchemaVersion` | Custom version |
|---|---|---|---|
| `URailwayTrackGeometryDefinition` | `VisualChanges` in each `FRailwayStoredTrack`: station, construction, transition length | 1 → 2 | the old one stays at 1; a **new** one (`RailwayTrackGeometryConstructions`) says that the list is stored |
| `URailwayTrackVisualDefinition` | `NominalGaugeMeters`, `GaugeToleranceMeters` | 1 → 2 | a new one for both definitions |
| `URailwayTrackbedDefinition` | `Form` (Free, Ballast, Slab) and the values of the simple forms | 1 → 2 | same |

`Visual` of a track stays the construction from station 0. `FRailwayAlignmentData`, IDs, sections and connections did not change.

Rules for `VisualChanges` (`FRailwayStoredTrack::CheckVisualChanges`): sorted; 0 < station < length; changes keep 1 mm from each other, from transitions and from the ends of the track; two transitions may touch, and a transition may reach an end of the track; half of a transition lies on each side of its station.

## Upgrade

Files of 006.7 and 006.8 open without a question. New fields get values that mean "as before": no change along the track, gauge not stated, form *Free*. The file on disk changes only when the user saves it.

## Downgrade

A file that was saved by 006.9:

| In 006.8 | Result |
|---|---|
| load | works, with the engine's warning about an unknown custom version |
| look | the whole track has the construction from station 0; later constructions are not shown |
| edit | refused: "… was saved by a newer RailwaySDK. It is shown but not changed, because newer values would be lost." |
| validation | the asset is reported as not valid |
| Content Browser | the asset may be missing in searches until it is loaded, because the registry skips files with an unknown version |

**Limits.** The old build cannot prevent that somebody saves the asset in its own asset window; the changes along the track are then lost. Own constructions and trackbeds have no such protection in the old track tools. There is no command that writes the old format. Keep a copy of the project, or its state in source control, before saving routes with 006.9 if an older SDK must read them.

Why a new custom version: the engine refuses to load a file with a **higher number of a version it knows**, so the track would be gone completely in 006.8. An unknown version is only a warning (`LinkerLoad.cpp`). The first draft had this mistake; the independent review found it.
