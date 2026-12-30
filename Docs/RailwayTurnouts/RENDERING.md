# RailwayTurnouts — rendering

Status: Build 007.1, specification. **Nothing here is implemented, compiled or measured.** Marks **B / P / O** as in [ARCHITECTURE](ARCHITECTURE.md); every paragraph without a mark in sections 2–12 is **P**. Statements about existing code were read in `master` `dbbc5d7`, engine statements in the installed UE 5.9.0 source.

Requirements (**B**): no overlapping of complete track meshes; rails, sleepers and fasteners of the existing constructions are reused; moving parts do not rebuild their surroundings; the look never decides the physics; no invented real dimensions; no dependency on Landscape or Cesium.

## 1. What exists and what is missing

`BuildChunkMesh` (`Extrusion.cpp`) **cannot** produce the rails of a turnout. It always writes both rails, mirrored with `Sign = ±1`, reads the distance from the centre line as a constant `FRingEntry::W`, and uses one cross-section per chunk and LOD. It refuses a gauge that differs from the alignment (`GaugeSourceMismatch`). Its normals assume that a point does not move sideways along the track, and a triangle without area is an error (`DegenerateEdge`). For trackbeds the needed idea already exists: `BedPointAt` changes `W` and `Z` along the station with a constant number of points and corrects the normals (`Along`).

| Existing | Use |
|---|---|
| `FTrackAlignment`, `EvaluateTrackFrames` | unchanged, frames of both paths |
| `CompileRailProfile`, `FCompiledRail` (gauge anchor, seat depth, foot centre, LODs) | unchanged, source of every rail body |
| `CompileTrackbed`, `FCompiledSection` | unchanged, source of both beds |
| `FRenderMeshBuffers`, `ToMeshDescription`, `BuildTransientStaticMesh` | unchanged |
| `CompilePreviewVisual`, `FRailwayResolvedVisualAssets` | unchanged; turnout slots are appended behind the existing ones |
| `HashAlignmentRange`, `HashVisualMesh`, `HashVisualInstances` | unchanged, part of the hashes of a turnout |
| `DescribePart` (hashes of rails and bed) | unchanged, describes a port to the neighbouring track |
| `SampleWithBudget` (`Sampling.cpp`) | generalise: measure any body, not only constant points beside an alignment |
| `BuildChunkMesh`, bed part | generalise: side limit and mandatory stations (§6) |
| `FTrackSurroundings`, `FJointSolver`, `FitJoints` (`TrackJoints.cpp`) | generalise: a neighbour with fixed sleepers (§5.3) |
| `FRailwayAssetTracks::Refresh`, `Surround` | generalise: today only `Connections` between two track ends |
| `AddLayer` in `FinalizeChunk` | generalise: also length scale; today `FTransform(Rotation, Location)` without scale |
| Worker job and stepwise mesh build in `PumpStreaming`, frame share in `ARailwayTrackActor::Advance` | extract into a helper used by tracks and turnouts, no change in behaviour |
| `PlaceSleepers`, `PlaceFasteners` (`Placement.cpp`) | not usable: regular grid, two rails at `±FootCentreLateral`, orientation of the sleeper |
| Loft, slice sections, frog body, trimmed bed, turnout placement | **new**, engine-free, in `RenderGeometry/` |

`IFrameSource` and `IRailwayTrackRenderContributor` are described in [API_SPECIFICATION §7](../RailwayRendering/API_SPECIFICATION.md) as the way for turnouts, but **neither exists in the code**. They are not needed: a turnout is an entity of its own (ARCHITECTURE §2), so no track has to give up a range, and the loft below takes finished rings. §7 there should be marked as replaced when this specification is approved.

### 1.1 The one new building block: loft

```
FLoftRing  { points[N] (position, u), station, distance }   // N is the same for all rings of a body
FLoftStrip { out, in, material slot, soft }                 // the same for all rings
BuildLoft(rings, strips, capStart, capEnd, tolerance) -> FRenderMeshBuffers
```

- A ring is a list of points in space, not necessarily in one plane. The caller calculates it from the layout; the loft knows neither turnouts nor paths.
- Every strip has its own two vertices per ring. Normal: cross product of the strip direction and the central difference along the body, one-sided at a mandatory station with a kink. Soft neighbours are averaged. So machined and tapering surfaces are shaded correctly.
- **Collapsed points are allowed.** Points that coincide have bit-identical coordinates; a triangle with two identical corners is left out without an error. A triangle with three different corners and an area below the existing limit remains an error.
- At a kink (knee of a wing rail) the ring is mitred with the same bisector as in `BuildChunkMesh`.

## 2. Rail bodies of a simple turnout

σ is the hand. In this document T is the path `Through` and D the path `Diverging` (MATHEMATICS uses the same letters for two lengths). "T, side +σ" is the rail of path T on that side. The running edge of every rail is an **exact offset curve of its own path**: the lateral distance is constant wherever the wheel is guided. A varying distance occurs only on the other side of the body, at flares and at the opened blade. Therefore the cross-sections stay perpendicular to the running edge and are not distorted.

| Body | Guide | From → to | Section | Ends | |
|---|---|---|---|---|---|
| straight stock rail | T, side −σ | `Toe` → `Through` | full profile | open at the ports if the neighbour has equal rails, else closed | fixed |
| curved stock rail | D, side +σ | `Toe` → `Diverging` | full profile | as above | fixed |
| curved blade | D, side −σ, lies on the straight stock rail | tip `s_tip` → heel `s_heel` | cut by the stock rail | both closed | **moving** |
| straight blade | T, side +σ, lies on the curved stock rail | as above | as above | both closed | **moving** |
| closure rail with wing rail, 2× | the path of its blade up to the throat, then parallel to the **other** path at the flangeway distance, then flare | heel → end of flare | full profile, foot cut where needed | both closed | fixed |
| frog body | left side T, right side D (σ = +1) | blunt point → end of the body | §3 | both closed | fixed |
| rails behind the frog, 2× | T side +σ, D side −σ | end of the body → port | full profile, feet cut where needed | closed at the frog, port as above | fixed |
| check rail, 2× | T side −σ, D side +σ, inwards by the check rail flangeway | flare → flare | profile of the definition, else the rail profile; foot cut | both closed | fixed |

All stations, flangeways, flares and the opening of the blades are values of the layout, see [MATHEMATICS](MATHEMATICS.md). Rendering calculates none of them.

- **Full section.** Uses the ring of `FCompiledRail` with its hard and soft edges. At a port with an equal neighbour it must be the ring of LOD 0 in every LOD, because `BuildChunkMesh` also puts `Lods.front()` at open ends. Otherwise there would be a crack.
- **Condition at the rear ports.** The frog body and all foot cuts end before the port, because the neighbouring track draws a complete rail. If the feet still overlap at the port, rendering reports an error (port too close to the frog). This is stricter than `ThroughEndsBeforeFrog` and `DivergingEndsBeforeFrog`, which only ask for the blunt point.
- **Common running plane.** All bodies need it. [MATHEMATICS §8](MATHEMATICS.md) provides it, also in a gradient: the stored branch then has a small cant. The remaining difference (1e-6 m) is far below the chord error.

### 2.1 Slice sections: cutting with a constant number of points

A cut polygon normally changes its number of points along the blade, which a loft cannot connect. Rail profiles have a useful property: a horizontal line crosses them in **one** interval. A section is therefore stored as `M` height levels, each with a left and a right value:

```
levels   z_1 < … < z_M : heights of all points of the own profile, of the neighbour's profile, and of the cuts
section  [ l(z_j), r(z_j) ]                         2·M points, always
```

A horizontal edge of the outline is given by two levels of equal height. The property is checked when the profile is compiled; a profile without it (for example a grooved rail) is refused for cut bodies with a clear message, and an imported part is needed.

| Cut | Operation on each level |
|---|---|
| vertical or inclined plane `y = a + b·z` | `l = max(l, a + b·z)` |
| surface of the neighbouring rail | `l = max(l, k(z) + c)`, `k` = outermost point of the neighbour towards the body, `c` = visual clearance |
| middle plane between two equal bodies | both are cut at the middle, minus `c/2` |
| lowered top `z_top(s)` | `z_j → min(z_j, z_top)`, `l` and `r` evaluated at the new height |

Mirrored for the right side. The plane cut asked for in the build order is the first row; the second row is the same operation with a broken line instead of a straight one and fits exactly.

**The error is always a gap, never an overlap.** Between two levels `l` and `k` are linear, `max` of linear functions is convex, and the mesh uses the chord, which lies on the side of the removed material. This holds only for the height. **Along the track** the straight blade lies beside a curved stock rail, and a chord can lie on the wrong side. The chord errors of the base construction (1, 4 and 16 mm in LOD 0 to 2) are far larger than `c`. Rule (P): where two bodies lie side by side with the clearance `c` (every pair of §2.3 in which one body is cut by the other, including the feet of closure, wing and check rails), **both** use an own chord limit of `c/2` and their full outline **in every LOD**. For R = 100 m and c = 0.4 mm this is a ring every 0.4 m, only in this short zone. The check in §11 is made for every LOD.

**Slivers.** A width below `w_min` is set to exactly 0, so both points coincide and the loft drops the quads. If a level has no width while levels above **and** below have some, the body would fall into two pieces: error, not a silent hole. `c` and `w_min` are rendering tolerances (fraction of a millimetre), not railway dimensions.

### 2.2 Blade on stock rail

1. The stock rail stays a complete rail. It is not machined in the first version.
2. The blade is the full profile at its own running edge, cut by the surface `k(z)` of the stock rail in the **closed** position. In the plane of the blade the section of the stock rail is wider by `1/cos ψ` (ψ = angle between both rails); this is included in `k`.
3. With the same profile for both rails the remaining width follows from one distance: `w(s) = min(d(s), W)` of MATHEMATICS §5.2 at the head, and `min(d, own width)` on every other level. So the section cannot break into pieces, and seen from the track the blade looks like a rail that grows out of the stock rail. Its back is the negative shape of the stock rail, visible only when open. This is a simplification: a real blade has a stronger web and usually a lower special profile.
4. The body begins at the blade tip with the thickness t > 0 and has an end face there. A knife edge never occurs (`BladeTipInvalid` for t = 0). Near the tip the top is lowered by the layout function `z_top(s)`.
5. From the station where `k` no longer touches the profile, the blade is a full rail up to the heel.
6. **Movement is free of collisions by construction.** On every level the blade lies completely beside the stock rail. Moving it away from the stock rail can only increase the distance.
7. Option: an own blade profile (`URailwayRailProfileDefinition`), with a loft from blade to rail profile before the heel. Both have the same levels, so nothing else changes. The check for broken sections of §2.1 applies.

### 2.3 Order of cutting

Every pair of bodies has exactly one that gives way, so no surface is cut twice and no order of calculation matters: **stock rail** (never cut) → **frog body** (never cut) → **rails behind the frog** (cut each other at the middle plane) → **closure and wing rails** (cut by stock rail and frog body, each other at the middle plane) → **blades** (cut by the stock rail) → **check rails** (cut by the stock rail). For most bodies only the foot is concerned. Between heads there is always an open flangeway; the heads are never cut except at the blade.

## 3. Frog

| Form | Construction | Judgement |
|---|---|---|
| **A. Built from separate bodies** | frog body, two wing rails, all closed in themselves, with open gaps between them down to the sleepers | **recommended first**: uses loft and slices only, no plan triangulation, wing rails are the closure rails |
| B. Cast monoblock | one body with raised running areas and flangeway floors | later; needs a triangulation in plan with several heights |
| C. Imported mesh | §7 | from the first version as an option |

**Frog body of form A.** The left side of a ring lies in the cross-section plane of T, the right side in that of D; two points in the middle connect them. So the ring is slightly folded, the running edges are the exact gauge faces of both paths, and the end face fits exactly to the starts of the two rails behind it.

- From the widest point of the head downwards the sides are vertical. With the recessed web of a rail profile the body would break into head and foot near the point. A machined block is solid too, but the shape below the head is a visual simplification.
- It starts at the blunt point: the station where the width reaches the value of the definition. The theoretical point is a value of the layout and is not drawn. The lowering of the point is a function `z_top(s)`, like at the blade.
- It ends where the two heads no longer overlap and have the distance needed by the layout. Behind it two rails begin, with their feet cut at the middle plane.

**Closed bodies.** Every body is a closed surface: strips plus both end faces. Bodies never share vertices or edges, so there are no T-junctions between bodies. Inside one body all strips use the same rings, so there are none either. End faces that touch look at each other and are hidden.

**Z-fighting** needs two visible surfaces in one plane. Tops of frog, wing rail and blade lie in the same plane but never above each other. Side faces keep the clearance `c`. Filler blocks between wing rail and frog body end below the flangeway floor and inside both bodies; they are a later detail.

## 4. Moving blades

Two properties decide: the material must be any material of the user, and the shown blade must be the blade of the physics.

| | a) rebuild small mesh | b) transform of a component | c) vertex shader (WPO) | d) skeletal mesh or morph | e) two meshes, switched |
|---|---|---|---|---|---|
| user's rail material unchanged | yes | **yes** | no: every material needs the displacement function | no: needs usage flags `bUsedWithSkeletalMesh`, `bUsedWithMorphTargets` | yes |
| virtual shadow maps | new primitive or new vertices; *not verified* | invalidation by transform is the default (`EShadowCacheInvalidationBehavior::Auto`) | default `Auto`, too | *not verified* | when switching |
| ray tracing | rebuild of the acceleration structure | instance transform | only with `bEvaluateWorldPositionOffsetInRayTracing` **and** `r.RayTracing.Geometry.StaticMeshes.WPO=1` | *not verified* | instance |
| motion vectors | none for the change of shape; *not verified* for `UDynamicMeshComponent` | **from the previous transform** (`FOpaqueVelocityMeshProcessor`) | `bWorldPositionOffsetWritesVelocity` | *not verified* | jump |
| CPU while moving | build and upload, high | one transform per part | custom primitive data, lowest | bone update | none |
| agreement with physics | exact for every law of movement | **exact for a rigid blade**; else deviation in the middle | second formula in the shader; must be kept equal | depends on bones | only in the end positions |
| collision, if ever wanted | cook again | moves with it | stays behind | physics asset | switched |
| streaming; many moving at once | normal; bad | normal; good | normal; best | own asset type; medium | double memory; best |

**Recommendation (P): b).** Each blade is an own static mesh in the closed position, and movement is a rotation of its component about the axis perpendicular to the running plane. What this means for the forms of movement S(q) in MATHEMATICS §5.3:

| Form | Shown by |
|---|---|
| rotation about the heel | one transform, pivot at the heel, angle `2 asin(δ/(2 r))` with r = distance pivot – tip at the gauge face ([MATHEMATICS §5.3](MATHEMATICS.md)). A curved blade turns at right angles to its chord, not to its own direction: 0.011 mm sideways and 1.5 mm along the track at the tip of SYN-T1 (calculated in 007.2; the estimate of 007.1 was 0.06 mm and 3.5 mm). Checks use a tolerance of 0.1 mm for the opening |
| bending zone λ | in front of the zone S(q) is linear and zero at `q = λ/2`. So this part is rigid and turns about the **middle of the zone**: one transform. Only the short zone at the heel is rebuilt (few rings, method a); its first ring is the turned ring of the rigid part. Angle `2 asin(δ/(2 r))`, δ at the tip, r from the middle of the zone to the tip |
| clamped beam | no rigid part: **fallback a)** for the two whole blades |

Fallback a) uses the same builder with the offset δ(s), at a limited rate while moving and exactly at the end. Not c): it excludes user materials and duplicates the law of movement. e) is allowed for blades beyond a distance. The first version should therefore offer rotation and bending zone, not the clamped beam.

Consequences:

- Moving parts are components with mobility `Movable`; the track components are `Static` today. Motion vectors and shadows depend on it.
- The planed section does not depend on the position; both end positions are exact, including the closed one.
- With a hinged heel, the turned end face leaves a small wedge to the fixed closure rail. The heel joint must be wide enough; rendering checks it. A flexible blade has no joint: blade and closure rail touch with equal sections, and their end faces are hidden.
- Drive rods and the lock move by δ at their station, without rotation. Inner parts of the machine are not shown.
- The position p comes from the runtime state once per frame, and only if it changed. Rendering never integrates time.

Targets, **not measured**: at most 6 transforms per moving turnout and frame; 50 turnouts with hinged blades moving at once below 0.5 ms on the game thread; a rebuilt bending zone below 0.2 ms.

## 5. Sleepers and fasteners

### 5.1 Sleepers

The layout gives a list, not a grid: `{ position on T, lateral offset of the centre, angle, length, kind }`. All three common arrangements (perpendicular to T, fanned, turning behind the frog) are only different values. Height: running plane minus the existing `SeatDepth`. Width and height are those of the base sleeper.

| Long sleepers from | Result | Judgement |
|---|---|---|
| imported meshes per length | best | **first choice if given**: several `URailwaySleeperDefinition`, each with its `NominalLengthMeters`; the nearest one within a stated tolerance, else a message with the missing length |
| procedural box with chamfer, part of the static mesh | exact length, clean ends, texture in metres | **default for timber (P)**; uses the material of the base sleeper, whose UV layout may differ, so an own material slot exists |
| scaling the base mesh | simple, instanced | only as explicit choice with a largest ratio; stretches texture, chamfers, bolt holes; `AddLayer` needs a scale |
| three parts: two ends, stretched middle | good for concrete | later; needs meshes made for it |

Sleepers with the length of the base sleeper always use its mesh as instances. A base sleeper with `bIncludesFasteners` cannot be used under a turnout, because its fasteners sit at fixed places; the procedural box is used and a message is shown.

### 5.2 Fasteners

For every sleeper and every fixed rail body: crossing point of the sleeper's centre line with the foot centre of the body; orientation from the **rail**, not from the sleeper as in `PlaceFasteners`. Kind of part by place:

| Place | Part |
|---|---|
| ordinary rail | fasteners of the base construction with their `SeatOffsetsMeters` |
| stock rail with blade beside it | slide plate under both; clips only on the outer side of the stock rail |
| wing rail, frog body | frog plate; clips outside |
| stock rail with check rail | check rail chair |
| two rails with a common sleeper and little space | common base plate; an inner clip is left out if its free width is smaller than the value in the definition |

Without an imported part the plate is a procedural box and the special clip is left out. All plates lie inside `SeatPadThicknessMeters`; a thicker one would need another seat depth and is refused.

### 5.3 Meeting the sleepers of the neighbouring track

Today `FJointSolver` knows only regular grids (`FSleeperGrid`), each end has at most one joint (`FindJoint`), and only the `Connections` of the asset are read. Exactly this has to change:

1. A neighbour can be a **port**. It is described by a list of fixed distances instead of a grid, always decides first, never loses a sleeper and always separates (`SeparatesJoints` = true). So no chain of neighbours leads through a turnout.
2. The track gives way with the existing rules: remove its sleeper if it is closer than `MinSleeperDistance`, add one if the gap exceeds `K_MaxSleeperGap`. At `Toe` this is sufficient.
3. **Behind the frog** the first sleepers of both tracks still overlap until the centre lines are about one sleeper length apart. The layout therefore contains common sleepers up to there, also **beyond the ports**. Each port states the occupied distance `d_occ`; the track draws no own sleepers before it, and its fit starts there.
4. The rails above these sleepers belong to the neighbouring tracks. The turnout places plates and fasteners there on the alignments of the neighbours, which it reads like `FRailwayAssetTracks::Surround` does. If such a track changes, only the instances of the turnout are rebuilt.
5. **One rule for each port.** If a port is not connected, the turnout places no sleepers beyond it. A connected track starts its own sleepers where they are clear of **all** timbers of the turnout and of the other track. So with only one connected port `d_occ` is smaller but not 0: the own timbers of the branch up to its open port still count. They are long enough to carry the connected track there, and the turnout places plates and fasteners for it, so no part of the track is without sleepers.
6. The neighbour is in another geometry asset: `Surround` knows only one asset. Common sleepers and trimmed beds end at such a port, with the existing message `Track.ConnectionAssets` for ports.
7. If the neighbour is shorter than `d_occ`, the rest is cut and reported. For two turnouts that meet directly at a port: REN-O4.

`FJointFit` and `HashChunkInstances` receive the new values, so that an unchanged track is not rebuilt.

## 6. Trackbed

### 6.1 Two trimmed beds with a common seam (recommended)

Not a union in one cross-section, but two beds that share a line:

- The **seam** is the line in plan with equal distance to both centre lines. At `Toe` it starts in the middle of the track.
- The bed of T is the normal loft along T, limited on the side of D by the seam. The bed of D is the mirror case. The number of points stays constant: a point beyond the seam moves onto it, and its height is taken from the profile there.
- For symmetrical forms the seam is exactly the line where the upper envelope of both beds changes from one to the other, because the height only decreases away from the middle. For other forms the seam is where both heights are equal.
- Both lofts have a ring for each of the same seam points. The coordinates are calculated once and used twice. So the seam has no T-junctions and no crack.
- Each bed ends in the plane of its own port with exactly the ring that the neighbouring track draws there. A union perpendicular to T would leave a wedge at the port `Diverging`.

| Alternative | Why not first |
|---|---|
| union envelope per cross-section perpendicular to T | wedge at the diverging port; oblique section of the other bed; ends at the ports |
| outline in plan with a height field | handles every form, also three-way; needs a robust triangulation; candidate for other turnout types |
| two complete beds above each other | tops in the same plane flicker; forbidden by the brief |

**Limits:** the forms `Ballast` and `Slab` of `URailwayTrackbedDefinition` (both have a point in the middle, `MakeTopSurface`); `Free` only if it has one height per place and falls away from the middle, otherwise a message. For a slab the sides at the seam are left out and the underside is trimmed in the same way. No trackbed: nothing is drawn. In a gradient the branch has a small cant (MATHEMATICS §8). The tops, anchored to `Track`, stay in the common plane; the feet of the slopes, anchored to `Level`, differ slightly, which only moves the seam where slopes meet. The base bed must be wide enough for the point machine; an extra widening is a later detail.

### 6.2 Behind the turnout

This is the honest problem: beds are much wider than sleepers, so they overlap **far behind the ports**, usually longer than any sensible turnout.

- As long as the flat tops overlap, both lie in one plane and flicker.
- Afterwards the slope of one bed disappears below the other bed. The open surfaces cross, and the picture is correct without any work.

So trimming is needed at least until the tops have separated. The same function trims the beds of the **tracks**: the turnout calculates the seam from the two alignments behind its rear ports and gives both tracks the same `FBedTrim { distance range, side, seam points }`. `BuildChunkMesh` moves the points as in §6.1. The values are part of `HashChunkMesh`. The existing bed code cannot do this yet; three changes are needed:

- **Strips without width.** Points on the seam coincide, and today such a strip fails the whole chunk (`DegenerateEdge`, `Extrusion.cpp`). A strip with zero width at both rings is skipped, one with zero width at one ring becomes a triangle.
- **Stations of the seam** are mandatory. The code for `FBedBlend` skips a station closer than 1 mm to another one; here the other one must be moved onto the seam station instead, except at chunk ends and ports, where the seam point takes their station on both sides.
- **Other rings** (sampler, chunk ends, other LOD) between two seam points take their point from the straight line between these two, not from the exact curve. Otherwise there would be a crack.

The number of vertices predicted for the chunk (`Chunking.cpp`) must include the seam stations.

If only one rear port is connected, its track is trimmed as long as the bed of the turnout reaches beside it, that is up to the oblique plane of the open port; behind it the full bed goes on. The change cannot be made with two rings at one station (strips without area): the trimmed bed ends with a closed end face, and the full bed begins as a new set of strips with its own end face, at the last station that the bed of the turnout reaches. Because the open port is oblique, a wedge of a few centimetres stays open there: a known limit, never an overlap. Not trimming it would lay two tops in one plane (about 1 m in SYN-T1 with a bed 3 m wide). The open port closes its bed. Limits: only the directly connected tracks are trimmed, up to their end. A transition to another construction inside this range is allowed only behind the trimmed part. Two tracks that come close without a turnout (parallel tracks in a station) already overlap today, and `FitJoints` does nothing about it; the trim function is the later solution for them too, but not part of 007 (REN-O5).

**Fallback** if this is too much for the first version: the diverging bed lies a few millimetres lower behind the port. This removes the flicker but shows a small step.

### 6.3 Neighbours

At a port the hashes of `DescribePart` are compared as at a track joint: equal bed, open end; different bed, both sides close (`bCloseBed`). A transition between two beds stays a matter of the track (`FBedBlend`), before the port; there is none inside the turnout.

## 7. Imported parts

Every part is optional and replaces exactly its procedural counterpart. Common frame: X in facing direction, Y right, Z up, metres after the existing `AnchorOffsetMeters` and `AssetToTrackRotation`.

| Part | Anchor (0, 0, 0) | Must match, checked |
|---|---|---|
| frog | theoretical point, running plane | declared gauge, angle and flangeways; rail ends at the declared distances |
| blade, left and right | pivot at the heel, running edge, running plane; closed position | length, tip station |
| check rail | middle of its length, its guiding edge | flangeway, length |
| slide plate, frog plate, chair | rail seat, top of the sleeper | — |
| drive rod | middle of the track | distance of the blades at its station |
| point machine | middle of the track at the station of the rod | side |
| sleeper | as in the sleeper definition | length |

- The mesh cannot be measured reliably. The author declares the values, the turnout compares them with the layout, and a difference beyond the tolerance is an error with both numbers. The layout is never changed by a mesh.
- For the other hand: an own mesh, or the same one mirrored. Mirroring uses a negative scale in Y, which the engine handles (`bIsLocalToWorldDeterminantNegative`). `bMirrorForLeftRail` of the existing fasteners is a rotation by 180° and not a mirror; it is not used for this.
- **Complete model:** one mesh for all fixed parts and two for the blades. Allowed only if the stored paths are equal to those of the definition, because a mesh cannot follow another curve. Sleepers and trackbed can each stay procedural.
- Provenance: source, licence and validity in `FRailwayDataProvenance`, as for all other definitions.

## 8. Materials

Order of the slots: regions of the rail, regions of the trackbed, sleeper, fasteners as today, then the new ones. All new slots are optional.

| New slot | Without a value |
|---|---|
| machined surfaces (cut faces of blade and frog) | rail region of the running band, else region 0 |
| frog, check rail | the rail's material regions |
| turnout sleeper | material of the base sleeper |
| plates, rods, machine | material of the imported mesh, else rail region 0 |

`UV0` keeps its meaning: distance along the body and perimeter of the **original** profile, so that the texture of a rail does not move where it is cut. `UV1.x` stays the region.

A base construction with imported rails (`CustomStaticMesh`) has no outline that could be cut. The turnout then uses the rail profile of its own definition or the `RailProfile` of the construction; without both it shows a message and simple rails. At the ports both sides close, because `RailsAtJoint` differs (REN-O6).

## 9. Actor and components

`ARailwayTurnoutActor` (P): one per stored turnout, not placeable, holds the geometry asset and the ID like `ARailwayTrackActor`, stores no geometry, is attached to the anchor of the route, moved only by it, and compares the revision of the asset.

| Component | Content | Rebuilt when |
|---|---|---|
| static mesh, fixed part | stock, closure, wing, check rails, frog, procedural sleepers and plates, both beds | layout, base construction, look of the turnout, open or closed ends at the ports |
| 2 static meshes, blades | closed position, origin at the pivot (§4); with a flexible heel a small second mesh each | layout values of the switch, rail profile |
| rods, machine | imported or simple boxes | their fields |
| instanced static meshes, one per mesh and material | short sleepers, fasteners, plates | sleeper list, fasteners, neighbours within `d_occ` |

| Change | Effect |
|---|---|
| position of the switch | transforms; with a flexible heel also the short bending zone (§4) |
| material | slots only, as in `URailwayTrackRenderComponent::Rebuild` |
| neighbouring track | port ends, instances beyond the port, trim of the neighbours; the fixed part only if an end opens or closes |
| definition | everything whose hash changes |

- **No division into chunks.** A turnout is one unit with one origin at `Toe`, rounded like `OriginGrid`. A turnout that exceeds `MaxVerticesPerChunk` is an error.
- **LOD.** Same tolerances and screen sizes as the base construction. LOD 0 has everything; from LOD 1 the reduced profile, wider sampling and no plates; all rail bodies that are cut, or that cut others, keep their outline and the dense rings of §2.1. The seam points of the bed are the same in all LODs.
- **World Partition.** `ARailwayTrackActor` sets `bIsSpatiallyLoaded = false` and lets its component load by distance (`LoadDistanceMeters` 2000, `UnloadDistanceMeters` 2500). The turnout does the same (P). It is small enough to be loaded spatially, but then a cell border could separate it from its tracks, and the two distances would not agree. Cost: one light actor per turnout is always loaded.
- **State.** The state lives outside the actor. A turnout that becomes visible shows the actual position at once, without a movement. Switching works without any mesh.
- **Work.** Mesh data on workers, engine objects stepwise on the game thread, within the 4 ms share of `Advance`, which has to become common for tracks and turnouts. **Editor preview:** the same builder and component with a temporary layout, coarser LOD first. No second code path.
- **Nanite** only for meshes built in the editor: imported parts, later baked turnouts. The runtime build has no Nanite data (UE-F2 in [UNREAL_RENDERING_BACKEND](../RailwayRendering/UNREAL_RENDERING_BACKEND.md)). HLOD: excluded like the chunks (`bEnableAutoLODGeneration = false`).
- **Size, estimate only:** 8 rail bodies × about 100 rings × about 80 points gives an order of 60,000 vertices in LOD 0, similar to several chunks of plain track. The first implementation measures it before any tuning.

## 10. Collision

**B: vehicle physics never uses mesh collision.** It reads the layout and the state ([PHYSICS_INTERFACES](PHYSICS_INTERFACES.md)).

Today no track has collision: the components use `NoCollision`, and `CollisionMode` is declared but not used. **Recommended for 007: none**, equal to plain track. Simple boxes for walking persons may come later, together with tracks and with one setting for both (RR-D10). A triangle mesh would have to be cooked at runtime and has no benefit here.

Selecting a turnout in the editor uses the drawn components or the layout, not collision.

## 11. Checks

On buffers, without GPU and without an editor window:

1. Every rail body is closed: after joining equal positions each edge belongs to exactly two triangles with opposite direction; volume is positive. Buffers are finite, with unit normals and no triangle without area; two runs are bit-identical.
2. **Agreement with the layout:** intersect the mesh at the measuring depth and compare gauge, flangeways, throat, tip thickness and opening with the layout functions, also between the rings. Expected values come from the independent reference of [VALIDATION_AND_TESTS](VALIDATION_AND_TESTS.md), not from the builder.
3. The smallest measured flangeway is not smaller than the layout value minus the chord tolerance.
4. No overlap of any two rail bodies at closed, middle and open position (sections at many stations, also between rings), in every LOD.
5. Slices: an uncut slice section has the area and outline of the compiled profile; a plane cut equals an independent polygon cut within the tolerance.
6. The left turnout is the mirror image of the right one.
7. Ports: ring equal to the first ring of the neighbouring chunk, in every LOD.
8. Trackbed, with both and with only one rear port connected: seam points equal on both sides, in every LOD; height equal to the upper envelope; no two tops in one plane, also behind the ports.
9. Sleepers, with both and with only one rear port connected: smallest distance between all sleepers of turnout and tracks at all ports; no sleeper twice; largest gap not above `K_MaxSleeperGap`; every plate below a rail.
10. Changing the state creates no mesh with a hinged heel and only the bending zone with a flexible one; changing one neighbour does not rebuild the fixed part.
11. Failures: profile that cannot be cut, port too close, missing mesh, unconnected port, very short neighbour.

GPU pictures, one after another through `Scripts/Invoke-GpuTest.ps1`: one right turnout from above, blade tip, frog, and the bed behind the ports. Four pictures are sufficient; motion vectors and shadows of the moving blade are part of the manual acceptance.

## 12. Fields needed in the definition

[DATA_DEFINITIONS §2](DATA_DEFINITIONS.md) already has the construction, gauge and path values, `TipThicknessMeters`, `BladeLengthMeters`, `HeelType`, `HeelLengthMeters`, `ThrowMeters`, all flangeways, `FrogBluntWidthMeters`, wing and check rails with flares, `Timbers`, `SlidePlate`, `Trackbed`, `Drive` and `Meshes`. Rendering also needs the following. The fields are in DATA_DEFINITIONS §2.2 and §2.3, all optional, none with an invented real default:

| Field | For | Without it |
|---|---|---|
| rail profile | construction with imported rails (§8) | simple rails and a message |
| blade profile, check rail profile | §2.1, §2.2 | rail profile of the construction |
| blade: depth and length of the lowered top | `z_top(s)` | not lowered |
| frog: depth and length of the lowered point | `z_top(s)` | not lowered |
| check rails: height above the running plane | §2 | 0 |
| hinged heel: joint width | §4 | smallest width that the movement needs |
| source of long sleepers; sleeper definitions per length; length tolerance; largest scale ratio | §5.1 | procedural box |
| frog plate, check rail chair, common plate; smallest free width for an inner clip | §5.2 | procedural plate, no special clip |
| `Meshes`: declared dimensions of each part | §7 | not checked, warning |
| stations of further drive rods | §4 | one rod at `Drive.StationMeters` |
| materials by slot name | §8 | table in §8 |

The layout must deliver: path, side and stations of every body, mandatory stations (tip, full head, lowering, heel, throat, flares, blunt point, ends), pairs of corresponding stations on T and D (seam and frog), δ or pivot and angle for each blade, the running plane, and the common sleepers beyond the ports.

## 13. Open points

| ID | Question | Options | Recommendation |
|---|---|---|---|
| REN-O1 | shape of the blade below the head | rail profile cut by the stock rail; own profile required | cut profile, own profile optional |
| REN-O2 | forms of movement shown first | rotation; bending zone; clamped beam | rotation and bending zone; no clamped beam, because it needs a rebuild of the whole blades. `HeelType` Flexible is the proposed default, so rotation alone is not enough |
| REN-O3 | default for long timber | procedural box; scaled base mesh; only imported | procedural box, imported meshes have priority |
| REN-O4 | port to port: sleepers and beds of two turnouts | one decides by a fixed order (ID); edited by hand; not supported | the connection is allowed. At a joint without common sleepers the smaller ID keeps its sleepers, the other gives way. Common sleepers or trimmed beds that would reach into another turnout are not supported in 007: message, simple picture |
| REN-O5 | beds behind the ports | trim both tracks; lower one bed; accept flicker | trim both tracks; lowering as fallback |
| REN-O6 | base construction with imported rails | extra profile; derive an outline from the mesh; imported parts only | extra profile |
| REN-O7 | recess in the stock rail for the blade tip | none; cut the stock rail | none in 007; the tip thickness stays visible |
| REN-O8 | sleepers beyond the ports | by the turnout; make every turnout long enough | by the turnout, because real drawings can end earlier |

## 14. Not verified

- Every cost, size and frame time in this document; they are estimates and targets.
- The entries marked *not verified* in §4, and the appearance of blade movement with virtual shadow maps, ray tracing and temporal anti-aliasing.
- Mirrored imported meshes with user materials.
- That the rebuilt bending zone shows no visible gap to the turned part while moving.
- The UV layout of procedural sleepers with the example materials.
