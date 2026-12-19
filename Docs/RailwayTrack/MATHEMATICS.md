# RailwayTrack — mathematics

Status: Build 003 architecture specification (proposed). Formulas are normative for the implementation. Measured values come from the isolated reference prototype [Reference/track_reference.py](Reference/track_reference.py) (CPython 3.11.0, Windows, standard library only). They are **prototype measurements, not measurements of the future C++ implementation**.

Conventions: see [COORDINATE_SYSTEM.md](COORDINATE_SYSTEM.md). Summary: route-local X forward, Y right, Z up; heading ψ from +X towards +Y; κ = dψ/ds > 0 for right-hand curves; s is horizontal station in metres; all quantities SI, `double`.

## 1. Notation

| Symbol | Meaning | Unit |
|---|---|---|
| s | station along the alignment | m |
| u | local station within an element, `u = s − s_i`, 0 ≤ u ≤ L | m |
| L | horizontal element length | m |
| P0 = (x0, y0), ψ0 | stored element start position and heading (plan) | m, rad |
| κ0, κ1 | curvature at element start and end | 1/m |
| c = (κ1 − κ0)/L | curvature rate (sharpness) | 1/m² |
| z, g, θ | elevation, grade, pitch | m, —, rad |
| h, φ, e | cant, cant angle, cant reference width | m, rad, m |

## 2. Horizontal alignment: the linear-curvature family

Straight, circular arc and clothoid are all special cases of

```
κ(u) = κ0 + c·u                                   (c = 0: straight if κ0 = 0, arc otherwise)
ψ(u) = ψ0 + κ0·u + c·u²/2                         exact, closed form
P(u) = P0 + ∫₀ᵘ (cos ψ(t), sin ψ(t)) dt           plan position
```

Writing the plan as a complex number `p = x + i·y`:

```
p(u) = p0 + e^{iψ0} · I(u),    I(u) = ∫₀ᵘ exp(i(κ0 t + c t²/2)) dt
```

Heading and curvature are polynomials and are exact up to rounding. Only the position integral I(u) needs a numerical method. Each element is evaluated from its **own stored start pose** (D-08), so cost and error do not depend on the element's position in the chain.

Element type is stored explicitly (Straight / Arc / Clothoid) for authoring intent and validation. The evaluation method is chosen by type, never by a numerical threshold on c. A clothoid with a tiny c is still evaluated as a clothoid, which keeps results continuous in the parameters (§4.4).

## 3. Straight and circular arc (closed form)

### 3.1 Straight (κ0 = κ1 = 0)

```
P(u) = P0 + u·(cos ψ0, sin ψ0),   ψ(u) = ψ0,   κ = 0
```

### 3.2 Circular arc (κ0 = κ1 = κ ≠ 0)

The textbook form `x = (sin(ψ0+κu) − sin ψ0)/κ` cancels catastrophically for small κu. Use the **chord form** instead:

```
ψ(u) = ψ0 + κ·u
chord(u) = u · sinc(κu/2)                    sinc(x) = sin(x)/x, sinc(0) = 1
P(u) = P0 + chord(u) · (cos(ψ0 + κu/2), sin(ψ0 + κu/2))
centre M = P0 + (1/κ)·(−sin ψ0, cos ψ0)      (right of the path for κ > 0)
```

`Railway::Math::Sinc(Units::FRadians(0.5 * Kappa * U))` from RailwayCore already implements the small-argument series, so no threshold is needed and κ → 0 reduces exactly to the straight line. Derivation: the chord of an arc of radius R subtending angle Δψ has length `2R·sin(Δψ/2) = u·sinc(Δψ/2)` and points along the mean heading. Measured error vs the 50-digit reference: ≤ 2.0e-14 m for a quarter circle of R = 100 m.

## 4. Clothoid

### 4.1 Definition and use cases

A clothoid (Euler/Cornu spiral) has curvature linear in arc length. Its parameter A satisfies `A² = L/|κ1 − κ0| = 1/|c|`. For a transition from a straight to radius R, `A² = R·L`.

| Case | κ0 → κ1 | Typical name |
|---|---|---|
| Entry transition | 0 → ±1/R | straight → arc |
| Exit transition | ±1/R → 0 | arc → straight |
| Compound transition | 1/R1 → 1/R2 (same sign) | arc → arc |
| Reverse (S) transition | −1/R1 → +1/R2 | inflection inside the element |

All four are one element type. There is no separate "Eilinie"/egg-shape code path.

### 4.2 Candidate evaluation methods

| Method | Accuracy in double | Performance per evaluation | Stability | Verdict |
|---|---|---|---|---|
| A. Standard Fresnel integrals C, S after shifting to the virtual inflection point u* = −κ0/c (approximations: Boersma 1960, Heald 1985, Cephes `fresnl`) | ~1e-15 relative near the inflection point. Degrades when \|u*\| ≫ L (see §4.5) | ~1 rational/asymptotic evaluation ×2 | **Unstable for small c** (u* → ∞, cancellation of two large nearly equal values). Needs a separate arc fallback with a threshold, which makes results discontinuous in the parameters | Rejected as primary; useful as an independent test reference for κ0 = 0 |
| B. Taylor series of exp(iφ(t)) about the element start | Machine precision if the phase variation is small, otherwise term growth/cancellation | Variable term count | Needs subdivision anyway | Used **only** in the 50-digit reference prototype |
| C. Generalized Fresnel integrals with small-parameter expansions (Bertolazzi & Frego 2015) | Machine precision, robust for small c | Moderate; several special-case branches | Good, but a larger implementation and more branches to test | Documented alternative if method D ever proves insufficient |
| D. **Composite Gauss–Legendre on heading-budget pieces** | Measured ≤ 6e-16 relative (§4.6) | n = 8 sin/cos pairs per piece; at most one partial piece per query with knot cache | No divisions by c, no thresholds. The integrand is entire, so convergence is geometric (Trefethen 2008) | **Selected** |
| E. Adaptive Simpson / Romberg | Controllable, but adaptive decisions vary with input | Higher and variable | Data-dependent iteration counts complicate determinism and timing bounds | Rejected |
| F. ODE stepping (RK4 etc.) from element start | Error grows with step count | O(u/h) per query | Accumulates error | Rejected |
| G. Lookup tables of normalized spirals | Limited by table resolution plus interpolation | Fast | Memory plus interpolation error. Still needs a fallback for κ0 ≠ 0 | Rejected (no demonstrated benefit) |

### 4.3 Selected algorithm (normative)

Constants: Gauss–Legendre order **n = 8**, heading budget **Θ = 1 rad** (`K_ClothoidQuadratureOrder`, `K_ClothoidHeadingBudget`).

Build time (once per clothoid element, immutable afterwards):

```
K      = max(|κ0|, |κ1|)                        (max |κ| on the element, κ linear)
N      = max(1, ceil(K·L / Θ))                  number of pieces
h      = L / N                                   uniform piece length
knot k = 0..N:  u_k = k·h,  ψ_k = ψ(u_k),  κ_k = κ(u_k),  p̃_k = e^{−iψ0}·(p(u_k) − p0)   (element-local, unrotated)
p̃_0 = 0;  p̃_{k+1} = p̃_k + e^{i(ψ_k − ψ0)}·Q(κ_k, c, h)
also store cos ψ_k, sin ψ_k (absolute)
```

Query at local station u (0 ≤ u ≤ L):

```
k  = min(N−1, floor(u/h));  τ = u − u_k          (0 ≤ τ ≤ h)
p(u) = p0 + e^{iψ0}·p̃_k + e^{iψ_k}·Q(κ_k, c, τ)
Q(a, c, τ) = (τ/2) · Σ_{j=1..8} w_j · exp(i(a·t_j + c·t_j²/2)),   t_j = (τ/2)(ξ_j + 1)
```

ξ_j, w_j are the 8-point Gauss–Legendre nodes/weights on [−1, 1] (Abramowitz & Stegun Table 25.4; DLMF §3.5). Hard-code them as `constexpr double` literals with at least 17 significant digits and cover them with a test that Σw = 2 and polynomials up to degree 15 are integrated exactly.

The phase inside Q is always measured **relative to the knot heading**, so its magnitude is ≤ Θ + |c|h²/2 ≤ 2Θ. Absolute headings never enter `sin`/`cos` with large arguments. Start headings are normalized to (−π, π] at build time.

Sanity limit (validation, configurable): K·L ≤ 64 rad per clothoid element, so N ≤ 64 knots. Larger values indicate data errors, not track.

### 4.4 Very small curvature changes

The algorithm contains no division by c and no type switch on c, so it is continuous as c → 0. Prototype measurement (κ0 = 1/500 m⁻¹, L = 100 m, end-point distance between the clothoid with κ1 = κ0 + Δκ and the arc with κ0):

| Δκ [1/m] | measured \|clothoid − arc\| [m] | first-order prediction Δκ·L²/6 [m] |
|---|---|---|
| 1e-6 | 1.665e-03 | 1.667e-03 |
| 1e-9 | 1.665e-06 | 1.667e-06 |
| 1e-12 | 1.665e-09 | 1.667e-09 |
| 1e-15 | 1.664e-12 | 1.667e-12 |
| 0 | 0 | 0 |

The deviation scales linearly with Δκ down to rounding level, with no jump. Test T-H-9 enforces this.

### 4.5 Why Fresnel-shifting is unstable for small c (method A)

With `u* = −κ0/c`, the generalized clothoid is a piece of the standard spiral between Fresnel arguments `σ_{0,1} = (u* + {0, L})·√(|c|/π)`. For κ0 = 0.002 m⁻¹ and c = 1e-12 m⁻², u* = 2e9 m, σ ≈ 1.1e3 and the Fresnel phase πσ²/2 ≈ 2e6 rad. The plan offset is `√(π/|c|)·(C(σ1) − C(σ0))`, a difference of two values of size ~0.5 scaled by 1.8e6 m. The phase alone carries an absolute rounding error of ~ε·2e6 ≈ 4e-10 rad, multiplied by the oscillation amplitude 1/(πσ). The estimated position error is ~1e-7 m, already above our 1e-9 m budget. It grows without bound as c → 0. Method D has none of these terms.

### 4.6 Accuracy evidence (prototype)

Composite Gauss–Legendre in double vs 50-digit series reference, worst end-point error over 8 synthetic clothoids (L = 40 … 5000 m, total heading change up to 6.7 rad, including inflection and near-arc cases):

| n \ Θ [rad] | 0.25 | 0.5 | 1.0 | 2.0 |
|---|---|---|---|---|
| 4 | 7.7e-09 | 1.9e-06 | 1.9e-06 | 2.9e-05 |
| 5 | 9.8e-12 | 9.8e-09 | 9.8e-09 | 2.0e-07 |
| 6 | 1.9e-12 | 4.1e-11 | 4.1e-11 | 1.1e-09 |
| **8** | 3.8e-12 | 2.8e-12 | **2.9e-12** | 2.9e-12 |

This table comes from a simplified variant (no knot cache; pieces measured from the element start; end point only) used to choose n and Θ. The n = 8 row is at the rounding floor. Its worst case is the 5000 m element: 2.9e-12 m ≈ 5.8e-16·L.

The **normative knot algorithm** of §4.3 (`KnotClothoid` in the prototype) was then measured separately at 41 stations per element (end points, interior points and off-grid stations) for H5–H10 and three long cases (1000 m with 7 knots, 400 m inflection with 14 knots, 5000 m). Maximum error 3.7e-12 m (5000 m case), ≤ 7.4e-16·L for every case. Θ = 1 rad leaves a factor ~2 margin to the point where n = 8 stops improving. n = 6 with Θ = 0.25 rad would be equally accurate but costs up to 4× more pieces on long curves. Per-case end-point errors for the reference set H5–H10 are ≤ 5.7e-14 m (VALIDATION_AND_TESTS §3).

Analytical background: Gauss–Legendre with n nodes integrates polynomials of degree ≤ 2n−1 exactly. The error term is `(b−a)^{2n+1}(n!)^4 / ((2n+1)[(2n)!]^3) · f^{(2n)}(ξ)` (A&S 25.4.30). For an arc piece, `|f^{(2n)}| = K^{2n}` and Kh ≤ Θ = 1, giving a relative bound of 1.7e-23 for n = 8. For clothoid pieces the quadratic phase adds derivative terms. The bound is then less sharp, and the measurements above are the acceptance evidence. The C++ tests repeat them (T-H-5…T-H-10, T-H-GL).

### 4.7 Other transition curve types (extension design)

Many transition curves are defined by an analytic curvature function over a normalized parameter v = u/L ∈ [0, 1], with ΔK = κ1 − κ0:

| Type | κ(v) | ψ(u) − ψ0 |
|---|---|---|
| Clothoid | κ0 + Δκ·v | L(κ0 v + Δκ v²/2) |
| Bloss | κ0 + Δκ(3v² − 2v³) | L(κ0 v + Δκ(v³ − v⁴/2)) |
| Cosine (half-wave sinusoid) | κ0 + Δκ(1 − cos πv)/2 | L(κ0 v + Δκ(v/2 − sin(πv)/(2π))) |
| Sine (full-wave, Klein) | κ0 + Δκ(v − sin(2πv)/(2π)) | L(κ0 v + Δκ(v²/2 + (cos(2πv) − 1)/(4π²))) |

All four give closed-form ψ, so the same machinery applies: knots at heading budget Θ, Gauss–Legendre of the phase relative to the knot, closed-form κ and ψ. Adding a type requires:

1. A new `EHorizontalElementType` value plus closed-form κ(v) and ψ(v). This is a `switch`, not virtual dispatch: data stay POD and serializable.
2. A piece budget `K = max|κ|` on the element (for monotone κ(v) this is max(|κ0|, |κ1|)). Verify the quadrature order against a 50-digit reference, because the phase is no longer quadratic. Bloss and sinusoidal phases are smooth, so n = 8 is expected to suffice. **This must be measured, not assumed.**
3. A matching cant ramp shape (Bloss ramp `h = h0 + Δh(3v² − 2v³)`, sinusoidal ramp) in §7.
4. Reference tests like T-H-5…10.

Not supported as native elements: the cubic parabola (y = x³/(6RL), not arc-length parameterized) and transitions that couple the roll axis or centre-of-gravity height into plan geometry (e.g. the Viennese transition curve, "Wiener Bogen"). They can be imported by fitting, or added later with their own derivation and approval.

## 5. Horizontal derived quantities

| Quantity | Formula |
|---|---|
| Plan tangent | t_h = (cos ψ, sin ψ) |
| Plan right normal | r_h = (−sin ψ, cos ψ) |
| Curvature, rate | κ(u), dκ/ds = c (Straight/Arc/Clothoid) |
| Heading change per 3D length | dψ/dd = κ·cos θ |
| Pitch change per station / per 3D length | dθ/ds = z''/(1+g²) = κ_v·√(1+g²);  dθ/dd = κ_v |
| Plan centripetal acceleration at track speed v | a_h = v²·cos²θ·κ, directed along **Rh** (horizontal), not along the canted R |
| Grade force component | uses sin θ = g/√(1+g²), not g |
| Rail plan length rate (rail at signed plan offset y, + right) | ds_rail/ds = √((1 − κ·y)² + (dy/ds)²), with y = ±(e/2)·cos φ. For constant cant: 1 − κ·y |

`EvaluateCurvature` returns the plan curvature per metre of station (κ). The other rows are consumer formulas for Build 009 (curving, cant deficiency, rolling-radius difference). They are documented here so the geometry layer and physics use the same definitions. They are not separate queries in Build 003.

## 6. Vertical profile

### 6.1 Representation (D-04)

The authored profile is a list of PVIs (points of vertical intersection, "Neigungswechsel"):

```
PVI_k = (s_k, z_k, Lv_k),   k = 0..M,   s_0 = 0, s_M = L_alignment, s strictly increasing
Lv_0 = Lv_M = 0;  Lv_k ≥ 0 for interior points (vertical curve length, horizontal)
g_k = (z_{k+1} − z_k)/(s_{k+1} − s_k)        tangent grades
```

At build time this expands into profile elements: constant-grade segments and **parabolic** vertical curves centred on each interior PVI with Lv_k > 0, spanning `[s_k − Lv_k/2, s_k + Lv_k/2]`. Validation: adjacent curves must not overlap (`s_k + Lv_k/2 ≤ s_{k+1} − Lv_{k+1}/2`), and the first and last curves must lie inside [0, L].

### 6.2 Formulas

Constant grade on [a, b]: `z(s) = z_a + g·(s − a)`, `g' = 0`.

Parabolic vertical curve at PVI k, with `s_B = s_k − Lv/2`, `v = s − s_B`, `Δg = g_k − g_{k−1}`:

```
z(s)  = z_k − g_{k−1}·Lv/2 + g_{k−1}·v + Δg/(2·Lv)·v²
g(s)  = g_{k−1} + Δg·v/Lv
z''   = Δg/Lv                    (constant)
κ_v   = z''/(1 + g²)^{3/2}
```

Δg > 0 is a sag (Wanne), Δg < 0 a crest (Kuppe). z and g are continuous by construction (C1 profile). z'' jumps at the curve ends. Authoring by nominal radius R_v: `Lv = R_v·|Δg|`, with `z'' = ±1/R_v` exactly. `Lv_k = 0` is a grade break, allowed only if the validation policy permits `|Δg| ≤ MaxGradeBreak` (default 0, i.e. not allowed).

### 6.3 Parabolic vs circular vertical curves

| Aspect | Parabola (z quadratic in s) | Circle (constant radius in the vertical plane) |
|---|---|---|
| Height, grade | Closed form, grade linear in station | Closed form with sqrt, grade nonlinear |
| 3D length | Closed form (§6.4) | Closed form (arc length) |
| Curvature | z'' constant; true curvature varies by (1+g²)^{-3/2} | True curvature constant |
| Authoring by radius | Lv = R·\|Δg\| (nominal radius at g = 0) | Tangent length R·tan(\|Δθ\|/2) |
| Continuity bookkeeping | Simple: all in station | Curve span in s depends on the grades |

Prototype comparison (same PVI and nominal radius, maximum height difference over the curve):

| R_v [m] | g1 → g2 | parabola length [m] | circle tangent span [m] | max \|z_par − z_circ\| |
|---|---|---|---|---|
| 2000 | −0.02 → +0.02 | 80.000 | 80.0000 | 0.040 mm |
| 1000 | +0.04 → −0.04 | 80.000 | 80.0000 | 0.320 mm |
| 5000 | 0 → +0.025 | 125.000 | 124.9805 | 0.115 mm |

**Decision:** parabolic vertical curves are the canonical profile element. The differences are sub-millimetre for railway-like grades, while the parabola keeps everything linear in station. A circular vertical curve element may be added later behind the same profile-element interface if a data source specifies true circles and sub-millimetre agreement matters (open question O-06).

### 6.4 Station ↔ 3D distance

```
d(s) = ∫₀ˢ √(1 + g(σ)²) dσ
constant grade:   Δd = Δs·√(1 + g²)
parabolic curve:  Δd = [F(g(b)) − F(g(a))] / (Δg/Lv),   F(g) = (g√(1+g²) + asinh g)/2
```

The closed form for the parabola divides by `Δg/Lv` and cancels when Δg is tiny. **Normative implementation:** use 6-point Gauss–Legendre for parabolic profile elements (the integrand is smooth with |g| ≪ 1, so the error is far below rounding) and the closed form only in tests as a reference. At build, store the cumulative distance D_j at every profile element start, accumulated with Neumaier (compensated) summation.

- `StationToDistance(s)`: binary search on element starts, then `D_j + Δd(s_j, s)`. O(log M).
- `DistanceToStation(d)`: binary search on D_j, then solve `Δd(s_j, s) = d − D_j` for s with Newton, `s ← s − (Δd(s) − target)/√(1+g(s)²)`, starting at `s_j + (d − D_j)/√(1+g_j²)` and safeguarded by the element bracket (bisection fallback). Since √(1+g²) ≥ 1 and varies slowly, convergence to |Δs| ≤ 1e-12·max(1, s) takes 2–4 iterations. The iteration cap is 32; reaching it returns `NotConverged`.

Reference values: constant grade 0.025 over 100 m gives d = 100.031245118712783 m. Parabola −0.02 → +0.02 over 80 m gives 80.005333013379039 m. Profile V4 over 800 m gives 800.085325334887 m.

## 7. Cant profile

Authored as cant points `(s_j, h_j, shape_j)` with `s_0 = 0`, `s_last = L`, strictly increasing stations. The shape applies to the interval [s_j, s_{j+1}].

```
Linear ramp:  h(s) = h_j + (h_{j+1} − h_j)·v,   v = (s − s_j)/(s_{j+1} − s_j),   h' = Δh/Δs
Bloss ramp (later):  h = h_j + Δh(3v² − 2v³),   h' = Δh·6v(1 − v)/Δs
φ(s)  = asin(h(s)/e)
φ'(s) = h'(s)/√(e² − h²)
```

Cant is C0 by construction, so a cant step is impossible in the data model. The cant gradient may jump at ramp ends (linear ramps). That is permitted, and a configurable rule can limit it. Coincidence of cant ramps with horizontal transition curves is a validation rule (§8), not a structural constraint, because real track sometimes deviates.

Time rate of cant for a vehicle at speed v: `dh/dt = h'(s)·v·cos θ`. This is a consumer formula for Build 009/comfort checks.

## 8. Track frame and rails

The frame (T, Rh, U0, R, U) is defined in COORDINATE_SYSTEM §6. Short proofs:

- T·Rh = −cosθ cosψ sinψ + cosθ sinψ cosψ = 0. |T| = |Rh| = 1.
- U0 = Cross(T, Rh) is a unit vector orthogonal to both. {T, Rh, U0} is orthonormal with the cyclic relations `Cross(T,Rh)=U0, Cross(Rh,U0)=T, Cross(U0,T)=Rh`.
- R, U are a rotation of (Rh, U0) by φ within the plane orthogonal to T. Therefore `Cross(T, R) = cosφ·U0 − sinφ·Cross(T,U0) = cosφ·U0 + sinφ·Rh = U`.

Frame angular velocity per metre of station (Euler-rate composition, exact and linear in the rates). With the component cross product, every frame axis v satisfies `dv/ds = Cross(ω, v)` with

```
ω = ψ'·Z − θ'·Rh − φ'·T,      ψ' = κ,   θ' = g'/(1+g²),   φ' = h'/√(e² − h²)
```

The minus signs follow from the axis layout: θ > 0 is nose-up and φ > 0 raises the left rail. Checks: `dT/dθ = U0 = Cross(−Rh, T)`, `dT/dψ = cosθ·Rh = Cross(Z, T)`, `dR/dφ = −U = Cross(−T, R)`. Test T-F-OMEGA compares central finite differences of the basis with Cross(ω, ·). Angular velocity in time is `ω·ds/dt`.

Rail and centre points: COORDINATE_SYSTEM §7.3–7.4. Reference case F1 (VALIDATION_AND_TESTS §3.4) checks all of them numerically.

## 9. Projection of a point onto an alignment

Problem: given Q (route-local, m), find stations s where the **plan** distance between Q and the alignment is locally minimal, then report lateral and vertical offsets. Plan projection is canonical because stations are horizontal. A 3D minimization would couple elevation into station and becomes ill-conditioned on tracks stacked in plan (bridges), where the caller must decide anyway.

Per element, with plan point p(u), tangent t_h(u) and right normal r_h(u):

```
f(u)  = (p(u) − Q)·t_h(u)                stationarity condition f = 0
f'(u) = 1 + κ(u)·(p(u) − Q)·r_h(u)       f' > 0 at a minimum
```

Viewed as a function of station over the whole alignment, f(s) is continuous across element joints. Position and heading continuity are mandatory, so any jump is bounded by the policy tolerances (gap ≤ 1e-6 m, kink ≤ 1e-9 rad). f' may jump where curvature jumps. A local minimum of the plan distance is a station where f changes from negative to non-negative (an interior root with f' > 0), or an alignment end where the distance grows into the alignment. The algorithm below finds **every** such station within the distance limits exactly once.

**Step 1 — broad phase (exact pruning only).** Each element stores a conservative plan AABB:
- straight: its two endpoints;
- arc: its endpoints plus every axis-extreme point of the circle it passes (the full circle box once |κ|·L ≥ 2π);
- clothoid: the box of its knot points, inflated by the maximum sagitta per piece, K·h²/8.

The global query discards an element only if its AABB plan distance from Q exceeds `MaxPlanDistance`. Any minimum inside such an element would be farther than MaxPlanDistance and would be filtered out anyway, so this pruning never loses a valid candidate. Pruning by the "best candidate so far" is **not allowed**: every local minimum within the limits is a required result, not only the nearest (hairpins, parallel legs, multiple revolutions).

**Step 2 — interior minima per element**, on the open interval u ∈ (0, L), with δ = 1e-9 m:
- **Straight:** `u* = (Q − p0)·t_h0`, reported if inside the interval.
- **Arc:** centre M = p0 + (1/κ)·r_h(0). Let α ∈ [0, 2π) be the angle swept in the travel sense from (p0 − M) to (Q − M). The minima are at `u_n = (α + 2πn)/|κ|` for **every** integer n ≥ 0 with u_n inside the interval, i.e. one per revolution. The maxima at `(α + π + 2πn)/|κ|` are never reported. Elements with κL > 2π (spirals, helical loops) therefore give several candidates with the same plan distance; the profile separates them in `VerticalOffset` and `Distance3D`. If |Q − M| ≤ 1e-9 m, every point is equidistant and α is undefined. The element then reports one candidate per revolution at u_n = 2πn/|κ| inside the interval, flagged `Ambiguous`. For |κ|·L ≤ 1e-6 compute u* by Newton on f, starting from the straight solution, to avoid forming a far-away centre. This switches only the starting point of the iteration, not the converged result, so it does not violate the "method by type, not by magnitude" rule of §10.
  Compute the travel angle as atan2(|κ|·along, fma(−κ, lateral, 1)), where along and lateral are components of Q−p0 in the initial tangent frame. The fused operation preserves the small radial component near the centre for the actual binary curvature. The centre convention includes u=0 once via Step 3 and excludes the redundant terminal endpoint.
- **Clothoid isolation (H1).** A minimum and a maximum can occur inside one cell with equal endpoint signs. Start with four subdivisions per knot interval (heading change ≤ 0.25 rad) and split again at any interior zero of κ. Reset the tangent frame at each resulting left endpoint. Write θ for the relative heading and (x,y) for the components of p−Q in this fixed frame. Since cos θ > 0, f has the sign of g = f/cos θ = x + y tan θ.

  With x′ = cos θ and y′ = sin θ, g′ = N/cos² θ where N = cos θ + κ y and N′ = κ′ y. At a zero of N, κ cannot vanish and N′ = −κ′ cos θ/κ. For a nonconstant linear curvature this has fixed nonzero sign at all zeros in the cell. Hence there is at most one such zero. Constant curvature gives constant N. This is the isolation argument in exact arithmetic.

  Keep the increasing portion N > 0. If endpoint signs of N differ, bisect the transition up to 64 times or until the midpoint equals an endpoint. Keep the positive side. A crossing f(left) < 0 ≤ f(right) on this portion brackets a minimum. An inflection is a cell boundary, never an artificial minimum.
- **Refinement and exhaustion (M3).** For each bracket use safeguarded Newton on f, bisecting when f′ ≤ 0 or the proposal leaves the bracket. Stop on f = 0 or |Δu| ≤ 1e−10 m. At 50 iterations return NotConverged with the smallest |f| among the final proposal and both updated bracket ends, lower station on a tie. Adjacent representable values can oscillate when one ULP exceeds the step target. Preserve the status even when a root snaps to a reported boundary. Keep the tolerance unchanged.

**Step 3 — joints and alignment ends (M1).** Assign an interior minimum within δ = 1e−9 m of an element end to that boundary using its solved local station. For this purpose Step 2 must inspect the full open element, including the snap bands. The old bound δ(1+K|Q−p|) on residual magnitude does not imply a root lies in the band.

- On each side let d = +1 at a start and −1 at an end. Accept that side for a snapped minimum, a centre plateau, or increasing distance into the element. Test d f > 0 for growth. If f = 0 require f′ > 0 (a negative derivative is a maximum). If both vanish on a clothoid, test d f″ > 0 using f″ = −κ′/κ. This follows by differentiating f′ at f = 0 and κ(p−Q)·r = −1.
- At an interior joint inspect both sides when either box passes, even at a closed window edge. Require both sides to pass. Retain the specified ambiguous curvature-jump exception when f′ values have opposite signs and the negative-derivative side is stationary while the other side passes. Emit once, owned by the right element. Flag opposite derivatives or a centre plateau as Ambiguous.
- Apply the corresponding single side at the alignment start or end with AtStart or AtEnd. For a centre plateau retain the first station of each turn and omit the terminal endpoint (P4). Apply window and distance limits to the final representative.

**Step 4 — report.** Each candidate reports:

```
station s, element index/id, plan foot point, lateral offset = (Q − p(s))·r_h (signed, + right),
vertical offset = Q.z − z(s) (above the reference line P; under LowRail that is the low-rail height, not C),  3D distance,
flags: AtStart / AtEnd (alignment end), Ambiguous, Truncated
```

Candidates are filtered by `MaxPlanDistance` and optional `MaxVerticalDistance`, then sorted ascending by `Distance3D` (ties by station). If more than `MaxCandidates` remain, the nearest ones are kept and the result is flagged `Truncated`, so truncation happens only after **all** candidates have been found. Each station appears at most once. Tests assert this, and no distance-based merging is needed. Choosing among candidates is the caller's job, typically via a station hint or the vertical offset.

**Hinted query (`ProjectPointNear`):** apply Steps 2–4 only to elements overlapping [s_hint − W, s_hint + W], and to joints inside that window. The window limits are artificial and are never candidates. Alignment ends are candidates only if they lie inside the window. A minimum just outside the window is not reported; callers widen W or fall back to the global query.

## 10. Numerical stability and error accumulation

| Risk | Mitigation (normative) |
|---|---|
| Drift along long chains | Every horizontal element stores its absolute start pose. The runtime never integrates across elements. The prototype chain T-LONG-1 (600 elements, 56.25 km) builds start poses by chaining in double: max deviation from the 50-digit chain 4.3e-11 m, heading 1.8e-14 rad |
| Large absolute coordinates | Element evaluation is local (offsets from p0, phase relative to ψ0/ψ_k), then one addition to p0. At 100 km, a double ulp is 1.5e-11 m |
| Large heading values | Normalize stored ψ0 to (−π, π]. Knot phases stay ≤ 2Θ |
| Summation of lengths/distances | Element start stations and cumulative 3D distances are computed once at build with Neumaier summation |
| Cancellation | Chord/sinc form for arcs; GL for parabolic 3D length; no Fresnel shifting |
| Threshold-induced discontinuities | Method selection by element type, not by magnitude; sinc's internal series threshold is continuous to rounding |
| Floating-point environment | Value-safe floating point for TrackCore. If UBT compiles with `/fp:fast` (to be verified in 003.1 from the response file), use `#pragma float_control(precise, on, push)` in TrackCore sources, so Neumaier compensation is not optimised away. Do not rely on FMA contraction or its absence. Results are reproducible for the same binary and inputs. Cross-compiler/platform bitwise equality is **not** promised (libm `sin`/`cos` differ by ≤ 1 ulp between implementations) |

## 11. Sources

- M. Abramowitz, I. A. Stegun (eds.), *Handbook of Mathematical Functions*, NBS 1964: §7.3 (Fresnel integrals), §25.4.29–30 and Table 25.4 (Gauss–Legendre nodes, weights, error term).
- NIST Digital Library of Mathematical Functions, https://dlmf.nist.gov/ — §3.5 (Gauss quadrature), §7 (Fresnel integrals).
- L. N. Trefethen, "Is Gauss quadrature better than Clenshaw–Curtis?", *SIAM Review* 50(1), 2008 — convergence of Gauss quadrature for analytic integrands.
- E. Bertolazzi, M. Frego, "G1 fitting with clothoids", *Mathematical Methods in the Applied Sciences* 38(5), 2015 — stable generalized Fresnel integrals (method C).
- J. Boersma, "Computation of Fresnel integrals", *Mathematics of Computation* 14, 1960. M. A. Heald, "Rational approximations for the Fresnel integrals", *Mathematics of Computation* 44, 1985 — method A.
- R. L. Bishop, "There is more than one way to frame a curve", *American Mathematical Monthly* 82(3), 1975. W. Wang, B. Jüttler, D. Zheng, Y. Liu, "Computation of rotation minimizing frames", *ACM Transactions on Graphics* 27(1), 2008 — frame alternatives.
- R. P. Brent, *Algorithms for Minimization without Derivatives*, 1973 — safeguarded root bracketing.
- A. Neumaier, "Rundungsfehleranalyse einiger Verfahren zur Summation endlicher Summen", *ZAMM* 54, 1974 — compensated summation.
- D. Goldberg, "What every computer scientist should know about floating-point arithmetic", *ACM Computing Surveys* 23(1), 1991.
- Bloss transition curve: A. Bloss, 1936, as commonly cited in German railway alignment literature. The curvature polynomial above is the standard form. Verify against a primary or textbook source before use in production data (open question O-07).

Railway design standards (e.g. EN 13803 for track alignment design parameters of 1435 mm and wider gauges, EN 13848 for track geometry quality, and national narrow-gauge regulations) define **limits and measurement conventions**, not the mathematics above. No parameter values were taken from them. Any limit used later must be sourced from a licensed copy with provenance.

## Global position comparisons (003.4.1, M-4)

Retain the local integration budget T. For a global reference point set M = max(|x_ref|, |y_ref|) in metres and compare the Euclidean position error with max(T, 4 × (nextafter(M, +∞) − M)). For normal binary64 M the upward spacing is 2^(floor(log2 M) − 52). At 90,000 m this is 1.45519e−11 m and the allowance is 5.82077e−11 m. One spacing first exceeds 1e−11 m at 65,536 m.

Rounding the independent reference and adding the origin each cost up to half a spacing per component under round-to-nearest at that scale. Four spacings allow for both components and additional rounding of the computed offset. This regression allowance does not prove integration accuracy. Check local geometry separately at the origin because subtracting the origin afterwards cannot recover lost bits. Heading, curvature and validation thresholds are unchanged.
