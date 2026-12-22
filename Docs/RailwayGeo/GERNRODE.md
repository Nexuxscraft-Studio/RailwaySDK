# Gernrode station DGM1 control

© GeoBasis-DE / LVermGeo ST [dl-de/by-2-0](https://www.govdata.de/dl-de/by-2-0).
The [state terrain model](https://www.lvermgeo.sachsen-anhalt.de/de/gdp-dgm-dom-lsa.html)
was subset via WCS on 2026-12-22. Controls below are derived from that subset.

[Tile metadata](https://geodatenportal.sachsen-anhalt.de/ows_WMS_ST_DGM1?Service=WMS&Request=GetFeatureInfo&version=1.3.0&layers=DGM_Kacheluebersicht&query_layers=DGM_Kacheluebersicht&styles=&crs=EPSG:25832&bbox=648304,5733070,648560,5733326&width=256&height=256&i=128&j=128&format=image/png&info_format=text/plain) for dgm1_32_648_5732_2_st_2024
reports initial acquisition 2021-04-27, revision 2024-08-13, ETRS89 UTM32,
DHHN2016 normal heights (EPSG 7837), GCG2016 and GENAUIGK 0.15.
Assign the vertical reference explicitly. Only horizontal EPSG 25832 is encoded
as a projected CRS in the file. The 1 m spacing describes sampling density.

Save the [WCS response](https://geodatenportal.sachsen-anhalt.de/ows_WCS_ST_DGM1?Service=WCS&Request=GetCoverage&version=2.0.1&CoverageId=ST_DGM1&subset=x(648304,648560)&subset=y(5733070,5733326)&format=image/tiff) outside the repository in DataRoot Harz.
Extract the binary TIFF MIME part unchanged as Gernrode.tif. Verify SHA256
`7d07da26f322282dbe47c6351a806940e0db8160ff8188247015e92af41a0d8b`
before comparing. Service updates can change this fixture. Keep all raw data external.

Run UnrealEditor-Cmd with the project and
`-unattended -nullrhi -GernrodeTest="<external TIFF path>" -ExecCmds="Automation RunTests Railway.Geo.Raster.Gernrode" -TestExit="Automation Test Queue Empty"`.
Without the argument the external check is skipped. Confirm the decoded message
and test success in the log.

## Independent controls

This particular little-endian Float32 TIFF has four uncompressed 128 square tiles.
IFD tags 33550 and 33922 give unit spacing and the NW corner (648304,5733326).
GeoKey 1025 is 1, hence the first sample centre is half a cell east and south.
For this exact hash, the following Python reads the tag 324 offsets directly.

```python
import struct
from pathlib import Path
b = Path("Gernrode.tif").read_bytes()
tiles = [struct.unpack_from("<16384f", b, p) for p in struct.unpack_from("<4I", b, 246)]
a = tiles[0]
print(min(map(min, tiles)), max(map(max, tiles)))
print(a[0], tiles[3][0], tiles[3][-1])
print((a[0] + a[1] + a[128] + a[129]) / 4)
```

The extrema are 205.88999938964844 and 218.74000549316406 m.
The NW, fourth tile NW and SE samples are 217.25, 210.25 and 211 m.
The midpoint of the first four neighbouring samples gives 217.24250030517578 m.
Exact equality here follows from binary Float32 values and dyadic weights
in double precision. It makes no claim of equivalent survey accuracy.
