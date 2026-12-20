"""UE Python commandlet. Use only in a disposable copy after GeoSchemaFixture resave."""
from pathlib import Path
import struct
import unreal as ue

content = Path(ue.Paths.project_content_dir())
source = content / "Geo502Fixture/SyntheticGeoKnown.uasset"
data = source.read_bytes()
guid = struct.pack("<4I", 0xa2998125, 0x7d7a47e6, 0xad5a6799, 0x2ccc3c0e)
version = guid + struct.pack("<I", 2)
assert data.count(version) == 1
future = content / "GeoFuture502/SyntheticGeoKnown.uasset"
future.parent.mkdir(exist_ok=True)
with future.open("xb") as stream:
    stream.write(data.replace(version, guid + struct.pack("<I", 3)))
try:
    assert ue.load_asset("/Game/GeoFuture502/SyntheticGeoKnown") is None
    ue.log("Geo502 rejected future version")
finally:
    # Windows may retain a linker handle until the commandlet exits.
    try:
        future.unlink()
    except PermissionError:
        ue.log_warning('Remove the generated future fixture after commandlet shutdown.')
