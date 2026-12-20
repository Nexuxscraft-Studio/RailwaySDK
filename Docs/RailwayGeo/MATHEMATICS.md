# RailwayGeo — mathematics

Status: Build 005.1 specification (proposed). Reference implementation and evidence: [Reference/geo_reference.py](Reference/geo_reference.py) (stdlib only) and [Scripts/GeoProjProbe.cpp](../../Scripts/GeoProjProbe.cpp) (PROJ oracle). Test IDs GEO-M-… refer to its checks; results in [VALIDATION_AND_TESTS §3](VALIDATION_AND_TESTS.md).

Notation: φ latitude, λ longitude (radians in formulas), h ellipsoidal height, H physical height (orthometric or normal), a semi-major axis, f flattening, e² = f(2−f), n = f/(2−f), ν = a/√(1−e² sin²φ). All quantities SI. Double precision throughout.

## 1. Ellipsoids

Ellipsoids are defined by (a, 1/f) exactly as in the EPSG registry: GRS80 (a = 6378137, 1/f = 298.257222101, ETRS89), WGS 84 (a = 6378137, 1/f = 298.257223563). The difference (b differs by 0.105 mm) is negligible for this project but the code never mixes them silently: an `FEllipsoid` travels with each geographic coordinate's CRS.

## 2. Geographic ↔ ECEF

Forward (closed form):

```
X = (ν + h) cos φ cos λ,  Y = (ν + h) cos φ sin λ,  Z = (ν(1 − e²) + h) sin φ
```

Inverse: Vermeille (2004) closed form (no iteration, valid everywhere except within ~43 km of the Earth's centre). Implementation notes: use `atan2` and `hypot`; latitude from `2·atan2(Z, D + √(D² + Z²))`, which is stable at the poles.

Evidence: EPSG/IOGP GN 7-2 geocentric example reproduced to 0.36 mm (published to 1 mm) — GEO-M-ECEF-01; inverse to 1.6e-5″ and 0.07 mm — GEO-M-ECEF-02; 270-point round trip −430 m…20 km height, poles and antimeridian ≤ 2.3e-9 m — GEO-M-ECEF-03; independent iteration (double precision) ≤ 2.2e-9 m — GEO-M-ECEF-04; PROJ `cart` ≤ 1.0e-9 m — GEO-M-PROJ-ECEF.

## 3. ECEF ↔ ENU

With origin (φ0, λ0, h0) and its ECEF position C0:

```
          ⎡ −sin λ0           cos λ0          0      ⎤
R_enu  =  ⎢ −sin φ0 cos λ0   −sin φ0 sin λ0   cos φ0 ⎥ ,   [E N U]ᵀ = R_enu (C − C0),   C = C0 + R_enuᵀ [E N U]ᵀ
          ⎣  cos φ0 cos λ0    cos φ0 sin λ0   sin φ0 ⎦
```

Evidence: GN 7-2 topocentric example (origin 55° N, 5° E, 200 m) to 0.31 mm — GEO-M-ENU-01; round trip to 200 km ≤ 5.1e-10 m — GEO-M-ENU-02; PROJ `topocentric` ≤ 1.1e-9 m — GEO-M-PROJ-ENU.

ENU is used for analysis, Cesium interop and error studies, **not** as the route frame (COORDINATE_SYSTEMS §4).

## 4. Transverse Mercator

### 4.1 Algorithm

Krüger series in n to order 6 as given by Karney (2011, "Transverse Mercator with an accuracy of a few nanometers", J. Geodesy 85:475–485): conformal latitude via τ′ = τ√(1+σ²) − σ√(1+τ²), σ = sinh(e·atanh(e τ/√(1+τ²))); ξ′ = atan2(τ′, cos λ), η′ = asinh(sin λ / √(τ′² + cos²λ)); ξ = ξ′ + Σ αⱼ sin 2jξ′ cosh 2jη′, η = η′ + Σ αⱼ cos 2jξ′ sinh 2jη′; x = k0·A·η, y = k0·(A·ξ − M0) with rectifying radius A = a/(1+n)·(1 + n²/4 + n⁴/64 + n⁶/256). Inverse with βⱼ and Newton iteration for τ(τ′). Karney states errors of a few nm within 4000 km of the central meridian at order 6; RailwayGeo uses the range |λ − λ0| ≤ 10° (route TM: far less).

### 4.2 Evidence

| Check | Result |
|---|---|
| GEO-M-TM-01 EPSG method 9807 (OSGB example, Airy 1830, k0 = 0.9996013 as printed) | 2.9 mm vs values printed to 1 cm |
| GEO-M-TM-02 inverse of the same | 9.3e-5″ |
| GEO-M-TM-03 vs Snyder/Redfearn series (independent formula) ≤ 3° from CM | 0.58 mm (Snyder truncation) |
| GEO-M-TM-04 UTM forward/inverse/forward up to 4.5° from CM | 2.8e-9 m |
| GEO-M-PROJ-UTM / -ROUTETM vs PROJ 9.1.1 `utm`/`tmerc` (13 points, 4 continents, GroundAtOrigin K0, up to ~200 km from the route origin) | ≤ 2.5e-9 m (oracle printed with 10 decimals) |
| GEO-M-PROJ-EPSG vs PROJ `EPSG:4258 → EPSG:25832/25833` from proj.db (10 of 10 eligible points compared) | ≤ 2.3e-9 m |

### 4.3 Convergence and point scale

γ = γ′ + atan2(q, p), γ′ = atan(tan λ · τ′/√(1+τ′²)), p = 1 + Σ 2jαⱼ cos 2jξ′ cosh 2jη′, q = Σ 2jαⱼ sin 2jξ′ sinh 2jη′;
k = k0 · √(1−e² sin²φ) · √(1+τ²)/√(τ′² + cos²λ) · (A/a) · √(p² + q²).

Sign: γ > 0 east of the central meridian; true azimuth = grid bearing + γ. Verified against finite differences of the projection (1.4e-4″, 3.3e-9) — GEO-M-TM-05/06 — and PROJ `proj_factors` (4.8e-7″, 5.1e-11; PROJ computes factors by numerical differentiation) — GEO-M-PROJ-CONV/SCALE. Formula limitation: γ′ uses `atan(tan λ …)`, valid for |λ| < 90°, far beyond the supported 10°.

## 5. Route frame

Definition in COORDINATE_SYSTEMS §4. Distortion of the route projection versus the ENU tangent plane at the Gernrode sample origin (example coordinate from a secondary source, see SELKETALBAHN_REFERENCE), points on the ellipsoid due east:

| Distance | ENU Up of the ground point | route-frame E − ENU E | route TM scale − 1 | convergence γ |
|---|---|---|---|---|
| 1 km | −0.078 m | 0.0000 m | 0.012 ppm | 0.0114° |
| 5 km | −1.956 m | 0.0010 m | 0.307 ppm | 0.0568° |
| 10 km | −7.823 m | 0.0082 m | 1.227 ppm | 0.1136° |
| 25 km | −48.894 m | 0.1277 m | 7.670 ppm | 0.2841° |
| 50 km | −195.572 m | 1.0213 m | 30.680 ppm | 0.5681° |
| 100 km | −782.229 m | 8.1698 m | 122.720 ppm | 1.1361° |
| 200 km | −3127.960 m | 65.3396 m | 490.912 ppm | 2.2708° |

Interpretation: the route frame keeps "up" vertical everywhere and pays with a small, known scale error that grows only east-west. A 100 km east-west route with the origin at one end has 123 ppm (12 cm per km) at the far end; with the origin in the middle, 31 ppm.

Combined horizontal scale relative to ground length (VALIDATION_AND_TESTS §2): k_total = k_point(x, y; K0) / (1 + h/R_G), where k_point is the route TM point scale returned by `Factors()` and **already contains K0** (GEO-M-ROUTE-06), and R_G = √(M0·N0) is the Gaussian mean radius at the origin latitude. With `GroundAtOrigin` (K0 = 1 + h0_ell/R_G, GEO-M-ROUTE-05) the height term cancels at h0 and leaves (h − h0)/R_G (Selketalbahn station heights 204–485 m per secondary source → ±22 ppm about the mid height).

Heading transfer: a direction in R with angle θ_R = atan2(dY, dX) (clockwise from +X, the RailwayTrack ψ of a track tangent) has grid bearing β_M = ψ_route + θ_R in the route projection and true azimuth α = ψ_route + θ_R + γ_M(point). Verified against finite differences on the ellipsoid up to 75 km from the origin (0.001″, GEO-M-ROUTE-07). Only the wizard and map need true azimuths; geometry stays in R.

## 6. Unreal conversion

W = RouteToWorld.TransformPosition(100·(X, Y, Z)) [cm] with the single rigid route placement shared with RailwayTrack (COORDINATE_SYSTEMS §5); inverse by `InverseTransformPosition` and /100. Round trip 3.6e-12 m for a translation of (1e7, −2e6, 0) cm — GEO-M-UE-01. Conversion lives only in `GeoUnreal` and uses `Railway::Units::ToUnrealCentimeters` / `ToMeters` from RailwayCore (the same functions RailwayTrack uses; no RailwayGeo → RailwayTrack dependency, no second literal).

## 7. Raster sample model

A raster is (origin O_E, O_N, cell sizes Δx, Δy > 0, width w, height h, row 0 north) plus **sample-origin offset o**: sample (i, j) lies at E = O_E + (i + o)Δx, N = O_N − (j + o)Δy. Readers convert every source convention into this model explicitly (GEO-D19):

| Source | O_E, O_N | o |
|---|---|---|
| GDAL geotransform (any GeoTIFF read through GDAL) | GT0, GT3 | **always ½** — GDAL already converts PixelIsPoint tiepoints to a corner-based transform unless `GTIFF_POINT_GEO_IGNORE` is set (the setting is recorded; with it set, use the libgeotiff rule) |
| libgeotiff: ModelTiepoint (I, J) → (X, Y) + ModelPixelScale (Sx, Sy) | X − I·Sx, Y + J·Sy | ½ for `RasterPixelIsArea`, 0 for `RasterPixelIsPoint` (tiepoint refers to the pixel corner resp. centre) |
| ModelTransformationTag | as above if it has no rotation/shear terms | rotation/shear ≠ 0 ⇒ rejected (`FormatError`) |
| ESRI ASCII `xllcorner`/`yllcorner` | xllcorner, yllcorner + nrows·cellsize | ½ |
| ESRI ASCII `xllcenter`/`yllcenter` | xllcenter, yllcenter + (nrows−1)·cellsize | 0 |
| GDAL ASCII `dx`/`dy` extension | as above with Δx = dx, Δy = dy | as above |
| XYZ lists | sample positions directly; regular grid detected, row order normalized to north-up | 0 |

Bottom-up rasters (negative Δy in the file) are flipped into row 0 = north at read time; the flip is logged.

- GEO-M-RAS-01/05/06: corner/centre, ASCII and GeoTIFF backend descriptions of the same grid give identical sample positions; o = 0 applied to a GDAL transform is detected as a half-cell error.
- GEO-M-RAS-03: misreading the convention shifts the surface by half a cell (5.1 mm on a 0.37 % slope at 2 m cells). Worst case at DGM1 resolution is a steep slope, e.g. a 1:1.5 cutting side: 0.5 m × 0.67 = 0.33 m for a one-axis misread, up to 0.71 m × 0.67 ≈ 0.47 m for a diagonal misread (both axes, as in GEO-M-RAS-03). Readers log which convention they applied.

### 7.1 Bilinear interpolation and NoData

With fractional indices fi = (E − O_E)/Δx − o, fj = (O_N − N)/Δy − o, i0 = ⌊fi⌋, j0 = ⌊fj⌋, t = fi − i0, u = fj − j0:
z = (1−u)[(1−t) z00 + t z10] + u[(1−t) z01 + t z11]. The last row/column is closed (query on the far edge uses the last cell).

Rules: exact for planar terrain (GEO-M-RAS-02, 5.7e-14 m); any NoData corner → result "no value"; outside the sample hull → "no value" (no extrapolation) — GEO-M-RAS-04. Interpolation error on smooth terrain ≤ (Δx²·|f_xx| + Δy²·|f_yy|)/8. Filling NoData is an explicit processing step with its own provenance flag ([TERRAIN_GENERATION §4](TERRAIN_GENERATION.md)).

Source tiles: a per-file view returns "no value" in the outer half cell of a PixelIsArea tile, so sampling across source-tile boundaries goes through a **mosaic sampler** that gathers the four samples from whichever neighbouring tile holds them (same grid required; different grids are resampled first). GEO-M-RAS-07 verifies a query between two tile hulls against the single raster.

Higher-order interpolation (bicubic) is optional for display; height queries for authoring use bilinear by default because it never overshoots and is deterministic with few operations.

### 7.2 Resampling between grids

Source grid (projected CRS P) → target grid (route frame R): for each target sample position compute (φ, λ) with the inverse route transform, then P coordinates with PROJ (offline), then sample the source through the mosaic sampler. Up-sampling: bilinear. Down-sampling by factor ≥ 2: area-weighted mean of source cells overlapping the target cell footprint (box filter) to avoid aliasing. The footprint uses the local Jacobian of R → P: rotation by ψ + γ_M(point) − γ_P(point) and scale k_P/k_M. Both convergences change at Δλ·sin φ, so their difference is ≈ (λP − λ0)·sin φ to first order and varies mainly with latitude, by ≈ (λP − λ0)·cos φ per radian: ≈ 4e-6 rad per km north–south for UTM 32 at the Gernrode sample (λP − λ0 ≈ 2.15°). The Jacobian is still evaluated at each tile corner and interpolated bilinearly (conservative rule).

## 8. Tiling

- Tile index along an axis: k = ⌊(c − c0)/T⌋, half-open [kT, (k+1)T) — GEO-M-TILE-01 (negative coordinates floor correctly).
- Terrain tiles own the samples of their half-open interval **plus** the first sample of the next tile (shared border row/column).
- Identity is **data-level** (GEO-D24): the generator computes each border sample once and writes the same bytes into both tiles; tests compare stored bytes. Runtime queries select exactly one owning tile by half-open ownership, so no query depends on two tiles recomputing equal values (inlining, vectorization and FMA contraction could differ by 1 ulp). GEO-M-TILE-02 shows in Python that independent resampling of two tiles yields identical borders on one code path; the C++ rule does not rely on that.
- Tile grids are defined in the route frame with integer sample indices (sample position = index × Δ, exact in double for |index| < 2⁵³), never by accumulating floating offsets.

## 9. Unreal Landscape height quantization

From the UE 5.9 `ULandscapeEditorSubsystem` contract (UE-G07): stored value s = 32768 + (z_cm − Location.Z)·128/Scale.Z, s ∈ [0, 65535]; height = Location.Z + (s − 32768)·Scale.Z/128 cm. Step q = Scale.Z/128 cm; range Location.Z ± 256·Scale.Z cm.

- Rounding error ≤ q/2 (GEO-M-LS-01): Scale.Z = 100 → q = 0.78125 cm, error ≤ 3.9 mm, range ±256 m.
- Values outside the range clamp silently in the engine (GEO-M-LS-02) → the generator must choose Scale.Z/Location.Z from the tile height range plus margin and **reject** instead of clamping.
- Choice rule **per seam group** (all blocks that must join seamlessly, normally one corridor band of a route section), never per tile: Location.Z = 100·(z_min + z_max)/2 over the group, Scale.Z = smallest value with 256·Scale.Z ≥ 100·(z_max − z_min)/2 + margin, rounded up to a value with an exact binary step where practical (e.g. 25, 50, 100, 200). GEO-M-LS-03 shows identical border heights with a group choice and a 1 mm seam with per-block choices.
- Consequence: the step grows with the relief of the group. Selketalbahn-like relief (~300 m station range plus terrain) fits Scale.Z = 100 (q 0.78 cm, error ≤ 3.9 mm). A mountain railway with 1800 m relief needs Scale.Z ≥ 352 (q 2.75 cm, error ≤ 1.4 cm); such routes split seam groups at band or section boundaries with skirts/overlap (TERRAIN_GENERATION §6).
- Resolution per axis = components × sections × quads + 1, sections ∈ {1, 2}, quads ∈ {7, 15, 31, 63, 127, 255}, ≤ 8192 (GEO-M-LS-04).

## 10. Vertical transformations

h = H + N (orthometric height H, geoid undulation N), h = H_N + ζ (normal height H_N, height anomaly ζ). The geoid/quasigeoid grid is sampled bilinearly in its own grid definition (geographic, usually ETRS89). Implemented only with a synthetic grid in Build 005.1 (GEO-M-VERT-01); GCG2016 itself is not used yet ([VERTICAL_DATUMS](VERTICAL_DATUMS.md)). Unknown vertical CRS raises an error (GEO-M-VERT-02).

## 11. Web Mercator (display)

x = R·λ, y = R·ln tan(π/4 + φ/2), R = 6378137 m (spherical formulas on ellipsoidal coordinates, EPSG:3857). Nominal spherical scale 1/cos φ = 1.6145 at 51.73° N; the ratio of Web Mercator east-west distance to the true ellipsoidal parallel length computed in GEO-M-MAP-01 is 1.6112 (a/(N·cos φ)). Allowed for map tiles and screen positions only (GEO-D16).

## 12. Numerical policy

- double everywhere in GeoCore; float32 only for render vertex data relative to a chunk origin (already the RailwayRendering pattern). float32 spacing: 0.98e-3 cm at 1e4 cm, 0.0625 cm at 1e6 cm, 1 cm at 1e7 cm (GEO-M-FP-01).
- `FPSemantics = Precise` in Build.cs, as for RailwayTrack and RailwayRendering, so Shipping keeps the same operation order.
- Transcendental functions differ between libms; bitwise identity across platforms is **not** promised. Reproducibility target: identical results on one platform/compiler build (GEO-D20). Cross-platform tolerances per quantity (double resolution near 6.4e6 m is ≈ 9.3e-10 m, so tighter targets are not meaningful): ECEF and geographic ≤ 1e-7 m; route-frame XY within 200 km ≤ 1e-8 m. NOT RUN until a second compiler/platform build exists.
- Determinism hash of the Python reference: `96e38600557e9866` (CPython 3.11.0, Windows x64; interpreter- and libm-specific, used only to detect accidental changes).

## 13. References

- Karney, C. F. F. (2011): Transverse Mercator with an accuracy of a few nanometers. *Journal of Geodesy* 85(8), 475–485, doi:10.1007/s00190-011-0445-3 — Krüger series (§4).
- Vermeille, H. (2004): Computing geodetic coordinates from geocentric coordinates. *Journal of Geodesy* 78, 94–95, doi:10.1007/s00190-004-0375-4 — closed-form inverse (§2).
- IOGP Publication 373-7-2, *Geomatics Guidance Note 7, part 2: Coordinate Conversions and Transformations including Formulas* — worked examples for methods 9602, 9837 and 9807 used by GEO-M-ECEF-01/02, ENU-01, TM-01/02. The revision used is not recorded in 005.1; 005.3 records it with the ported reference values.
- Snyder, J. P. (1987): *Map Projections — A Working Manual*. USGS Professional Paper 1395 — independent TM series (GEO-M-TM-03).
- OGC 07-147r2, *OGC KML 2.2* — altitude reference (VERTICAL_DATUMS §5, GEO_DATA_IMPORT).
- IETF RFC 7946 (2016), *The GeoJSON Format* — ellipsoidal z.
- GCG2016 quasigeoid (BKG; accuracy, licence and links: [VERTICAL_DATUMS](VERTICAL_DATUMS.md), [SELKETALBAHN_REFERENCE §2](SELKETALBAHN_REFERENCE.md)); EPSG:9925 accuracy from proj.db (UE-G04).
- ETRS89/ITRF drift (COORDINATE_SYSTEMS §7): order-of-magnitude statement; source citation pending (005.3).
