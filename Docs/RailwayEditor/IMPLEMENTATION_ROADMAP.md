# RailwayEditor — implementation roadmap

Status: order approved in principle (ED-O15, 2026-12-24). Each sub-build: own branch, draft PR, tests, review, owner approval.

## 1. Sub-builds

| Build | Content | Needs | Decision before start | Result |
|---|---|---|---|---|
| 006.1 | this specification, probes | — | — | owner decisions |
| 006.2 | module, mode, tabs, context, extension registry, validation list, settings | 006.1 | ED-O01, O05, O15 | empty but complete workspace with screenshot |
| 006.3 | wizard A–H, where C, D and F only note what is planned; new or existing level with anchor; CRS search and presets; draft, journal, undo. **Merged (PR 44)** | 006.2 | — | route without terrain in one go |
| 006.4 | import from the wizard, path rules and automatic data roots (moved from 006.3), folder index, preflight without assets, page D, structured messages, import for existing routes. **Merged** | 006.3 | — | **owner's manual import passes** |
| 006.5 | terrain panel, page E in full, generation from the wizard, option "Create default environment", window for existing routes, terrain status. **Merged (PR 47).** The stored footprint moves to 006.9 (terrain fitting) — proposal, owner decides | 006.4 | — | terrain from the wizard |
| 006.6 | spike for ion access, overlay gates, provider, streaming, page F | 006.2, terrain for tests | ED-O06 to O12, O19 | imagery on the Landscape. **Deferred** |
| 006.7 | geometry asset, track actor, place, extend, parallels, connect, select, sections, undo. **Merged (PR 48).** Split, join and reverse as own commands move to 006.8 | 006.2 | ED-O02, O03, O04 | laid track is saved |
| 006.8 | numeric editing of all values, handles, height profile, vertical curves, cant, suggestion from the terrain, split, join, reverse. **Merged (PR 52)** ([validation](BUILD006_08_VALIDATION.md)) | 006.7 | — | complete geometry |
| 006.9 | A: several constructions on one track, joints, simple trackbeds, own copies. **Merged (PR 53)** ([validation](BUILD006_09_A_VALIDATION.md)). B: terrain fitting with cut and fill, **deferred by the owner on 2026-12-29, not completed** | 006.5, 006.8 | ED-O13, O14, O17 | finished section |
| 006.10 | [user interface of all Railway windows](BUILD006_10_UI_REQUIREMENTS.md) (binding), elevation tiles in the background, [user guide](EDITOR_USER_GUIDE.md), full run. **Implemented, draft pull request** ([validation](BUILD006_10_VALIDATION.md)) | all except 006.6 and 006.9 B | layout approved 2026-12-29 | acceptance by the owner is open |

## 2. Dependencies

```mermaid
flowchart LR
    1[006.1] --> 2[006.2] --> 3[006.3] --> 4[006.4] --> 5[006.5] --> 9[006.9] --> 10[006.10]
    2 --> 6[006.6] --> 10
    2 --> 7[006.7] --> 8[006.8] --> 9
```

## 3. Changes to the proposed order

The order of the brief works. Three changes are proposed:

1. **Path messages first.** Rules 1, 2 and 5 of [GEODATA_WORKFLOW §3](GEODATA_WORKFLOW.md) and the new texts are a small fix in RailwayGeoEditor. It should come before 006.2, because the owner's 005.10 check is blocked by it (ED-O16).
2. **Spike for ion access early.** The largest risk is outside our control. A limited test (two sessions) directly after 006.2 shows whether 006.6 can start as planned. It needs approval for downloads (ED-O18).
3. **006.7 does not wait for 006.6.** Track can be laid on terrain and reference line without imagery. If Cesium is blocked, the rest continues.

## 4. Not in Build 006

RailwayMap, network and rules, turnouts, stations, markers, physics, vehicles, Blueprint interfaces, LiDAR, Cesium terrain, HLOD, real complete route.

## 5. Go / no-go

| Build | Stop when |
|---|---|
| 006.2 | input of Railway Mode conflicts with Landscape Mode or selection in a way that cannot be solved |
| 006.4 | the official DGM1 files cannot be imported by choosing the folder |
| 006.6 | spike variants A and C fail, or overlay gate 1, 3 or 4 fails; then the owner decides |
| 006.7 | saved data are not bitwise equal after reload |
| 006.9 | conformance changes track data or is not repeatable |

**006.2: implemented, waiting for review and merge** (evidence in [VALIDATION_AND_TESTS §2a](VALIDATION_AND_TESTS.md)). The stop rule did not apply: Railway Mode and Landscape Mode replace each other cleanly, and actors stay selectable in Railway Mode. Key conflicts are listed in [EDITOR_WORKSPACE §5](EDITOR_WORKSPACE.md).
