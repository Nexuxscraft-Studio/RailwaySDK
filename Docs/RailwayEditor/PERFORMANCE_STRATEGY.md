# RailwayEditor — performance

Status: targets, **not measured** unless marked. Reference PC: 8 cores / 16 threads, 64 GB, D3D12. Every sub-build reports the numbers for its part.

## 1. Targets

| Area | Case | Target |
|---|---|---|
| Workspace | open on an existing route of 10 km | 2 s without terrain loading |
| Cost of the open workspace | nothing happens | 0.3 ms game thread per frame |
| Snap and pick | 100 tracks, 10,000 elements | 2 ms per mouse move |
| Candidate | build and check one alignment, 1000 elements | 5 ms (003 target: 20 ms for 10,000) |
| Live preview | line while dragging; mesh of 200 m after release | 30 per second; 300 ms with a standard visual |
| Accept | 1000 elements | 50 ms plus mesh generation in the background |
| Undo | same | 50 ms |
| Connect | list of proposals | 50 ms |
| Profile | 50 km | 30 frames per second |
| Index | 100 files with 4 million samples each | first run limited by the disk; second run 1 s |
| Plan | 100 km corridor | 5 s |
| Generation | per tile | not slower than 1.25 s (measured in 005.8) |
| Overlay | 2560 x 1440 | 0.5 ms GPU for the pass, 1.0 ms for mask rendering |
| Overlay streaming | flight | 0.5 ms game thread average, 2 ms upload, 512 MiB |
| Editor memory | workspace without terrain and imagery | 200 MiB more than the empty editor |

## 2. Methods

- Nothing scans all assets per frame; the context listens to events.
- One writer task at a time; readers use immutable snapshots (`shared_ptr<const FTrackAlignment>`).
- Broad search for picking: bounds per track, then `ProjectPointNear` with the last station as hint.
- Rebuild only the changed station range (`InvalidateStationRange`, exists).
- Work above 100 ms goes to a worker with progress and cancel.
- Optimise after measuring, not before.

## 3. Known costs

| Cost | Source |
|---|---|
| M-STRESS visual: 1034 ms for 200 m | 004.8; the editor draws only lines while dragging |
| about 60 MiB per generated tile stay in the editor | 005.8, open |
| custom depth draws the loaded Landscape once more | overlay; measure in 006.6 |

## 4. How it is measured

`TRACE_CPUPROFILER_EVENT_SCOPE` around each operation, GPU event for the overlay, an automation test with fixed synthetic routes (1, 10, 100 km) that writes a CSV to `Saved`. Median and 95 % value of 100 runs. A missed target is reported, not changed silently.
