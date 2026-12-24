# Build 006.1 — review record

2026-12-24. Read-only reviews by the project agents, each with its own area, on commit 3f82bc0 / 11d16ea. The lead checked and fixed the findings. H = high, M = medium, L = low.

## 1. Track (railway-track)

| # | | Finding | Disposition |
|---|---|---|---|
| 1 | H | moving stations changes grades; end points missing for extend | fixed: rule per operation, TRACK_EDITING_MATHEMATICS §6 |
| 2 | H | profile and cant undefined for split and join; `MaxGradeBreak` is 0 | confirmed in `TrackProfileBuilder.cpp`; fixed, §1 and §6a, reference EDT-M-12 |
| 3 | H | Reverse without math, API, test | fixed, §6a; plan part EDT-M-11; cant and profile test in 006.7 |
| 4 | M | one free element cannot close a joint | fixed: three unknowns; movement in Join limited and shown |
| 5 | M | S-curve did not check the length along the track | fixed in script and text, EDT-M-05/06 |
| 6 | M | near and at 180 degrees | fixed: search limit, own reason, half turn EDT-M-09 |
| 7 | M | elements of length 0 | fixed, EDT-M-10 |
| 8 | M | operations and ID rules incomplete | fixed, API_SPECIFICATION §3 |
| 9 | M | profile suggestion not buildable as described | rewritten, marked as untested proposal |
| 10–12 | L | given start poses, name per track, old build numbers | fixed |

## 2. Imagery and rendering (railway-rendering)

| # | | Finding | Disposition |
|---|---|---|---|
| 1 | H | depth tolerance 0.1 % paints over flat track at a distance | **confirmed by measurement** and fixed: tolerance 1e-6, twelve cases up to 2 km |
| 2 | H | changing `r.CustomDepth` registers all components again | confirmed in source by the reviewer; ED-O10 changed, new gate 9 |
| 3 | H | jitter also at 100 % screen percentage | limit and gate 1 corrected; **not solved**, gate of 006.6 |
| 4 | M | dirty state not measured for the chosen mask | measured in the second run: not marked |
| 5 | M | statements on largest error too strong | corrected |
| 6 | M | conditions of the probe missing; real switch-off not tested | conditions added; real switch-off measured: identical |
| 7 | M | detection of lost masks | corrected, test stays gate 3 |
| 8 | M | limits of `SetPreviewOverride` | TRACK_EDITING §8 corrected |
| 9 | M | gauge check does not exist | corrected, ED-O17 |
| 10, 11 | M | tile size against budget; ring centre in flat views | corrected |
| 12 | L | HLOD, PIE, captures | added |

## 3. Editor (railway-editor)

| # | | Finding | Disposition |
|---|---|---|---|
| 1 | H | reference imported before the Geo asset exists | fixed, order changed |
| 2 | H | coverage and estimate need assets that do not exist yet | fixed: preflight function, new in 006.4 |
| 3, 4 | H | journal: own later saves, crash between writing and noting | fixed: intent before, hash update after |
| 5 | H | page C needs data roots of 006.4 | fixed: moved to 006.3 |
| 6 | M | height needed before the folder is chosen | fixed |
| 7 | M | imagery module "optional" but linked | fixed: direction reversed |
| 8 | M | extension contract incomplete | fixed |
| 9 | M | undo of manifest settings restores old results | rule changed; to be tested in 006.5 |
| 10–12 | M/L | unsaved levels, undo barrier, wrong statement on an engine module | fixed |

## 4. Geodata (railway-geo)

| # | | Finding | Disposition |
|---|---|---|---|
| 1, 5 | H/M | order and journal, same as section 3 | fixed |
| 2 | H | slope rule without toe | fixed, TERRAIN_CONFORMANCE §3 |
| 3 | M | service refuses incomplete runs by default | fixed |
| 4 | M | path fix incomplete (time between check and use, other readers) | fixed: one shared open function |
| 6, 7 | M | clearance and tolerance | fixed |
| 8 | M | later terrain run removes the fitting | fixed: stored footprint |
| 9 | M | no rule for ETRS89 / WGS 84 | fixed |
| 10 | M | licence duties, missing sources | fixed: addresses added, source required |
| 11, 12 | L | values and states differ from the code | fixed |
| – | | round trips do not find a wrong heading sign | reference IMG-12 added; PROJ comparison in 006.6 |

## 5. QA (railway-qa), on commit 8da66b8

Verdict: GO WITH CONDITIONS for 006.2 is justified.

| # | | Finding | Disposition |
|---|---|---|---|
| 1 | H | new rule for relative paths could refuse files from the file dialog | fixed: dialog result becomes absolute; both readings are checked; test case added |
| 2 | H | very wide data folders would make the check useless | fixed: refused, always confirmed |
| 3 | M | basis of drawing without field and interface | fixed: field in the proposed asset, neutral interface |
| 4 | M | old arrow in the diagram, no wizard page registration | fixed |
| 5, 6 | M | conditions and owner decisions incomplete | fixed: ED-O18 to O20, roadmap aligned |
| 7 | M | path work without clear sub-build | fixed |
| 8 | M | largest change on the cube not reported | fixed |
| 9 | M | probe evidence incomplete | mode source and log lines added |
| 10–12 | L | double check number, old map number, different messages | fixed |

The fixes after this review were checked by the lead only.
