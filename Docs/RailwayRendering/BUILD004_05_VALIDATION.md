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

## Paired spring clip revision

Generate SYNTH_Clip.gltf with the same --instances command in an empty output folder. The embedded glTF contains two opposing spring clips with guide plates, washers and hex heads in one mesh. The three material slots are Guide, TemperedSteel and Zinc. Dimensions are illustrative and specific to the 100 mm wide synthetic foot with no pad or inclination. This is a visual sample, with no manufacturer or HSB dimensional claim.

In RailwayFastenerDefinition use a single (0, 0) seat offset, zero anchor and the imported orientation with the 258 mm dimension across the track. The origin lies on sleeper top below the projected rail foot centre. Each rail gets one assembly, giving 322 instances for 161 sleepers. The test fixture uses classic rendering for the detailed clip and Nanite for the sleeper. Regenerate the fixture before running the revised capture.

### Spring toe contact check

For the uninclined SYNTH_RailA fixture with zero pad, the foot extends 50 mm either side of the projected centre. The guide starts at 51 mm and rests at sleeper height zero. The former toes cleared the sloped foot by 0.61–0.79 mm. Lowering the whole assembly would bury the guides. The revised toes extend inward to about 28 mm from centre and bear on the 8:44 slope. Each toe has a projected contact area of 89–90 mm² measured on the exported glTF. The generator checks for a contact quad at each toe. Keep the single zero seat offset. This checks geometric contact only. A different pad thickness, foot profile or inclination requires a fresh fit check.

## Original block fixture validation on 2026-12-20

- Both Python references passed. MSVC C++20 TrackCore reported zero failures and RenderCore passed. RR-S-SLEEPER-01..03 covered 1,000 seed-4001 partitions on metre gauge with random, grid and round-trip cuts. Each yielded the same ordered 447 placements. Frame and seat checks used 0.750, 1.000, 1.435 and 1.668 m gauge. The standalone source switch uses a seat snapshot. The editor test uses a real glTF conversion.
- UE 5.9 Win64 Development Editor and Shipping builds passed. Automation with -culture=en passed 62/62 (Core 5, Definitions 10, Track 38, Rendering 9). RR-UE-ISM-01 compared both component classes against core transforms at 0.001 cm. Separate import, GPU capture and PIE passed. The first import launch put options before the project path and found no tests. The corrected runner passes the project first.
- RR-GPU-03 and RR-VIS-03 run inside RR-GPU-01 with -Instances. Imported synthetic blocks represent the sleeper and fastener. The 100 m straight had 161 sleepers and 644 fasteners at 0.625 m including both ends. The Nanite Triangles image shows the sleeper surfaces. Close views of both rail sources show blocks on the sleeper top adjacent to the foot. The imported rail shows a shading change at the chunk seam. No visible displacement of the seats or gross floating at the crest and sag. Captures also cover arc, clothoid, grade, cant and the 200 m boundary. This is a visual check with synthetic geometry.
- RailwayQA found no Critical or High defects in its static review. Follow-up changes used batch frame evaluation, retained other chunks on batch failure, applied the override across material slots and added crest/sag views. Resolved mesh grouping remains in the adapter. The preview uses a single visual range.

### Timing and memory

Standalone PT-02 averaged 0.2197 ms over 100 calls for 308 sleepers and 1,232 fasteners (184,800 bytes of instance payload). Editor GPU run below uses the procedural 1 km curve at 0.700 m with five 200 m chunks, 1,429 sleepers, 5,716 fasteners and ten instance components per run. Values are one synchronous rebuild per class, with resource estimates summed over chunks.

| Class | Placement ms per chunk | Finalization ms per chunk in route order | Component bytes |
|---|---|---|---|
| ISM | 0.184–0.233 | 3.575, 17.266, 23.240, 17.456, 3.298 | 926,240 |
| HISM | 0.188–0.221 | 4.828, 17.982, 23.369, 17.827, 3.781 | 1,002,280 |

PT-02 met 0.5 ms on this route. PT-03 missed the editor 4 ms target. Retain ISM by default. Shipping runtime timings and packaged validation **NOT RUN**. GO WITH CONDITIONS for feature review. Defer performance closure to 004.10.

## Profile-dependent cant reference width after PR #23

The isolated UE 5.9 GPU test rebuilt each fixture with GaugeVariants and again with manual override on Straight100m. It queried the built alignment via DeriveGaugeParams, checked the gauge points at 14 mm depth, the running reference distance, a generated rail component and the preview status. All 16 cases passed. Measurements below are in millimetres. Each source returned the same values through both controls.

| Gauge | Procedural reference width | Imported reference width |
|---:|---:|---:|
| 750 | 800 | 799.999997 |
| 1000 | 1050 | 1049.999997 |
| 1435 | 1485 | 1484.999997 |
| 1668 | 1718 | 1717.999997 |

The imported fixture stores float vertices. The inclined procedural regression checks the copied width against twice the installed LOD0 origin. An intentionally incompatible inline width still produces RailWidthMismatch. No existing tolerance changed. Editor and Shipping builds, standalone RenderCore, 62 Railway automation tests, GPU capture and PIE passed. Shipping runtime NOT RUN.
