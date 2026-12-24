# RailwayEditor — track visuals

Status: specification for 006.9.

## 1. Today

`URailwayTrackVisualDefinition` with rail, sleeper, fastener and trackbed definitions, LOD and provenance exists, plus a compiler and validator. A track gets it through `Alignment.Track` (`URailwayTrackDefinition`) or directly on the preview actor. One visual per alignment; ranges are planned but not built.

## 2. Panel

List of all visual definitions with picture, gauge, type, author and note "synthetic" or source. Filter by gauge is on by default. Hover shows the visual on the selected track as preview, click assigns it. "Edit" opens the asset; "Duplicate" makes an own copy. Library assets of the plugin are read-only for the user.

## 3. Rules

1. The visual never changes geometry or gauge.
2. A visual with another gauge is shown with the reason and cannot be assigned (check exists: rail width mismatch).
3. Compile errors are shown in the panel; the old visual stays.
4. Assignment is one transaction on the geometry asset (`Track` reference).
5. A visual without a `URailwayTrackDefinition`: the panel creates one after confirmation, named after the visual.
6. Placeholder data are marked "synthetic"; the editor never calls them measured.

## 4. Ranges

Changing the visual inside one alignment needs visual ranges (`FTrackVisualRange` in RailwayRendering DATA_DEFINITIONS §8), which is a schema extension. Until then: split the track at the station and assign two visuals. The tool offers this directly. The chunk seam at the split is tested by existing seam tests only for one alignment; a test across two alignments is part of 006.9.

## 5. Pictures

Generated with the normal asset thumbnail system from a 10 m sample track. Stored as thumbnail in the asset, no extra file.

## 6. Acceptance

Assign, undo, redo, save and reload; preview leaves no change behind; wrong gauge refused; 20 visuals in the list open in less than 1 s after thumbnails exist.
