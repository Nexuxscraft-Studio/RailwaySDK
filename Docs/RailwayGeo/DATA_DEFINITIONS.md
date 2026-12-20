# RailwayGeo — data definitions

Status: Build 005.1 specification (proposed, revised after the RailwayDefinitions review DEF-REV-1…27). The owner approved GEO-O01 and GEO-O02 for 005.2. See [migration steps](EDITOR_QUICKSTART.md). Conventions follow the Build 002 contract ([ARCHITECTURE.md](../../ARCHITECTURE.md) "Build 002 data contract"): primary asset ID = first class below `URailwayDefinition` + `DefinitionId`; reflected doubles carry SI units in their names (no centimetres in definitions); `Validate` is load-free; `IsDataValid` only resolves soft references. UE serialization behaviours cited here (delta serialization against the CDO, custom versions, `_DEPRECATED` properties) are engine conventions that 005.2 must confirm with load/resave automation tests (GEO-T-DEF-*).

## 1. Asset matrix — GEO-D12

| Candidate | Decision | Reason |
|---|---|---|
| `URailwayGeoDefinition` | **Keep**, schema 1 → 2 (additive + migration) | Already referenced by every route |
| `URailwayCoordinateSystemDefinition` | **No asset** → `FRailwayCrsReference` struct | A CRS is a registry entry, not an authored asset |
| `URailwayGeoSourceDefinition` | **New primary asset, editor-only** (`bIsEditorOnly=True` in the scan rule) | Import state of one dataset (files, hashes, settings, provenance); listed and discovered in the editor; never cooked. The runtime needs only attributions, which are snapshotted into the terrain definition |
| `URailwayTerrainDefinition` | **New primary asset, cooked** | Corridor, levels, tile grid, Landscape parameters, source priority, attribution snapshot, reference to derived runtime data |
| `URailwayTerrainTileDefinition` | **No asset** → records in a versioned manifest | Thousands of tiles |
| `URailwayPointCloudDefinition` | **No asset** → GeoSource with `Kind = PointCloud` | Same provenance needs |
| `URailwayGeoImportSettings` | **No asset** → per-kind settings in the source (`FInstancedStruct` keyed by `Kind`) | Settings belong to the dataset they produced |
| `URailwayTerrainDataAsset` | **New cooked data container** (`UDataAsset`, not a primary definition type) in RailwayDefinitions: bulk tile data + manifest, written only by RailwayGeoEditor, read by RailwayGeo; its interface uses engine/std types only | Derived runtime tiles need a cooked home; defining it in RailwayDefinitions keeps the `TSoftObjectPtr` from the terrain definition acyclic (QA-REV-3) |

Result: one migrated and two new primary asset types plus one cooked data container; part of GEO-O02.

## 2. Shared types (RailwayDefinitions, `Public/RailwayGeoDefinitionTypes.h`)

All USTRUCTs use `USTRUCT(BlueprintType)` + `GENERATED_BODY()`; fields follow Build 002: `UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = ...)` (read-only Blueprint visibility like existing fields; no new functions, consistent with "no new Blueprint interfaces"); derived fields `VisibleAnywhere` and, where import-only, inside `WITH_EDITORONLY_DATA`.

```cpp
UENUM() enum class ERailwayCrsKind : uint8 { None, Geographic2D, Geographic3D, Geocentric, Projected, Vertical, Engineering };
// Same order as GeoCore Railway::Geo::EHeightKind; conversion only by explicit switch (never static_cast).
UENUM() enum class ERailwayHeightKind : uint8 { None, Ellipsoidal, Orthometric, Normal, NormalOrthometric, LocalUnspecified };
UENUM() enum class ERailwayCrsResolution : uint8 { Unresolved, MigratedFromToken, AssignedByUser, Resolved };

USTRUCT(BlueprintType) struct FRailwayCrsReference {
    FString Authority;              // "EPSG", "IGNF", "ESRI", "OGC"; empty for None/Engineering
    FString Code;                   // "4258", "CRS84"; must be a positive integer when Authority == "EPSG"
    FString Wkt2;                   // optional; authoritative when Code is empty and Kind != None
    ERailwayCrsKind Kind = ERailwayCrsKind::None;
    ERailwayHeightKind HeightKind = ERailwayHeightKind::None;    // vertical CRS only
    bool    bHasCoordinateEpoch = false;
    double  CoordinateEpochYear = 0.0;                          // decimal year, valid only with the flag
    ERailwayCrsResolution Resolution = ERailwayCrsResolution::Unresolved;
    FString CachedName;             // display only, never parsed
};

USTRUCT(BlueprintType) struct FRailwayGeoDataProvenance {
    FString Provider, ProductName, SourceUrl;      // SourceUrl must not contain tokens/credentials (validated: no '?token=', no userinfo)
    ERailwayLicenseIdScheme LicenseIdScheme;       // SPDX | Official | Proprietary
    FString LicenseId, LicenseUrl;                 // "CC-BY-4.0" (SPDX), "dl-de/by-2-0" (Official)
    FString Attribution;                           // verbatim legal text: FString, excluded from localization gathering
    bool    bCommercialUseAllowed = false, bRedistributionAllowed = false;  // as stated by the licence
    FString LicenseReviewedBy, LicenseReviewDate;  // reviewer confirms; ISO 8601 date
    FString AcquisitionDate, DownloadDate;         // ISO 8601 (YYYY or YYYY-MM or YYYY-MM-DD), checked load-free
    FString Notes;
};

USTRUCT(BlueprintType) struct FRailwayGeoFileEntry {
    FString RelativePath;           // relative to the source's DataRoot; path rules §7.1
    FString Sha256;
    int64   SizeBytes = 0;
};
```

## 3. `URailwayGeoDefinition` schema 2

### 3.1 Fields

Existing fields keep names and units (`LatitudeDegrees`, `LongitudeDegrees`, `ElevationMeters`, `HeadingRadians`). New fields:

| Field | Type | Unit | Migrated value | Validation |
|---|---|---|---|---|
| `bHasGeographicReference` | bool | — | true | false ⇒ conditional matrix §3.4 |
| `GeographicCrs` | `FRailwayCrsReference` | — | Unresolved (datum of lat/lon was never stated) | Geographic2D/3D, Resolved or AssignedByUser |
| `VerticalCrs` | `FRailwayCrsReference` | — | exact `EPSG:<int>` token in `VerticalDatum` → Authority/Code with `MigratedFromToken`; anything else Unresolved | Vertical, Resolved or AssignedByUser |
| `ReferenceProjectedCrs` | `FRailwayCrsReference` | — | exact `EPSG:<int>` in `CRS` → Authority/Code, `Kind = None`, `MigratedFromToken` (kind is resolved by the editor validator through the registry) | optional; wizard/import default only, never the route frame |
| `LegacyCrsText`, `LegacyVerticalDatumText` | FString, VisibleAnywhere | — | verbatim schema-1 strings | kept until the owner-approved cleanup (§3.2) |
| `OriginHeightSource` | enum {Unknown, OfficialSurvey, SampledFromSource, AssignedByUser} + `OriginHeightNote` FString | — | Unknown | new geographic routes: not Unknown; migrated: warning only (QA-REV-21) |
| `RouteProjectionScaleMode` | enum {Ellipsoid, GroundAtOrigin} | — | Ellipsoid | — |
| `RouteProjectionScaleFactor` | double | — (ratio) | 1.0 | finite, 0.999 < K0 < 1.001; equals 1.0 for Ellipsoid |
| `ScaleFactorSource` | FString, VisibleAnywhere | — | "schema 1 migration" | for GroundAtOrigin: records h0_ell, R_G, geoid/transformation id used, or "user-accepted approximation" |
| `bOriginLocked` | bool, VisibleAnywhere | — | true | default **false** for new assets; set only by the wizard and "Change Route Origin"; `CanEditChange` guard (EDITOR_INTEGRATION §4) |
| `OriginGroupHash` | FString, VisibleAnywhere | — | computed at migration | recorded at lock time; `Validate` fails if the origin group no longer matches (catches Python/C++/paste bypassing `CanEditChange`) |

Removed from the previous draft: `UnrealWorldOffsetCm` (route placement is the single RailwayTrack `RouteToWorld` transform, COORDINATE_SYSTEMS §5), `Terrain` and `DefaultSources` (references point one way only, §5), `OriginEllipsoidalHeightMeters` (replaced by the stored, locked `RouteProjectionScaleFactor` plus its source record — GEO-REV-1, DEF-REV-11).

Origin group (all fields that define the route-frame ↔ geography mapping, protected by `bOriginLocked` and changed only through the migration tool): `LatitudeDegrees`, `LongitudeDegrees`, `ElevationMeters`, `HeadingRadians`, `GeographicCrs`, `VerticalCrs`, `RouteProjectionScaleMode`, `RouteProjectionScaleFactor`. The factor is computed once by the editor (k0 = 1 + h0_ell/R_G, R_G = √(M0·N0) at φ0) and **never recomputed on load**. If no quasigeoid/geoid transformation is available, GroundAtOrigin is refused unless the user accepts an approximation, which is recorded in `ScaleFactorSource`. Changing the origin group never edits track data (route frame is authoritative); the migration tool re-derives geo-derived data (terrain tiles, reference lines) only.

### 3.2 Schema detection and migration — DEF-REV-1/2/4/13/14

- A registered custom version `FRailwayDefinitionsCustomVersion` (`FCustomVersionRegistration`, `Ar.UsingCustomVersion` in `URailwayGeoDefinition::Serialize`) identifies the on-disk schema. `PostLoad` reads `GetLinkerCustomVersion`; packages saved before the version exists are schema 1. `SchemaVersion` stays a visible field, but its CDO default is not used for detection (delta serialization would make old assets look new).
- **Frozen origin-group defaults** (QA-REV-9): delta serialization does not store values equal to the CDO default, so the C++ defaults of every origin-group field and of `bHasGeographicReference`, `bOriginLocked`, `OriginHeightSource` never change after 005.2 ships (`RouteProjectionScaleMode = Ellipsoid`, `RouteProjectionScaleFactor = 1.0`, `bOriginLocked = false`). The wizard sets the GEO-O07 default for new routes explicitly. Changing a default requires a new custom version with an explicit PostLoad fixup. `PostLoad` sets `SchemaVersion = 2` after the in-memory migration. Test GEO-T-DEF-10.
- UE 5.9 rejects a newer version of a registered GUID. An unknown GUID has different behavior. The 005.1 Asset Registry skipped the package, but direct loading produced a warning and returned the object. For persistent uncooked editor saves, GeoDefinition now disables delta serialization for its own Serialize call so even a value equal to the CDO stores SchemaVersion 2. A 005.1 direct validator then rejects the incompatible schema. A registry-wide scan alone cannot enforce this. **Never resave schema-2 route content with an older build.**
- Base validation gets `virtual int32 GetCurrentSchemaVersion() const` (default 1; GeoDefinition returns 2); `Validate` checks `SchemaVersion == GetCurrentSchemaVersion()`. Other 14 types are unchanged; the existing test that rejects 2 for them keeps passing.
- Deprecated properties: `CRS` → `CRS_DEPRECATED`, `VerticalDatum` → `VerticalDatum_DEPRECATED` with `UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "..."))`; class names unchanged, so no redirector. `PostLoad` copies them verbatim into `LegacyCrsText`/`LegacyVerticalDatumText` (which are saved) and performs the token mapping in memory.
- Token mapping in runtime code is limited to exact `EPSG:<int>` strings. Country-specific names (`DHHN2016`, `NHN`, …) are **not** mapped in code: "m ü. NHN" is used for DHHN92 and DHHN2016 alike. An editor-only migration tool in RailwayGeoEditor may offer data-table-driven suggestions; the user confirms (`AssignedByUser`).
- `PostLoad` never calls `MarkPackageDirty` (cooks, commandlets, async loads). The editor validator reports "needs resave/migration"; an explicit "Migrate Geo Definitions" command or Resave Packages performs it.
- Deprecated properties are removed only after a resave of all consumer content with a recorded check (owner-approved cleanup); the Legacy* fields keep the text either way.

### 3.3 Consumer impact

All existing GeoDefinitions will fail validation after 005.2 until `GeographicCrs` and `VerticalCrs` are resolved (the Build 002 test asset uses `CRS = "Synthetic"`, `VerticalDatum = "Local"`, which become Unresolved, or `bHasGeographicReference = false` for synthetic routes). 005.2 must document the steps for consumers (HSB project): open validator, assign CRS, run migration command, resave. Root ARCHITECTURE's "registers all nine types" sentence is updated in 005.2 (DefaultGame.ini already lists 15, then 17).

### 3.4 Conditional validation matrix

| `bHasGeographicReference` | Required | Ignored | Allowed vertical kinds |
|---|---|---|---|
| true | lat/lon ranges, finite elevation/heading, GeographicCrs + VerticalCrs resolved, scale factor rules | — | Ellipsoidal is rejected as route vertical CRS (route Z must be physical) unless explicitly accepted for a test route |
| false | finite heading (used only for map north arrow, may be 0) | lat/lon, CRS fields, scale mode | `LocalUnspecified` |

The Build 002 rule "a route requires a geographic origin" becomes "a route requires a Geo definition, which may be non-geographic".

## 4. `URailwayGeoSourceDefinition` (new, editor-only)

| Field | Type | Notes |
|---|---|---|
| `Kind` | enum {TerrainRaster, SurfaceRaster, PointCloud, VectorReference, Orthophoto, GeoidGrid} | DGM = TerrainRaster, DOM = SurfaceRaster |
| `HorizontalCrs`, `VerticalCrs` | `FRailwayCrsReference` | From file, official metadata or user (`AssignedByUser`) |
| `Provenance` | `FRailwayGeoDataProvenance` | Required |
| `DataRoot` | FName | Key into per-user editor config (`EditorPerProjectUserSettings`), mapping to a local folder; never cooked, never absolute in the asset |
| `Files` | `TArray<FRailwayGeoFileEntry>` | Manifest with hashes; files outside `Content/`, not committed |
| `Settings` | `FInstancedStruct` (Raster/PointCloud/Vector settings by `Kind`) | Only the matching struct type is accepted |
| `NominalResolutionMeters` | double + `bHasNominalResolution` | e.g. 1.0 for DGM1 |
| `StatedVerticalAccuracyMeters`, `StatedHorizontalAccuracyMeters` | double + `bHas…` flags | From publisher metadata; no flag = unknown |
| `BoundsInSourceCrs` | FBox2D (double) | Computed at import |
| `ImportReportKey` | FString | Relative to DataRoot or a derived-cache key; same path rules |
| `ImporterVersion`, `SettingsHash` | int32, FString | Reimport triggers |

Primary asset id `RailwayGeoSourceDefinition:<DefinitionId>`. Scan rule (host DefaultGame.ini, same format as the existing 15):
`+PrimaryAssetTypesToScan=(PrimaryAssetType="RailwayGeoSourceDefinition",AssetBaseClass="/Script/RailwayDefinitions.RailwayGeoSourceDefinition",bHasBlueprintClasses=False,bIsEditorOnly=True,Directories=((Path="/Game/Railway")),Rules=(CookRule=NeverCook))`. Consumers register their own scan roots.

## 5. `URailwayTerrainDefinition` (new, cooked)

| Field | Type | Unit | Notes |
|---|---|---|---|
| `Geo` | `TSoftObjectPtr<URailwayGeoDefinition>` | — | Required; the only Geo↔Terrain link |
| `Sources` | ordered `TArray<FRailwayTerrainSourceUse>`, inside `WITH_EDITORONLY_DATA` | — | `TSoftObjectPtr<URailwayGeoSourceDefinition>` + priority + allowed levels + clip polygon; never cooked (EDITOR_INTEGRATION §12) |
| `Attributions` | `TArray<FRailwayGeoDataProvenance>` | — | Snapshot written by the generator; cooked; used for credits/map |
| `Corridor` | `FRailwayCorridorSpec` | m | centreline source (reference-line or alignment polyline export), half-widths per band |
| `Levels` | `TArray<FRailwayTerrainLevel>` | m | cell size, tile samples, band outer distance (`bHas` flags, no zero sentinels) |
| `TileOriginRouteMeters` | FVector2D (double) | m | grid anchor in route frame |
| `LandscapeSettings` | `FRailwayLandscapeSettings` | quads, ratios | quads per section, sections, components per block, Z policy per seam group, material |
| `RuntimeData` | `TSoftObjectPtr<URailwayTerrainDataAsset>` | — | derived runtime tiles and manifest (§1, §6.2); cooked through the terrain definition's asset-manager dependencies (verified by GEO-T-UE-SHIP-01) |
| `ManifestHash`, `SettingsHash` | FString | — | |

Primary asset id `RailwayTerrainDefinition:<DefinitionId>`; scan rule as above with `bIsEditorOnly=False`. A route selects a terrain through an optional `TSoftObjectPtr<URailwayTerrainDefinition> Terrain` on `URailwayRouteDefinition` (additive field), so a route can switch terrain without touching its origin. The former `HeightPolicy` enum is removed: GEO-D11 is binding, not a choice.

## 6. Derived data

### 6.1 Manifest format

Header: `Format = "RailwayTerrainManifest"`, `FormatVersion`, `HashAlgorithm = "SHA-256"`, `Units = "m"`, route vertical CRS, grid spec (origin, levels), GeoDefinition origin-group hash, source settings hashes, generator version. Unknown versions are rejected (same rule as RailwayRendering conversion data). Records: `{Level, Ix, Iy, ContentHash, RelativeFile, bHasZRange, MinZ, MaxZ, AccuracyRssM, Flags (HasNoData, Filled, Approximate)}`.

### 6.2 What is cooked

| Data | Location | Cooked |
|---|---|---|
| Raw source files | DataRoot (per-user, outside the project) | never |
| GeoSource assets | `/Game/Railway/...` | never (editor-only type) |
| Terrain tiles for runtime height queries/far meshes | `URailwayTerrainDataAsset` assets with bulk data under the scanned content root | yes |
| Generated Landscape actors | level / World Partition cells | yes (normal level content) |
| Manifest | inside the terrain data asset | yes |

## 7. Validation

### 7.1 Load-free (`Validate`)

Enum consistency, finite numbers, CRS kinds per §3.4, EPSG codes are positive integers, epoch flag consistency, `RouteProjectionScaleFactor` rules, provenance completeness (licence id, scheme, attribution, ISO dates, URL without credentials), path rules (reject drive letters, UNC, leading `/` or `\`, `..` segments, empty, backslashes — normalized forward slashes only), levels monotone and nested, settings struct matches `Kind`.

### 7.2 `IsDataValid` (RailwayDefinitions)

Only resolves soft references (Geo, Sources, RuntimeData), as Build 002 does. No registry, no file IO.

### 7.3 Editor validators (RailwayGeoEditor, `UEditorValidatorBase` subclasses)

CRS codes exist in the registry and have the right kind (reports `MigratedFromToken` entries; resolving them is the explicit "Resolve CRS" action or migration command, EDITOR_INTEGRATION §4 — validators are read-only), migration needed, route consistency (`Route.Terrain.Geo == Route.Geo`; terrain manifest origin-group hash equals the GeoDefinition's `OriginGroupHash`, else error "terrain out of date"; QA-REV-10), DataRoot mapping present (missing mapping or files ⇒ **warning** "data not available locally", because CI and other machines have no licensed data), hash mismatch of present files ⇒ error, manifest tile keys unique, manifest version known, scale-factor source consistent with origin group. RailwayDefinitions never includes RailwayGeo or RailwayGeoImport headers (no cycle, CORE-REV-2/DEF-REV-5).

## 8. Reimport behaviour

1. Reimport compares file hashes, importer version and `SettingsHash`; unchanged ⇒ no work.
2. Changed source ⇒ affected tiles invalidated by bounds; tile content hashes change only if samples change.
3. Generated Landscapes carry the manifest hash; user edit layers are never overwritten (regenerate replaces only the generated layer).
4. A missing source file is reported (warning locally unavailable / error if the manifest says it must exist on this machine), never silently removed.

## 9. Tests (planned, 005.2)

GEO-T-DEF-01 schema-1 package load (custom version absent) → migrated fields in memory, Legacy* filled; GEO-T-DEF-02 exact EPSG token → `MigratedFromToken`; GEO-T-DEF-03 unknown token stays Unresolved with legacy text; GEO-T-DEF-04 resave/reload round trip keeps legacy text and new fields; GEO-T-DEF-05 newer custom version rejected by an older-version simulation; GEO-T-DEF-06 per-class schema check (others still reject 2); GEO-T-DEF-07 path rule rejection cases; GEO-T-DEF-08 conditional matrix for `bHasGeographicReference = false`; GEO-T-DEF-09 no package dirtying during PostLoad in a commandlet; GEO-T-DEF-10 CDO defaults of the origin group equal the frozen constants and a schema-2 asset saved with defaults reloads with the same geographic meaning; GEO-T-DEF-11 route/terrain/geo mismatch and stale manifest origin hash are reported by the validator and refused by `InitializeFromRoute`; GEO-T-DEF-05 additionally runs in a build without the custom-version GUID registered, if feasible.
