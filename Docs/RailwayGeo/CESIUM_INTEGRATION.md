# RailwayGeo — optional Cesium integration

Status: Build 005.1 research (proposed). Cesium is **optional** and never a mandatory dependency (GEO-D14). RailwayGeo works without Cesium, without any user account and offline.

> Update 2026-12-24: this document covers Cesium **terrain** as distant background only (005.9, deferred). Aerial imagery on the native Landscape is specified in [RailwayEditor CESIUM_INTEGRATION](../RailwayEditor/CESIUM_INTEGRATION.md) (Build 006.6) and has newer compatibility findings.

## 1. Findings (2026-12-20)

| Topic | Finding | Source |
|---|---|---|
| Licence | cesium-unreal and cesium-native: Apache-2.0 | GitHub licence API |
| UE versions | v2.28.0 added UE 5.8; v2.29.0 requires UE 5.6+; v2.31.0 lists UE 5.6, 5.7, 5.8; latest found v2.32.0 (December 2026) does not mention UE 5.9; policy: three most recent engine versions | Cesium changelog and release pages (see links below) |
| **UE 5.9 compatibility** | **Not available** as of this research → Cesium cannot be used with this project's engine version yet | — |
| Service | Cesium ion (hosted tiles, World Terrain, imagery) requires an account and access token; usage and redistribution follow Cesium ion terms and per-asset licences | Cesium documentation |
| Offline | Possible with self-hosted 3D Tiles / quantized-mesh / imagery from local files or a local server; requires producing tiles (tooling outside the SDK) | Cesium documentation |

## 2. Technical fit

- Cesium uses a **round-planet** ECEF model placed with `CesiumGeoreference` (origin lat/lon/height, ENU tangent frame at the origin). RailwayTrack/RailwayGeo use a **flat route frame** (local TM + physical heights). Their surfaces diverge with distance from the origin: ellipsoid drop 7.8 m at 10 km, 195.6 m at 50 km (GEO-M-ROUTE-04); plus ellipsoidal vs physical height (geoid tens of metres in Germany).
- Consequence: Cesium terrain cannot replace the near corridor; it can serve as **far background** beyond a band where the visual discrepancy is acceptable or compensated.
- Integration design (`RailwayGeoCesium`, separate optional plugin):
  1. Configure `CesiumGeoreference` from `URailwayGeoDefinition` (origin in WGS 84/ETRS89 ellipsoidal height, which requires the geoid conversion of H0 — refuse if unavailable).
  2. Align Cesium's ENU at the origin with the route frame: rotation by heading ψ and the Y-axis convention (ENU right-handed → route frame left-handed).
  3. Hide/clip Cesium tiles inside the corridor bands L0–L2 (mask volume or tile exclusion) and use local DGM there.
  4. Optional curvature compensation for the background (shader offset of d²/2R) — research item.
- RailwayTrack never reads Cesium geometry; collisions on Cesium tiles are not used by railway physics.

## 3. Costs and risks

Plugin is free (Apache-2.0); Cesium ion has free and paid tiers whose terms may change — out of scope for core. Risks: engine-version lag (already the case for 5.9), online dependency for ion data, attribution requirements per dataset, frame mismatch above.

## 4. Decision

GEO-D14: Cesium is a separate optional plugin, planned as sub-build 005.9 only after Cesium supports UE 5.9 and the owner approves (GEO-O12). Local DGM terrain remains the default everywhere.

Sources: [Cesium releases July 2026](https://cesium.com/blog/2026/07/01/cesium-releases-in-july-2026), [December 2026](https://cesium.com/blog/2026/12/04/cesium-releases-in-december-2026/), [changelog](https://cesium.com/learn/cesium-unreal/ref-doc/changes.html), [v2.31.0 release](https://github.com/CesiumGS/cesium-unreal/releases/tag/v2.31.0).
