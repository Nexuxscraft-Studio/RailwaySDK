# RailwayTrack — C++ API specification

Status: Build 003.10 review draft. Names are normative unless an implementation review records a justified change. Namespace `Railway::Track`. Header locations follow [ARCHITECTURE.md §4](ARCHITECTURE.md#4-module-structure-d-13). Everything in this document belongs to `TrackCore/` (no Unreal types) except §9.

## 1. Basic types (`TrackCore/TrackTypes.h`)

```cpp
#include <cstdint>  <limits>  <memory>  <span>  <string>  <vector>  <array>  <compare>  <type_traits>   // std:: only
namespace Railway::Track
{
// Track-local strong scalar. RailwayCore's Units::TQuantity has no default constructor or
// comparisons, so it cannot be a member of default-initialized result structs.
template<typename Tag> struct TTrackScalar {
    double Value = 0.0;
    constexpr TTrackScalar() = default;
    explicit constexpr TTrackScalar(double V) : Value(V) {}
    friend constexpr auto operator<=>(TTrackScalar, TTrackScalar) = default;
    friend constexpr TTrackScalar operator+(TTrackScalar A, double D) { return TTrackScalar(A.Value + D); }
    friend constexpr TTrackScalar operator-(TTrackScalar A, double D) { return TTrackScalar(A.Value - D); }
    friend constexpr double       operator-(TTrackScalar A, TTrackScalar B) { return A.Value - B.Value; }
};  // no Station+Station, no implicit conversion, no mixing of tags
using FStation       = TTrackScalar<struct FStationTag>;        // horizontal station, m
using FTrackDistance = TTrackScalar<struct FTrackDistanceTag>;  // 3D length along reference line, m
static_assert(std::is_trivially_copyable_v<FStation>);

struct FTrackVec2 { double X = 0, Y = 0; };                         // route-local plan, m
struct FTrackVec3 { double X = 0, Y = 0, Z = 0; };                  // route-local, m (or unitless for directions)
// free functions: operator+,-,* (scalar), Dot, Cross (component formula, COORDINATE_SYSTEM §2), Length, Normalize

enum class ETrackStatus : std::uint8_t {
    Ok,            // value valid
    Clamped,       // station outside [0, L] beyond tolerance, policy Clamp: value at nearest end
    OutOfRange,    // station outside [0, L] beyond tolerance, policy Reject: value is default-initialized
    InvalidInput,  // NaN/Inf or otherwise invalid argument: value is default-initialized
    NotConverged,  // iterative solve hit its cap: value is best estimate, flagged
    NoCandidate,   // projection found nothing within limits
};

template<typename T>
struct TTrackResult { T Value{}; ETrackStatus Status = ETrackStatus::InvalidInput;
                      bool IsOk() const { return Status == ETrackStatus::Ok; } };

enum class EOutOfRangePolicy : std::uint8_t { Reject, Clamp };          // default Reject
enum class ETrackSide        : std::uint8_t { After, Before };          // boundary ownership, default After
enum class ETrackDirection   : std::uint8_t { Forward, Reverse };
enum class ERailSide         : std::uint8_t { Left, Right };            // relative to alignment direction
enum class ERailReference    : std::uint8_t { RunningSurface, GaugePoint };
enum class ECantPivot        : std::uint8_t { Centerline, LowRail };
enum class EHorizontalElementType : std::uint8_t { Straight, Arc, Clothoid };   // extensible (MATHEMATICS §4.7)
enum class ECantRampShape    : std::uint8_t { Linear };                          // Bloss etc. later

struct FTrackElementId { std::uint64_t Hi = 0, Lo = 0;    // 0/0 = invalid
    friend constexpr auto operator<=>(const FTrackElementId&, const FTrackElementId&) = default;
    constexpr bool IsValid() const { return Hi != 0 || Lo != 0; } };
}
```

Units rule: TrackCore uses raw `double` with the unit stated in the name or comment for every quantity except station and track distance, which use the strong types above. RailwayCore helpers keep their signatures; for example the arc chord calls `Railway::Math::Sinc(Units::FRadians(0.5 * Kappa * U))`.

Rules shared by every query in §4:

- **Coordinate space:** route-local frame (COORDINATE_SYSTEM §2), metres, radians, double.
- **Station argument:** `FStation s`. NaN/Inf → `InvalidInput`. `s ∈ [−ε_s, L+ε_s]` with `ε_s = 1e-9 m + 16·DBL_EPSILON·L` is clamped silently into [0, L] and returns `Ok`. Outside that band, `EOutOfRangePolicy::Reject` (default) returns `OutOfRange` with a default value, and `Clamp` returns `Clamped` with the value at the nearest end. **No extrapolation.**
- **Direction:** results are in alignment direction unless a function takes `ETrackDirection` (§5).
- **Threading:** all functions are `const`, thread-safe and allocation-free unless stated otherwise.
- **Cursor:** optional `FTrackCursor*` (may be null) is a locality hint only. It never changes results, only speed. A cursor from a different alignment is detected (alignment serial number) and ignored.
- **No exceptions, no asserts on user input, no logging** in query paths.

## 2. Description and build (`TrackCore/TrackAlignmentBuilder.h`)

```cpp
struct FHorizontalElementDesc {
    FTrackElementId Id; EHorizontalElementType Type;
    double Length;                  // m, > 0
    double StartCurvature;          // 1/m, signed (+ right); Straight: must be 0; Arc: == EndCurvature
    double EndCurvature;            // 1/m
    FTrackVec2 StartPosition;       // m, used if !bDeriveStartPoses
    double StartHeading;            // rad, used if !bDeriveStartPoses
};
struct FProfilePointDesc { double Station; double Elevation; double VerticalCurveLength; };   // m, m, m
struct FCantPointDesc    { double Station; double Cant; ECantRampShape RampToNext; };         // m, m
struct FTrackGaugeDesc   { double Gauge; double CantReferenceWidth; double GaugeMeasurementDepth; }; // m

struct FTrackAlignmentDesc {
    std::string Id;                                  // network SegmentId (diagnostics)
    FTrackGaugeDesc GaugeParams; ECantPivot CantPivot = ECantPivot::Centerline;
    bool bDeriveStartPoses = true;
    FTrackVec2 StartPosition; double StartHeading = 0;   // pose of element 0 (route-local plan)
    std::vector<FHorizontalElementDesc> Horizontal;  // >= 1
    std::vector<FProfilePointDesc> Profile;          // >= 2, first at 0, last at L
    std::vector<FCantPointDesc> Cant;                // >= 2, first at 0, last at L
};

struct FTrackValidationPolicy { /* tolerances and switches of ARCHITECTURE §7; defaults = proposed values */
    double MaxPositionGap = 1e-6; double MaxHeadingKink = 1e-9;
    bool bRequireCurvatureContinuity = false; double MaxCurvatureJump = 1e-9;
    double MaxGradeBreak = 0.0;
    bool bCheckCantGradientContinuity = false;
    bool bWarnCantRampTransitionMismatch = false; double MaxRampTransitionOffset = 0.01;
    bool bWarnCantSignMismatch = true;
    // optional operational limits (from TrackRuleDefinition), NaN = unchecked
    static constexpr double Unchecked = std::numeric_limits<double>::quiet_NaN();
    double MinRadius = Unchecked, MaxGrade = Unchecked, MaxCant = Unchecked, ExpectedGauge = Unchecked;
};  // test with std::isnan, never with comparisons

enum class ETrackIssueSeverity : std::uint8_t { Warning, Error };
enum class ETrackIssueCode : std::uint16_t { /* exactly the codes of VALIDATION_AND_TESTS §4, in that order */ };
struct FTrackIssue { ETrackIssueSeverity Severity; ETrackIssueCode Code;
                     FTrackElementId Element; double Station; double Value; double Limit; std::string Field; };
struct FTrackBuildReport { std::vector<FTrackIssue> Issues; bool HasErrors() const; };

class FTrackAlignmentBuilder {
public:
    static std::shared_ptr<const FTrackAlignment> Build(const FTrackAlignmentDesc& Desc,
                                                       const FTrackValidationPolicy& Policy,
                                                       FTrackBuildReport& OutReport);
};
```

| Aspect | Behaviour |
|---|---|
| Input | Description in route-local SI units |
| Output | Immutable alignment, or `nullptr` if any Error-severity issue exists. Warnings never block |
| Report | All issues found, not only the first, ordered by station. Each carries code, element ID, station, offending value and limit |
| Complexity | O(n log n) worst case (sorting issues); geometry work O(n + Σ clothoid knots) |
| Threading | Pure function. Different descriptions can be built concurrently |
| Determinism | Same input → identical alignment and report |

## 3. Alignment object (`TrackCore/TrackAlignment.h`)

```cpp
struct FTrackCursor { std::uint64_t AlignmentSerial = 0; std::int32_t Horizontal = -1, Profile = -1, Cant = -1; };

struct FTrackElementLocation {
    std::int32_t Index;            // runtime index (not persistent)
    FTrackElementId Id;       // persistent
    EHorizontalElementType Type;
    FStation StartStation;    // m
    double Length;            // m
    double LocalStation;      // s - StartStation, m
};

struct FTrackBasis { FTrackVec3 T, R, U; };        // orthonormal, Cross(T,R)=U

struct FTrackCurvature { double Horizontal;        // κ, 1/m per station metre, + right
                         double HorizontalRate;    // dκ/ds, 1/m²
                         double Vertical; };       // κ_v, 1/m, + sag

struct FTrackCant { double Height;     // h, m, + left rail up
                    double Angle;      // φ, rad
                    double Gradient; };// dh/ds, m/m

struct FTrackFrame {
    FStation Station;                  // evaluated (possibly clamped) station
    FTrackVec3 Origin;                 // track centre point C(s) incl. pivot offset, m
    FTrackVec3 ReferencePoint;         // P(s) on alignment + profile (before pivot offset), m
    FTrackBasis Basis;                 // T, R, U (canted)
    double Heading, Pitch;             // ψ, θ rad
    double Grade;                      // g
    FTrackCurvature Curvature;
    FTrackCant Cant;
    FTrackDistance Distance;           // d(s) of the reference line P, m
    std::int32_t HorizontalElement = -1, ProfileElement = -1, CantInterval = -1;
    bool bAtStart = false, bAtEnd = false;   // station within ε_s of 0 / L (informational)
};
static_assert(std::is_default_constructible_v<FTrackFrame>);
```

Normative class declaration (implementation details private; parameter order and defaults are binding):

```cpp
class FTrackAlignment
{
    struct FPassKey { explicit FPassKey() = default; };      // only the builder can construct
    friend class FTrackAlignmentBuilder;
public:
    explicit FTrackAlignment(FPassKey);                       // used via std::make_shared by the builder

    double         GetHorizontalLength() const;
    FTrackDistance GetLength3D() const;
    const std::string& GetId() const;
    std::int32_t   GetElementCount() const;
    TTrackResult<FTrackElementLocation> GetElement(std::int32_t Index) const;
    TTrackResult<FTrackElementLocation> FindElementById(const FTrackElementId& Id) const;
    TTrackResult<FTrackElementLocation> FindElementAtStation(FStation S, ETrackSide Side = ETrackSide::After,
        EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;

    TTrackResult<FTrackVec3>      EvaluatePosition(FStation S, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<FTrackVec3>      EvaluateReferencePosition(FStation S, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<FTrackVec3>      EvaluateTangent(FStation S, ETrackSide Side = ETrackSide::After, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<double>          EvaluateHeading(FStation S, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<FTrackBasis>     EvaluateOrientation(FStation S, ETrackSide Side = ETrackSide::After, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<FTrackCurvature> EvaluateCurvature(FStation S, ETrackSide Side = ETrackSide::After, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<double>          EvaluateElevation(FStation S, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<double>          EvaluateGradient(FStation S, ETrackSide Side = ETrackSide::After, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<FTrackCant>      EvaluateCant(FStation S, ETrackSide Side = ETrackSide::After, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<FTrackFrame>     EvaluateTrackFrame(FStation S, ETrackSide Side = ETrackSide::After, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<FTrackVec3>      EvaluateRail(FStation S, ERailSide Rail, ERailReference Ref = ERailReference::RunningSurface, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<FTrackVec3>      EvaluateLeftRail(FStation S, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<FTrackVec3>      EvaluateRightRail(FStation S, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;

    TTrackResult<FTrackDistance>  StationToDistance(FStation S, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
    TTrackResult<FStation>        DistanceToStation(FTrackDistance D, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;

    ETrackStatus EvaluateTrackFrames(std::span<const FStation> Stations, std::span<const ETrackSide> Sides,  // Sides empty = all After
                                     std::span<FTrackFrame> OutFrames, std::span<ETrackStatus> OutStatus,
                                     EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject) const;
    ETrackStatus SampleStations(FStation S0, FStation S1, double MaxChordError, double MaxSpacing,
                                std::vector<FStation>& OutStations) const;   // clears and fills OutStations

    ETrackStatus ProjectPoint(const FTrackVec3& Q, const FTrackProjectionOptions& Options,
                              std::span<FTrackProjection> Out, std::int32_t& OutCount) const;
    ETrackStatus ProjectPointNear(const FTrackVec3& Q, FStation Hint, double Window, const FTrackProjectionOptions& Options,
                                  std::span<FTrackProjection> Out, std::int32_t& OutCount, FTrackCursor* Cursor = nullptr) const;
private:
    /* element arrays, knots, AABBs, cumulative distances, id index, serial */
};
```

Projection output is a caller-provided `std::span` plus count (no allocation). `SampleStations` is the only query that allocates, into the caller's vector.

## 4. Query functions

Notation: complexity "C" = O(1) with a valid cursor, otherwise O(log n) in the relevant layer's element count. "Q" adds the clothoid evaluation cost: at most one partial Gauss–Legendre piece, 8 sin/cos pairs.

| Function | Inputs | Returns | Units / space | Errors & out-of-range | Complexity |
|---|---|---|---|---|---|
| `GetHorizontalLength()` | — | `double` L | m (station range [0, L]) | never fails | O(1) |
| `GetLength3D()` | — | `FTrackDistance` d(L) | m | never fails | O(1) |
| `GetElementCount()` / `GetElement(i)` | index | count / `FTrackElementLocation` | — | invalid i → `InvalidInput` | O(1) |
| `FindElementAtStation(s, side, policy, cursor)` | station, `ETrackSide` | `TTrackResult<FTrackElementLocation>` | m | common station rules | C |
| `FindElementById(id)` | `FTrackElementId` | `TTrackResult<FTrackElementLocation>` | — | unknown → `InvalidInput` | O(log n) via sorted id index built at build time |
| `EvaluatePosition(s, policy, cursor)` | station | `TTrackResult<FTrackVec3>` = **C(s)** (track centre incl. pivot offset) | m, route-local | common | C + Q |
| `EvaluateReferencePosition(s, …)` | station | `TTrackResult<FTrackVec3>` = P(s) | m | common | C + Q |
| `EvaluateTangent(s, …)` | station | `TTrackResult<FTrackVec3>` unit 3D tangent T | unitless | common | C |
| `EvaluateHeading(s, …)` | station | `TTrackResult<double>` ψ normalized to (−π, π] | rad | common | C |
| `EvaluateOrientation(s, …)` | station | `TTrackResult<FTrackBasis>` | unitless | common | C (no position needed) |
| `EvaluateCurvature(s, side, …)` | station, side | `TTrackResult<FTrackCurvature>` | 1/m, 1/m² | common. At a discontinuity the `side` value is used | C |
| `EvaluateElevation(s, …)` | station | `TTrackResult<double>` z of the profile reference line | m | common | C |
| `EvaluateGradient(s, side, …)` | station, side | `TTrackResult<double>` g | ratio | common | C |
| `EvaluateCant(s, side, …)` | station, side | `TTrackResult<FTrackCant>` | m, rad, m/m | common (side affects gradient only) | C |
| `EvaluateTrackFrame(s, side, …)` | station, side | `TTrackResult<FTrackFrame>` | see struct | common. `side` selects one-sided limits for κ, dκ/ds, κ_v, dh/ds (and g/T at permitted grade breaks) | C + Q |
| `EvaluateRail(s, side, ref, …)` | station, `ERailSide`, `ERailReference` | `TTrackResult<FTrackVec3>` | m | common | C + Q |
| `EvaluateLeftRail(s, …)` / `EvaluateRightRail(s, …)` | station | = `EvaluateRail(s, Left/Right, RunningSurface)` | m | common | C + Q |
| `StationToDistance(s, …)` | station | `TTrackResult<FTrackDistance>` | m | common | C + O(1) GL-6 |
| `DistanceToStation(d, policy, cursor)` | `FTrackDistance` | `TTrackResult<FStation>` | m | d range [0, d(L)] with tolerance like stations. Newton cap → `NotConverged` | O(log M) + ≤ 32 iterations, typically 2–4 |
| `EvaluateTrackFrames(stations, sides, frames, status)` | stations (any order), optional per-sample sides | per-sample frame and status | as above | per-sample. Mismatched span sizes → returns `InvalidInput` and writes nothing | O(k) for sorted input (internal cursor), O(k log n) otherwise |
| `SampleStations(s0, s1, maxChordError, maxSpacing, out vector)` | range, tolerances (m) | station list incl. all element/profile/cant boundaries in range | m | invalid tolerances (≤ 0, NaN) → `InvalidInput` | O(k). Allocates (caller's vector) |
| `ProjectPoint(Q, options, out candidates)` | route-local point, `FTrackProjectionOptions` | count + status (§6) | m | NaN → `InvalidInput`. None within limits → `NoCandidate` | O(n) AABB scan + refinement per surviving element/joint |
| `ProjectPointNear(Q, hint, window, options, out, cursor)` | point, hint station, window W (m) | as above, restricted to [hint−W, hint+W] | m | hint out of range is clamped. Window ≤ 0 → `InvalidInput` | O(elements in window) |

Additional semantics:

- `EvaluatePosition` deliberately returns the **track centre C(s)**, the point vehicles and rendering use. P(s) (alignment + profile without pivot offset) is only different for `ECantPivot::LowRail` with nonzero cant.
- `EvaluateTangent`, `EvaluateOrientation`, `EvaluateGradient`, `Pitch` and `Distance` all refer to the **reference line P(s)** and do not depend on the pivot. Under `LowRail` with a cant ramp, the path of C(s) has a slightly different slope (COORDINATE_SYSTEM §7.3). Consumers needing it use the documented dC/ds.
- `SampleStations` chord error for an element with max curvature K: spacing `Δs ≤ √(8·maxChordError/K)` (sagitta bound). Straights use `maxSpacing`. Vertical curvature and cant change are included via the same bound with κ_v and a cant-angle tolerance (`maxChordError/e` rad). Intended for debug drawing and later rendering.

## 5. Direction helpers

```cpp
FTrackFrame OrientFrame(const FTrackFrame& Frame, ETrackDirection Direction);  // COORDINATE_SYSTEM §8 table
ERailSide   ToAlignmentRailSide(ERailSide VehicleSide, ETrackDirection Direction);
```

`Reverse` negates T, R, Grade, Pitch, Curvature.Horizontal, Cant.Height and Cant.Angle, and turns Heading by π (normalized). Curvature.HorizontalRate and Cant.Gradient keep their sign: both the quantity and the station direction change sign, e.g. dκ_vehicle/ds_vehicle = (−dκ)/(−ds). Curvature.Vertical keeps its sign (a sag stays a sag). Station and Distance stay alignment values. Pure function, O(1).

## 6. Projection (`TrackCore/TrackProjection.h`)

```cpp
struct FTrackProjectionOptions {
    double MaxPlanDistance = 10.0;         // m, > 0
    double MaxVerticalDistance = std::numeric_limits<double>::infinity(); // m, >= 0
    std::int32_t MaxCandidates = 8;             // >= 1; extra candidates dropped (flag)
};
namespace EProjectionFlags { inline constexpr std::uint8_t None = 0, AtStart = 1, AtEnd = 2, Ambiguous = 4, Truncated = 8; }
// plain bitmask (no UE ENUM_CLASS_FLAGS in TrackCore); test with (Flags & EProjectionFlags::Ambiguous) != 0
struct FTrackProjection {
    FStation Station; std::int32_t HorizontalElement; FTrackElementId ElementId;
    FTrackVec3 FootPoint;          // P(s) on the reference line, m
    double LateralOffset;          // (Q − P)·Rh, m, + right of alignment direction
    double VerticalOffset;         // Q.z − z(s), m
    double Distance3D;             // |Q − P(s)|, m
    std::uint8_t Flags = EProjectionFlags::None;
};
ETrackStatus ProjectPoint(const FTrackVec3& Q, const FTrackProjectionOptions&,
                          std::span<FTrackProjection> Out, std::int32_t& OutCount) const;
```

- **Algorithm:** MATHEMATICS §9. Candidates are all local minima of the plan distance: interior roots of f, minima at element joints (reported once, owned by the right element), and alignment ends where the distance grows into the alignment. They are filtered by the distance limits and sorted ascending by `Distance3D`, ties by station. The broad phase prunes only by `MaxPlanDistance`, never by the best candidate so far. `MaxCandidates` truncation (flag `Truncated`) is applied after all candidates are found.
- **Ambiguity and multiple revolutions:** an arc with κL > 2π gives one candidate per revolution. A point at the centre of an arc (every station equidistant) gives one `Ambiguous` candidate per revolution. Multiple genuine minima are returned as separate candidates, never collapsed. A qualifying joint with opposite one-sided derivative signs is reported with `Ambiguous`.
- **Status:** `Ok` with OutCount ≥ 1, `NoCandidate` with OutCount = 0, `InvalidInput` (NaN in Q, bad options, empty span), or `NotConverged` (a candidate failed to converge; it is still reported with its best estimate).
- **Coordinates:** Q in route-local metres. Unreal callers convert with `FromUnrealPosition` first.
- **Accuracy target:** station error ≤ 1e-9 m for points within 10 m of the track, on any element type (T-P-*).

### Build 003.8 implementation notes

- Clothoid cells are partitioned into monotone intervals of the scaled stationarity equation (MATHEMATICS §9). Only a solved minimum within 1e−9 m of a boundary is snapped to it. Stationary endpoint maxima are excluded. Both sides of a joint are checked with the documented curvature-jump exception.
- At the 50-step cap, NotConverged retains the estimate with the smallest absolute stationarity residual among the final proposal and bracket ends, subject to the usual candidate filters and capacity. The accuracy target applies to converged solutions.

- The effective capacity is the smaller of the output span length and MaxCandidates. A bounded heap in caller storage computes the exact nearest set across the entire search. Its contents never affect broad-phase pruning. After enumeration the retained results are sorted and all carry Truncated if any eligible candidate did not fit.
- At an arc centre, use the start of each turn, including the first partial turn (P4). Do not add a redundant alignment end. Shared starts still use the joint test. Hint windows filter these same representatives without moving them.
- ProjectPointNear requires a finite hint and finite positive window. MaxPlanDistance must be finite and positive. Positive infinity disables the vertical limit. A cursor is a lookup hint only.
- Batch Ok means the spans were processed. Check each sample status separately. SampleStations replaces the output and rejects reversed ranges, non-finite spacing and unrepresentable subdivisions. Distance always follows the uncanted reference profile. Use StationToDistance and DistanceToStation for conversion.

## 7. Validation-only helpers

```cpp
static ETrackStatus CantHeightToAngle(double h, double e, double& OutPhi);  // asin(h/e); |h|>=e or e<=0 → InvalidInput
static ETrackStatus CantAngleToHeight(double phi, double e, double& OutH);  // e·sin φ; |φ| >= π/2 → InvalidInput
static double WrapAngle(double a);                                          // (−π, π]
```

## 8. Complexity summary and memory

| Layer | Lookup | Evaluate | Memory |
|---|---|---|---|
| Horizontal | binary search or cursor | closed form, or ≤ 1 GL-8 piece | element + clothoid knots |
| Profile | binary search or cursor | closed form; GL-6 for 3D length | element + cumulative distance |
| Cant | binary search or cursor | closed form + `asin` | interval |

## 9. Unreal adapter (`TrackUnreal/RailwayTrackConversion.h`)

```cpp
namespace Railway::Track::Unreal {
bool    ToDesc(const FRailwayAlignmentData& In, FTrackAlignmentDesc& Out, TArray<FText>& OutErrors);
FVector ToUnrealPosition(const FTrackVec3& P, const FTransform& RouteToWorld = FTransform::Identity);     // cm
FVector ToUnrealDirection(const FTrackVec3& V, const FTransform& RouteToWorld = FTransform::Identity);    // unit
FQuat   ToUnrealRotation(const FTrackBasis& B, const FTransform& RouteToWorld = FTransform::Identity);
FTransform ToUnrealTransform(const FTrackFrame& F, const FTransform& RouteToWorld = FTransform::Identity);
FTrackVec3 FromUnrealPosition(const FVector& Pcm, const FTransform& RouteToWorld = FTransform::Identity);  // m
bool    IsValidRouteToWorld(const FTransform& T);   // finite, scale == 1 within 1e-12, normalized rotation
}
```

- Conversion uses `Railway::Units::ToUnrealCentimeters` / `ToMeters`. Rotation follows COORDINATE_SYSTEM §9.2.
- `ToDesc` maps `FGuid` ↔ `FTrackElementId` (`Hi = (uint64(A) << 32) | B`, `Lo = (uint64(C) << 32) | D`) and rejects invalid GUIDs, non-finite values and unknown enum values with an `FText` error naming the field and element index.
- Blueprint exposure (optional, later): a thin `UBlueprintFunctionLibrary` that wraps a query on an alignment held by `URailwayTrackSubsystem`. It returns UE types and centimetres and contains no geometry logic.

### 9.1 Runtime use in 003.9

Include TrackUnreal/RailwayTrackData.h for the reflected schema in ARCHITECTURE §10.1. Populate the gauge and reference width explicitly in metres. ToDesc clears the error list and replaces the descriptor only on success. Schema version 1 and a nonempty SegmentId are required. Track and Rule remain soft references for the host. Conversion performs no synchronous load. Use ToElementId and ToGuid for the two directions of D-14. Pass the resulting description and host policy to FTrackAlignmentBuilder::Build for geometry and continuity validation.

Call IsValidRouteToWorld before using conversion helpers. Both quaternion squared norm and each scale component must differ from one by at most 1e−12. Conversions assume a validated placement and use rotation and translation only. The frame transform uses Origin (including pivot displacement), with rows T, R and U converted to a quaternion. The host owns the immutable alignment.

### 9.2 Debug rendering

Include TrackUnreal/RailwayTrackDebugDraw.h and guard calls with !UE_BUILD_SHIPPING. On the game thread call Railway::Track::Unreal::DrawTrackDebug(World, Alignment, RouteToWorld, Query, Lifetime). Query is an optional pointer to a route-local position in metres. Lifetime defaults to one frame (0 seconds). The result counts submitted lines. Invalid world, placement or lifetime returns zero. The caller schedules drawing. No automatic world registration or tick is installed.

All variables use the Railway.Track.Debug. prefix.

| Suffix | Default | Effect |
|---|---:|---|
| Centreline | 1 | Cyan straights, magenta clothoids and yellow arcs |
| Rails | 1 | White running surfaces |
| Boundaries | 1 | Transverse element marks |
| Frames | 1 | Forward, right and up in red, green and blue |
| Projection | 1 | Query to up to eight reference feet using the default search limits |
| Curvature | 0 | Signed comb along R with 1000 m² scale |
| Cant | 0 | Signed height along route Z magnified 20 times |
| SampleSpacing | 5 | Maximum spacing in metres |
| ChordError | 0.01 | SampleStations chord budget in metres |
| FrameSpacing | 20 | Frame and cant interval in metres |
| Thickness | 20 | World-space line thickness in centimetres |

## 10. Naming changes relative to the task proposal

| Proposed | Specified | Reason |
|---|---|---|
| `GetLength` | `GetHorizontalLength` + `GetLength3D` | Two different lengths (COORDINATE_SYSTEM §5); an unqualified name invites misuse |
| `EvaluatePosition` | kept; returns track centre C(s). `EvaluateReferencePosition` added | Pivot offset (LowRail) |
| `ProjectPositionToTrack` | `ProjectPoint` / `ProjectPointNear` | Multiple candidates; hinted variant for vehicles |
| `FindSegmentAtDistance` | `FindElementAtStation` (+ `DistanceToStation`) | "Segment" is reserved for network edges (Build 006); lookup is by station |
| — | `EvaluateHeading`, `EvaluateElevation`, `StationToDistance`, `DistanceToStation`, `EvaluateTrackFrames`, `SampleStations`, `OrientFrame` | Required by physics, rendering and tests |

## Build 003.6 implementation notes

The internal FTrackConstruction::BuildWithCant takes explicit plan poses, profile points, cant points, gauge parameters and pivot. It reuses the 003.5 profile builder. A flat cant profile has two zero heights at 0 and L. The older partial builders supply no gauge, so cant-dependent queries on their output return InvalidInput. No nominal gauge is inferred. The optional OutCantSignMismatch flag reports C4 across arc/ramp overlaps. The ordered validation report belongs to 003.7.

EvaluateFrameRates(FStation, ETrackSide, EOutOfRangePolicy, FTrackCursor*) returns TTrackResult<FTrackFrameRates> with the same defaults and boundary ownership as EvaluateTrackFrame. HeadingRate, PitchRate and CantRate are derivatives of ψ, θ and φ per horizontal station metre. AngularVelocity is the route-local vector ω in rad/m from MATHEMATICS §8. Multiply by signed station speed to obtain rad/s. These values describe the basis of P even under LowRail. The centre offset is |h| U0 / 2 and its derivative can change abruptly at a sign reversal.

Running surfaces use ±e/2 along R. Gauge points use ±G/2 along R and −d_G along U. EvaluateLeftRail and EvaluateRightRail select running surfaces. All rail sides refer to the alignment direction.

## Build 003.7 implementation notes

Use the public `TrackCore/TrackAlignmentBuilder.h` entry point for complete alignments. The private construction helpers support isolated regression fixtures. Supply both profiles in horizontal station metres, even for flat track. For example, a 100 m straight with a 2% grade and zero cant uses the following synthetic data.

```cpp
using namespace Railway::Track;
FTrackAlignmentDesc Desc;
Desc.GaugeParams = {1.435, 1.5, 0.014};
Desc.Horizontal = {{{1, 1}, EHorizontalElementType::Straight, 100}};
Desc.Profile = {{0, 0}, {100, 2}};
Desc.Cant = {{0, 0}, {100, 0}};
FTrackBuildReport Report;
auto Alignment = FTrackAlignmentBuilder::Build(Desc, {}, Report);
```

Read `Report.Issues` even on success. `Field` identifies the input or rule, including for profile points without element IDs. The builder replaces the previous report. A failed build never publishes partial geometry. For explicit imports set `bDeriveStartPoses = false` and provide each element pose. The position and wrapped heading checks apply before publication. Duplicate stations cannot encode elevation or cant steps. A zero-length vertical curve permits only grade changes within `MaxGradeBreak`.

`GetCurvatureJumps()` exposes a read-only span in station order for the lifetime of the alignment. Each entry contains horizontal `Station` and signed `Delta` (after minus before, in 1/m). This list is independent of the optional G2 warning. Use `FindElementById` for persistent references. Cursor serials distinguish runtime instances and are excluded from geometric reproducibility.

## Build 003.10 compatibility

Use the builder descriptions and const alignment queries. FHorizontalElement, FClothoidKnot, FProfileElement and FCantInterval are private storage records. Code that accessed their fields must migrate to GetElement and the Evaluate methods. Relink consumers for the out-of-line alignment destructor. Include and declare dependencies on RailwayDefinitions and RailwayCore explicitly if using them directly.

An equal-curvature clothoid retains its authored type even when evaluation reduces to circular geometry. GetArcRadius returns InvalidInput for that clothoid.
