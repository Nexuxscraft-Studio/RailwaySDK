# RailwayGeo 005.2 editor quickstart

Use a UE 5.9 Development Editor build. For an automated, synthetic example see [validation](BUILD005_02_VALIDATION.md). The fixture creates a World Partition level and a linked route set in a disposable project.

1. Choose File → New Level → Empty Open World. Save the map. Leave its anchor outside runtime data layers.
2. In the Content Browser under `/Game/Railway`, create a Data Asset of class RailwayGeoDefinition. Assign a unique DefinitionId and DisplayName. For a purely local test clear Has Geographic Reference. For a geographic route supply measured latitude and longitude in degrees, physical elevation in metres, origin height source, and heading in radians clockwise from true north toward route +X. Use explicitly confirmed geographic and vertical references with the correct Kind, Resolution and physical HeightKind. Never infer them from a projected code.
3. Create RailwayTerrainDefinition, give it an ID and name and set Geo. Create RailwayRouteDefinition with its own ID and name. Set Geo to the same asset and Terrain to the terrain definition. Terrain is optional. No terrain mesh is generated.
4. Place Railway Route Anchor, set Route and retain unit scale. Use yaw only with Landscape. The actor transform is RouteToWorld in Unreal centimetres. Add another anchor only with a different route ID. Validate the assets and map, save, reopen and run PIE.
5. Existing track hosts still require manual alignment. Select them and run `Railway.Geo.CheckSelected MyRouteId` in the Output Log. This compares transforms without moving actors.

For programmatic creation use `IGeoAssetWriter::Get().CreateRouteSet` with three templates and an unused package destination. Creation saves the linked set and locks the origin. Creation is not undoable. Manual authoring requires a native `LockOrigin()` call at finalization. A mismatch after locking invalidates the definition.

## Migrating an existing route

**Use 005.2 or newer for all saves after migration.** An older editor may open a schema-2 asset with a warning and discard fields on save. Its registry can skip the file entirely, even when a batch validation reports success. Keep a versioned backup before migration. If you saved Geo assets with the first 005.2 draft, resave them with this revision to persist the visible schema marker.

Opening a schema-1 asset migrates it in memory. Its legacy text is retained. An exact EPSG token still requires verification. Use Validate Assets, then prepare a separate valid Geo definition with the confirmed references. In the Output Log run

```text
Railway.Geo.ResolveCrs /Game/Railway/Old.Old /Game/Railway/Confirmed.Confirmed
```

This fills only missing geographic and vertical assignments, in a transaction. Check the displayed origin, document the height source, validate and explicitly save. Reopen to verify. Leave unknown references unresolved until authoritative metadata is available. The command does not reproject coordinates or unlock the origin. A local-only legacy route needs a separately authored local Geo definition and an explicit relink.

## 005.3 geographic probe

Follow steps 1–4 with an identity anchor, geographic reference enabled, origin
51° N, 9° E, H = 200 m assigned by user, heading 0 rad, Ellipsoid scale 1.
Set Authority EPSG and Resolution AssignedByUser on both references. Use code
4258 with Geographic2D and code 7837 with Vertical and Normal respectively.
Select just that anchor and run in the Output Log

    Railway.Geo.Probe 51.01 9.02 205 25832

Arguments are latitude and longitude in degrees, physical height in the route
datum in metres and an optional projected EPSG code. The action re-registers
the anchor, validates its origin lock and prints local metres, live world cm,
the inverse geographic point, grid factors and north vectors. The optional
projection is a separate horizontal round trip in native CRS units. No assets
are edited. The synthetic example returns (1112.674141, 1403.651737, 5) m,
(111267.414, 140365.174, 500) cm and UTM (501403.090276, 5650937.117203) m.
This example exercises coordinate arithmetic only. It has no surveyed height.
