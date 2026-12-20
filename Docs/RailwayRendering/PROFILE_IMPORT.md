# Rail profile import · 004.3

In the Content Browser create a Data Asset of class `RailwayRailProfileDefinition`. Set a unique stable `DefinitionId` and a `DisplayName`. Right-click the asset and select **Import Rail Profile (CSV/JSON)**. Selecting a file replaces the outlines, region names and provenance in a single undoable edit after field and geometry validation. The identity stays unchanged. Inspect the result, run **Validate Assets** and save. No source file is watched.

Both formats use UTF-8 (optional BOM), metres, decimal points and finite coordinates. Author the right rail looking along the track. The origin is at the running surface. Positive u points toward the field side and positive v points up. Use a simple counter-clockwise outline, start at a hard vertex and omit the repeated closing vertex. The region index on each vertex applies to the outgoing edge. The examples below describe the same synthetic rectangle for import testing only.

## CSV v1

```csv
# railway-rail-profile v1
lod,u_m,v_m,edge,region
0,0.025,-0.1,hard,0
0,0.025,0,hard,0
0,-0.025,0,hard,0
0,-0.025,-0.1,hard,0
```

The exact header is required. Its unit suffixes specify metres. The optional version comment must precede the header. Other whole-line comments beginning with `#` and blank lines are ignored. Use five unquoted comma-separated fields, contiguous LOD blocks starting at zero, lowercase `hard` or `soft`, and integer region indices 0 through 255. Slots receive names Region0, Region1 and so on. CSV declares zero deviation for every LOD. Use JSON for simplified outlines with nonzero deviation. CSV starts as synthetic with the source filename. For measured profiles supply the source and licence and clear the synthetic flag before use.

## JSON v1

```json
{
  "format": "railway-rail-profile",
  "version": 1,
  "units": "m",
  "provenance": {
    "synthetic": true, "source": "Import example",
    "license": "", "validity": "", "notes": "Synthetic rectangle"
  },
  "regions": ["Region0"],
  "lods": [{
    "maxDeviation_m": 0,
    "outline": [
      {"u": 0.025, "v": -0.1, "edge": "hard", "region": 0},
      {"u": 0.025, "v": 0, "edge": "hard", "region": 0},
      {"u": -0.025, "v": 0, "edge": "hard", "region": 0},
      {"u": -0.025, "v": -0.1, "edge": "hard", "region": 0}
    ]
  }]
}
```

Use exactly the shown keys, in any order. Duplicate and unknown keys fail. Write Unicode characters directly in UTF-8. Simple JSON escapes are supported, Unicode escape sequences are outside this subset. Provide 1–256 distinct names. LOD0 has zero deviation. Each later outline declares a nondecreasing maximum deviation from LOD0. Measured profiles require source and licence.

## Validation context

The Content Browser has no selected alignment. Standalone profile checks use measurement depth 14 mm with zero inclination and defer width compatibility to installation. Standalone bed validation uses a 150 mm placeholder sleeper height for the sleeper-bottom datum. Combined visual validation uses the synthetic reference gauge of 1 m and cant reference width of 1.05 m. Always check the chosen installation on the Preview Actor with the intended track settings. A width error in the synthetic context can depend on that choice.
