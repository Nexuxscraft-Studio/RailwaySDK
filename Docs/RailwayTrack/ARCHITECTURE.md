# RailwayTrack — architecture (Build 003)

Build 003.10 review draft. Design targets below remain the baseline. See [final validation](FINAL_VALIDATION.md) for implementation evidence and outstanding decisions.

Companion documents: [MATHEMATICS.md](MATHEMATICS.md) (formulas, algorithms, evidence), [COORDINATE_SYSTEM.md](COORDINATE_SYSTEM.md) (frames, signs, Unreal mapping), [API_SPECIFICATION.md](API_SPECIFICATION.md) (C++ interface), [VALIDATION_AND_TESTS.md](VALIDATION_AND_TESTS.md) (rules, reference cases, tolerances).

## 1. Scope

In scope for Build 003:

- An engine-independent mathematical model of **one continuous track alignment**: horizontal geometry (straight, arc, clothoid), vertical profile (grades, parabolic vertical curves), cant, gauge parameters and the track frame.
- Chaining of elements, continuity validation, station/distance queries, frame and rail evaluation, and point projection.
- Unreal serialization structs, conversion to Unreal space and debug visualization.

Out of scope (later builds; interfaces only keep room for them): network topology and directed traversal (008), turnouts and crossings (009), track editor (006), rail/sleeper rendering (004), georeferenced imports (005 RailwayGeo), vehicle physics (011). No HSB-specific values and no real-railway parameter defaults.

## 2. Decision register

| ID | Decision | Main alternative(s) rejected | Rationale |
|---|---|---|---|
| D-01 | Core geometry uses the Build 002 route-local frame: X forward, Y right, Z up, metres, double | Right-handed ENU core with a flip at the UE boundary | Existing data contract; same component layout as UE, so no axis flip |
| D-02 | Horizontal station s is the canonical query parameter. 3D track distance d is derived | 3D arc length as primary parameter | Stable under profile edits; matches chainage practice; clean separation of plan and profile |
| D-03 | Horizontal elements: Straight, Arc, Clothoid as one linear-curvature family. Closed form for straight/arc; composite Gauss–Legendre (n = 8, Θ = 1 rad) with precomputed knots for clothoids | Fresnel integrals; lookup tables; ODE stepping | Machine-precision accuracy, no small-c instability, bounded O(1) cost (MATHEMATICS §4) |
| D-04 | Vertical profile authored as PVIs with parabolic vertical curves | Circular vertical curves; free z(s) splines | Linear in station, closed form, sub-mm from circles at railway grades |
| D-05 | Grade = dz/ds (ratio), pitch θ = atan g | Grade per 3D length; per mille internally | Build 002 contract (`MaxGradeRatio`) |
| D-06 | Signed cant h (+ raises left rail), φ = asin(h/e) about T, cant reference width e as an explicit parameter, pivot `Centerline` or `LowRail` per alignment | Small-angle φ ≈ h/e; fixed pivot; built-in widths | Exact, no invented constants, data-driven pivot |
| D-07 | Gravity-referenced yaw–pitch–roll track frame computed analytically per station | Frenet frame; rotation-minimizing frame | No singularity on straights/inflections, no path dependence, physical "up" |
| D-08 | Each horizontal element stores its absolute start pose. The builder chains poses. Validation checks continuity | Intrinsic-only elements integrated at runtime | O(1) evaluation and no cross-element drift; survey/import friendly |
| D-09 | Mandatory continuity: position, heading, elevation, cant. Configurable: curvature, grade, cant gradient, ramp/transition coincidence | Everything mandatory / everything optional | Physically impossible states are blocked; design choices remain policy |
| D-10 | Elements own half-open station intervals [s_i, s_{i+1}); the last element also owns s = L. Optional one-sided lookup | Closed intervals with arbitrary ties | Unambiguous boundary ownership in both directions |
| D-11 | No extrapolation. Explicit out-of-range policy (Reject/Clamp), a small end tolerance, status codes, no exceptions, NaN/Inf → `InvalidInput` | Silent clamping; asserts; tangent extrapolation | Errors are visible but not fatal; UE builds disable exceptions |
| D-12 | Built alignments are immutable and shared as `std::shared_ptr<const FTrackAlignment>`. Caller-owned cursors provide locality hints | Mutable caches inside the alignment | Lock-free concurrent reads; deterministic |
| D-13 | One runtime module `RailwayTrack` with a strict `TrackCore/` (C++20 standard library + RailwayCore pure headers only) and `TrackUnreal/` split. Debug drawing compiled out of Shipping | Separate core module now; geometry in RailwayDefinitions | Incremental module policy from top-level ARCHITECTURE.md; the boundary is enforced by a standalone compile check |
| D-14 | Element IDs are 128-bit and persisted (`FGuid` in Unreal). Alignment persistent ID = Build 002 network `SegmentIds` FName. Runtime indices are not persisted | Array index; per-alignment counter | Stable across inserts, copy/paste and merges; reuses the existing network contract |
| D-15 | Unreal conversion: ×100 (m → cm), identical axes, optional rigid double `RouteToWorld`. Orientation from basis vectors | Euler angles / FRotator arithmetic | No handedness flip, no roll-sign ambiguity |
| D-16 | Projection is in plan, returns all local minima as candidates, with a hinted local mode | Single nearest point; 3D minimization | Ambiguities are explicit (bridges, hairpins); stations are horizontal |
| D-17 | Results are always in alignment direction. Travel direction is applied by an explicit re-orientation helper | Direction-dependent geometry storage | One source of truth; trivially consistent forward/reverse |
| D-18 | Minimal vector types (`FTrackVec2`, `FTrackVec3`) and the strong scalar `TTrackScalar` live in `Railway::Track` | Adding vector math to RailwayCore now | No change to existing runtime modules in this build; can be promoted later with approval |
| D-19 | Cumulative 3D distance table at profile element starts; GL-6 per parabolic element; Newton inverse | Uniform arc-length lookup tables | Exact to rounding, small memory, O(log n) |

## 3. Conceptual model

```mermaid
classDiagram
    class FTrackAlignment {
        <<immutable>>
        Id (network SegmentId)
        HorizontalLength, Length3D
        Gauge params, CantPivot
    }
    class FHorizontalElement {
        Id (128-bit)
        Type: Straight|Arc|Clothoid
        StartStation, Length
        StartPos, StartHeading
        K0, K1, knots
    }
    class FProfileElement {
        Type: Grade|ParabolicCurve
        StartStation, Length
        StartElevation, StartGrade, GradeRate
        CumulativeDistance3D
    }
    class FCantInterval {
        StartStation, Length
        StartCant, EndCant, RampShape
    }
    FTrackAlignment "1" *-- "1..*" FHorizontalElement
    FTrackAlignment "1" *-- "1..*" FProfileElement
    FTrackAlignment "1" *-- "1..*" FCantInterval
```

- An **alignment** is a continuous, unbranched piece of track from one future network node to another. In Build 008 one alignment becomes the geometry of one network segment (edge). Turnout geometry (Build 009) will consist of alignments for each path through the turnout, joined at nodes.
- The three layers (horizontal, profile, cant) are **independent station-indexed functions** with their own breakpoints. Their element boundaries need not coincide. A query looks up each layer separately.
- Gauge parameters (`GaugeM`, `CantReferenceWidthM`, `GaugeMeasurementDepthM`) and `CantPivot` are per alignment. A gauge change inside one alignment is not supported; gauge changes happen at network nodes (Build 008+). This supports narrow, standard and broad gauge equally. The engine contains no gauge constants.

## 4. Module structure (D-13)

```
Plugins/RailwaySDK/Source/RailwayTrack/
  RailwayTrack.Build.cs                 Runtime; deps: Core, CoreUObject, Engine, RailwayCore, RailwayDefinitions
  Public/
    TrackCore/                          *** C++20 standard library + RailwayCore pure headers only ***
      TrackTypes.h                      FTrackVec2/3, ETrackStatus, TTrackResult, enums, IDs
      TrackElements.h                   element descriptions (POD) and runtime element structs
      TrackAlignment.h                  FTrackAlignment (immutable) query API
      TrackAlignmentBuilder.h           FTrackAlignmentDesc, FTrackBuildReport, builder
      TrackValidation.h                 FTrackValidationPolicy, issue codes
      TrackProjection.h                 projection options/results
      TrackConstants.h                  quadrature nodes/weights, budgets, tolerances
    TrackUnreal/
      RailwayTrackData.h                USTRUCT serialization (FRailwayAlignmentData, ...)
      RailwayTrackConversion.h          data <-> core desc; m <-> cm; frame -> FTransform/FQuat
      RailwayTrackSubsystem.h           (003.9, optional) owns built alignments for a world
      RailwayTrackDebugDraw.h           (003.9) debug drawing, !UE_BUILD_SHIPPING
  Private/
    TrackCore/*.cpp                     same rule as Public/TrackCore
    TrackUnreal/*.cpp
    Tests/                              UE automation tests Railway.Track.*
```

Rules:

1. Files under `TrackCore/` include only standard headers, other `TrackCore/` headers, and `RailwayUnits.h`/`RailwayMath.h` from RailwayCore (both pure C++). There are no `UObject`, `FVector`, `TArray`, logging macros or `check()` in `TrackCore/`. Core uses `std::vector`, `std::span`, `std::shared_ptr` and `std::array`. A build step (003.1) compiles all `TrackCore/` sources with plain MSVC C++20 outside UBT, as Build 001 did for RailwayCore. This enforces the boundary.
2. `RAILWAYTRACK_API` export macros are the only UE-generated symbol allowed. Put them on free functions and out-of-line member functions, never on templates. Prefer exporting functions over whole classes with `std::` members, to avoid C4251. A shim header `TrackCore/TrackCoreApi.h` defines `RAILWAYTRACK_API` as empty when it is not predefined, so the standalone check compiles without UBT.
2a. UBT force-includes the shared PCH into every module `.cpp` (`UseExplicitOrSharedPCHs`), so inside UBT the boundary is **not** enforced by the compiler. Only the standalone compile check and the grep check enforce it. Core names must not collide with UE macros (`check`, `verify`, `TEXT`, `PI`). Call `(std::min)`/`(std::max)` parenthesised, as `RailwaySimulation.h` does. File-local helpers need unique names because unity builds merge `.cpp` files. The include prefix `TrackCore/` (not `Core/`) avoids ambiguity with UE's Core module.
2b. Floating-point semantics: TrackCore requires value-safe floating point (no reassociation; Neumaier summation must survive optimisation). 003.1 must read the actual MSVC flags from a UBT response file (`*.rsp`). If UBT compiles with `/fp:fast`, TrackCore `.cpp` files wrap their contents in `#pragma float_control(precise, on, push)` / `pop`, and the standalone check must use the same effective setting. The determinism statements in §9 assume this environment.
2c. Shared pointers to alignments must not outlive the RailwayTrack DLL. After hot reload or a Live Coding patch of RailwayTrack, rebuild all alignments. This is a development-only constraint.
3. Logging happens in `TrackUnreal/` (category `LogRailwayTrack`), at build/validation time only. Query hot paths never log; they return status codes.
4. Dependency direction: RailwayTrack → RailwayDefinitions → RailwayCore. RailwayDefinitions must not depend on RailwayTrack.
5. Later modules: `RailwayEditor` (editor-only; track editing tools, spline handles) and `RailwayRendering` (runtime; meshes from sampled frames) depend on RailwayTrack and never the reverse. RailwayTrack contains no editor code. Editor-only conveniences under `#if WITH_EDITOR` are limited to validation messages.

A separate `RailwayTrackCore` module is **not** created now (top-level policy: no empty or speculative modules). The `TrackCore/` folder can later be moved into its own module without API changes, if a non-UE consumer such as a CMake test runner or server tool needs it.

## 5. Data flow and lifecycle

```mermaid
flowchart LR
    A["UE asset / USTRUCT data<br/>(FRailwayAlignmentData, SI doubles, FGuid ids)"] -->|Unreal/RailwayTrackConversion| B["FTrackAlignmentDesc<br/>(core POD)"]
    B -->|FTrackAlignmentBuilder::Build + policy| C{"valid?"}
    C -->|errors| R["FTrackBuildReport<br/>(issues, element ids, stations)"]
    C -->|ok| D["shared_ptr&lt;const FTrackAlignment&gt;<br/>(stations, knots, AABBs, cumulative 3D distance)"]
    D --> Q["Queries (any thread)"]
    D --> V["Debug draw / later rendering"]
    E["Editor edit (later)"] -->|new desc| B
```

- **Build** is the only place where work proportional to alignment size happens. It validates, normalizes headings, computes element start stations (Neumaier summation), clothoid knots, AABBs, profile elements from PVIs and cumulative 3D distances.
- **Edits** never mutate a built alignment. They produce a new description and a new alignment. The owner of the shared pointer swaps it, typically on the game thread. Readers holding the old pointer remain valid until they release it.
- **Chaining (authoring):** the builder can derive start poses. `FTrackAlignmentDesc::bDeriveStartPoses = true` takes element 0's pose from the description and computes each next start pose from the previous element's exact end. Imported data can supply explicit start poses instead (`false`), and validation then checks the continuity gaps (D-08).

## 6. Element lookup and boundaries (D-10)

- Element i covers `[S_i, S_i + L_i)`. The last element covers `[S_n, L]`. Lookup is binary search over `S_i`, O(log n), or O(1) with a valid cursor hint (check the hinted element, then its neighbours).
- `ETrackSide::After` (default) selects the element starting at a boundary. `ETrackSide::Before` selects the element ending there. Use `Before` for one-sided limits of discontinuous quantities (curvature at an arc–straight joint, cant gradient at ramp ends, z'' at vertical curve ends) when moving in reverse.
- Continuous quantities (position, heading, elevation, grade where C1, cant) give the same value on both sides within the continuity tolerances.
- Station tolerance: `ε_s = 1e-9 m + 16·DBL_EPSILON·L`. Stations in `[−ε_s, 0)` or `(L, L + ε_s]` are clamped and return status `Ok`. Beyond that the out-of-range policy applies (D-11). Frames carry informational flags `bAtStart`/`bAtEnd` (station within ε_s of 0 or L), so vehicles know when to hand over to the next alignment (Build 008).

## 7. Continuity policy (D-09)

| Quantity | Class | Default tolerance (proposed) | Notes |
|---|---|---|---|
| Plan position gap between consecutive elements | **Mandatory** (error) | 1e-6 m | Derived poses have zero gap by construction (next start = computed end); the tolerance matters for explicit/imported poses |
| Heading kink | **Mandatory** (error) | 1e-9 rad | Kinked track is physically invalid within one alignment; intentional angles belong to network nodes (later) |
| Curvature continuity (G2) | Configurable | Off (warning if enabled and \|Δκ\| > 1e-9 m⁻¹) | Arc–straight without transition is legitimate at low speed |
| Elevation continuity | **Mandatory** | by construction (PVI model) | |
| Grade continuity (C1 profile) | Configurable | Required: vertical curve at every PVI with Δg ≠ 0 (`MaxGradeBreak = 0`) | Policy can allow small breaks |
| Cant continuity | **Mandatory** | by construction (cant points) | A cant step is unrepresentable |
| Cant gradient continuity | Configurable | Off | Linear ramps have gradient jumps by nature |
| Cant ramp ↔ transition curve coincidence | Configurable | Warning if enabled and offset > 0.01 m | Design rule, not geometry |
| Cant sign vs curvature sign | Configurable | Warning | |
| Gauge consistency with referenced `URailwayTrackRuleDefinition::GaugeMeters` | Configurable | Error if both set and \|ΔG\| > 1e-6 m | Integration rule |
| Limits from TrackRuleDefinition (`MinRadiusMeters`, `MaxGradeRatio`, `MaxCantMeters`) | Configurable | Warning | Operational/design limits, not geometry validity |

Sanity bounds (always errors, guard against data corruption): finite values everywhere, last PVI and last cant point at L within ε_s (§6), `L > 0`, `|κ| ≤ 1 m⁻¹`, `|g| < 0.5`, `|h| < e`, `e > G > 0`, `d_G ≥ 0`, clothoid `K·L ≤ 64 rad`, profile and cant stations strictly increasing and covering [0, L]. These are not railway limits. They only exclude nonsense such as a 1 m radius or a 50 % grade.

## 8. Identity (D-14)

- `FTrackElementId` is 128-bit (`uint64 Hi, Lo`). It maps 1:1 to `FGuid` in Unreal. For words A, B, C, D in display order, Hi = (uint64(A) << 32) | B and Lo = (uint64(C) << 32) | D, independent of host byte order. It is created once when an element is created, preserved through edits of its parameters, and never reused. Splitting an element keeps the ID on the first part and creates a new ID for the second. Merging keeps the first ID.
- The alignment ID is the `FName` from `URailwayTrackNetworkDefinition::SegmentIds` (Build 002). Core stores it as an opaque `std::string` for diagnostics only. Runtime lookups use indices assigned at load.
- Profile PVIs and cant points have no IDs in Build 003. Markers that need stable references to them (ranges, stops) refer to **stations on an alignment ID**. Remapping on edits is a concern of Build 006 (station map) and 010 (markers), recorded as risk K-05.

## 9. Concurrency, determinism, memory

- All `FTrackAlignment` methods are `const`, allocation-free in evaluation, and free of internal mutable state. The only global state is a process-wide `std::atomic<uint64_t>` that assigns each built alignment a serial number for cursor validation. Serial values are not deterministic across runs and never affect results. Concurrent reads from any thread are safe. Projection writes candidates into a caller-provided buffer (`std::span` plus count, or a caller-owned `std::vector`).
- `FTrackCursor` (caller-owned, a few bytes) caches the last element index per layer. Results with and without a cursor are bit-identical. This is a required test (T-API-6).
- Deterministic for identical binary, inputs and floating-point environment: fixed iteration counts or exact convergence criteria, no time- or address-dependent behaviour, no unordered containers in the result order. No cross-platform bitwise promise (MATHEMATICS §10).
- Memory estimate (proposed target, not measured): horizontal element ≤ 160 bytes plus 32 bytes per clothoid knot; profile element ≤ 64 bytes; cant interval ≤ 48 bytes. A route with one element per ~80 m needs < 10 KB per km, i.e. < 10 MB for 1000 km. Geometry therefore never needs streaming. Only rendering and debug visualization are spatially partitioned.

## 10. Unreal integration

### 10.1 Serialized data (schema 1, implemented in 003.9)

```cpp
USTRUCT() struct FRailwayHorizontalElementData {
    FGuid ElementId; ERailwayHorizontalElementType Type;      // Straight, Arc, Clothoid
    double LengthMeters; double StartCurvaturePerMeter; double EndCurvaturePerMeter;
    FVector2D StartPositionMeters; double StartHeadingRadians; // used when bDeriveStartPoses == false
};
USTRUCT() struct FRailwayProfilePointData { double StationMeters; double ElevationMeters; double VerticalCurveLengthMeters; };
USTRUCT() struct FRailwayCantPointData   { double StationMeters; double CantMeters; ERailwayCantRampShape RampToNext; };
USTRUCT() struct FRailwayAlignmentData {
    FName SegmentId; int32 SchemaVersion = 1;
    double GaugeMeters; double CantReferenceWidthMeters; double GaugeMeasurementDepthMeters;
    ERailwayCantPivot CantPivot;                               // Centerline (default), LowRail
    bool bDeriveStartPoses = true;
    FVector2D StartPositionMeters; double StartHeadingRadians; // pose of element 0
    TArray<FRailwayHorizontalElementData> HorizontalElements;
    TArray<FRailwayProfilePointData> ProfilePoints;
    TArray<FRailwayCantPointData> CantPoints;
    TSoftObjectPtr<URailwayTrackDefinition> Track;             // optional, visual/technical profile
    TSoftObjectPtr<URailwayTrackRuleDefinition> Rule;          // optional, gauge/limit checks
};
```

All fields carry SI units in their names, matching the Build 002 convention. Curvature is stored, not radius, so there is no infinity for straights. Editors display the radius.

**Container (requires owner approval, open question O-01):** a new Primary Data Asset `URailwayTrackGeometryDefinition : URailwayDefinition` in the RailwayTrack module. It holds `TSoftObjectPtr<URailwayTrackNetworkDefinition> Network` and `TArray<FRailwayAlignmentData> Alignments`, and validates that every alignment's `SegmentId` exists in the network and is unique. It needs a new primary asset type entry in `Config/DefaultGame.ini`. The alternative is to embed the geometry in `URailwayTrackNetworkDefinition`, but that would make RailwayDefinitions depend on track geometry types and change an existing runtime module.

### 10.2 Runtime adapter

- `Railway::Track::Unreal::ToDesc(const FRailwayAlignmentData&, FTrackAlignmentDesc&, TArray<FText>& Errors)` converts data and validates enum/finite values.
- Conversion helpers (COORDINATE_SYSTEM §9): `ToUnrealPosition(FTrackVec3, const FTransform& RouteToWorld)`, `ToUnrealTransform(const FTrackFrame&, ...)`, `FromUnrealPosition(...)` for projection input.
- Optional `URailwayTrackSubsystem` (UWorldSubsystem, 003.9) holds built alignments keyed by SegmentId and the `RouteToWorld` transform, and serves the debug drawer. It is a convenience owner, not a requirement: core consumers can build and hold alignments themselves.

### 10.3 Debug visualization (003.9)

Compiled when `!UE_BUILD_SHIPPING`. It draws from sampled `FTrackFrame`s via `ULineBatchComponent`/`DrawDebug*`: centreline, both running-surface rails, element boundaries colour-coded by type, frame triads every N m, a curvature comb (lines along R scaled by κ), a cant indicator, and projection results. Console variables `Railway.Track.Debug.*` toggle each layer and the sample spacing. Sampling uses a chord tolerance (API `SampleStations`) so long straights do not create thousands of lines.

### 10.4 Unreal splines, World Partition, LWC

- `USplineComponent` may be generated from samples for previews/editor handles only. It is never an input to geometry (top-level ARCHITECTURE rule).
- World Partition: geometry is data in an asset, not actors, so it is independent of cell streaming. Later rendering actors/ISMs are partitioned spatially and built from the same alignment queries.
- LWC: UE 5 `FVector` is double. Route-local positions up to ±1000 km keep < 1.2e-10 m resolution in double. The only space conversion is ×100 plus `RouteToWorld`.

## 11. Performance targets (proposed development targets, **not measured**)

Release build, single thread, one modern desktop x64 core. To be measured in 003.10 with a micro-benchmark. Targets that are missed are reported, not silently relaxed.

| Operation | Target |
|---|---|
| `EvaluateTrackFrame` with valid cursor, straight/arc element | ≤ 150 ns |
| `EvaluateTrackFrame` with valid cursor, clothoid element | ≤ 400 ns |
| `FindElementAtStation` without cursor, 10,000 elements | ≤ 100 ns |
| `StationToDistance` / `DistanceToStation` | ≤ 200 ns / ≤ 500 ns |
| `ProjectPointNear` (hinted, window ≤ 3 elements) | ≤ 2 µs |
| `ProjectPoint` global, 10,000 elements, linear AABB scan | ≤ 200 µs. If more is needed, add a BVH/grid and measure first |
| `Build`, 10,000 elements | ≤ 20 ms |

No lookup tables, SIMD or caches beyond the clothoid knots are planned until a measurement shows a need (top-level rule: no unproven optimizations).

## 12. Risks

| ID | Risk | Mitigation |
|---|---|---|
| K-01 | Mixing station and 3D distance in consumers (physics, markers) | Strong types `FStation`/`FTrackDistance` (Track-local `TTrackScalar<Tag>`, API §1; RailwayCore's `TQuantity` lacks a default constructor and comparisons) in all public signatures |
| K-02 | Left-handed axis layout misread as right-handed, giving wrong curve or cant signs | Component-defined cross product; sign table; reference tests with left/right mirror pairs |
| K-03 | Unreal roll sign or FRotator conventions misapplied | Basis-vector → FQuat only; axis-rotation test |
| K-04 | Quadrature accuracy insufficient for future transition types | Each new type is measured against a 50-digit reference before acceptance |
| K-05 | Station-based markers become invalid after geometry edits | Station map of the edit operations in Build 006; stable element IDs give anchors |
| K-06 | Pivot/cant reference width differ per real railway and are set wrongly | Explicit fields without defaults in data; owner/data-source decision (O-04, O-05) |
| K-07 | Projection picks the wrong local minimum (bridges, hairpins) | All candidates returned; hinted mode; tests with stacked/hairpin geometry |
| K-08 | `TrackCore/` boundary erodes (UE types creep in) | Standalone compile check in 003.1 and per sub-build |
| K-09 | Over-engineering before need (BVH, SIMD, LUTs) | Targets and measurements first |

## 13. Open questions (owner decisions)

| ID | Question | Recommendation |
|---|---|---|
| O-01 | Container for serialized geometry: new `URailwayTrackGeometryDefinition` asset type (needs a DefaultGame.ini entry) vs extending `URailwayTrackNetworkDefinition` | New asset type in RailwayTrack |
| | O-01 update 2026-12-24: proposal with comparison in [TRACK_PERSISTENCE](../RailwayEditor/TRACK_PERSISTENCE.md), ED-O03 | approved in principle; schema in 006.7 |
| O-02 | Adopt D-01 (core frame = existing route-local frame) | Adopt |
| O-03 | Add vector math to RailwayCore later or keep it in RailwayTrack | Keep in RailwayTrack until a second module needs it |
| O-04 | Which cant pivot applies to the first test content and later to real routes | `Centerline` for synthetic tests; real routes need sourced data |
| O-05 | Cant reference width e and gauge measurement depth d_G for test gauges | Synthetic values in tests only; real values from licensed standards with provenance |
| O-06 | Need for circular vertical curves | Defer until a data source requires them |
| O-07 | Bloss/sinusoidal transitions priority and primary-source verification | After Build 003, on demand |
| O-08 | Verify Unreal `FRotator` roll sign for display only | Verified in 003.9 on F1. Positive cant gives positive display roll. Never used for geometry |
| O-09 | Should Build 008 allow gauge change inside an alignment? | No; gauge changes at nodes only |
| O-10 | Mapping to Build 002 fields: `MaxCantMeters` ("rail height difference") is compared with h (measured along U0, this spec) or h·cos θ (vertical)? Platform `HeightMeters` ("above rail level") is measured from which rail point under cant/LowRail? | Compare MaxCantMeters with h (differs < 0.2 % for \|g\| ≤ 0.063). Platform height: decide in the platform build, relative to the running-surface point of the platform-side rail, measured along Z |

## Build 003.10 implementation review

TrackUnreal converts schema data into owning descriptions and metres into engine centimetres. TrackCore has no engine lifecycle hooks. The module exposes engine dependencies for reflected headers and keeps RailwayCore and RailwayDefinitions private. Runtime vectors belong to the noncopyable alignment. Keep its owner alive until readers finish and discard borrowed spans before releasing it. Give each reader separate cursor and projection output storage.

The knot stores two local position components, two direction components and curvature. Retain the five doubles to preserve the validated evaluator. This costs 40 bytes per knot against the original 32-byte estimate. Reassess recomputation only with accuracy and timing comparisons.
