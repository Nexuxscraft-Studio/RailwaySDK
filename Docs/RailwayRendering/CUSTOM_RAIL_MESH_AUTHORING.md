# RailwayRendering — custom rail mesh authoring, data assets and import (Build 004.4)

Status: Build 004.4 authoring contract. See [BUILDLOG](../../BUILDLOG.md) for implementation and verification status. Deformation mathematics: [CUSTOM_RAIL_MESH_DEFORMATION.md](CUSTOM_RAIL_MESH_DEFORMATION.md). Decisions RR-D21…RR-D35 and decisions RR-O17…RR-O24: [DECISIONS.md](DECISIONS.md). Review corrections: [REVIEWS/BUILD004_04A_REVIEW.md](REVIEWS/BUILD004_04A_REVIEW.md).

## 1. Goal and principle

Owner decision for Build 004.4: rails come either from a **procedural 2D profile** (existing, unchanged) or from an **imported 3D static mesh segment** that is deformed along the track. Principle: *data-driven, no-code content authoring*. An artist imports an FBX/glTF rail segment, creates one data asset (or uses the static mesh context menu), presses **Convert**, assigns the asset in a track visual definition and sees the result on a preview actor. No C++, no Blueprint graph and no project restart is involved. C++ remains the implementation language and stays available to SDK consumers (AGENTS.md).

**Visual only (normative).** An imported rail mesh is visual content. It has no collision, is approximated by chord tolerance and LODs, and is never exposed to RailwayPhysics or RailwayVehicle. A provenance record on a rail mesh describes the visual source, not contact accuracy. The wheel–rail contact profile of Build 011 (RR-O14) is separate data that is never derived from or validated against rail meshes or profiles.

## 2. Data asset structure

### 2.1 Options considered (decision matrix, RR-D21)

| Criterion | A: extend `URailwayRailProfileDefinition` with mesh fields | **B: separate `URailwayRailMeshDefinition` + geometry mode in the visual definition** | C: abstract base `URailwayRailGeometryDefinition` with two subclasses | D: discriminated union struct inside the visual definition |
|---|---|---|---|---|
| backward compatibility of existing profile assets | fields added to a class whose meaning changes | **unchanged class, additive fields on the visual only** | reparenting changes the primary asset type of every profile asset (`URailwayDefinition::GetPrimaryAssetId` uses the first class below `URailwayDefinition`) → new asset IDs that a class redirect cannot fix | unchanged profile assets |
| validation clarity | half the fields irrelevant per mode; validation must branch | **one class per source, focused validation** | clean | nested struct validation, no own asset |
| reuse across visuals | yes | **yes (soft reference)** | yes | no — mesh data duplicated in every visual |
| primary asset registration | none new | **one new type (owner approval, RR-O17)** | base type plus migration | none |
| asset manager discovery, cook rules, size | profile assets become heavy (MB of mesh data) even when unused | **mesh data only where a mesh rail is used; soft ref loads on demand** | same as B | every visual heavy |
| editor UX | confusing (profile editor shows mesh buttons) | **clear: Profile asset vs Rail Mesh asset; visual chooses the mode** | clear | inline data in visual, poor reuse |
| schema versioning | profile schema bump | **new class starts at its own `SchemaVersion = 1`; visual schema stays 1 (additive fields with defaults)** | bump for all | visual schema bump |
| shipping / runtime risk | low | **low** | migration risk | low |

**Chosen: B.** Option C was rejected for the asset-ID break, A for coupling and asset weight, D for missing reuse.

### 2.2 Changes to `URailwayTrackVisualDefinition` (additive, RR-D22, owner approval RR-O18)

| Field | Type | Default | Meaning |
|---|---|---|---|
| `RailGeometryMode` | `ERailwayRailGeometryMode { ProceduralProfile = 0, CustomStaticMesh = 1 }` | `ProceduralProfile` | selects the rail source; all existing assets load in procedural mode unchanged |
| `RailMesh` | `TSoftObjectPtr<URailwayRailMeshDefinition>` | null | required when the mode is `CustomStaticMesh` |
| `RailMeshMaterials` | `TMap<FName, TSoftObjectPtr<UMaterialInterface>>` | empty | override per mesh material slot name; missing entry → material recorded in the mesh definition |

Validation changes (concrete, replacing the current unconditional rule):

- `ValidateFields`: `RailProfile` is required only in `ProceduralProfile` mode, `RailMesh` only in `CustomStaticMesh` mode ("RailMesh required for CustomStaticMesh", existing "`<Field> required`" style); `RailGeometryMode ≤ CustomStaticMesh` is checked in the existing enum-range style. The rendering issue code `RailMeshMissing` exists only in the compiler report; field validation emits text with the field path.
- `CompileTrackVisual`: in mesh mode it does not load `RailProfile` and skips the `RailMaterials` region-key check (stale profile keys must not raise errors); it checks `RailMeshMaterials` keys against the mesh slot names instead (`RailMeshMaterialKeyUnknown`, warning).
- Regression tests: both modes, and an old asset without the mode field (RR-UE-CM-DEF-01).

`RailProfile` and `RailMaterials` stay stored and are ignored in mesh mode, so switching back loses nothing. Inclination, seat pad, sleeper, fastener, trackbed and render settings apply to both modes. `SchemaVersion` stays 1: the fields are additive with defaults that reproduce the old behaviour (Build 002 rule; precedent `URailwayTrackDefinition::VisualDefinition`). **Limitation:** an older SDK build loading a `CustomStaticMesh` visual drops the unknown fields and falls back to procedural mode (or reports "RailProfile required"); there is no downgrade detection.

### 2.3 `URailwayRailMeshDefinition` (new Primary Data Asset, RailwayDefinitions, RR-D23, owner approval RR-O24)

Fields are grouped in two details categories. **Conversion** fields are inputs of Convert and part of `SourceContentHash`; changing them marks the asset out of date. **Deformation** fields are applied live by `CompileRailMesh` at generation time, are not hashed into the source hash and rebuild the preview immediately.

| Field | Category | Type | Default | Meaning |
|---|---|---|---|---|
| `DisplayName` | — | `FText` | — | inherited |
| `SourceMesh` | Conversion | `TSoftObjectPtr<UStaticMesh>`, property inside `WITH_EDITORONLY_DATA` | null | the imported segment; read only by the editor conversion |
| `SourceLodIndex` | Conversion | `int32` | 0 | source model LOD used for LOD0; must have a mesh description (not reduction-generated) |
| `AdditionalSourceLods` | Conversion | `TArray<FRailwayRailMeshLodSource>`, property editor-only (struct type declared outside the editor-only block) | empty | optional further LODs; used from 004.7 |
| `LongitudinalAxis`, `LateralFieldAxis`, `VerticalAxis` | Conversion | `ERailwaySignedAxis { PosX, NegX, PosY, NegY, PosZ, NegZ }` | `PosX`, `PosY`, `PosZ` | source axis for ξ (track forward), u (field side of the **right** rail), v (up). Three distinct axes; a determinant −1 set is converted (§4) |
| `SourceUnitsToMeters` | Conversion | `double` | 0.01 | Unreal centimetres to metres |
| `UniformScale` | Conversion | `double` | 1.0 | > 0; no non-uniform scaling |
| `ReferencePointMeters` | Conversion | `FVector2D` (u, v, converted frame) | (0, 0) | running-surface point on the crown; **Detect** fills it (§3.2) |
| `DetectReferenceDepthMeters` | Conversion | `double` | 0.014 | depth below the head top at which Detect measures the head width (synthetic default; the track's d_G is not known at conversion) |
| `bOverrideSegmentStart`, `SegmentStartMeters` | Conversion | `bool` (`InlineEditConditionToggle`), `double` | false, 0 | explicit ξ of the segment start; otherwise derived as the minimum ξ |
| `bOverrideSegmentLength`, `SegmentLengthMeters` | Conversion | `bool`, `double` | false, 0 | explicit L_s; otherwise the ξ extent. Field validation checks 0.05–50 m only when overridden; conversion checks the derived value (`SegmentLengthInvalid`) |
| `GaugeAnchorMode` | Deformation | `ERailwayRailMeshGaugeAnchor { DeriveFromMesh, Explicit }` | `DeriveFromMesh` | §3.3 |
| `GaugeReferenceSliceFraction` | Deformation | `double` | 0.5 | gauge slice position as fraction of L_s, in (0, 1) |
| `GaugeFaceLateralMeters` | Deformation | `double` | 0 | u of the gauge face at d_G for `Explicit` |
| `RepeatMode` | Deformation | `ERailwayRailMeshRepeat { ExactClip, StretchToFit }` | `ExactClip` | CUSTOM_RAIL_MESH_DEFORMATION §3.3 |
| `SegmentPhaseOffsetMeters` | Deformation | `double` | 0 | shifts the segment grid for `ExactClip` |
| `MaxSegmentStretchRatio` | Deformation | `double` | 0.05 | for `StretchToFit`; validated in (0, 0.5] |
| `UvMode` | Deformation | `ERailwayRailMeshUv { Imported, TrackDistance }` | `Imported` | deformation §9 |
| `TrackDistanceTileLengthMeters` | Deformation | `double` | 1.0 | L_u for `TrackDistance`, > 0 |
| `NormalMode` | Deformation | `ERailwayRailMeshNormals { Jacobian, FrameRotation }` | `Jacobian` | deformation §5 |
| `SeamToleranceMeters` | Conversion | `double` | 1e-5 | seam position tolerance, > 0 |
| `SeamNormalToleranceRadians` | Conversion | `double` (`Units="Radians"`) | 0.01745 (1°) | seam normal tolerance, > 0 |
| `MinLongitudinalStretchRatio`, `MaxLongitudinalStretchRatio` | Deformation | `double` | 0.5, 1.5 | deformation §5.4; validated `0 < min < 1 < max` |
| `Provenance` | — | `FRailwayDataProvenance` | synthetic | same rules as profiles; a real rail mesh requires source and licence |

Compiled data (written only by Convert, saved and cooked):

| Field | Exposure | Contents |
|---|---|---|
| `Compiled` | plain `UPROPERTY()` (no Edit/Visible/BlueprintReadOnly) of a USTRUCT with `WithSerializer` and a native bulk `Serialize` (`BulkSerialize` of flat arrays) guarded by a `FCustomVersion` | per LOD: positions `float[3]` (m, converted frame), normals, tangents + binormal sign, up to three UV channels, optional RGBA8 colours (linear), `uint32` indices, sections `{FirstIndex, IndexCount, SlotIndex}`, per-vertex seam flag (start loop / end loop / interior); plus `MaterialSlotNames`, `MaterialSlotDefaults`, bounding box (ξ, u, v), distinct source slices, `UvSpanTiles`, the compiled L_s (double of the float end ξ, deformation §3.2) |
| `CompiledFormatVersion` | `VisibleAnywhere` `int32` | layout/semantic version of `Compiled`. The runtime rejects unsupported values with `UnsupportedFormatVersion` |
| `ConverterVersion` | `VisibleAnywhere` `int32` | editor-only staleness signal: a newer converter marks the asset out of date |
| `SourceContentHash`, `CompiledDataHash` | `VisibleAnywhere` (as strings; `uint64` is not Blueprint-exposed) | hash of the source mesh description plus all Conversion fields; hash of the compiled payload |
| summary | `VisibleAnywhere` | per LOD vertex/triangle/section counts, bounds, L_s, slot names, conversion state |
| `ConversionReport` | `WITH_EDITORONLY_DATA` `TArray<FString>` | last conversion messages (codes plus parameters); not cooked, not localized |

The implementation in `RailwayVisualDefinitions.h` stores native LOD arrays inside `FRailwayCompiledRailMesh`. Format 1 writes the three source UV channels as `UV0`, `UV1` and `UV2`. The rendering adapter maps the third channel to output UV3. `Railway.Definitions.RailMesh` checks the object archive round trip with a synthetic triangle. This check covers serialization only. The packaged test separately verifies cooking and runtime availability.

The bulk arrays are never shown as editable rows: a 65,536-vertex LOD is several megabytes, would freeze the details panel and would be copied by property refreshes. Payload size and load time are measured in RR-UE-CM-DEF-01. A later `FByteBulkData` (lazy loading) is possible without changing the contract.

Positions are float32 in metres in the segment frame. For segments up to 50 m the float spacing is ≤ 3.8e-6 m; route-scale arithmetic happens in double after mapping. Engine-free descriptor in `RenderGeometry/`: `FRailMeshDesc` (API_SPECIFICATION §3.1a), filled by the adapter like `FRailProfileDesc`.

Load-free field validation (RailwayDefinitions): distinct axes; finite positive scale; overridden length in range; ratios and tolerances in range; `MaterialSlotNames` unique, non-`None`, `MaterialSlotDefaults.Num() == MaterialSlotNames.Num()`; section slot indices below the slot count; LOD source entries with valid indices; provenance rule. Geometric checks run in the converter and in `CompileRailMesh` (RR-D12 layering).

UHT notes: no `BlueprintReadOnly` on editor-only properties, on `uint64` or on `TArray<uint32>`; no nested containers (the core's per-channel UV vectors map to named arrays inside the serialized struct).

### 2.4 Registration, discovery, cooking

- **Primary asset type.** `URailwayRailMeshDefinition` is a direct `URailwayDefinition` subclass, so its primary asset type is `RailwayRailMeshDefinition`. The development host registers this type in `Config/DefaultGame.ini` under `/Game/Railway` (RR-O17).
- **Soft references only.** Visual → mesh definition → source mesh are soft references. The compiler loads the mesh definition on the game thread (synchronously in editor and preview, asynchronously in 004.8), copies the compiled data into an immutable `FRailMeshDesc` and does not retain the definition. Only the slot materials are rooted in `FRailwayResolvedVisualAssets` (existing `Materials` array; no new field).
- **Cooking (expected, to verify).** Cooked builds should contain only the compiled data: `SourceMesh` is an editor-only property, and soft paths saved from editor-only properties are recorded as editor-only and are expected not to be cook dependencies. This is **expected behaviour, verified by RR-UE-CM-COOK-01** (cooked asset-registry evidence), not a fact. Pitfall: a host with no maps or always-cook directories configured cooks everything under `/Game`, which would include the source meshes regardless of references; hosts keep source meshes in a directory excluded from cooking (or set cook rules), and RR-UE-CM-COOK-01 includes that case. The compiled data does not depend on `bAllowCPUAccess`, Nanite settings or render data (UE-F12…F17).
- **Out-of-date detection.** Never on load (it would load the source mesh and its description with every definition). The editor validator (Validate Assets, on save) and the asset details panel compare a cheap pre-check first — the source's `FMeshDescriptionBulkData` hash (or the asset-registry package saved hash) stored at conversion — and compute the full `SourceContentHash` only on Validate or Convert. Stale → `RailMeshOutOfDate` (warning) with a Convert button.
- **Cook guard.** In `PreSave` while cooking, a definition whose `ConverterVersion` is older than the current converter or that has no compiled data logs a warning; an optional project setting turns this into a cook error. The cook never converts.
- **Runtime.** No editor module, no `FMeshDescription` and no static mesh API at runtime. Missing compiled data → `RailMeshNotConverted` (error, no rails); unsupported `CompiledFormatVersion` → `UnsupportedFormatVersion`.

## 3. Authoring contract for artists

### 3.1 Coordinate system and orientation

| Item | Rule |
|---|---|
| segment | one straight, undeformed piece of the **right** rail, modelled along one axis; the left rail is a runtime mirror |
| axes after conversion | ξ forward along the track, u towards the field side of the right rail, v up (= profile (u, v), DATA_DEFINITIONS §3) |
| source axes | any; set the three axis fields. Default matches Unreal X forward, Y right, Z up for a right rail |
| units | metres after conversion; Unreal imports in centimetres → `SourceUnitsToMeters = 0.01` |
| scale | `UniformScale` only |
| origin | **identical to the profile convention**: the running-surface point on the crown at the head centre line (the point RailwayTrack's `R_rs` represents), ξ = 0 at the start face. A mesh with another origin is corrected by `ReferencePointMeters` (Detect) and the segment start, not by re-export |
| straightness | the segment must be straight; modelled curvature or twist becomes a permanent kink pattern |
| discrete features | bolts, clips or joint bars modelled into the rail repeat with the segment grid and stay aligned with sleepers only if L_s and the phase match the sleeper grid; segment boundaries are never joints (deformation §3.1) |

### 3.2 Reference point detection

**Detect reference point** applies the axis/unit mapping in memory (no saved conversion needed), slices the mesh at the gauge reference slice, finds the slice top `v_top`, intersects the slice with the line `v = v_top − DetectReferenceDepthMeters`, takes the head centre line `u_c` as the midpoint of the outermost crossings (gauge face and field face) and sets `ReferencePointMeters = (u_c, highest crossing of the slice with u = u_c)`. It reports the detected point and the resulting `2·w0 − e` for the synthetic validation gauges. The artist may override it.

Why it matters: the gauge anchor makes the gauge exact regardless of the reference point, but the reference point sets the rail height relative to RailwayTrack's running surface and enters the width check `|2·w0 − e|` (MATHEMATICS §2.4). A point off the crown therefore causes wheels to sink into or float above the rail and false `RailWidthMismatch` results. Checks: `ReferencePointNotOnSurface` (warning) if the reference point is more than 1e-4 m from the reference slice polygon or more than 2 mm below its top; `RunningSurfaceMismatch` (warning) if, at compile time, the rendered head top along U through `R_rs`/`L_rs` deviates by more than 1 mm (deformation §4.3). Prototype: RR-M-CM-REF-01 and RR-M-CM-RS-01.

### 3.3 Gauge anchor

`DeriveFromMesh` slices the mesh at `GaugeReferenceSliceFraction·L_s`, applies the inclination and finds the gauge face at the track's measurement depth d_G (deformation §4.3). `Explicit` uses `GaugeFaceLateralMeters`. w0 is recomputed per alignment at compile time because d_G comes from the track.

### 3.4 Seamless segment rules

| Rule | Why | Validation code |
|---|---|---|
| start and end faces lie in the planes ξ = 0 and ξ = L_s | segments abut without gap or overlap | `VertexOutsideSegment`, `SegmentLengthMismatch` |
| start and end boundary loops have identical cross-section vertex positions | watertight repetition | `SeamPositionMismatch` |
| matching normals (≤ 1°), V and other UV channels across the seam; UV U span an integer number of tiles; vertex colours exempt | invisible shading and texture seam | `SeamNormalOrUvMismatch`, `SeamUvSpanNotInteger` |
| same material slots on both ends | no material jump | `SeamMaterialMismatch` |
| no faces inside the seam planes (open ends) | end faces would appear inside the rail | `FaceInSeamPlane` |
| finite values, no degenerate or inverted triangles | correct normals and winding | `NonFinite`, `DegenerateTriangle`, `WindingNormalMismatch` |
| one connected tube cross-section per seam loop | auto caps | `CapUnavailable` (warning, no cap) |
| segment length 0.05–50 m | slicing budget, float precision | `SegmentLengthInvalid` |
| ≤ 65,536 vertices per segment LOD and ≤ 20,000 vertices per metre of L_s | runtime budget | `SourceMeshTooDense` |

Recommended segment length: 1–12 m. The runtime cuts segments as curvature requires (deformation §6), so pre-slicing for curves is unnecessary.

### 3.5 Materials and UVs

- Each material slot becomes one section per chunk. Slot names come from the static mesh; overrides via `RailMeshMaterials`.
- `Imported` UVs keep the artist's mapping; U must advance an integer number of tiles per segment. `TrackDistance` replaces U by the procedural rule.
- Up to three UV channels (buffer UV0, UV1, UV3; UV2 is reserved for the editor highlight) and one vertex colour channel (linear RGBA8) are carried; more channels are dropped with `ExtraChannelsDropped` (info). UV1 is not the procedural region mask in mesh mode.
- Lightmap UVs are irrelevant (transient meshes use no static lighting).

### 3.6 Normals and tangents

Authored normals and tangents are used as they are (hard edges via split vertices). Normal maps must be baked in MikkTSpace on the straight segment. Missing tangents are computed during conversion on a **clone** of the mesh description (`CloneMeshDescription`), never on the source's cached description (`TangentsComputed`, info). A determinant −1 axis mapping is converted automatically (§4 step 3). `WindingNormalMismatch` remains an error for inconsistent source data and suggests checking the axis fields; the converter never flips winding by heuristic.

### 3.7 LODs and Nanite

Conversion reads the source `FMeshDescription`, not Nanite or fallback render data (UE-F12…F14). If the static mesh has a separate Nanite high-resolution source (`HiResSourceModel`), conversion uses the LOD source model and reports `HiResSourceIgnored` (info); an option to use the hi-res source can be added later. A source LOD that is reduction-generated has no mesh description: `SourceMeshUnavailable` with the message "LOD n is auto-generated; import it or use LOD0". Runtime-deformed rails are never Nanite (UE-F2, RR-D03). Additional source LODs are used from Build 004.7 with the existing crack rule.

## 4. Editor conversion (Variant B, RR-D26)

**Entry points (RailwayRenderingEditor only; the runtime asset class has no editor code).**

- Detail customization (`IDetailCustomization` registered with `FPropertyEditorModule::RegisterCustomClassLayout` for `URailwayRailMeshDefinition`): buttons **Detect reference point**, **Convert**, conversion state and summary.
- Content Browser context menus via ToolMenus (existing pattern in the editor module): on a rail mesh definition **Convert**; on a static mesh **Create Rail Mesh Definition**, which creates the asset next to the mesh under a Railway asset category, pre-fills `SourceMesh`, runs Detect and Convert and opens it.
- Native editor commands in `URailwayRailMeshConversionLibrary` (Blueprint API deferred): `ConvertRailMesh`, `DetectReferencePoint`, `GetConversionState(Definition) → { NotConverted, UpToDate, OutOfDate, Failed }`. Convert and Detect are editing operations. The state query is read-only.
- New editor module dependencies: `PropertyEditor`, `MeshDescription`, `StaticMeshDescription` (editor Build.cs; listed in IMPLEMENTATION_ROADMAP 004.4.3).

**Steps of Convert.**

1. Open an `FScopedTransaction`, call `Modify()` on the definition (this also dirties the package).
2. Load `SourceMesh`, clone the LOD's description (`CloneMeshDescription(SourceLodIndex, …)`, editor-only API, UE-F12). Fail with `SourceMeshUnavailable` if there is none.
3. Read positions, wedge normals/tangents/binormal signs, UV channels, colours, polygon groups (material slots) and triangles. Missing normals/tangents → compute them on the clone.
4. Apply the signed axis mapping, units, scale, reference point and segment start. Determinant −1: reverse every triangle's winding, transform normals and tangents with the same mapping, negate binormal signs.
5. Validate (§3.4 and field checks), find the gauge face at the synthetic validation depths, compute bounding box, slices, seam loops, n_U and seam flags; write start-loop ξ = 0.0f and end-loop ξ = float32(L_s) (deformation §3.2).
6. Canonicalize the end loop to the start loop (deformation §8).
7. Success: write compiled data, hashes, versions, report; `PostEditChange()`. Failure: write only the report; the old compiled data stays. Undo restores compiled data, hashes and report together.

Conversion is deterministic for a given source and fields. It never runs implicitly (load, cook, validation); only an explicit user or script action converts, including Python run through a commandlet.

### 4.1 Why not runtime access to `UStaticMesh` (Variants A and C)

| Variant | Description | Assessment |
|---|---|---|
| A: runtime read of `UStaticMesh` render data | read `FStaticMeshLODResources` at generation time | needs `bAllowCPUAccess` on every source mesh, otherwise cooked builds drop the CPU copy (UE-F12); Nanite meshes may only have a reduced, stripped or zeroed fallback (UE-F13/F14); 8-bit tangents and half UVs by default (UE-F15); LOD streaming can evict LODs (UE-F17). Rejected as default; possible later as an optional fast path |
| **B: editor conversion into own serialized data** | as above | independent of render data, Nanite, CPU access, streaming and cook settings; full precision; validation at authoring time; versioned with the asset. **Chosen** |
| C: runtime `FMeshDescription` | read source models at runtime | editor-only data, not available in cooked builds. Impossible |

## 5. RailwayEditor and preview actor contract (no-code)

### 5.1 Authoring steps

1. Import the FBX/glTF segment with the standard Unreal importer (any Nanite setting).
2. Right-click the static mesh → **Create Rail Mesh Definition** (or Content Browser → Data Asset → `RailwayRailMeshDefinition`, then set `SourceMesh`). Save under `/Game/Railway/...` (source meshes in a non-cooked directory, §2.4).
3. Check the detected reference point and the reported `2·w0 − e` in the details panel; adjust axes or units if the reported bounds are implausible. Press **Convert** and read the report (errors block, warnings inform).
4. In a track visual definition, set `RailGeometryMode = CustomStaticMesh` and `RailMesh`.
5. Assign the visual to an `ARailwayTrackPreviewActor` (or a track definition via RR-O02). Enable `bDrawRailMeshSourceFrame` to check orientation on the track.
6. Fix and re-convert as needed: the preview refreshes automatically (§5.2).

### 5.2 Preview behaviour and debug views

**Automatic refresh (editor builds).** The render component subscribes to `FCoreUObjectDelegates::OnObjectPropertyChanged` and `OnObjectTransacted`, filters by the objects it resolved (visual definition, rail mesh definition, profile, trackbed, sleeper and fastener definitions) and requests a `Deferred` rebuild. Convert, live Deformation-field edits and undo therefore update the preview without pressing Regenerate (RR-UE-CM-ACTOR-01).

Debug toggles (additive to `bDrawDebugGeometry`). The UPROPERTYs exist in all configurations (UHT cannot compile properties out of Shipping); drawing and retention of debug data are under `#if !UE_BUILD_SHIPPING`, and debug data is retained only while a toggle is on.

| Toggle | Shows |
|---|---|
| `bDrawRailMeshSegmentBoundaries` | planes at every segment boundary d_k (both rails) |
| `bDrawRailMeshCutPlanes` | runtime cut planes per chunk (colour by kind: seam, sampler, clip) |
| `bDrawRailMeshSourceFrame` | converted (ξ, u, v) axes and the reference point on the first segment |
| `bDrawRailMeshStretchWarnings` | stations where μ leaves `[Min, Max]LongitudinalStretchRatio` or `StretchToFit` exceeds its limit |
| status text | first error with code, station and field path plus segment count, cut planes, vertices per chunk |

Existing presets apply unchanged. Two preview actors with the same preset and two visuals compare procedural and mesh rails.

### 5.3 RailwayEditor (Build 006) interface notes

RailwayEditor switches visuals and rail geometry modes only through visual definition assets and the render component API (API_SPECIFICATION §6). It uses `URailwayRailMeshConversionLibrary` (`ConvertRailMesh`, `DetectReferencePoint`, `GetConversionState`) for its UI and never writes the compiled data directly. No editor-mode work is part of Build 004.4.

## 6. Validation messages (complete list for mesh rails)

All codes below are `ERenderIssueCode` values (appended to the enum, API_SPECIFICATION §2); the editor conversion reports with the same enum, and field validation in RailwayDefinitions emits text with field paths.

| Code | Severity | Raised by | Message (field path) |
|---|---|---|---|
| `RailMeshMissing` | error | compiler (field validation: text) | RailMesh required for CustomStaticMesh (`RailMesh`) |
| `RailMeshNotConverted` | error | compiler | mesh definition has no compiled data |
| `UnsupportedFormatVersion` | error | compiler | existing code: unsupported `CompiledFormatVersion` |
| `CompiledDataInvalid` | error | compiler | malformed compiled data: index out of range, per-vertex array count mismatch, section range out of bounds or overlapping, slot index ≥ slot count |
| `RailMeshOutOfDate` | warning | editor validator, details panel | source or converter changed since the last conversion |
| `SourceMeshUnavailable` | error | conversion | source mesh or LOD has no mesh description (auto-generated LOD message) |
| `InvalidAxisMapping` | error | conversion (field validation: text) | axes must be three distinct axes |
| `InvalidScale` | error | conversion (field validation: text) | scale must be finite and > 0 |
| `MaterialSlotInvalid` | error | conversion (field validation: text) | duplicate or `None` slot name, default-material count mismatch |
| `RailMeshMaterialKeyUnknown` | warning | compiler | `RailMeshMaterials` key matches no slot |
| `LodSourceInvalid` | error | conversion | invalid `AdditionalSourceLods` entry |
| `SegmentLengthInvalid` | error | conversion | L_s outside 0.05–50 m |
| `SegmentLengthMismatch` | error | conversion | overridden L_s ≠ ξ extent |
| `VertexOutsideSegment` | error | conversion | vertex with ξ outside [0, L_s] |
| `SeamPositionMismatch` | error | conversion | start/end loops differ (first unmatched position) |
| `SeamNormalOrUvMismatch` | error | conversion | matched wedge differs in normal, V or another UV channel |
| `SeamUvSpanNotInteger` | error | conversion | Imported UVs: U span not an integer or not uniform |
| `SeamMaterialMismatch` | error | conversion | slot differs between seam loops |
| `FaceInSeamPlane` | error | conversion | triangle inside ξ = 0 or ξ = L_s |
| `NonFinite` | error | conversion, compiler | existing code: NaN or infinite value |
| `DegenerateTriangle` | error | conversion | area below 1e-12 m² |
| `WindingNormalMismatch` | error | conversion | geometric normal opposes vertex normals |
| `SourceMeshTooDense` | error | conversion | > 65,536 vertices per segment LOD or > 20,000 per metre |
| `ReferencePointNotOnSurface` | warning | conversion | reference point off the slice polygon or below its top (§3.2) |
| `NoGaugeFaceAtMeasurementDepth` | error | conversion (synthetic depths), compiler (track d_G) | existing code |
| `RailWidthMismatch` | warning / error | compiler | existing rule (MATHEMATICS §2.4) |
| `RunningSurfaceMismatch` | warning | compiler | head top at `R_rs`/`L_rs` deviates > 1 mm |
| `SegmentStretchExceeded` | error | compiler | `StretchToFit` needs more than `MaxSegmentStretchRatio` |
| `InvertedDeformation` | error | generation (per chunk) | μ ≤ 0, station and rail |
| `DeformationNearSingular` | error | generation | 0 < μ < min |
| `ExcessiveLongitudinalStretch` | warning | generation | μ > max |
| `ToleranceNotMet` | warning | generation | existing code: cut-plane budget reached or post-deformation estimate above ε |
| `VertexBudgetExceeded` | error | generation | existing code: `MaxSegmentsPerChunk` or vertex budget after the split limit |
| `CapUnavailable` | warning | conversion / generation | multiple or open loops, no cap |
| `PossibleDiscreteFeatures` | info | conversion | L_s > 2 m with non-prismatic interior slices |
| `TangentsComputed` | info | conversion | source had no tangents |
| `ExtraChannelsDropped` | info | conversion | more than three UV channels |
| `HiResSourceIgnored` | info | conversion | Nanite hi-res source present, LOD source used |
| `SyntheticNameMismatch` | warning | conversion | `bSynthetic` is true but the asset name lacks the `SYNTH_` prefix (imported art without recorded source and licence) |

## 7. Synthetic test content

The plugin keeps `CanContainContent: false`. Tests construct transient `URailwayRailMeshDefinition` objects and fill the compiled data from the Python reference's synthetic generators (prism of `SYNTH_RailA`, box, tapered, multi-material, irregular slices), or build a transient static mesh from a `FMeshDescription` in editor tests to exercise Convert. A packaged Shipping test needs cooked content; where it lives (host `/Game/Railway/Test`, a separate test plugin, or generated at cook time) is **owner decision RR-O21**. No real rail model is shipped; all test meshes are synthetic and named `SYNTH_RailMesh*`.

## Additional source LODs in 004.7

Each Additional Source Lods entry selects a static mesh and an authored source model index. An empty mesh reference reuses the main static mesh. The converter reads each source mesh description, checks the common material slot order, length, UV repeat, reference crown and measurement width, and stores its converted streams. Changes to a referenced source or its selected index invalidate the revision. Reconvert and validate before cooking.

The runtime compiler currently certifies exactly matching indexed surfaces or straight extruded strips with matching transverse edges and complete longitudinal coverage. Such strips may have fewer longitudinal rings and a different diagonal. This deliberately conservative test rejects some valid simplified or non-prismatic art even when its visual deviation would be small. Keep the original surface and remove redundant longitudinal rings for compatible authored LODs. The Visual uses the last available source for higher levels. Mesh UV0/UV1 are retained under Imported mode. Source UV2 goes to UV3, leaving UE UV2 reserved.
