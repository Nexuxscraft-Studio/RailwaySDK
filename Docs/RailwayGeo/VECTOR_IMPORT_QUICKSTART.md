# Vector import quickstart (Build 005.4)

Imports KML, KMZ, GeoJSON, GPX and CSV as **reference data** into a
`URailwayGeoSourceDefinition` (Kind `VectorReference`). The result is drawn
at every route anchor that uses the same GeoDefinition. Reference lines are
never track geometry, and no tracks are created (GEO-D11). Editor only. The
importer and editor modules are not part of cooked games.

## 1. Prerequisites

- A route whose GeoDefinition has a supported geographic reference
  (EPSG 4258, 4937, 4326 or 4979) and a vertical CRS. See
  [EDITOR_QUICKSTART](EDITOR_QUICKSTART.md).
- A per-user **data root**: Editor Preferences > Plugins > Railway Geo Data, or
  `Railway.Geo.Vector.MapDataRoot <Key> <AbsoluteFolder>`. Commandlets and CI
  can pass `-RailwayGeoDataRoot=Key=Path`. Only the key and the relative path
  are stored in assets and reports. Absolute paths are never stored.
- Provenance: provider, product, licence id, attribution, reviewer and
  review/acquisition/download dates (YYYY-MM-DD). Without them nothing is created (`VEC-LICENSE`).

## 2. Window

Tools > Railway > Import Geo Vector Reference (or `Railway.Geo.Vector.Window`).

1. Choose **Route** (or **Geo**), the **File** and its **Data Root**. The file must
   be inside that folder. The "..." button, a pasted path (also in quotation marks)
   and a name relative to the data root all work.
2. **Probe** shows format, stated or assigned CRS, feature counts, heights and diagnostics.
3. Under **Settings** assign the CRS where needed. CSV always needs **Horizontal Crs**.
   It also needs **Vertical Crs** when a Z column is mapped. A GPX `<ele>` value is only
   used after a vertical CRS is assigned. WGS 84 sources on an ETRS89 route require
   **Accept WGS84/ETRS89 Approximation** (EPSG:1149 null transformation, 1 m default).
4. **Import** creates and saves the asset atomically, then draws it.
   **Reimport Existing** is a no-op unless the file hash, settings, importer
   version or route origin changed. **Draw Existing** and **Clear Drawing** control the
   debug view.

![Import window](Build005_04/import_window.jpg)

## 3. Console

    Railway.Geo.Vector.Probe <AbsoluteFile> [Key=Value ...]
    Railway.Geo.Vector.Import <RouteOrGeo> <DataRootKey> <RelativeFile> <Folder> <Id> [Key=Value ...] [Draw=1]
    Railway.Geo.Vector.Reimport <GeoSource> [Force=1] [Save=1] [Key=Value ...]
    Railway.Geo.Vector.Draw <GeoSource> [Seconds]     Railway.Geo.Vector.Clear
    Railway.Geo.Vector.Report <GeoSource>             Railway.Geo.Vector.Corridor <GeoSource> <FeatureId> <HalfWidthM> [Draw=1]

Keys (case-insensitive, `%XX` decoding for spaces, `;` and `,`): `Format`, `Crs=EPSG:n`,
`Vertical=EPSG:n`, `AcceptApprox`, `Accuracy`, `LegacyCrs`, `Skip`, `Path`, `Densify`,
`Delimiter`, `Decimal`, `Header`, `X`, `Y`, `Z`, `Id`, `Name`, `Lines`, `Grid=<Key>/<rel>`,
`GridSha`, `DisplayName`, and the provenance keys `Provider`, `Product`, `Url`,
`LicenseScheme`, `License`, `LicenseUrl`, `Attribution`, `Reviewer`, `ReviewDate`,
`Acquired`, `Downloaded`, `Commercial`, `Redistribution`, `Notes`.

Example: semicolon CSV with decimal comma in UTM 32N with DHHN2016 heights:

    Railway.Geo.Vector.Import /Game/Route/MyRoute.MyRoute Survey line.csv /Game/Route/Geo Line
      Crs=EPSG:25832 Vertical=EPSG:7837 Delimiter=%3B Decimal=%2C X=E Y=N Z=H Id=id Lines=1
      Provider=... License=... Attribution=... Reviewer=... ReviewDate=2026-01-01
      Acquired=2026-01-01 Downloaded=2026-01-01 Draw=1

`Report` prints every feature with source coordinates, route metres, world
centimetres per matching anchor and the inverse latitude/longitude.

## 4. Height rules

| Source | Height interpretation | Used when |
|---|---|---|
| KML `altitudeMode absolute` | EGM96 (EPSG:5773) | a registered 5773 → route vertical operation exists, otherwise warning and 2D |
| KML clamp/relative modes | ignored (`KML-ALTITUDE-IGNORED`) | never |
| GeoJSON third coordinate | WGS 84 ellipsoidal (RFC 7946) | a GCG2016 grid with matching SHA-256 is configured (`Grid`, `GridSha`) |
| GPX `<ele>` | LocalUnspecified | a vertical CRS is assigned |
| CSV Z column | assigned vertical CRS (mandatory) | always, else refused |

A missing height stays missing (no `HasSourceHeight` flag, route Z 0 at the
origin height, part `bHasRouteHeight` false). A height of 0 is a real value.
A part that mixes vertices with and without height uses no heights (`VEC-HEIGHT-PARTIAL`).

## 5. What is refused

DTD/entities (XXE), UTF-16, more than 64 XML levels or 10 million elements,
KMZ with ZIP64, encryption, multi-volume, absolute or `..` entries, duplicate
entries, CRC errors, inflated size above 2 GB or ratio above 100:1. Also refused:
open or self-intersecting rings, non-finite or out-of-range coordinates, CSV
without CRS, legacy GeoJSON `crs` without confirmation, and assigned CRS that conflict with
KML/GPX/GeoJSON. `NetworkLink`, overlays, models and external `href` are
reported and never followed. Invalid features are only skipped with explicit `Skip=1`, which
reports each skipped feature. Geometry is never repaired silently.
