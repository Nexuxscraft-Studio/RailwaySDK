# RailwayEditor — imagery coordinate transformations

Status: proposal ED-P04. Numbers come from [imagery_reference.py](Reference/imagery_reference.py) (synthetic origin 51.7 N, 11.1 E, heading 33 degrees). The Transverse Mercator model in it was compared with PROJ in Build 005.1.

## 1. Chain

| Step | From -> to | Owner |
|---|---|---|
| 1 | Unreal world cm -> route metres | inverse `RouteToWorld` of the anchor (rigid, yaw only), exists |
| 2 | route metres -> latitude, longitude | `FRouteFrame::ToGeographic`: rotation by heading, inverse Transverse Mercator with stored K0, exists |
| 3 | route CRS -> CRS of the image | see §4 |
| 4 | geographic -> projection of the source | Web Mercator (EPSG:3857) or geographic |
| 5 | projection -> tile and pixel | XYZ scheme, row 0 in the north; TMS row = 2^z - 1 - row |

Heading, meridian convergence and scale factor are already inside step 2. They must not be applied again.

Web Mercator: `x = R lon`, `y = R asinh(tan lat)`, `R = 6378137 m`, latitude up to 85.0511 degrees. It is used for display only (GEO-D16).

## 2. Why reprojection per tile is not enough

| Method | Error |
|---|---|
| one affine map around the origin | 0.099 m at 1 km, **0.893 m at 3 km**, 9.9 m at 10 km |
| exact points on a 64 m grid, bilinear between | **0.0001 m** |
| exact points on a 256 m grid | 0.0016 m |
| ignoring K0 (origin 345 m high) | 0.16 m at 3 km |

So the source image is resampled into the route frame with exact transforms on a grid of at most 64 m. Afterwards the shader needs only a shift and a scale.

## 3. Precision

| Value | Result |
|---|---|
| Web Mercator position in 32-bit float | up to 0.15 m wrong, not allowed in shaders |
| route metres relative to a ring origin in 32-bit float | 0.0002 m |
| round trip world -> tile pixel -> world, three anchors, up to 20 km | 3e-9 m |
| direction: 1 km along X and along Y against azimuth 33 and 123 degrees, computed from the radii of the ellipsoid without the route frame | 0.11 m at 1 km (first-order comparison), so sign and side of the rotation are right |
| moved and rotated anchor | no difference |
| shared tile border from both sides | no gap |

CPU: double. GPU: camera-relative or ring-relative float.

## 4. Datum

German data use ETRS89, web imagery usually WGS 84. Both differ by the movement of the European plate, estimated at about 0.9 m in 2026 (2.5 cm per year since 1989; estimate, not measured). Providers rarely state the exact realisation. Rules:

- In Build 006 no shift is applied: ETRS89 coordinates are used as WGS 84 coordinates (null transformation). This is for display only and accepts about 1 m. `ICrsTransformer` refuses this pair unless the accuracy is accepted explicitly; the user accepts it once per source (ED-O19), never the overlay by itself.
- A fictional route has no geographic position. Imagery is off with this reason.
- The difference is shown as part of the position uncertainty.
- An own orthophoto in ETRS89 that is uploaded to ion is converted by ion; whether a datum shift is applied is unknown and must be tested with control points.
- The user can enter an offset (east, north, at most 5 m) per source. It is stored with the user's imagery settings, shown in the panel, and never applied to track or terrain.

## 5. Ground resolution

| Level | m per pixel at 51.7 N (256 px tiles) |
|---|---|
| 16 | 1.480 |
| 17 | 0.740 |
| 18 | 0.370 |
| 19 | 0.185 |
| 20 | 0.093 |

Level choice: smallest level whose resolution is at least as fine as the target ring. Beyond the last level of the source the image is enlarged and the panel shows the real resolution.

## 6. Five separate accuracies

| Kind | Typical value | Source |
|---|---|---|
| projection of this software | target 0.10 m, reference 0.001 m | measured in tests |
| position of the image | depends on provider; unknown for global imagery; for official orthophotos see the provider's data sheet | must be stated per source, "unknown" allowed |
| ground resolution | table above | geometry |
| height of DGM1 | provider statement per product | terrain sources |
| track placement | exact number input 1 mm; by eye on an image about two pixels plus image position | user |

The panel shows image position and resolution next to each other. The software never adds them to one number.

Buildings and trees in ordinary aerial images lean away from the image centre; only true orthophotos avoid this. Rails on the ground are less affected.

## 7. Reference tests for 006.6

1. EPSG example for method 1024 (done here: 0.005 m, the example is printed to 0.01 m).
2. C++ against the Python values at 20 points, at most 1e-6 m, and the full chain against PROJ values at 5 points (round trips alone would not find a wrong sign).
3. Test image with a coded position: rendered pixel against CPU reference (method of the probe), at most 0.10 m.
4. Anchor at zero, moved by 100 km, rotated: same result.
5. Points on tile borders and level changes.
6. Origins at 5, 51.7 and 70 degrees latitude, west and east.
7. A real check with at least five known points from official data, reported as image position error, separate from 1–6. NOT RUN.
