# RailwayRendering reference prototype

`rendering_reference.py` is an isolated mathematical prototype for Build 004.1. It is **not production code** and contains only **synthetic** data (rail profile, gauge parameters, inclination, sleeper spacing, trackbed). It imports the RailwayTrack prototype `../../RailwayTrack/Reference/track_reference.py` read-only for the plan evaluator and track frame and does not change its results.

Run from any directory (standard library only):

```powershell
python Docs/RailwayRendering/Reference/rendering_reference.py
```

Exit code 0 means all checks passed.

## Recorded run

2026-12-20, CPython 3.11.0 (MSC v.1933, AMD64), Windows x64: 35 checks, all PASS, exit code 0 (rerun after the Build 004.1 review corrections; hash unchanged). Key values are tabulated in [VALIDATION_AND_TESTS.md §3](../VALIDATION_AND_TESTS.md#3-mathematical-tests-rr-m-executed). The determinism hash `724ec8ed6d6ff2e3` is specific to this interpreter and libm; other platforms may differ in the last bits of transcendental functions.

## What the prototype does not prove

- It is not the C++ implementation; C++ must reproduce the values through RR-S tests.
- Its alignment model reimplements profile and cant evaluation in a minimal form for the synthetic fixture only; the C++ implementation uses `FTrackAlignment` exclusively.
- No Unreal behaviour (mesh build, Nanite, ISM, streaming, performance) is exercised.
