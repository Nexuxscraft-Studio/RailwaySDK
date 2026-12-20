# Build 004.5 — Sleeper and fastener authoring

Use a RailwayTrackVisualDefinition on the preview actor. The default preview without a visual retains its rail-only behaviour. The following dimensions belong to a synthetic test, with no route or manufacturer provenance.

1. Import static meshes at their actual size. In RailwaySleeperDefinition set Meshes, nominal length, width and height, and an optional material override for all slots. Variants share an anchor and orientation. Set AnchorOffsetMeters to the local point at the centre of the top surface. AssetToTrackRotation maps authored axes to X forward, Y right, Z up.
2. In RailwayFastenerDefinition assign Mesh and the local anchor and rotation. Each SeatOffsetsMeters pair is measured in metres from the projected inclined foot centre at sleeper top. Positive lateral points outwards. Positive vertical points up. Mirror for Left Rail rotates the part by 180 degrees about up. Use two offsets for two pieces per rail. Leave Fasteners empty if the sleeper includes hardware.
3. On the visual assign Sleeper and Fasteners, set SleeperSpacingMeters and SleeperGridOffsetMeters, and check SeatPadThicknessMeters and RailInclinationRadians. Choose a procedural profile or converted static rail mesh compatible with gauge and cant reference width. The rail compiler supplies both seat depth and lateral foot position. Geometry is never stretched to fit the gauge.
4. Assign Visual on RailwayTrackPreviewActor. Use Show Sleepers and Show Fasteners independently. Sleeper Spacing Override Meters = 0 restores the visual spacing. Use HISM opts into hierarchical batches. Press Regenerate after changing referenced assets.

The grid uses signed indices and 3D distance. The final chunk owns its end point. Variants use the compiled seed and global index. The current single visual uses the default seed. Placement produces native arrays without UObject references. The adapter groups by resolved mesh within each layer and chunk. An over-budget layer (>20,000 per component) reports an error and omits that chunk’s instances. No streaming or async work is scheduled.

## Reproduction in a fresh disposable project copy

Use the temporary workspace rules in AGENTS.md. Run Scripts/Test-RenderCore.ps1 and Scripts/Test-TrackCore.ps1 in an x64 MSVC developer shell. For the editor fixture only, copy Scripts/RailwayImportFixture.cpp into Plugins/RailwaySDK/Source/RailwayRenderingEditor/Private. Run the following in the copy with the UE 5.9 editor executable path in $Editor and build the Development Editor target before launching tests.

```powershell
python -B Scripts/GenerateSyntheticRail.py . --instances
./Scripts/Test-RailwayCore.ps1 -Editor $Editor -IncludeRendering
./Scripts/Test-RenderGPU.ps1 -Editor $Editor -ImportInstances
./Scripts/Test-RenderGPU.ps1 -Editor $Editor -Instances
```

The import creates test packages under /Game/Railway/Test. Use an empty test directory. Inspect Saved/RailwayGPU and the RailwayInstances records in Report/RailwayGPU-*/Editor.log. PT-02 measures placement. PT-03 covers mesh finalization, component construction and instance upload submission, excluding placement. Component resource size is an engine estimate, excluding shared assets. A valid Nanite resource alone does not establish that the GPU rendered its clusters.
