# RailwayGeo — coordinate systems, frames and origins

Status: Build 005.1 specification (proposed). Formulas: [MATHEMATICS.md](MATHEMATICS.md). Heights: [VERTICAL_DATUMS.md](VERTICAL_DATUMS.md). Numbers marked GEO-M-… come from [Reference/geo_reference.py](Reference/geo_reference.py).

## 1. Frames

| ID | Frame | Axes / handedness | Unit | Used for |
|---|---|---|---|---|
| G | Geographic (φ, λ, h) on an ellipsoid of a named datum (ETRS89, WGS 84 realization, …) | latitude north +, longitude east +, ellipsoidal height up | deg (storage), rad (math), m | Exchange, origin definition, KML/GPX |
| C | Geocentric ECEF of the same datum | X to (0°,0°), Z to north pole, right-handed | m | Datum transformation, Cesium, ENU |
| L | Local ENU at a point | East, North, Up (right-handed, Up = ellipsoid normal) | m | Analysis, Cesium tangent frames, error studies |
| P | Projected CRS (UTM, Gauß-Krüger, national grids, any EPSG projected CRS) | Easting, Northing (axis order per CRS definition, see §3) | m (grid) | Source rasters, point clouds, official data |
| M | Route projection: Transverse Mercator, lat_0/lon_0 = geographic origin, k0 per GEO-D02, false origin 0/0 | e (east), n (grid north) | m | Intermediate, never exposed as authoritative |
| **R** | **Route frame** (authoritative, existing contract) | **X forward, Y right, Z up**; X→Y clockwise from above (left-handed under the right-hand rule, same layout as UE) | **m, double** | Track geometry, terrain tiles, map, physics |
| W | Unreal world | W = RouteToWorld(100·R); default identity, so X, Y, Z = R axes | cm, double (LWC) | Actors, Landscape, rendering |
| V | Map display (e.g. Web Mercator EPSG:3857) | x east, y north | display units | RailwayMap only, never metric authority |

## 2. Heading, true north, grid north, convergence

- Route heading ψ (existing field `HeadingRadians`): clockwise angle **from true north at the geographic origin** to route +X.
- In the route projection M, grid north equals true north **at the origin** because the central meridian passes through it. Away from the origin true north rotates relative to grid north by the meridian convergence γ ≈ Δλ·sin φ (route TM at Gernrode sample: 0.114° at 10 km east, 0.568° at 50 km, table in MATHEMATICS §5).
- In a national grid (e.g. UTM 32) grid north differs from true north already at the origin: 1.688° at the Gernrode sample point (GEO-M-UTM-02). A heading read from a UTM map is a **grid bearing**; the wizard converts it: ψ = grid bearing + γ_P(origin) (sign convention in MATHEMATICS §4.3).
- Magnetic north is out of scope (time-dependent; never used for geometry).

## 3. Axis order and units at boundaries

- EPSG geographic CRS define latitude first (EPSG:4258, 4326); KML, GeoJSON and GPX store longitude first. Readers convert to an internal `FGeoPoint {LatRad, LonRad, H}`; axis order is a property of the reader, never guessed from values.
- Some projected CRS are northing-first (e.g. EPSG:31468 is Northing/Easting in the registry). With PROJ use `proj_normalize_for_visualization` or explicit axis handling; record the decision in the import report.
- Degrees appear only at I/O and in reflected fields named `...Degrees`; all math is radians. Unreal centimetres appear only in `GeoUnreal` conversion functions named `...Cm`.
- Metres vs feet: projected CRS with US survey feet or other units are converted using the unit factor from the registry; unit-less files require an explicit user choice.

## 4. Proposed route-frame definition — GEO-D01

```text
(φ, λ, h_ell) ──datum transform (if source datum ≠ route datum)──► (φ, λ) in route datum
(φ, λ)  ──route TM (lat_0 = φ0, lon_0 = λ0, K0 stored, FE = FN = 0)──► (e, n)
X = n·cos ψ + e·sin ψ          e = X·sin ψ + Y·cos ψ
Y = e·cos ψ − n·sin ψ          n = X·cos ψ − Y·sin ψ
Z = H − H0                     H = physical height in the route vertical CRS, H0 = origin height in the same CRS
W = RouteToWorld.TransformPosition(100·(X, Y, Z))   RouteToWorld = the single rigid route placement of RailwayTrack (default identity)
```

Checks: origin maps to (0,0,0); ψ = 0 → +X north, +Y east; ψ = 90° → +X east, +Y south; det ∂(X,Y,Z)/∂(E,N,U) = −1 by finite differences of the implementation (GEO-M-ROUTE-01…03). Round trip ≤ 1e-9 m at 7.6–212 km (GEO-M-ROUTE-01); identical to PROJ `tmerc` (incl. a GroundAtOrigin K0 and points ~100/200 km away) within 2.5e-9 m (GEO-M-PROJ-ROUTETM).

Why not the alternatives:

| Alternative | Problem |
|---|---|
| ENU tangent plane as route frame | Ground falls below the plane by d²/2R: 7.82 m at 10 km, 195.6 m at 50 km; "up" tilts by d/R, about 0.009° per km, i.e. a false grade of 0.157 ‰ per km of distance from the origin (3.9 ‰ at 25 km, comparable to real railway grades; GEO-M-ROUTE-04). Violates "Z up = against gravity" of RailwayTrack. |
| UTM/Gauß-Krüger coordinates 1:1 | Grid scale up to −400 ppm on the central meridian (−129.5 ppm at Gernrode), convergence 1.69° at the origin, coordinates of 5.7e6 m → float hazards, zone jumps of hundreds of km (421 km at the 12° boundary in GEO-M-UTM-01). |
| Web Mercator | East-west scale 1.61× true length at 51.7° N (GEO-M-MAP-01). Display only (GEO-D16). |
| ECEF / round planet in UE | Breaks gravity-aligned Z of RailwayTrack; needs per-actor gravity and tangent frames; only Cesium-style backgrounds use it ([CESIUM_INTEGRATION](CESIUM_INTEGRATION.md)). |

Properties and limits of the route frame:

- Conformal: angles and small shapes preserved; curvature and headings of track elements are faithful.
- Scale error of the route TM grows with the east-west distance x from the origin's meridian: k − 1 ≈ x²/2R² → 1.2 ppm at 10 km, 30.7 ppm at 50 km, 123 ppm at 100 km, 491 ppm at 200 km (GEO-M-ROUTE-04). North-south extent costs nothing. Long east-west routes (> ~100 km) should choose the origin near the middle or accept the documented budget (GEO-O08).
- Heights are physical heights relative to H0, not ellipsoidal distances. The route frame is a "flat Earth with correct local metric", consistent with the RailwayTrack contract that ignores curvature and deflection of the vertical.
- Ground versus ellipsoid distance: projected distances refer to the ellipsoid; ground distances at ellipsoidal height h are longer by ≈ h/R_G (39 ppm at 250 m). GEO-D02 makes this explicit: `RouteProjectionScaleMode` `Ellipsoid` (K0 = 1) or `GroundAtOrigin` (K0 = 1 + h0_ell/R_G with the Gaussian mean radius R_G = √(M0·N0) at φ0; 6 383 090.9 m at 51.73° N, giving 39.17 ppm for h0_ell = 250 m — GEO-M-ROUTE-05). K0 is computed once by the editor, stored in `RouteProjectionScaleFactor`, locked with the origin group and never recomputed on load (a later, better geoid model would otherwise move every geographic correspondence). Without a geoid/quasigeoid transformation GroundAtOrigin is refused unless the user accepts a recorded approximation. Default recommendation for new routes: GroundAtOrigin (GEO-O07). Schema-1 routes migrate as Ellipsoid; their route-frame coordinates never move in either case (the route frame is authoritative) — only their newly defined geographic meaning depends on the mode.

## 5. Unreal world (W) and the route placement contract — GEO-D21

- W = RouteToWorld.TransformPosition(100·R), exactly the existing RailwayTrack conversion (`ToUnrealPosition`, [Track COORDINATE_SYSTEM §9.1](../RailwayTrack/COORDINATE_SYSTEM.md)): ×100 through `Railway::Units::ToUnrealCentimeters`, no axis flip, then one rigid `FTransform` (rotation + translation, scale 1). RailwayRendering uses the host actor transform as that source ([UNREAL_RENDERING_BACKEND §7](../RailwayRendering/UNREAL_RENDERING_BACKEND.md)).
- **Single source:** a world contains one route placement per route. `URailwayGeoSubsystem` reads the `RouteToWorld` of the route anchor `ARailwayRouteAnchor` ([EDITOR_INTEGRATION §1](EDITOR_INTEGRATION.md)), which track hosts of that route must match; it does not store a separate offset in the GeoDefinition (the earlier `UnrealWorldOffsetCm` proposal is dropped). Generated Landscape blocks are placed with that transform. Default: identity; translation lets the level origin sit at the route centroid; rotation is allowed by the contract, but only yaw when the route has Landscape terrain (Landscape data APIs reject tilted landscapes; EDITOR_INTEGRATION §5).
- **Validation:** RailwayGeoEditor's validator checks every Geo-owned actor (generated terrain blocks, far-terrain actors) against the anchor (position tolerance 1e-3 cm, rotation 1e-9 rad, scale exactly 1) using generic actor transforms, without linking RailwayTrack/RailwayRendering; track hosts are checked by a manual command until a track-host association exists (change request, GEO-O17). Test GEO-T-UE-PLACE-01 (test-only integration module): `ToUnrealPosition(P, T)` of RailwayTrack equals `URailwayGeoSubsystem::RouteToWorldCm(P)` for sample points.
- No RailwayRendering or RailwayTrack code change is implied; the contract only forbids moving a georeferenced track actor independently of its terrain.
- Unreal LWC stores positions in double (`WORLD_MAX` 8,796,093,022,208 cm, UE-G05). Route lengths of 200 km (2e7 cm) are far inside. Rendering uses camera-relative/tile-relative floats internally; RailwayRendering already uses chunk-local float32. float32 has 1 cm resolution at 1e7 cm (GEO-M-FP-01), so no RailwayGeo data type stores world positions in float.
- World origin rebasing: **not used** (GEO-D09). In UE 5.9 `bEnableWorldOriginRebasing` is only editable with World Composition (UE-G06), which World Partition replaces. LWC makes it unnecessary for the target ranges; keep the route centroid near W = 0 via the translation of `RouteToWorld` to keep float-based subsystems accurate.
- Epic GeoReferencing interop (optional, GEO-D15): Epic's flat-planet mode maps projected Easting to UE +X and Northing to UE −Y (UE-G03). This equals our frame exactly when ψ = 90°, the projected CRS is the route TM (expressed as a PROJ string) and the origin coincides. Otherwise RailwayGeo supplies the conversion itself; the plugin is never required.

## 6. Origins and reference positions

| Position | Stored in | Defines | Can change after authoring? |
|---|---|---|---|
| Geographic origin (φ0, λ0, H0, horizontal CRS, vertical CRS) | `URailwayGeoDefinition` | Route projection centre and route frame (0,0,0) | Only via migration tool that transforms all dependent data (existing ARCHITECTURE rule) |
| Route coordinate origin | = geographic origin by definition (GEO-D01). A fictional route has a route frame without geographic origin (`bHasGeographicReference = false`) | | |
| Route placement in the Unreal world | `RouteToWorld` of the route host/anchor (RailwayTrack contract), per level | Where route (0,0,0) sits in the level | Yes, as a level-wide move of track and terrain together (validator, §5); not geometry |
| Operational route start | RouteDefinition / network (later) | Start station, timetable reference | Yes |
| Track station zero | Each alignment (`s = 0`) | Chainage reference of one alignment | Yes (track data) |
| Player spawn | Scenario/level (later) | Gameplay start | Yes |

Fictional routes: `bHasGeographicReference = false`, horizontal/vertical CRS = `None`, heights are route-frame Z only; terrain may come from synthetic or authored heightmaps in route-frame coordinates. All runtime APIs that need geography return `EGeoStatus::NoGeographicReference` (GeoCore status, API_SPECIFICATION §1).

## 7. Datums, realizations and epochs

- ETRS89 is fixed to the stable part of the Eurasian plate; WGS 84 / ITRF realizations move relative to it by roughly 2.5 cm per year in Europe (order of magnitude of Eurasian plate motion; the exact EUREF/ITRF source is cited in 005.3, MATHEMATICS §13), so the two differed at metre level by the 2020s. The EPSG null transformation "ETRS89 to WGS 84 (1)" (EPSG:1149) carries a stated accuracy of 1 m. RailwayGeo allows it only for sources flagged `Approximate` (KML, GPX, consumer GNSS) and records the accuracy class (GEO-D06).
- cm-level work (survey points, LiDAR control) requires named realizations and, for dynamic datums, a coordinate epoch (`FRailwayCrsReference.bHasCoordinateEpoch`/`CoordinateEpochYear`).
- Route policy: the route `GeographicCrs` should be plate-fixed (ETRS89 in Europe, GDA2020 in Australia, NAD83(CSRS) in Canada, …). If a dynamic CRS (WGS 84 / ITRF realization) is chosen, the route definition must carry an epoch and sources from other epochs need time-dependent transformations (plate motion reaches several cm per year in some regions).
- Germany: official data use ETRS89/DREF91 (Realisierung 2016) with UTM zone 32 or 33 and DHHN2016 heights; Sachsen-Anhalt uses EPSG:25832 state-wide for DGM1 (see [SELKETALBAHN_REFERENCE](SELKETALBAHN_REFERENCE.md)). Readers must still take the CRS from the file or its official metadata.

## 8. UTM zones

Zone = floor((λ + 180°)/6°) + 1, with the Norway/Svalbard exceptions coming from the CRS registry, not hard-coded. A route never switches zones internally: sources in different zones are transformed into the single route frame. States use extended zones (Sachsen-Anhalt delivers its whole area in zone 32 although its east lies in zone 33's longitude band); the scale error of an extended zone is part of the source, not of the route frame, because the route frame is computed from geographic coordinates.

## 9. Implications for RailwayTrack (no change to its mathematics)

- Station s, curvature κ, heading ψ, grade g and cant remain route-frame quantities; RailwayTrack does not know about projections.
- Ground length of a route-frame length s: L_ground ≈ s·(1 + h/R_G)/k_point, where k_point is the route TM point scale including K0. With `Ellipsoid`, stations are shorter than ground by h/R_G (h ellipsoidal; ≈ H + several tens of metres in Germany ⇒ roughly 40–80 ppm in the Harz, 0.4–0.8 m per 10 km). With `GroundAtOrigin` the residual is ±(h − h0)/R_G plus the TM term x²/2R² (MATHEMATICS §5).
- Grades: g = ΔZ/Δs changes by a relative factor of the same ppm order (≈ 4e-6 absolute at 40 ‰): negligible, no correction applied. Physics distances, times and energies differ at ppm level only; documented, not corrected.
- Official kilometrage (km posts, signal positions from documents) is **not** station. A later RailwayTrack/network marker mapping relates kilometrage to station; station is never edited to match.
- A straight line in R is not a geodesic: a projected geodesic has curvature of order x/R² (≈ 1e-9 1/m at 50 km); κ_R differs from ground curvature by the ppm scale. True azimuth differs from the route-frame direction by ψ + γ (γ up to 0.57° at 50 km); true azimuths are only for map, wizard and compass.
- The Track docs refer here for the geographic meaning of "1:1" (doc cross-reference only).
