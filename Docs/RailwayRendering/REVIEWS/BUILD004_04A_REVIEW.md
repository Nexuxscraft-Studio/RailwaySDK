# Build 004.4 architecture extension — review register

Scope: specification-only extension "Procedural Rail Profiles & Custom 3D Rail Meshes" (CUSTOM_RAIL_MESH_DEFORMATION.md, CUSTOM_RAIL_MESH_AUTHORING.md, Reference/custom_mesh_reference.py and the updated RailwayRendering documents). Date 2026-12-20. Four independent, read-only reviews by project agents: RailwayQA, RailwayDefinitions, RailwayEditor, RailwayPhysics. None ran a build; the QA reviewer could not run Python. The lead (Claude) fixed findings in the documents and the prototype and reran the prototype (50 checks, all PASS).

Severity counts as reported: QA 0 Critical / 1 High / 12 Medium / 16 Low; Definitions 0 / 3 / 11 / 9; Editor 0 / 4 / 9 / 7; Physics 0 / 2 / 6 / 4. **Total 0 Critical, 10 High, 38 Medium, 36 Low.** All High findings are fixed. Medium and Low findings are fixed unless the table says otherwise.

## High findings

| ID | Reviewer | Finding | Disposition |
|---|---|---|---|
| QA-H1 | QA | float32 compiled positions vs double L_s break the `ξ == L_s` boundary rule for non-representable lengths | Fixed: L_s := (double)float32(end ξ), start ξ = 0.0f, per-vertex seam flags select the boundary rule (DEFORMATION §3.2). New RR-M-CM-FLOAT-01 (0.6 m, 1.1 m): watertight; RR-S-CM-FLOAT-01 planned |
| DEF-1 | Definitions | RR-D23 field set not flagged for owner approval | Fixed: RR-D23 "owner approval", new RR-O24 |
| DEF-2 | Definitions | RR-O19 omits public additions | Fixed: RR-O19 lists status/issue codes, functions, editor library, preview toggles, refresh subscription |
| DEF-3 | Definitions | RR-D33 "variant" vs API "two optionals" | Fixed: two optionals with tested exclusivity everywhere (DECISIONS, API, ARCHITECTURE) |
| ED-1 | Editor | Convert button cannot live on the runtime asset class | Fixed: `IDetailCustomization` + ToolMenus in RailwayRenderingEditor, new Build.cs dependencies listed (AUTHORING §4, ROADMAP 004.4.3) |
| ED-2 | Editor | no undo/transaction contract for Convert | Fixed: `FScopedTransaction`, `Modify`, `PostEditChange`, failure writes only the report; RR-UE-CM-CONV-03 extended |
| ED-3 | Editor | preview does not refresh after Convert or definition edits | Fixed: render component subscribes to `OnObjectPropertyChanged`/`OnObjectTransacted` filtered by resolved assets (AUTHORING §5.2); RR-UE-CM-ACTOR-01 extended |
| ED-4 | Editor (also Definitions M4) | 65k-element arrays as `VisibleAnywhere` UPROPERTYs | Fixed: plain `UPROPERTY()` USTRUCT with bulk `Serialize` and `FCustomVersion`, summary fields only in the details panel |
| PHY-1 | Physics | mesh reference point "gauge-side top" contradicts the profile crown convention, breaks `2·w0 ≈ e` | Fixed: crown at head centre line (AUTHORING §3.1/§3.2), Detect rewritten; new RR-M-CM-REF-01 (shifted export recovered exactly, 2·w0 − e = −0.684 mm) |
| PHY-2 | Physics | no check that the rendered head meets `R_rs`/`L_rs` | Fixed: RR-M-CM-RS-01 (+0.009 mm, both rails and pivots), tolerance 1 mm, `RunningSurfaceMismatch` warning, RR-S-CM-RS-01 planned |

## Medium findings

| ID | Finding | Disposition |
|---|---|---|
| QA-M1 | bit-identity to procedural / w0 1e-12 m impossible with float32 storage | Fixed: condition stated, C++ tolerance ≤ 1e-8 m |
| QA-M2 | discrete-feature drift statement wrong | Fixed: features stay aligned with the sleeper plane; along-rail spacing scales by μ (DEFORMATION §3.1); RR-O22 reworded |
| QA-M3 | prototype skipped LowRail Δ' at φ = 0 and breakpoint rates | Fixed: prototype follows the rule; new RR-M-CM-PIVOT-01 (22 breakpoints, 3.2e-8) |
| QA-M4 | cap plane not snapped; interior-slice cap failed | Fixed in spec and prototype; RR-M-CM-SNAP-01 |
| QA-M5 | snapping and irregular slices without evidence | Fixed: RR-M-CM-SNAP-01 |
| QA-M6 | dense check under-sampled (no edge midpoints, every third triangle) | Fixed: midpoints, every triangle. **Result: 1.009 mm > ε at ε = 1 mm** → normative 0.9·ε sampler reserve, now 0.917 mm |
| QA-M7 | §6.1 theorem scope overstated (diagonals) | Fixed: scope limited to constant-(w, z) paths, reserve and diagonal estimate added. Same gap noted for the procedural dense check (pre-existing, RR-S-SAMPLE-01 must add diagonals) |
| QA-M8 | UV2 double assignment, trackbed fill undefined | Fixed: UV2 stays highlight; mesh channels UV0/UV1/UV3; trackbed fill defined |
| QA-M9 | cook behaviour stated as fact | Fixed: "expected, verified by RR-UE-CM-COOK-01" in AUTHORING and backend |
| QA-M10 | `IFrameSource` lacks rates and distance inverse | Fixed: mesh path bypasses `IFrameSource` in Build 004; Build 007 extends it |
| QA-M11 | vertex budget unbounded per metre; prediction circular | Fixed: density limit, curvature-based P̄ prediction, split stop at 25 m / depth 4 |
| QA-M12 | 64-plane limit vs 50 m segments; dropping at the segment end | Fixed: `max(64, ceil(16·L_s))` per segment piece, uniform dropping (prototype still drops in station order; noted) |
| DEF-5 | no compiled-format version | Fixed: `CompiledFormatVersion`, runtime rejection |
| DEF-6 / ED-5 | out-of-date check on load loads the source mesh | Fixed: validator/details panel only, cheap bulk-data hash pre-check |
| DEF-7 / ED-6 | hash mixes conversion and runtime fields | Fixed: Conversion vs Deformation categories; `CompiledDataHash` in the visual content hash |
| DEF-8 / ED-9 | "auto" doubles undefined | Fixed: override toggles |
| DEF-9 | rooting of the definition | Fixed: definition not retained; only materials rooted |
| DEF-10 | code list incomplete | Fixed: complete list in AUTHORING §6 and API enum |
| DEF-11 | material slot validation missing; stale `RailMaterials` keys | Fixed: slot rules, compiler skips region check in mesh mode |
| DEF-12 | visual validation change unspecified | Fixed: concrete rules and regression tests (AUTHORING §2.2) |
| DEF-14 | budget fields without home | Fixed: core constants in 004.4 |
| ED-7 | conversion could mutate the source description | Fixed: `CloneMeshDescription` |
| ED-8 | workflow order impossible | Fixed: Detect works in memory, steps reordered |
| ED-10 | mirrored-mesh contradiction | Fixed: det −1 automatic, `WindingNormalMismatch` stays an error |
| ED-11 | tag serialization of bulk arrays | Fixed with ED-4 |
| ED-12 | stale data cooked silently | Fixed: `PreSave` cook guard, optional error setting |
| ED-13 | Nanite hi-res source not addressed | Fixed: `HiResSourceIgnored`, UE-F12 extended |
| PHY-3 | no `OriginNotOnOutline` equivalent | Fixed: `ReferencePointNotOnSurface` |
| PHY-4 | mesh not stated as non-contact geometry | Fixed: visual-only paragraphs (AUTHORING §1, DEFORMATION §13, ARCHITECTURE §3a rule 6) |
| PHY-5 | physics could call rendering gauge/pivot helpers | Fixed: prohibition stated; RR-O08 target "before Build 009" |
| PHY-6 | RR-O12 due "before 004.4" still open | Kept open as a condition for 004.4 implementation approval (owner decision; RailwayTrack docs not changed in this PR) |
| PHY-7 | segment grid could be mistaken for joints | Fixed: normative "segment boundaries are not joints", `PossibleDiscreteFeatures` info |
| PHY-8 | RR-O11 joints need rail side | Fixed: recorded in RR-O11 |

## Low findings (summary)

Fixed: honest by-construction list (QA-L1); NORM-02 per pivot (Centerline 0.057°, LowRail 0.108°) and wording (QA-L2); GAUGE-01 exact assertion (QA-L3); SUBDIV-03 scans all intersection vertices (QA-L4); SRC-02 now ten models incl. `FaceInSeamPlane` and `SegmentLengthMismatch`, `NonFinite` listed (QA-L5); `TrackDistance` and left-rail UV checks (QA-L6, RR-M-CM-UV-01); `C ± (G/2)R` (QA-L7); r_max wording and pivot terms (QA-L8); `floor(x + 0.5)` (QA-L9); pivot inference tolerance (QA-L10); kink at segment boundary (QA-L11); variant wording (QA-L12); review file link and `RailProfile` condition (QA-L13); normal-map bound for tram radii (QA-L14); message style, ratio suffixes, stretch limit wording, UHT notes, `ConversionReport` editor-only, linear colours, cook-everything pitfall, synthetic-name warning, downgrade limitation (DEF-13, 15–22); debug toggles in all configurations with drawing compiled out, never-implicit wording, Create-from-static-mesh menu, auto-generated LOD message, cook wording, Build 005 conversion API (ED-14–20); rendered length not physical, audio/physics note, StretchToFit feature stretch, label "frame evaluation error" (PHY-9–12).

Not changed: QA-L16 (stacked PRs) is now the roadmap recommendation; the decision stays with the owner (RR-O20). QA-L15 / DEF-23: the untracked `Content/` folder in the working tree (`Content/Definition/Test.uasset`, `tets1.uasset`) is not part of this change and was not committed.

## Remaining open items (not findings, owner decisions)

RR-O12, RR-O17, RR-O18, RR-O19, RR-O20, RR-O21, RR-O22, RR-O23, RR-O24. No open Critical or High finding.

## Evidence

- `python Docs/RailwayRendering/Reference/custom_mesh_reference.py`: 50 checks, all PASS, exit 0 (CPython 3.11.0, Windows x64), hash `c10e5633e3c73988`.
- `python Docs/RailwayRendering/Reference/rendering_reference.py`: 35 checks, all PASS, exit 0.
- NOT RUN: any C++ compile, RR-S tests, UE Editor/Shipping build, UHT, automation, cook, packaging, GPU capture, benchmarks.
