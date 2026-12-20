# Build 005.2 review register

Four independent role checks were performed by Codex agents. No external approval or merge is implied.

| Reviewer | Finding | Resolution |
|---|---|---|
| RailwayGeo | Definition references and custom version present. Migrated CRS must remain unresolved until confirmed. | Verified real legacy packages, negative validation and the explicit editor assignment. |
| RailwayDefinitions | Registry initially accepted stale terrain manifests. CRS descriptors lacked height and resolution metadata. | Added runtime version and origin hash checks, negative placement tests and descriptor fields. |
| RailwayCore | Geodesy and engine separation consistent. Missing directional ENU sweep, assertion-dependent input reads, floating-point edge rejection in raster view. | Added sweep and NDEBUG guard. Test world-coordinate bounds before clamping fractional indices. |
| RailwayQA | Module graph and cook flags consistent. Risks from changed IDs and nonfinite positions. | Check loaded IDs and transform inputs, verify Shipping linker response and rerun regressions. |

Integration found an Unreal reflection collision with the visual provenance struct. The geographic name is now FRailwayGeoDataProvenance. No existing visual asset type changed. The writer stages three files before publishing and attempts rollback on failure. Process termination and filesystem failures during rollback can still leave files. See [evidence and limits](../BUILD005_02_VALIDATION.md).
