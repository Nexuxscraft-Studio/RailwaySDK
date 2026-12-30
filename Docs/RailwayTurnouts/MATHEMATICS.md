# RailwayTurnouts — mathematics

Status: specification of Build 007.1; sections 1 to 6 and 8 to 11 are implemented as TurnoutCore by 007.2, with the additions listed in [BUILD007_02_IMPLEMENTATION](BUILD007_02_IMPLEMENTATION.md). Section 7 is not implemented. B, P, O as in [ARCHITECTURE](ARCHITECTURE.md); its frame, hand and names are used here. Signs follow [COORDINATE_SYSTEM](../RailwayTrack/COORDINATE_SYSTEM.md). Reference values come from [Reference/turnout_reference.py](Reference/turnout_reference.py).

All numbers in this document are **synthetic**. None is a dimension of a real turnout, rail or wheelset.

## 1. Inputs and derived values

### 1.1 Notation

All formulas are written for the right turnout, σ = +1. The left turnout is the mirror image: `y, ψ, κ, h, φ` change sign and the left and right rails change roles. Stations, lengths and gaps stay equal.

| Symbol | Field ([DATA_DEFINITIONS](DATA_DEFINITIONS.md)) | Meaning | Unit |
|---|---|---|---|
| G | `GaugeMeters` | gauge | m |
| L0 | `LeadLengthMeters` | `Toe` to the start of the arc, ≥ 0 | m |
| R | `RadiusMeters` | radius of the centre line of the diverging path | m |
| α | `AngleRadians` | turnout angle: heading at the end of the arc | rad |
| L_T | `ThroughLengthMeters` | `Toe` to `Through` | m |
| T | `DivergingLegMeters` | straight behind the arc, ≥ 0 | m |
| W | `HeadWidthMeters` | width of the rail head | m |
| t | `TipThicknessMeters` | lateral offset of the blade's gauge face at the tip | m |
| L_b | `BladeLengthMeters` | tip to heel, as a difference of stations on the blade's own path | m |
| D | `ThrowMeters` | opening at the tip | m |
| f_w, f_c | `FrogFlangewayMeters`, `CheckFlangewayMeters` | flangeways at the frog and at the check rail | m |
| b | `FrogBluntWidthMeters` | width of the real frog point | m |
| g, e | from the track | grade of the through path, cant reference width | —, m |

`R_o = R + G/2` and `R_i = R − G/2` are the radii of the outer and inner rail of the diverging arc. All widths are measured at the measuring depth of the gauge.

### 1.2 Which values are independent (P)

| Group | Independent | Derived |
|---|---|---|
| paths | G, L0, R, α, L_T, T, σ | ports, x_W, frog, θ_F, straight or curved frog |
| blades | t, W, L_b, D, form of movement | station of the tip, full head, heel offset, flangeway behind the open blade |
| frog | f_w, f_c, b, lengths of wing and check rails | throat, unguided gap, check gauge |

Any further path value over-determines the turnout. These relations must **not** be entered twice:

| Extra value | Fixed by |
|---|---|
| ratio 1:n | α |
| tangent length `R·tan(α/2)` | R, α |
| length of the arc `R·α` | R, α |
| position of the frog | G, L0, R, α |
| length of the branch behind x_W, `R·tan(α/2) + T` | R, α, T |

An editor may accept another set, for example the position of the frog instead of L0, and solve it once. Only the independent set is stored.

**Schema 1** has `LengthMeters`, `RadiusMeters`, `AngleRadians`. R and α are independent. The meaning of the length is not written down. If it is the length of the arc or its projection `R·sin α`, the three values are over-determined. If it is the full length, L0 and T are missing. The gauge is missing in every case, so there is no frog. Nothing can be converted without the user.

### 1.3 Ratio 1:n

```
tan α = 1/n        α = atan(1/n)                 (P: the only meaning in the SDK)
```

Another convention measures along and across the centre line of the frog: `α = 2·atan(1/(2n))` [S1]. The two differ by about `1/(4n³)` rad. Some sources give the ratio of the frog and not of the end of the turnout [S2]; for a curved frog these are different angles (§3.2). The stored value is always α in radians; see MAT-O1.

## 2. Ports and theoretical points

```
arc end      E  = (L0 + R sin α,  R (1 − cos α)),   heading α
tangent pt.  W  = (x_W, 0),       x_W = L0 + R tan(α/2)
Toe             = (0, 0),         heading 0
Through         = (L_T, 0),       heading 0
Diverging       = E + T (cos α, sin α),   heading α
```

Port headings point in facing direction. At `Toe` the neighbouring track must match heading 0 of the frame. The tangents of both legs meet in W, because the tangent length of an arc is `R tan(α/2)`.

Lengths are plan lengths, as every station in RailwayTrack. A real turnout laid in a slope is measured in its inclined plane. The difference is `√(1+g²) − 1 ≈ g²/2` of a length: 16 mm in 20 m at g = 0.04. See MAT-O4.

## 3. Frog

### 3.1 Theoretical point

The frog lies where the gauge face of the right rail of `Through` (`y = G/2`) meets the gauge face of the left rail of `Diverging`. On the arc this left rail is a circle of radius R_o around `(L0, R)`.

**Curved frog**, the arc continues through the frog:

```
R − R_o cos θ_F = G/2      →   cos θ_F = (R − G/2)/(R + G/2)
x_F = L0 + R_o sin θ_F     =   L0 + √(R_o² − R_i²) = L0 + √(2 R G)        exact
tan(θ_F/2) = √(G/(2R)),    station on Diverging  s_F = L0 + R θ_F
```

**Straight frog**, the arc ends before it. Both gauge faces are straight there and lie G/2 beside two lines through W:

```
x_F = x_W + (G/2) cot(α/2),   θ_F = α
distance of the frog behind the end of the arc:   (G/2) cot(α/2) − R tan(α/2)
```

This distance is ≥ 0 exactly if `tan²(α/2) ≤ G/(2R)`. With the limit angle `θ_L = 2·atan √(G/(2R))`:

```
α ≤ θ_L : straight frog          α > θ_L : curved frog, θ_F = θ_L
```

Both cases give the same point at `α = θ_L`. The code needs no switch in the general algorithm (§4); the closed formulas are test references.

### 3.2 Frog angle and turnout angle

θ_F is the angle between the two gauge faces in F. It equals α only for a straight frog; otherwise `θ_F < α`. The ratio of the frog is `1 : cot θ_F`. For a symmetrical turnout with radius R on both sides the frog lies on the axis:

```
cos ψ_F = R/R_o,   x_F = L0 + √(R G + G²/4),   θ_F = 2 ψ_F
```

### 3.3 Real point, throat, gap

The real point starts where the frog is b wide. The width is measured between two points of the gauge faces that have the same distance r from F.

```
straight:   b = 2 r_b sin(θ_F/2)                                →  r_b = b / (2 sin(θ_F/2))
curved:     b = 2 r_b sin( (θ_F + asin(r_b/(2 R_o))) / 2 )      →  numeric, monotone in r_b
```

The curved formula needs the arc up to the real point: `α − θ_F ≥ 2 asin(r_b/(2 R_o))`. Just above θ_L the arc ends between F and the real point, and the formula is wrong (0.18 mm in SYN-T7). The code therefore always solves the condition for b numerically on the real path; both formulas are test references.

A closure rail becomes a wing rail where it would come closer than f_w to the other rail of the frog. These knees are offset intersections like F itself:

| Knee | Intersection of | Straight frog: distance before F | Curved frog |
|---|---|---|---|
| K_T, end of the guiding right rail of `Through` | `y = G/2` and the left diverging rail moved inwards by f_w | f_w / sin θ_F | `cos θ = R_i/(R_o − f_w)`, `x = L0 + (R_o − f_w) sin θ` |
| K_D, end of the guiding left rail of `Diverging` | the left diverging rail and `y = G/2 − f_w` | f_w / sin θ_F | `cos θ = (R_i + f_w)/R_o`, `x = L0 + R_o sin θ` |

The formulas of the last column hold while θ ≤ α, also for a straight frog. The **throat** is the narrowest place, at the knees. The rail on the frog side gives no guidance between knee and real point. On the straight path:

```
gap_T = x_F + r_b − x(K_T)      straight frog:  f_w / sin θ_F + b / (2 sin(θ_F/2))  ≈  (f_w + b)/θ_F
```

On a curved path it is the difference of the stations of the two points. Wing rails run parallel to the frog with f_w, then flare. The lengths of the parallel part and the flares are data.

### 3.4 Check rails

The check rail lies beside the other running rail of the same path. Its working face has the distance f_c from the gauge face of that rail.

```
check gauge            C = G − f_c             frog face to working face of the check rail
guard face width       S = G − f_c − f_w       working face of the wing rail to working face of the check rail
```

The European terms for C and S are fixed nose protection and free wheel passage at the crossing nose [S3, S4]. For a wheelset with back-to-back distance A and flange thickness d_f, both **given by the user** with their tolerances and measured at the same depth:

```
flange does not hit the point:   A_max + d_f,max ≤ C        (back of one wheel on the check rail)
wheelset does not jam:           A_min ≥ S
flange fits:                     d_f,max < f_w,  d_f,max < f_c,  flange height < depth of the flangeway
```

The inequalities follow from the geometry of a rigid axle at right angles to the track. Yaw in curves needs more room; that belongs to 011. Without wheelset data they are **not checked**, and the report says so.

The parallel part of the check rail must cover the gap. Its stations on the path must enclose `[s(K), s(real point)]`. How much more is needed is data (`CheckRail…` lengths), not a constant.

## 4. General intersection of two rails

Everything above is a special case of: *find all points where offset a of path A meets offset b of path B.* This makes other types possible without new geometry.

### 4.1 Algorithm (P)

```
q(s)    = P_B(s) + b r_B(s)                         point on the rail of B
φ(s)    = LateralOffset_A(q(s)) − a                 projection of RailwayTrack
φ'(s)   = (1 − κ_B b) sin(ψ_B(s) − ψ_A(s_A(s)))
```

1. Take pairs of rails of different paths. Split B at its element joints, and further so that the heading changes by at most 0.25 rad in a cell. Cells whose boxes are farther apart than |a| + |b| are skipped.
2. Split a cell where the relative heading passes zero. φ is then strictly monotone in each part.
3. A change of sign of φ brackets exactly one root. Solve by bisection or safeguarded Newton until the interval cannot become smaller in `double`. This needs the closed projection for straights and arcs; the iterative projection of RailwayTrack ends at 1e-10 m and is only sufficient for later clothoids. Limit 200 steps, then `NotConverged`.
4. Check: `|P_A + a r_A − q| ≤ 1e-9 m`. Remove a root that was found twice at a joint (distance ≤ 1e-6 m).
5. **Too short legs:** for the frog of a simple turnout the last element of both paths is extended straight for the search only. A root behind the real end gives `ThroughEndsBeforeFrog` or `DivergingEndsBeforeFrog` by comparing stations; no root at all gives `NoCrossing`.
6. Return all roots sorted by station, each with both stations, both headings and the angle `θ = ψ_B − ψ_A`.

The calculation runs in the turnout frame, near the origin, so large route coordinates do not enter.

### 4.2 Existence and uniqueness

- The offset curves must be regular: `1 − κ a > 0` and `1 − κ b > 0`. For a rail this means R > G/2.
- If `0 < θ < π` on an interval, φ is monotone and there is **at most one** crossing. It exists exactly if φ has different signs at the ends.
- A simple turnout has θ = 0 only up to L0 and then `0 < θ ≤ α < π/2`. So there is one frog, provided both legs are long enough.
- With a reverse curve several roots are possible (SYN-M1). In a simple turnout the first is the frog; a second one inside the same turnout is an error (`FrogNotUnique`).
- φ ≡ 0 over an interval is a common rail, not a crossing. This is the region before the blades. Rails that only touch have no sign change and are refused. A rail that has shrunk to nearly a point beside the centre of an arc is no common rail; with 1 − κ·offset below 1e-6 it is refused as irregular.

**Conditioning.** A lateral error δ moves the point by `δ / sin θ` along the rail: factor 8.35 for SYN-T1. A crossing with `sin θ < 1e-3` is refused as `CrossingTooFlat`; this is a numerical limit (P), not a railway rule.

### 4.3 Meaning of the crossings

| Rails | Result |
|---|---|
| right of one path with left of the other | acute angle between the running edges: common frog |
| right with right, left with left | obtuse frog; in turnouts these rails only separate at the blades |

A diamond of two straights has all four, at `±(G/2)/sin(θ/2)` along the bisector (common) and `±(G/2)/cos(θ/2)` across it (obtuse). A three-way turnout is three pairs of paths. A curved turnout uses the same call with two arcs.

## 5. Blades

### 5.1 Rails and blades

| | Runs along | Used by |
|---|---|---|
| left stock rail | left rail of `Through` | both |
| right stock rail | right rail of `Diverging` | both |
| left blade | left rail of `Diverging`, closed against the left stock rail | `Diverging` |
| right blade | right rail of `Through`, closed against the right stock rail | `Through` |

This is the right turnout. The first model is the **tangential** blade: its gauge face is the rail of the path itself. Blades that cut the stock rail at an angle are not modelled; `BladeForm` can be added later.

### 5.2 Closed position

d is the distance of the blade's gauge face from the gauge face of the stock rail, found by projection onto the stock rail. With `u = s − L0` on the arc:

```
left blade    d_D(u) = R_o (1 − cos(u/R))        ≈ u²/(2R)·(R_o/R)
right blade   d_T(u) = √(u² + R_i²) − R_i        ≈ u²/(2 R_i)
```

Behind the end of the arc the general projection is used. d is the width that is left for the blade: `w(s) = min(d(s), W)`. The rest is taken by planing the blade; the shape below the head is a matter of rendering.

| Point | Condition | Left blade | Right blade |
|---|---|---|---|
| tip | d = t | `cos(u/R) = 1 − t/R_o`; `x = L0 + √(2 R_o t − t²)` | same x as the left tip; its offset is derived: `√(x_u² + R_i²) − R_i`, `x_u = x − L0` |
| full head | d = W | `cos(u/R) = 1 − W/R_o` | `u = √(2 R_i W + W²)` |
| heel | tip + L_b | on its own path | on its own path |

For t = 0 the tip is at L0 and infinitely thin: allowed for the geometry, refused for a mesh. **The tip does not lie at the start of the arc**, but `√(2 R_o t)` behind it. A wheel meets the lateral step t there. If the tip is hidden in a recess of the stock rail, t is the step that remains visible.

### 5.3 Position and movement

p ∈ [0, 1] is the normalised position: **p = 0 is set for `Through`, p = 1 for `Diverging`**. Which one is the normal position is data. Both blades are coupled and move in the same direction:

```
opening of the left blade   δ_D = D (1 − p) S(q)
opening of the right blade  δ_T = D p S(q)            q = (s_heel − s)/L_b,  S(0) = 0, S(1) = 1
```

The offset is applied at right angles to the closed blade. The form S(q) is one of:

| Model | S(q) | Assumption |
|---|---|---|
| rotation about the heel | `q` | hinged heel, rigid blade |
| clamped beam | `q² (3 − q)/2` | clamped at the heel, one force at the tip, constant stiffness, small deflection [S5] |
| bending zone of length λ L_b | `q²/(2λ(1 − λ/2))` for q ≤ λ, then `(q − λ/2)/(1 − λ/2)` | constant curvature in a weak zone at the heel, rigid in front of it |

λ → 0 gives the rotation. `HeelLengthMeters = λ L_b`. The beam formula comes from `y = F x²(3L − x)/(6EI)`, divided by the value at the tip. A real blade has a changing section and often several drive points. S is a **kinematic form**, not a stress calculation.

The exact rotation angle for an opening D is `β = 2 asin(D/(2 r))`. r is the distance from the pivot to the tip, measured at the gauge face. For a straight blade with a hinged heel r = L_b. *Corrected in 007.2:* L_b is a length along the path; the gauge face of the curved blade of SYN-T1 is longer (radius R_o instead of R), so `2 asin(D/(2 L_b))` opened its tip by 0.48 mm too much. Moving points sideways instead of rotating them ignores a change of length of `D²/(2 L_b)` for the rotation and `3D²/(5 L_b)` for the beam: 1.0 mm and 1.2 mm for SYN-T1. A mesh that is rotated has no such error.

Two separate drives (one blade moves first) need two functions p_D(p) and p_T(p). The formulas do not change. The first implementation uses `p_D = p_T = p` (P).

### 5.4 Flangeway behind the open blade

The free width between the stock rail and the back of the blade is

```
o(s) = d(s) + δ(s) − w(s) = δ(s) + max(0, d(s) − W)
```

- At the tip o = D.
- Up to the full head the planed blade fills d. Only δ is left, and it falls towards the heel.
- Behind the full head d − W grows.

So the minimum is **not at the tip**. It is at the full head, or behind it where `δ'(s) + d'(s) = 0`, or at the heel. For the rotation the inner point is `u ≈ R D/L_b`, valid only if it lies between full head and heel. The implementation compares full head, inner point and heel.

For SYN-T1 with D = 0.100 the smallest width is 0.0463 (rotation), 0.0369 (bending zone 0.3) and 0.0272 (clamped beam). The choice of the model matters as much as the throw.

Condition for a wheelset on the closed blade, whose other wheel passes the open one:

```
min o(s) > G − A_min − d_f,min          equivalent:  G − min o < A_min + d_f,min
```

`G − o` is measured from the gauge face of the closed blade to the back of the open one. Without wheelset data only `min o ≥ BladeFlangewayMeters` is checked.

### 5.5 Lowered tops

Blade tip and frog point may lie below the running plane. With depth h and length l from the definition, and u = distance behind the tip or behind the real point:

```
z_top(u) = −h (1 − u/l)   for 0 ≤ u < l,   else 0
```

h = 0 or l = 0 means not lowered. The straight line is an assumption (P); a drawing with another form needs a further value. The check rail lies `CheckRailRaiseMeters` above the running plane, constant along its length. Both are functions of the layout, so rendering and physics read the same values.

## 6. Continuity

| Place | Position, heading | Curvature | Reaction |
|---|---|---|---|
| ports to neighbours | G1 within the tolerances of §10 | step allowed | `FFit::IsContinuous`, `HasCurvatureStep` |
| L0, start of the arc | G1, exact by construction | step 1/R | normal for a simple turnout; `CurvatureJump` information |
| end of the arc | G1 | step 1/R | as above |
| inside a path | G1 required, else error | — | `PositionGap`, `HeadingKink` of RailwayTrack |

RailwayTrack accepts curvature steps and lists them in `GetCurvatureJumps`. `bRequireCurvatureContinuity` must stay off for these paths. The step of the lateral acceleration at speed v is

```
Δa = v² cos²(pitch) · Δκ,     Δκ = 1/R
```

There is no limit here. Limits belong to the rules (008).

## 7. Other forms of the diverging path

The mathematics of §4 and §5 needs only: starts tangentially to `Through`, `0 < ψ_D − ψ_T < π/2` behind L0. Compound curves and clothoids fit. The closed formulas do not; the general algorithm is used. The first implementation accepts straights and arcs (ARCHITECTURE §7).

## 8. Heights and cross slope

### 8.1 The common plane

In front of the frog the two tracks share sleepers and rails. Their running surfaces must lie in **one plane**. A through path with constant grade g and without cant gives

```
z = z0 + g x
```

The diverging path has heading ψ in this plane. Let `T, Rh, U0` be the axes of COORDINATE_SYSTEM §6 and `n = (−g, 0, 1)/√(1+g²)` the normal of the plane. `n·T = 0` gives the grade, `n·Rh = sin φ` the cant angle:

```
grade          g_D(ψ) = g cos ψ
cant angle     sin φ_D = g sin ψ / √(1 + g²)
cant           h_D(ψ) = e g sin ψ / √(1 + g²)
height         z_D(s) = z0 + g x_D(s)
```

This is exact. With it both running surface points `C ∓ (e/2) R` lie in the plane; the script finds ≤ 1e-14 m.

**Sign.** On the branch of a right turnout, a step at right angles to the right has the component `−sin ψ` along X. On a rising grade it leads downhill, so the right rail is lower and the left rail is raised. h is positive, as defined. The table shows all cases, with g seen from `Toe`:

| | g > 0 | g < 0 |
|---|---|---|
| right, κ > 0 | h > 0, helps in the curve | h < 0, adverse |
| left, κ < 0 | h < 0, helps in the curve | h > 0, adverse |

For g < 0 RailwayTrack reports the warning `CantSignMismatch`. Here it is expected and must be shown as an information of the turnout.

**Simpler forms are not good enough.** The tables of §11.4 give the values for SYN-T5 (g = 0.04): keeping the constant grade g on the branch is 3.5 mm too high at the port; leaving out the cant moves each rail 2.5 mm out of the plane.

**A flat plan calculation is allowed.** The gauge lies in the plane, so the offset in plan is `(G/2) cos φ` and not G/2. The difference is ≤ `G g² sin²α / 4`, that is 6e-6 m for SYN-T5. The layout is calculated in plan with G/2 (P); points in space are taken from the track frame of each path, as RailwayTrack does. So the rails meet the neighbouring track exactly.

### 8.2 Storing it in RailwayTrack

RailwayTrack stores parabolic heights over station and linear cant. On straights the values above are linear and exact. On an arc `z_D = z0 + g (L0 + R sin((s − L0)/R))` is no parabola. Proposed representation (P):

Divide each arc into N equal **spans** of length w. In every span use **two parabolas of nearly length w/2** that match height and grade at both ends. The points of vertical intersection have closed form:

```
span [p, q],  w = q − p
PVI 1:  station p + w/4,   height z_D(p) + g_D(p) w/4,   curve length w/2 − 2 mm
PVI 2:  station q − w/4,   height z_D(q) − g_D(q) w/4,   curve length w/2 − 2 mm
```

Why it works: the tangents of the first and last parabola pass through these points, and the grade line between them is the common grade in the middle, `2Δz/w − (g_p + g_q)/2`. Consequences:

- Height and grade are **exact at every span end**, also at the port. Errors do not add up.
- Grade has no break. `MaxGradeBreak` stays 0.
- Straights need no point. The whole path has 2 + 2N profile points.
- Each curve is **2 mm shorter than w/2**, so it ends 1 mm before the span ends, where cant points and element borders lie. The SDK needs this: stations must be exactly equal or at least 0.9 mm apart, otherwise a mesh fails ([TRACK_EDITING_MATHEMATICS](../RailwayEditor/TRACK_EDITING_MATHEMATICS.md), [TRACK_PLACEMENT_MATHEMATICS §4](../RailwayEditor/TRACK_PLACEMENT_MATHEMATICS.md)). A gap of one nanometre would satisfy the builder but not the mesh; curves that touch exactly were refused by the builder in the trial below. Heights and grades at the span ends stay exact. The largest error inside grows by `ΔG · 0.002/8`, 1e-8 m for SYN-T5, where ΔG is the change of grade in one curve.

**Tried with the real builder** (2026-12-29, throwaway program outside the repository, TrackCore sources of `dbbc5d7`, MSVC, `/fp:precise`): `FTrackAlignmentBuilder` accepts the stored form of SYN-T5: right with g = 0.04 for N = 1, 2, 5, 8 at route coordinates of 12 km, and left with g = −0.04 for N = 5. Largest errors for N = 5: 1.82e-7 m in height and 3.31e-7 m at the running surfaces, the values of §11.4. For g < 0 it reports only `CantSignMismatch`. A mesh was not built.

Cant points stand at `Toe`, at all span ends and at the port, with the exact h_D. Between them it is linear.

### 8.3 Error and number of spans

With arc angle α and N spans, `|z'''| ≤ |g|/R²`:

| Error | Formula | Kind |
|---|---|---|
| height, guaranteed | `ε_z ≤ \|g\| R α³ / (96 N³)` | bound; the constant is the integral of the Peano kernel at the middle of the span, its maximum over the span was found numerically. The 2 mm of §8.2 add `ΔG · 0.002/8` |
| height, expected | `ε_z ≈ \|g\| R α³ / (324 N³)` | leading term, at w/3 from either end |
| grade | `≈ \|g\| α² / (24 N²)` | leading term, in the middle |
| cant | `ε_h ≤ e \|g\| sin α · α² / (8 N²)` | bound of linear interpolation |

```
N = max( 1, ceil(α (|g| R / (96 ε))^(1/3)), ceil(α √(e |g| sin α / (8 ε))) )
```

A span must be at least 24 mm long, because a vertical curve needs 10 mm (`K_ShortestVerticalCurve`). With ε = 1e-6 m SYN-T5 needs N = 5, 12 profile points. For g = 0 both paths are level with two points.

### 8.4 At port Diverging

```
z = z0 + g x_port,    grade = g cos α,    cant = e g sin α / √(1+g²)       (constant on the last straight)
```

The branch starts with exactly these values. The user may then change the grade with a vertical curve and remove the cant with a ramp. Both must begin **behind** the port, better behind the last sleeper that carries both tracks. If the last sleepers reach beyond the ports, the ramp starts later; the length of the ramp is a rule of the user. A track in opposite direction sees −grade and −cant (`Reverse` in `EditCore`).

**Reference width.** The physical value is φ. The stored value is `h = e sin φ`, so turnout and neighbour must have the same e.

**Pivot.** The formulas describe the track centre. With `LowRail` the profile would mean the low rail, `(e/2) |sin φ| cos θ` lower: 2.5 mm at the port of SYN-T5. A comparison of ports with different pivots would accept a wrong height. First version: both paths use `Centerline`, and a neighbour with cant ≠ 0 and another pivot is refused (P, MAT-O5).

### 8.5 Cant or vertical curves in the through path

| Through path | Shared surface | Result |
|---|---|---|
| straight, constant grade, constant cant h0 | plane `z = z0 + g x + c y`, `c = −h0 √(1+g²)/√(e² − h0²)` | still exact: grade `g cos ψ + c sin ψ`, `sin φ = (g sin ψ − c cos ψ)/√(1+g²+c²)`. Possible extension |
| straight with a vertical curve | cylinder `z = f(x)` | no plane; the wheels' cross-sections of both tracks touch it only approximately; frog and blades need curved parts |
| curve with cant, or a cant ramp | twisted surface | grade and cant of the branch depend on both; in an outside curve the branch gets adverse cant |

The first implementation refuses all three (ARCHITECTURE §7). The reasons are the missing closed representation, parts made in one plane, and missing test references, not a law of nature.

## 9. Validity

"Rule" means: limit supplied by the definition or by rules of the user. Without it the check is not made and not reported as passed.

| Code | Condition | Level |
|---|---|---|
| `NonFinite` | a value is not finite | error |
| `GaugeInvalid` | G ≤ 0 | error |
| `RadiusInvalid` | R ≤ G/2, or R < 1 m (limit of RailwayTrack) | error |
| `AngleInvalid` | not 0 < α < π/2 | error |
| `LegNegative` | L0 < 0 or T < 0 | error |
| `ElementTooShort` | an element with 0 < length < 1e-3 m (`K_ShortestElement`) | error |
| `RatioConflict` | angle and ratio are both entered and differ by more than 1e-9 rad. Only for input in the editor; the ratio is not stored | error |
| `ThroughEndsBeforeFrog` | L_T ≤ x_F + r_b | error |
| `DivergingEndsBeforeFrog` | L0 + Rα + T ≤ s_F + r_b | error |
| `NoCrossing` | the frog rails do not cross, also with extended legs | error |
| `FrogBluntInvalid` | b ≤ 0 | error |
| `FrogNotUnique` | more than one crossing of the frog rails | error |
| `CrossingTooFlat` | sin θ < 1e-3 | error |
| `FlangewayInvalid` | f_w ≤ 0, f_c ≤ 0 or f_w + f_c ≥ G | error |
| `BladeTipInvalid` | not 0 ≤ t < W; t = 0 also for a mesh | error |
| `BladeTooShort` | the heel lies before the full head, d(heel) < W | error |
| `RailFeetAtPort` | at a rear port the feet of the two inner rails still overlap; needs the rail profile | error for showing |
| `BladeReachesFrog` | the heel lies at or behind the throat | error |
| `ThrowInvalid` | D ≤ 0 | error |
| `HeelZoneInvalid` | flexible heel and not 0 < `HeelLengthMeters` ≤ L_b | error |
| `DropInvalid` | h < 0, l < 0, or l longer than the blade or the frog | error |
| `ElementNotSupported` | the diverging path contains a clothoid, or turns back beside the blades (§7); limit of the first implementation | error |
| `ThroughNotStraight`, `ThroughCanted`, `ThroughVerticalCurve` | limits of the first implementation | error |
| `PlaneMismatch` | stored heights or cant leave the common plane by more than ε of §8.3 | error |
| `PivotUnsupported` | a pivot other than `Centerline` | error |
| `BladeGapSmall` | min o(s) < `BladeFlangewayMeters` | warning, rule |
| `CheckRailTooShort` | the parallel part does not cover the gap | warning |
| `NoseUnprotected` | A_max + d_f,max > C | warning, wheelset |
| `FlangeDoesNotFit` | d_f,max ≥ f_w or ≥ f_c, or flange height ≥ depth of the flangeway | warning, wheelset |
| `WheelsetJams` | A_min < S | warning, wheelset |
| `OpenBladeTouched` | min o ≤ G − A_min − d_f,min | warning, wheelset |
| `RadiusBelowRule`, `GradeAboveRule`, `CantAboveRule` | as in RailwayTrack | warning, rule |
| `AdverseCrossSlope` | g < 0 with α > 0 (§8.1) | information |
| `WheelsetNotGiven` | wheelset checks not made | not checked |
| `NotConverged` (007.2) | the search did not end within its limit of steps | error |
| `PathsInvalid` (007.2) | stored paths cannot be built or do not belong together | error |
| `GuardRailInvalid` (007.2) | length or flare of a check or wing rail negative, or outside its path | error |
| `WheelsetInvalid` (007.2) | contradictory wheelset values; the checks are not made | not checked |
| `CheckNotMade` (007.2) | an optional value is missing; the field names it | not checked |

The three `…Rule` codes are reported by the builder of RailwayTrack for the stored paths, not by the turnout (007.2).

Order of checks: scalars, paths, frog, blades, clearances, heights. A later group runs only if the earlier one has no errors. There are no built-in limits for radius, angle, grade or speed.

## 10. Tolerances

**Numerical tolerances.** They only cover rounding and are the same as in RailwayTrack and `EditCore`:

| Quantity | Value | Source |
|---|---|---|
| position, height at joins | 1e-6 m | `K_PositionGap` |
| heading inside a path; at ports | 1e-9 rad; 1e-8 rad | `K_HeadingKink`; `FFit::IsContinuous` |
| grade at ports | 1e-8 | `FFit::IsContinuous` |
| cant at ports | 1e-6 m | `FFit::IsContinuous` |
| curvature step reported | > 1e-9 1/m | `HasCurvatureStep`, `MaxCurvatureJump` |
| station | 1e-9 m + 16 ε L | `K_StationAbsoluteTolerance` |
| residual of a crossing | 1e-9 m | §4.1, new (P) |
| heights and cant between span ends | 1e-6 m | §8.3, new (P) |
| stored paths against the definition: gauge; lengths; curvature | 1e-6 m; 2e-6 m; 1e-9 1/m | [DATA_DEFINITIONS §6.1](DATA_DEFINITIONS.md), new (P) |

The position allowance for large coordinates is the one of RailwayTrack ("Global position comparisons").

**Tolerances of manufacturing and maintenance** (wear, gauge widening, minimum and maximum flangeways) are much larger and come **only as data** with a source. They never replace a numerical tolerance, and a numerical tolerance is never shown as a railway limit. The geometry uses nominal values.

## 11. Synthetic reference cases

Command, in `Docs/RailwayTurnouts/Reference`: `python -I turnout_reference.py`, exit code 0. The tables are copied from the output of CPython 3.11.0 on Windows. Method A: closed formulas with 50 digits. Method B: general search of §4 in `double`, which knows only paths and offsets. Largest difference of all compared pairs: 7.11e-15 m or rad, limit 1e-10. Compared with both methods are ports, frog, knees, real point, tip, full head, heel offset and all crossings. C, S, the gap, the heel stations and the first table of §11.4 are simple formulas without a second method; the review recalculated them by hand. The rows "Smallest gap" belong to the left blade. They are printed in `double` and were compared with 200001 samples per blade, limit 1e-6 m. These are values of the prototype, not measurements of a C++ implementation.

| Case | Content |
|---|---|
| SYN-T1 | gauge 1.000, right, straight frog |
| SYN-T2 | mirror image of T1, left |
| SYN-T3 | gauge 1.435, right, curved frog |
| SYN-T4 | gauge 0.750, right, no lead, angle from 1:7 with tan α = 1/n |
| SYN-T5 | T1 in a slope, g = ±0.04, e = 1.06 |
| SYN-T6 | gauge 1.000, symmetrical, L0 = 1, R = 150 on both sides, arcs of 0.09 rad |
| SYN-C1 | gauge 1.000, inside curve: L0 = 1, through R = 300, diverging R = 100, both right |
| SYN-X1 | gauge 1.000, diamond, two straights through the origin, 0.2 rad |
| SYN-M1 | gauge 1.000, reverse curve: 1 m straight, R = 100 right 12 m, R = 100 left 24 m, 5 m straight |
| SYN-T7, T8 | T1 with α = θ_L + 1e-6 and θ_L − 1e-6 |
| SYN-E1…E11 | impossible inputs |

### 11.1 Inputs

| Input | SYN-T1 | SYN-T2 | SYN-T3 | SYN-T4 |
|---|---:|---:|---:|---:|
| G | 1 | 1 | 1.435 | 0.75 |
| L0 | 1 | 1 | 0.5 | 0 |
| R | 100 | 100 | 200 | 60 |
| alpha | 0.12 | 0.12 | 0.14 | 0.141897054604 |
| L_T | 20 | 20 | 40 | 14 |
| T | 8 | 8 | 5 | 5 |
| t | 0.003 | 0.003 | 0.003 | 0.002 |
| W | 0.06 | 0.06 | 0.07 | 0.05 |
| L_b | 5 | 5 | 10 | 3.5 |
| D | 0.1 | 0.1 | 0.12 | 0.09 |
| f_w | 0.045 | 0.045 | 0.045 | 0.04 |
| f_c | 0.04 | 0.04 | 0.042 | 0.036 |
| b | 0.01 | 0.01 | 0.012 | 0.008 |
| sigma | 1 | -1 | 1 | 1 |

### 11.2 Simple turnouts

| Value | SYN-T1 | SYN-T2 | SYN-T3 | SYN-T4 |
|---|---:|---:|---:|---:|
| Diverging.x | 20.913689815723 | 20.913689815723 | 33.359702909910 | 13.435028842544 |
| Diverging.y | 1.676834072925 | -1.676834072925 | 2.654516330694 | 1.310137161517 |
| Diverging.heading | 0.120000000000 | -0.120000000000 | 0.140000000000 | 0.141897054604 |
| Tangent point x_W | 7.007210383130 | 7.007210383130 | 14.522911574401 | 4.264068711929 |
| Limit angle theta_L | 0.141186358568 | 0.141186358568 | 0.119648542415 | 0.157785708862 |
| Frog x_F | 15.330541315640 | 15.330541315640 | 24.458297101422 | 9.540719141378 |
| Frog y_F | 0.500000000000 | -0.500000000000 | 0.717500000000 | 0.375000000000 |
| Frog angle theta_F | 0.120000000000 | 0.120000000000 | 0.119648542415 | 0.141897054604 |
| Frog station diverging | 15.316120549380 | 15.316120549380 | 24.429708482955 | 9.526404993771 |
| Frog kind | straight | straight | curved | straight |
| Throat knee K_T x | 14.954639801341 | 14.954639801341 | 24.078325852359 | 9.257876428903 |
| Throat knee K_D x | 14.957343046013 | 14.957343046013 | 24.080978563240 | 9.260719141378 |
| Frog point distance r_b | 0.083383354341 | 0.083383354341 | 0.100145038075 | 0.056426227854 |
| Check gauge C | 0.960000000000 | 0.960000000000 | 1.393000000000 | 0.714000000000 |
| Guard face width S | 0.915000000000 | 0.915000000000 | 1.348000000000 | 0.674000000000 |
| Unguided gap through | 0.459284868640 | 0.459284868640 | 0.480116287138 | 0.339268940329 |
| Blade tip x | 1.776524951305 | 1.776524951305 | 1.597404209943 | 0.491422425211 |
| Tip offset, through blade | 0.003030059391 | 0.003030059391 | 0.003021557011 | 0.002025089300 |
| Full head, diverging blade, station | 4.455645639537 | 4.455645639537 | 5.782189972346 | 2.442039335182 |
| Full head, through blade, station | 4.455951388547 | 4.455951388547 | 5.782466280063 | 2.442334948364 |
| Heel station, diverging blade | 6.772669331357 | 6.772669331357 | 11.593486793510 | 3.988375504713 |
| Heel station, through blade | 6.776524951305 | 6.776524951305 | 11.597404209943 | 3.991422425211 |
| Heel offset, diverging blade | 0.167405153071 | 0.167405153071 | 0.308688210722 | 0.133338880886 |
| Smallest gap, rigid | 0.046340 | 0.046340 | 0.069736 | 0.039763 |
| Station of it, rigid | 4.455646 | 4.455646 | 5.782190 | 2.442039 |
| Smallest gap, clamped beam | 0.027236 | 0.027236 | 0.049013 | 0.022471 |
| Station of it, clamped beam | 4.455646 | 4.455646 | 5.782190 | 2.442039 |
| Smallest gap, bending zone 0.3 L_b | 0.036871 | 0.036871 | 0.060865 | 0.030898 |
| Station of it, bending zone 0.3 L_b | 4.455646 | 4.455646 | 5.782190 | 2.442039 |

### 11.3 Other types

| Case | Crossing | x | y | angle |
|---|---|---:|---:|---:|
| SYN-T6 | frog | 13.257650672131 | 0.000000000000 | 0.163072998018 |
| SYN-C1 | frog | 18.298843892006 | 1.000000000000 | 0.115198061107 |
| SYN-X1 | right x left (acute) | 4.983322211630 | 0.500000000000 | 0.200000000000 |
| SYN-X1 | left x right (acute) | -4.983322211630 | -0.500000000000 | 0.200000000000 |
| SYN-X1 | right x right (obtuse) | -0.050167336043 | 0.500000000000 | 0.200000000000 |
| SYN-X1 | left x left (obtuse) | 0.050167336043 | -0.500000000000 | 0.200000000000 |
| SYN-M1 | root 1 | 15.613764705785 | 0.500000000000 | 0.093893444886 |
| SYN-M1 | root 2 | 34.271118209783 | 0.500000000000 | -0.093893444886 |

Limit angle, T1 with another α. The last column shows the error of the arc formula of §3.3 there:

| Case | α − θ_L | Frog x_F | Frog angle | r_b | r_b, arc formula |
|---|---:|---:|---:|---:|---:|
| SYN-T7 | 1e-06 | 15.142135623731 | 0.141186358568 | 0.070886733504 | 0.070711335008 |
| SYN-T8 | -1e-06 | 15.142135624088 | 0.141185358568 | 0.070887735646 | — |

### 11.4 Slope, SYN-T5

| Port Diverging | g = 0.04 | g = -0.04 | g = 0.04, left |
|---|---:|---:|---:|
| height z | 0.836547592629 | -0.836547592629 | 0.836547592629 |
| grade | 0.039712345434 | -0.039712345434 | 0.039712345434 |
| cant angle phi | 0.004784680348 | -0.004784680348 | -0.004784680348 |
| cant h | 0.005071741817 | -0.005071741817 | -0.005071741817 |
| error with constant grade g | 0.003452407371 | -0.003452407371 | 0.003452407371 |
| rail height error without cant at the port | 0.002535870909 | -0.002535870909 | -0.002535870909 |
| LowRail minus Centerline height | -0.002533873647 | -0.002533873647 | -0.002533873647 |

Error of the stored form for g = 0.04, maximum over 20001 stations:

| N | profile points | height error | estimate | bound | grade error | estimate | cant error | bound | rail off the plane |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 4 | 2.14e-05 | 2.13e-05 | 7.20e-05 | 2.40e-05 | 2.40e-05 | 4.69e-06 | 9.13e-06 | 2.35e-05 |
| 2 | 6 | 2.68e-06 | 2.67e-06 | 9.00e-06 | 6.01e-06 | 6.00e-06 | 1.72e-06 | 2.28e-06 | 3.47e-06 |
| 3 | 8 | 8.04e-07 | 7.90e-07 | 2.67e-06 | 2.69e-06 | 2.67e-06 | 8.47e-07 | 1.01e-06 | 1.19e-06 |
| 4 | 10 | 3.46e-07 | 3.33e-07 | 1.12e-06 | 1.53e-06 | 1.50e-06 | 5.00e-07 | 5.71e-07 | 5.73e-07 |
| 5 | 12 | 1.82e-07 | 1.71e-07 | 5.76e-07 | 9.95e-07 | 9.60e-07 | 3.29e-07 | 3.65e-07 | 3.31e-07 |
| 8 | 18 | 4.93e-08 | 4.17e-08 | 1.41e-07 | 4.17e-07 | 3.75e-07 | 1.34e-07 | 1.43e-07 | 1.10e-07 |

Stored profile and cant for N = 5, heights relative to `Toe`:

| Profile point | station | height | vertical curve | | Cant point | station | cant |
|---:|---:|---:|---:|---|---:|---:|---:|
| 0 | 0.000000000 | 0.000000000000 | 0.000000000 | | 0 | 0.000000000 | 0.000000000000 |
| 1 | 1.600000000 | 0.064000000000 | 1.198000000 | | 1 | 1.000000000 | 0.000000000000 |
| 2 | 2.800000000 | 0.111997695934 | 1.198000000 | | 2 | 3.400000000 | 0.001016689287 |
| 3 | 4.000000000 | 0.159983872597 | 1.198000000 | | 3 | 5.800000000 | 0.002032792989 |
| 4 | 5.200000000 | 0.207953923185 | 1.198000000 | | 4 | 8.200000000 | 0.003047725858 |
| 5 | 6.400000000 | 0.255898637801 | 1.198000000 | | 5 | 10.600000000 | 0.004060903322 |
| 6 | 7.600000000 | 0.303813413620 | 1.198000000 | | 6 | 13.000000000 | 0.005071741817 |
| 7 | 8.800000000 | 0.351689051359 | 1.198000000 | | 7 | 21.000000000 | 0.005071741817 |
| 8 | 10.000000000 | 0.399520954823 | 1.198000000 | |  | |  |
| 9 | 11.200000000 | 0.447299940640 | 1.198000000 | |  | |  |
| 10 | 12.400000000 | 0.495021421895 | 1.198000000 | |  | |  |
| 11 | 21.000000000 | 0.836547592629 | 0.000000000 | |  | |  |

### 11.5 Impossible inputs

| Case | Change of SYN-T1 | Result |
|---|---|---|
| SYN-E1 | G = 0 | GaugeInvalid |
| SYN-E2 | R = 0.4 | RadiusInvalid |
| SYN-E3 | alpha = 0 | AngleInvalid |
| SYN-E4 | L0 = -1 | LegNegative |
| SYN-E5 | f_w = 0.97 | FlangewayInvalid |
| SYN-E6 | T = 1.5 | DivergingEndsBeforeFrog |
| SYN-E7 | L_T = 15 | ThroughEndsBeforeFrog |
| SYN-E8 | t = 0.07 | BladeTipInvalid |
| SYN-E9 | L_b = 2 | BladeTooShort |
| SYN-E10 | L_b = 14 | BladeReachesFrog |
| SYN-E11 | D = 0 | ThrowInvalid |

`NonFinite`, `ElementTooShort`, `RatioConflict`, the crossing codes, the limits of the first implementation and all warnings have no case in the script yet. They are tested in 007.2 and later.

## 12. Open points

| No. | Question | Options | Recommendation |
|---|---|---|---|
| MAT-O1 | meaning of an entered ratio 1:n | tan α = 1/n; centre line measure `2·atan(1/(2n))`; let the user choose | tan α = 1/n, show the angle beside it; the choice can be added without a change of data |
| MAT-O2 | movement form of flexible blades | rotation; clamped beam; bending zone λ | one function with λ in the layout, used by checks, picture and physics alike. Pivoted heel: λ = 0. Flexible heel: λ from `HeelLengthMeters`; the blade in front of the zone turns as one body and only the zone is bent ([RENDERING §4](RENDERING.md), REN-O2). No clamped beam in 007 |
| MAT-O3 | turnouts in a grade | exact plane with cross slope; refuse grades; ignore the cross slope | exact plane. The user sees a small cant on the branch and an explanation |
| MAT-O4 | lengths of a turnout in a grade | plan lengths; lengths in the inclined plane | plan lengths, as everywhere in RailwayTrack; the difference is g²/2 |
| MAT-O5 | tracks with pivot `LowRail` | refuse if the cant is not 0; convert the heights | refuse in Build 007 |

## 13. Sources

Opened for this build. Only definitions and general formulas were used, no dimensions.

- [S1] "Frog Angles", Templot Club Archive, topic 2158, https://85a.uk/templot/archive/topics/topic_2158.php — two ways to measure 1:n. A forum of a design program, no standard. The arctangent formulas are derived here from its description.
- [S2] "Weiche (Bahn)", Wikipedia (German), https://de.wikipedia.org/wiki/Weiche_(Bahn) — ratio as the tangent of the angle at the frog; straight and curved frogs. Read in part.
- [S3] "Fixed nose protection", ERA railway terminology collection, https://www.era.europa.eu/era-railway-terminology-collection/fixednoseprotection/term/infrastructure
- [S4] "Free wheel passage at crossing nose", ERA railway terminology collection, https://www.era.europa.eu/era-railway-terminology-collection/freewheelpassageatcrossingnose/term/infrastructure
- [S5] "Deflection (engineering)", Wikipedia, https://en.wikipedia.org/wiki/Deflection_(engineering) — deflection curve of the cantilever with a load at the end, with its assumptions.

**Not source-checked**, general engineering knowledge or own derivation: the shape of planed blades, recessed tips, knees of the wing rails, several drive points, bending zone at the heel, the wheelset inequalities of §3.4 and §5.4. Standards such as EN 13232 were not available and were not read.
