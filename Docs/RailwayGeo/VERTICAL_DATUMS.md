# RailwayGeo — vertical reference systems

Status: Build 005.1 specification (proposed). Registry facts were read from the proj.db shipped with UE 5.9 (EPSG v10.076, 2022-08-31; UE-G04). Licence facts are from the publishers' pages linked in [SELKETALBAHN_REFERENCE §2](SELKETALBAHN_REFERENCE.md) (assessment in §3).

## 1. Height kinds

| Kind | Reference surface | Relation | Typical source |
|---|---|---|---|
| Ellipsoidal height h | Ellipsoid of the geodetic datum (GRS80 for ETRS89) | geometric | GNSS, ECEF, Cesium, some LiDAR deliveries |
| Orthometric height H | Geoid (equipotential surface) | h = H + N | EGM96/EGM2008-based heights, many national systems |
| Normal height H_N | Quasigeoid (height anomaly ζ) | h = H_N + ζ | Germany DHHN2016/DHHN92, many European systems |
| Normal-orthometric | historic hybrids | system-specific | DHHN85 (NN), legacy data |
| Local / unknown | none | — | CAD, fictional routes, undocumented files |

Physical heights (H, H_N) follow gravity; water flows from higher to lower values. Ellipsoidal heights do not. In the Harz region the difference between h and H_N is several tens of metres, so mixing them is a gross error, not a precision issue. (The synthetic grid in GEO-M-VERT-01 uses 39 m only as a plausible magnitude; it is not GCG2016 data.)

## 2. Germany

| System | EPSG | Kind | Note |
|---|---|---|---|
| DHHN2016 height ("NHN") | 7837 | normal height | Current official system; heights "m ü. NHN" |
| DHHN92 height | 5783 | normal height | Predecessor (unified network after reunification); also written "m ü. NHN" |
| DHHN85 height (NN) | 5784 | normal-orthometric | Former West German system |
| SNN76 height ("HN") | 5785 (present in proj.db v10.076) | normal height | Former GDR system; legacy data in Sachsen-Anhalt/Thüringen may still use it |

- Official DGM1 for Sachsen-Anhalt declares EPSG:25832 + DE_DHHN2016_NH (AdV metadata; [SELKETALBAHN_REFERENCE](SELKETALBAHN_REFERENCE.md)).
- The link between ETRS89 ellipsoidal heights and DHHN2016 is the quasigeoid **GCG2016** of the BKG (stated accuracy 1 cm in flat areas, 2 cm in high mountains). proj.db v10.076 lists the transformation **EPSG:9925 "ETRS89 to DHHN2016 height (1)"**, grid `GCG2016.txt`, accuracy 0.02 m, source CRS EPSG:4937 — but no PROJ-data grid alternative is registered in that database version (v10.076 / PROJ_DATA 1.12), and the UE plugin ships no German grids (UE-G04). Newer PROJ-data releases may provide a converted grid; 005.3 checks the current PROJ-data before building own conversion tooling. Using GCG2016 therefore needs (a) the BKG file, (b) conversion to a PROJ-readable grid (GTX or GeoTIFF) or an own grid reader, (c) registration in the project's PROJ search path. Planned for 005.3, not done here.
- GCG2016 licence: BKG Open Data, **CC BY 4.0**, attribution "© BKG (year) CC BY 4.0" with links; commercial use allowed under the attribution condition. It may be redistributed with attribution; RailwayGeo still does **not** commit it to this public repository (size, versioning, GEO-O10) — consumers download it and register its hash.

## 3. International

Supported through the same model, data-driven via EPSG codes: EGM96/EGM2008 heights (geoid, global), EVRF2007/EVRF2019 (European, normal heights; proj.db holds DHHN2016→EVRF2019 transformations EPSG:9435/9436/9555/9556), national systems (e.g. NAVD88, AHD, Ordnance Datum Newlyn). Each requires its own grid or transformation, chosen explicitly; there is no global default. Tide-related, mean-tide versus tide-free variants are distinguished by their EPSG entries.

## 4. Data model — GEO-D05

```cpp
// GeoCore (engine-free)
enum class EHeightKind : std::uint8_t { None, Ellipsoidal, Orthometric, Normal, NormalOrthometric, LocalUnspecified }; // same order as ERailwayHeightKind; convert by switch only
struct FVerticalCrs {
    std::string Authority;     // "EPSG", "" for local
    std::string Code;          // "7837", "5783", "3855" (EGM2008), ... empty = none
    EHeightKind Kind = EHeightKind::None;
    std::string Name;          // display only, never parsed for semantics
};
struct FHeightTransformRef {   // how a source height was or will be converted
    FVerticalCrs From, To;
    std::string  Method;       // e.g. "EPSG:9925"
    std::string  GridId;       // e.g. "GCG2016", resolved via a registered resource with SHA-256
    double       AccuracyM;    // stated accuracy (0.02 for EPSG:9925)
};
```

- Horizontal and vertical CRS are separate fields everywhere (definitions, sources, tiles). A compound EPSG code (e.g. EPSG:9518 "WGS 84 + EGM2008 height") is decomposed at import into its parts.
- The route has exactly one vertical CRS (`URailwayGeoDefinition.VerticalCrs`). Route-frame Z = H − H0 in that CRS. All sources are converted into it during import; the conversion is recorded in the tile/source provenance.
- `LocalUnspecified` is allowed for fictional routes and for authored heightmaps whose heights are already route-frame Z; it is never mixed with geographic sources in one terrain.

## 5. Rules — GEO-D06

1. A missing or unrecognised vertical CRS stops the import of heights with `EGeoImportStatus::VerticalCrsUnknown`. The user may assign one explicitly (recorded as `AssignedByUser` with a note); there is no automatic guess, not even "Germany ⇒ DHHN2016".
2. A conversion that needs an unavailable grid fails (`EGeoImportStatus::GridUnavailable`); it never falls back to a null transformation.
3. A null vertical transformation is allowed only between CRS that the registry declares equivalent, or when the user accepts it explicitly with an accuracy value (recorded).
4. Accuracy is propagated: tile metadata carries the root-sum-square of source accuracy, transformation accuracy and resampling estimate (VALIDATION_AND_TESTS §2).
5. KML altitudes are interpreted only for `absolute` altitude mode. OGC KML 2.2 defines them relative to sea level (WGS 84 EGM96 geoid), so they are imported as EGM96 heights (EPSG:5773), class `Approximate`, and need an explicit vertical conversion to the route vertical CRS before any profile use; they never feed terrain. GeoJSON third coordinates are heights above the WGS 84 ellipsoid (RFC 7946 §4), also `Approximate` because the WGS 84 realization is unknown. GPX `<ele>` has no stated datum ⇒ `LocalUnspecified` until the user assigns one.
6. LAS files often lack a vertical CRS VLR. The import requires the user or the source definition to supply it (official metadata). Point heights stay in their source CRS until gridding; conversion happens on gridded or sampled values.

## 6. Existing `VerticalDatum` string migration

Schema 1 stores a free string. Migration to schema 2 (DATA_DEFINITIONS §3.2) maps only exact `EPSG:<int>` tokens (state `MigratedFromToken`, confirmed by the editor validator through the registry) and leaves anything else `Unresolved`; the original text is kept in `LegacyVerticalDatumText`. Names such as "NHN" or "DHHN2016" are **not** mapped in runtime code ("m ü. NHN" is used for both DHHN92 and DHHN2016, and country tables do not belong in reusable modules); an editor-only migration tool may suggest candidates from a data table for user confirmation. `ElevationMeters` keeps its value and is interpreted in the resolved CRS.

## 005.3 offline grid registration

The [PROJ catalog](https://cdn.proj.org/) lists de_bkg_gcg2016.tif for EPSG:10283
to 7837. That realization and resource are not automatically substituted for
the installed database operation. For the explicit ETRS89 grid path, obtain the
licensed BKG ASCII node list and record version, attribution and source digest.
Use Python 3 to run the following outside the content tree.

    python Scripts/Convert-GCG2016.py GCG2016v2023.txt local-grid.bin

Pass the output filename and printed SHA-256 to FCrsOperationPolicy as documented
in [dependencies](THIRD_PARTY_DEPENDENCIES.md). The converter checks regular
north-to-south rows and west-to-east columns using the [BKG ASCII specification,
§6.2](https://sgx.geodatenzentrum.de/web_public/gdz/dokumentation/eng/quasigeoid_eng.pdf).
It preserves 999999 as missing. Unknown accuracy, incomplete coverage and absent
grids must remain visible to callers. No grid is included.
