# RailwayEditor — track visuals

Status: early specification, replaced by [Build006_09/TRACK_VISUALS](Build006_09/TRACK_VISUALS.md), which is built. Gauge field and several constructions on one track exist since 006.9. Since 006.7 a construction can be chosen while laying and for selected tracks; it is stored directly in `FRailwayStoredTrack::Visual`, without a `URailwayTrackDefinition` (rules 4 and 5 do not apply). The sleeper is compared with the gauge as a stopgap for ED-O17.

## 1. Today

`URailwayTrackVisualDefinition` with rail, sleeper, fastener and trackbed definitions, LOD and provenance exists, plus a compiler and validator. A track gets it through `Alignment.Track` (`URailwayTrackDefinition`) or directly on the preview actor. One visual per alignment; ranges are planned but not built.

## 2. Panel

List of all visual definitions with picture, gauge (when stated), type, author and note "synthetic" or source. Filter by gauge is on by default. A click on "Preview" shows the visual on the selected range with an own preview component (`SetPreviewOverride` cannot change the visual), "Assign" stores it. "Edit" opens the asset; "Duplicate" makes an own copy. Library assets of the plugin are read-only for the user.

## 3. Rules

1. The visual never changes geometry or gauge.
2. **There is no gauge check today.** The visual definition has no gauge field; rails follow the gauge of the alignment, and the existing rail width message only compares rail spacing with the cant width. Proposal: optional gauge field in the visual definition (schema change, ED-O17). Until then the sleeper length is shown and the user decides.
3. The panel compiles the visual **before** it assigns it (`CompileTrackVisual`). Today a failed visual clears the track display; with the check in front, the old one stays.
4. Assignment is one transaction on the geometry asset (`Track` reference).
5. A visual without a `URailwayTrackDefinition`: the panel creates one after confirmation, named after the visual.
6. Placeholder data are marked "synthetic"; the editor never calls them measured.

## 4. Ranges

Changing the visual inside one alignment needs visual ranges (`FTrackVisualRange` in RailwayRendering DATA_DEFINITIONS §8), which is a schema extension. Until then: split the track at the station and assign two visuals. The tool offers this directly. The chunk seam at the split is tested by existing seam tests only for one alignment; a test across two alignments is part of 006.9.

## 5. Pictures

Generated with the normal asset thumbnail system from a 10 m sample track. Stored as thumbnail in the asset, no extra file.

## 6. Acceptance

Assign, undo, redo, save and reload; preview leaves no change behind; wrong gauge refused when the field exists; 20 visuals in the list open in less than 1 s after thumbnails exist.
