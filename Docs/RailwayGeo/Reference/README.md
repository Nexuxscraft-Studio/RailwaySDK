# RailwayGeo reference implementation

`geo_reference.py` is an isolated, standard-library-only Python prototype that verifies the mathematics in [MATHEMATICS.md](../MATHEMATICS.md). It is **not production code** and not a dependency of the SDK.

## Run

```text
python -I -B Docs/RailwayGeo/Reference/geo_reference.py
```

Exit code 0 means every check passed. Recorded run (2026-12-20, CPython 3.11.0 (MSC v.1933 64 bit, AMD64), Windows x64): **47 checks, 47 PASS** — 40 own checks plus 7 comparisons with the archived PROJ table `proj_oracle.txt`; by evidence class 34 independent, 9 self-consistency, 4 contract illustration (each check prints its class). Determinism hash `96e38600557e9866`. `GEO-M-PROJ-00` is a failure-only guard on the oracle row count and is not counted.

Files: `geo_reference.py` (reference), `proj_oracle.txt` (archived PROJ output, derived numbers only), this README.

## PROJ oracle (optional)

[Scripts/Test-GeoReference.ps1](../../../Scripts/Test-GeoReference.ps1) compiles [Scripts/GeoProjProbe.cpp](../../../Scripts/GeoProjProbe.cpp) against the PROJ 9.1.1 static library shipped in UE 5.9's GeoReferencing plugin, writes 13 points (ECEF, UTM, convergence, point scale, route TM incl. a GroundAtOrigin K0 and ~100/200 km distances, topocentric ENU, EPSG registry path; 10 decimals; EPSG database version in the header), compares (with `-UpdateArchive` it also refreshes the tracked `proj_oracle.txt`; review that diff). The script refuses a work directory on the system drive, in the user profile or inside the repository. The probe fails if an eligible registry operation cannot be created, and the comparison requires all 10 eligible registry points. Run it from an x64 MSVC developer environment; put the work directory on the build workspace drive (AGENTS.md):

```powershell
& "<VS>\VC\Auxiliary\Build\vcvars64.bat"   # or a Developer PowerShell
powershell -File Scripts/Test-GeoReference.ps1 -WorkDir <task folder> -EngineDir <UE 5.9>/Engine
```

Build 005.1 result: 47 checks, 47 PASS; regenerated table byte-identical to the archive. Without cl.exe or an engine path the script runs the Python checks (still using the archived table) and reports the live oracle as NOT RUN. `proj_oracle.txt` is derived numeric output (no PROJ code or data). The probe links the engine's PROJ only for validation; no library is added to the SDK.

## Independence

| Kind | Used for |
|---|---|
| Published values | IOGP GN 7-2 / EPSG method examples (geocentric 9602, topocentric 9837, TM 9807) |
| Different algorithms | Snyder TM series, fixed-point latitude iteration for the inverse geodetic (decimal sums, float trig), finite-difference convergence/scale, R_G from ECEF geometry |
| External library | PROJ 9.1.1 (OSGeo) via GeoProjProbe |

## Limitations

- Vertical datum checks use a synthetic quasigeoid grid only; GCG2016 is not included.
- Raster, tiling and Landscape checks use tiny synthetic grids.
- The Gernrode coordinate is a secondary-source example (Wikipedia), used only as a realistic test location.
- Python floats and libm are platform-specific; the determinism hash detects accidental changes on one platform only.
