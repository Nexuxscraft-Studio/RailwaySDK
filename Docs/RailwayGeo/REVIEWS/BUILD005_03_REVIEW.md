# Build 005.3 review

**QA recommendation: draft for owner review.** Runtime math, synthetic height
handling, editor round trips and Win64 packaging passed the [checks](../BUILD005_03_VALIDATION.md).
Keep real vertical accuracy unqualified until verified against authoritative
points. Do not assign EPSG:9925 accuracy to bilinear interpolation.

Independent QA compared a temporary MSVC harness to the live PROJ 9.1.1 probe.
In addition to the repository points, the Cartesian sweep used latitudes
−79, −50, 0, 34, 66, 83°, origin latitude shifted by +0.5°, central meridians
−179.5, 12, 179.5°, wrapped offsets 0, ±0.01, ±1, ±9.99°, K0 1 and 1.0002,
GRS80, H/H0 215/50 m and headings 0, 0.77, π/2, 3.14159, 5.854 rad.
The ±10° edge smoke also passed. The measured errors are below the existing
limits. The local TM scale and convergence remain location-dependent.

QA identified stale editor snapshots after asset edits. The probe now calls
RegisterRoute each time. Native callers must refresh after edits. World transforms
remain live, per world and route ID. Custom ellipsoids require explicit GeoCore
construction. No unsupported CRS is silently mapped to WGS84.

The lead reviewed module separation, operation policy, orientation signs,
grid ordering, hash validation and cooked manifests. The [notices](../THIRD_PARTY_DEPENDENCIES.md)
cover the installed dependency set. Owner items are editor distribution terms
(GEO-O11), future platform supply (GEO-O03), wizard scale default (GEO-O07)
and grid distribution (GEO-O10). No approval to distribute grids is assumed.
Vertical testing uses synthetic data. Missing resources fail closed.
A second independent editor integration review and clean Shipping exit remain open.
