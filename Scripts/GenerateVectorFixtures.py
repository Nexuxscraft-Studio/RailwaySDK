#!/usr/bin/env python3
"""Synthetic vector fixtures for Build 005.4 (KML, KMZ, GeoJSON, GPX, CSV).

All coordinates are invented test values near 51 N / 11 E. They are NOT survey
data and do not describe any real railway. The same geometry is written in
every format; expected route-frame coordinates come from the independent
Python reference (Docs/RailwayGeo/Reference/geo_reference.py), not from the
C++ code under test.

    python -I -B Scripts/GenerateVectorFixtures.py           # write fixtures
    python -I -B Scripts/GenerateVectorFixtures.py --check   # verify committed files
"""
from __future__ import annotations

import argparse
import io
import json
import math
import os
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Docs", "RailwayGeo", "Reference"))
import geo_reference as ref  # noqa: E402

OUT = os.path.join(ROOT, "Plugins", "RailwaySDK", "Tests", "GeoVector")

# Synthetic route origin (also used by the UE automation tests).
ORIGIN_LAT, ORIGIN_LON, ORIGIN_H, HEADING = 51.0, 11.0, 200.0, 0.3
FRAME = ref.RouteFrame(ref.GRS80, ORIGIN_LAT, ORIGIN_LON, ORIGIN_H, HEADING, 1.0)
UTM32 = ref.utm(ref.GRS80, 32)

# (lon, lat, height or None)
LINE = [(11.000, 51.000, 200.0), (11.004, 51.003, 202.5), (11.010, 51.004, 205.0),
        (11.016, 51.008, 207.0), (11.020, 51.012, 210.0)]
STATIONS = [("staA", "Station A", (11.005, 51.002, 201.0)),
            ("staB", "Station B", (11.012, 51.006, None)),
            ("staZero", "Zero height", (11.008, 51.001, 0.0))]
OUTER = [(11.001, 51.009), (11.007, 51.009), (11.007, 51.013), (11.001, 51.013), (11.001, 51.009)]
HOLE = [(11.003, 51.010), (11.003, 51.012), (11.005, 51.012), (11.005, 51.010), (11.003, 51.010)]
BRANCHES = [[(11.002, 51.000), (11.003, 51.001)], [(11.004, 51.000), (11.005, 51.0015)]]
TIMES = ["2026-01-01T10:00:00Z", "2026-01-01T10:01:00Z", "2026-01-01T10:02:00Z",
         "2026-01-01T10:03:00Z", "2026-01-01T10:04:00Z"]


def f9(v: float) -> str:
    return f"{v:.9f}".rstrip("0").rstrip(".") if "." in f"{v:.9f}" else f"{v:.9f}"


def kml_coords(points, with_h=True) -> str:
    out = []
    for p in points:
        lon, lat = p[0], p[1]
        h = p[2] if len(p) > 2 else None
        out.append(f"{f9(lon)},{f9(lat)}" + (f",{f9(h)}" if with_h and h is not None else ""))
    return " ".join(out)


def kml_document(name: str) -> str:
    sta = "\n".join(
        f"""      <Placemark id="{i}"><name>{n}</name>
        <Point>{'<altitudeMode>absolute</altitudeMode>' if p[2] is not None else ''}<coordinates>{kml_coords([p])}</coordinates></Point>
      </Placemark>""" for i, n, p in STATIONS)
    return f"""<?xml version="1.0" encoding="UTF-8"?>
<kml xmlns="http://www.opengis.net/kml/2.2" xmlns:gx="http://www.google.com/kml/ext/2.2">
  <Document>
    <name>{name}</name>
    <description>Synthetic RailwaySDK test data, not survey data.</description>
    <Folder><name>Strecke</name>
      <Placemark id="ref"><name>Reference line</name>
        <description><![CDATA[<b>Synthetic</b> reference line]]></description>
        <ExtendedData><Data name="category"><value>reference</value></Data></ExtendedData>
        <LineString><altitudeMode>absolute</altitudeMode><coordinates>{kml_coords(LINE)}</coordinates></LineString>
      </Placemark>
      <Placemark id="branches"><name>Branches</name>
        <MultiGeometry>
          <LineString><coordinates>{kml_coords(BRANCHES[0])}</coordinates></LineString>
          <LineString><coordinates>{kml_coords(BRANCHES[1])}</coordinates></LineString>
        </MultiGeometry>
      </Placemark>
    </Folder>
    <Folder><name>Punkte</name>
{sta}
    </Folder>
    <Folder><name>Flaechen</name>
      <Placemark id="area"><name>Area with hole</name>
        <Polygon>
          <outerBoundaryIs><LinearRing><coordinates>{kml_coords(OUTER)}</coordinates></LinearRing></outerBoundaryIs>
          <innerBoundaryIs><LinearRing><coordinates>{kml_coords(HOLE)}</coordinates></LinearRing></innerBoundaryIs>
        </Polygon>
      </Placemark>
    </Folder>
  </Document>
</kml>
"""


def geojson_document() -> str:
    def pos(p):
        return [p[0], p[1]] + ([p[2]] if len(p) > 2 and p[2] is not None else [])
    features = [
        {"type": "Feature", "id": "ref", "properties": {"name": "Reference line", "category": "reference"},
         "geometry": {"type": "LineString", "coordinates": [pos(p) for p in LINE]}},
        {"type": "Feature", "id": "branches", "properties": {"name": "Branches"},
         "geometry": {"type": "MultiLineString", "coordinates": [[pos(p) for p in b] for b in BRANCHES]}},
    ]
    for i, n, p in STATIONS:
        features.append({"type": "Feature", "id": i, "properties": {"name": n},
                         "geometry": {"type": "Point", "coordinates": pos(p)}})
    features.append({"type": "Feature", "id": "area", "properties": {"name": "Area with hole", "nested": {"a": [1, 2]}},
                     "geometry": {"type": "Polygon", "coordinates": [[pos(p) for p in OUTER], [pos(p) for p in HOLE]]}})
    features.append({"type": "Feature", "id": "multi", "properties": {"name": "Points and area"},
                     "geometry": {"type": "GeometryCollection", "geometries": [
                         {"type": "MultiPoint", "coordinates": [pos(STATIONS[0][2])[:2], pos(STATIONS[1][2])[:2]]},
                         {"type": "MultiPolygon", "coordinates": [[[pos(p) for p in OUTER], [pos(p) for p in HOLE]]]}]}})
    return json.dumps({"type": "FeatureCollection", "features": features}, indent=1) + "\n"


def gpx_document() -> str:
    def pt(tag, p, t=None):
        ele = f"<ele>{f9(p[2])}</ele>" if p[2] is not None else ""
        tm = f"<time>{t}</time>" if t else ""
        return f'<{tag} lat="{f9(p[1])}" lon="{f9(p[0])}">{ele}{tm}</{tag}>'
    wpts = "\n  ".join(
        f'<wpt lat="{f9(p[1])}" lon="{f9(p[0])}">' + (f"<ele>{f9(p[2])}</ele>" if p[2] is not None else "") +
        f"<name>{n}</name><sym>{i}</sym></wpt>" for i, n, p in STATIONS)
    trk = "".join(pt("trkpt", p, t) for p, t in zip(LINE, TIMES))
    br = "".join("<trkseg>" + "".join(pt("trkpt", (q[0], q[1], None)) for q in b) + "</trkseg>" for b in BRANCHES)
    rte = "".join(pt("rtept", p) for p in LINE[::2])
    return f"""<?xml version="1.0" encoding="UTF-8"?>
<gpx version="1.1" creator="RailwaySDK synthetic fixture" xmlns="http://www.topografix.com/GPX/1/1">
  <metadata><name>Synthetic GPX</name><desc>Not survey data.</desc><time>2026-01-01T00:00:00Z</time></metadata>
  {wpts}
  <rte><name>Planned</name>{rte}</rte>
  <trk><name>Reference line</name><trkseg>{trk}</trkseg></trk>
  <trk><name>Branches</name>{br}</trk>
</gpx>
"""


def csv_points() -> str:
    rows = ["id,name,lon,lat,h"]
    for i, n, p in STATIONS:
        rows.append(f"{i},\"{n}\",{f9(p[0])},{f9(p[1])},{'' if p[2] is None else f9(p[2])}")
    return "\n".join(rows) + "\n"


def csv_utm_line() -> str:
    rows = ["id;E;N;H_DHHN2016"]
    for p in LINE:
        e, n = UTM32.forward(p[1], p[0])
        rows.append(f"ref;{e:.6f};{n:.6f};{p[2]:.3f}".replace(".", ","))
    return "\n".join(rows) + "\n"


def kmz_bytes(kml: str) -> bytes:
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        for name, data, method in (("doc.kml", kml.encode(), zipfile.ZIP_DEFLATED),
                                   ("files/marker.png", b"\x89PNG\r\n\x1a\nsynthetic", zipfile.ZIP_STORED)):
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = method
            z.writestr(info, data)
    return buf.getvalue()


def zip_with(entries) -> bytes:
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        for name, data in entries:
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, data)
    return buf.getvalue()


def invalid_fixtures(kml: str) -> dict[str, bytes]:
    head = '<?xml version="1.0"?>\n'
    return {
        "Invalid/xxe.kml": (head + '<!DOCTYPE kml [<!ENTITY x SYSTEM "file:///c:/windows/win.ini">]>\n'
                            '<kml xmlns="http://www.opengis.net/kml/2.2"><Placemark><name>&x;</name>'
                            '<Point><coordinates>11,51</coordinates></Point></Placemark></kml>\n').encode(),
        "Invalid/networklink.kml": (head + '<kml xmlns="http://www.opengis.net/kml/2.2"><Document>'
                                    '<NetworkLink><name>remote</name><Link><href>http://example.invalid/x.kml</href></Link></NetworkLink>'
                                    '<Placemark id="p"><Point><coordinates>11,51</coordinates></Point></Placemark>'
                                    '</Document></kml>\n').encode(),
        "Invalid/truncated.kml": kml.encode()[: len(kml) // 2],
        "Invalid/open_ring.geojson": json.dumps({"type": "Feature", "geometry": {"type": "Polygon", "coordinates":
                                                 [[[11, 51], [11.01, 51], [11.01, 51.01], [11, 51.01]]]}, "properties": None}).encode(),
        "Invalid/infinite.geojson": b'{"type":"Feature","properties":{},"geometry":{"type":"Point","coordinates":[11,1e999]}}',
        "Invalid/swapped_axes.geojson": b'{"type":"Feature","properties":{},"geometry":{"type":"Point","coordinates":[51.0,95.0]}}',
        "Invalid/legacy_crs.geojson": b'{"type":"FeatureCollection","crs":{"type":"name","properties":{"name":"urn:ogc:def:crs:EPSG::25832"}},'
                                      b'"features":[{"type":"Feature","properties":{},"geometry":{"type":"Point","coordinates":[641000.0,5651000.0]}}]}',
        "Invalid/duplicate_ids.geojson": b'{"type":"FeatureCollection","features":['
                                         b'{"type":"Feature","id":"a","properties":{},"geometry":{"type":"Point","coordinates":[11,51]}},'
                                         b'{"type":"Feature","id":"a","properties":{},"geometry":{"type":"Point","coordinates":[11.001,51]}}]}',
        "Invalid/empty.geojson": b'{"type":"FeatureCollection","features":[]}',
        "Invalid/self_intersection.geojson": json.dumps({"type": "Feature", "properties": {}, "geometry": {"type": "Polygon", "coordinates":
                                                         [[[11, 51], [11.01, 51.01], [11.01, 51], [11, 51.01], [11, 51]]]}}).encode(),
        "Invalid/bad_rows.csv": b"id,lon,lat\na,11.0,51.0\nb,eleven,51.0\nc,11.0\n",
        "Invalid/traversal.kmz": zip_with([("../evil.kml", kml.encode())]),
        "Invalid/absolute.kmz": zip_with([("/tmp/doc.kml", kml.encode())]),
        "Invalid/bomb.kmz": zip_with([("doc.kml", (kml[:-7] + " " * (8 << 20) + "</kml>\n").encode())]),
    }


def expected_route() -> str:
    """Route-frame metres from the Python reference for every vertex of the shared geometry."""
    lines = ["# id part ring vertex X_m Y_m Z_m_or_nan  (origin 51N 11E, H0 200, heading 0.3 rad, GRS80, K0 1)"]

    def emit(fid, part, ring, pts):
        for k, p in enumerate(pts):
            x, y, z = FRAME.from_geo(p[1], p[0], p[2] if len(p) > 2 and p[2] is not None else ORIGIN_H)
            zs = f"{z:.9f}" if len(p) > 2 and p[2] is not None else "nan"
            lines.append(f"{fid} {part} {ring} {k} {x:.9f} {y:.9f} {zs}")
    emit("ref", 0, 0, LINE)
    for b, pts in enumerate(BRANCHES):
        emit("branches", b, 0, pts)
    for i, _, p in STATIONS:
        emit(i, 0, 0, [p])
    emit("area", 0, 0, OUTER)
    emit("area", 0, 1, HOLE)
    for p in LINE:
        e, n = UTM32.forward(p[1], p[0])
        lines.append(f"# utm32 {e:.6f} {n:.6f}")
    return "\n".join(lines) + "\n"


def fixtures() -> dict[str, bytes]:
    kml = kml_document("Synthetic KML")
    files = {
        "reference.kml": kml.encode(),
        "reference.geojson": geojson_document().encode(),
        "reference.gpx": gpx_document().encode(),
        "points_wgs84.csv": csv_points().encode(),
        "line_utm32.csv": csv_utm_line().encode(),
        "reference.kmz": kmz_bytes(kml_document("Synthetic KMZ")),
        "expected_route.txt": expected_route().encode(),
    }
    files.update(invalid_fixtures(kml))
    return files


def zip_contents(data: bytes) -> list[tuple[str, bytes]]:
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        return [(i.filename, z.read(i)) if ".." not in i.filename and not i.filename.startswith("/") else (i.filename, b"")
                for i in z.infolist()]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    for name, data in fixtures().items():
        path = os.path.join(OUT, *name.split("/"))
        if args.check:
            try:
                with open(path, "rb") as f:
                    current = f.read()
            except OSError:
                print(f"MISSING {name}")
                bad += 1
                continue
            same = current == data or (name.endswith(".kmz") and zip_contents(current) == zip_contents(data))
            print(f"{'OK' if same else 'DIFF'} {name}")
            bad += not same
        else:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as f:
                f.write(data)
            print(f"wrote {name} ({len(data)} bytes)")
    # Independent sanity of the reference itself: route round trip and UTM inverse.
    for p in LINE:
        x, y, z = FRAME.from_geo(p[1], p[0], p[2])
        lat, lon, h = FRAME.to_geo(x, y, z)
        e, n = UTM32.forward(p[1], p[0])
        lat2, lon2 = UTM32.inverse(e, n)
        assert abs(lat - p[1]) < 1e-11 and abs(lon - p[0]) < 1e-11 and abs(h - p[2]) < 1e-9
        assert abs(lat2 - p[1]) < 1e-11 and abs(lon2 - p[0]) < 1e-11
    print("reference round trips OK" if not bad else f"{bad} fixture(s) differ")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
