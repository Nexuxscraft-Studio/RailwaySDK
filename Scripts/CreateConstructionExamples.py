"""Create the synthetic examples of Build 006.9 (steel sleeper, simple trackbeds, constructions with a stated gauge).

All dimensions are round, invented values without a prototype. Run once in a project that contains the plugin:
UnrealEditor-Cmd.exe <project> -run=pythonscript -script=<this file> -nullrhi -unattended
"""
import base64
import json
import struct
from math import sqrt
from pathlib import Path

import unreal

ROOT = "/RailwaySDK/Examples/Track/"
LENGTH, HEIGHT, PLATE = 2.0, .10, .01
TOP, FOOT = .08, .125  # half widths of the trough


def trough():
    """Upside-down steel trough, closed at both ends, open below. Metres; x along the track, y across, z up, top at z = 0."""
    positions, normals, uvs, indices = [], [], [], []

    def face(*points):
        a, b, c = points[:3]
        u, v = [q - p for p, q in zip(a, b)], [q - p for p, q in zip(a, c)]
        n = [u[i-2]*v[i-1] - u[i-1]*v[i-2] for i in range(3)]
        size = sqrt(sum(x*x for x in n))
        start = len(positions)
        for x, y, z in points:
            positions.append((x, z, y))  # glTF is right-handed with y up, Unreal left-handed with z up
            normals.append((n[0]/size, n[2]/size, n[1]/size))
            uvs.append((x - z, y))
        for i in range(1, len(points) - 1):
            indices.extend((start, start + i + 1, start + i))

    def shell(top, foot, end, height, outwards):
        ring = [(-foot, -HEIGHT), (-top, height), (top, height), (foot, -HEIGHT)]
        for (x0, z0), (x1, z1) in zip(ring, ring[1:]):
            quad = [(x0, -end, z0), (x1, -end, z1), (x1, end, z1), (x0, end, z0)]
            face(*(quad if outwards else quad[::-1]))
        for side in (-1, 1):
            cap = [(x, side*end, z) for x, z in ring]
            face(*(cap if (side > 0) == outwards else cap[::-1]))

    end = LENGTH / 2
    shell(TOP, FOOT, end, 0., True)
    shell(TOP - PLATE, FOOT - PLATE, end - PLATE, -PLATE, False)
    outer = [(-FOOT, -end), (FOOT, -end), (FOOT, end), (-FOOT, end)]
    inner = [(x - PLATE*(1 if x > 0 else -1), y - PLATE*(1 if y > 0 else -1)) for x, y in outer]
    for i in range(4):
        j = (i + 1) % 4
        face(*((x, y, -HEIGHT) for x, y in (outer[i], inner[i], inner[j], outer[j])))
    return positions, normals, uvs, indices


def check(positions, normals, indices):
    """Closed surface with outward triangles: the enclosed volume equals the steel."""
    volume = 0
    for i in range(0, len(indices), 3):
        a, b, c = (positions[k] for k in indices[i:i+3])
        volume += (a[0]*(b[1]*c[2]-b[2]*c[1]) + a[1]*(b[2]*c[0]-b[0]*c[2]) + a[2]*(b[0]*c[1]-b[1]*c[0])) / 6
    outer = (TOP + FOOT) * HEIGHT * LENGTH
    inner = (TOP + FOOT - 2*PLATE) * (HEIGHT - PLATE) * (LENGTH - 2*PLATE)
    if abs(volume - (outer - inner)) > 1e-9:
        raise ValueError(f"The trough is not closed: {volume} instead of {outer - inner}")


def write_gltf(path, name):
    positions, normals, uvs, indices = trough()
    check(positions, normals, indices)
    blob, views, accessors = bytearray(), [], []
    for rows, kind in ((positions, "VEC3"), (normals, "VEC3"), (uvs, "VEC2"), ([(i,) for i in indices], "SCALAR")):
        data = b"".join(struct.pack("<" + ("I" if kind == "SCALAR" else "f")*len(r), *r) for r in rows)
        views.append(dict(buffer=0, byteOffset=len(blob), byteLength=len(data)))
        accessors.append(dict(bufferView=len(accessors), count=len(rows), type=kind, componentType=5125 if kind == "SCALAR" else 5126))
        blob += data
    accessors[0].update(min=[min(c) for c in zip(*positions)], max=[max(c) for c in zip(*positions)])
    path.write_text(json.dumps(dict(
        asset=dict(version="2.0"), scene=0, scenes=[dict(nodes=[0])], nodes=[dict(mesh=0, name=name)],
        meshes=[dict(name=name, primitives=[dict(indices=3, attributes=dict(POSITION=0, NORMAL=1, TEXCOORD_0=2))])],
        buffers=[dict(byteLength=len(blob), uri="data:application/octet-stream;base64," + base64.b64encode(blob).decode())],
        bufferViews=views, accessors=accessors)))


def new(folder, name, kind, title, **values):
    path = ROOT + folder + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        raise RuntimeError(path + " exists")
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", kind)
    asset = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT + folder, kind, factory)
    source = unreal.RailwayDataProvenance()
    source.import_text('(bSynthetic=True,Source="RailwaySDK",License="MIT",Notes="Invented round values, no prototype.")')
    for key, value in dict(values, definition_id=name, display_name=title, provenance=source).items():
        asset.set_editor_property(key, value)
    unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
    return asset


def load(path):
    asset = unreal.load_asset(ROOT + path)
    if not asset:
        raise RuntimeError(path + " is missing")
    return asset


def main():
    unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([ROOT.rstrip("/")], True)
    name = "SM_SYNTH_SteelSleeper"
    if unreal.EditorAssetLibrary.does_directory_exist("/Game/ConstructionImport"):
        raise RuntimeError("/Game/ConstructionImport exists. It is used for the import and deleted afterwards; move its content first.")
    work = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / "ConstructionExamples"
    work.mkdir(parents=True, exist_ok=True)
    write_gltf(work / (name + ".gltf"), name)
    data = unreal.AutomatedAssetImportData()
    data.set_editor_property("filenames", [str(work / (name + ".gltf"))])
    data.set_editor_property("destination_path", "/Game/ConstructionImport")
    data.set_editor_property("replace_existing", True)
    imported = [a for a in unreal.AssetToolsHelpers.get_asset_tools().import_assets_automated(data) if isinstance(a, unreal.StaticMesh)]
    if len(imported) != 1:
        raise RuntimeError(f"Expected one mesh, got {imported}")
    mesh = unreal.EditorAssetLibrary.duplicate_loaded_asset(imported[0], ROOT + "Meshes/" + name)

    # The copy keeps the usage flag for instances, without which a cooked game shows the default material.
    steel = unreal.EditorAssetLibrary.duplicate_asset(ROOT + "Materials/MI_SYNTH_47_Timber", ROOT + "Materials/MI_SYNTH_SleeperSteel")
    for key, value in (("Metallic", .4), ("Roughness", .7), ("Dirt", .2)):
        unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(steel, key, value)
    unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(steel, "Tint", unreal.LinearColor(.2, .11, .07, 1))
    for key, texture in (("Surface", "T_SYNTH_Steel_D"), ("Normal", "T_SYNTH_Steel_N")):
        unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(steel, key, load("Textures/" + texture))
    unreal.MaterialEditingLibrary.update_material_instance(steel)
    nanite = mesh.get_editor_property("nanite_settings")
    nanite.set_editor_property("enabled", False)
    mesh.set_editor_property("nanite_settings", nanite)
    unreal.EditorAssetLibrary.save_loaded_asset(steel, False)
    mesh.set_material(0, steel)
    unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)

    sleeper = new("Sleepers", "DA_SYNTH_Steel", unreal.RailwaySleeperDefinition, "SYNTH Steel Sleeper",
                  meshes=[mesh], nominal_length_meters=LENGTH, nominal_width_meters=2*FOOT, nominal_height_meters=HEIGHT,
                  material_override=steel, category=unreal.RailwaySleeperCategory.STEEL)

    grey, slab = load("Materials/MI_SYNTH_47_Grey"), load("Materials/MI_SYNTH_47_Slab")
    bottom, forms = unreal.RailwayTrackbedDatum.SLEEPER_BOTTOM, unreal.RailwayTrackbedForm

    def ballast(name, title, half, above, depth, slope):
        return new("Trackbeds", name, unreal.RailwayTrackbedDefinition, title, form=forms.BALLAST, datum=bottom,
                   top_width_left_meters=half, top_width_right_meters=half, top_height_meters=above, depth_meters=depth,
                   side_slope_left=slope, side_slope_right=slope, material_region_names=["Top", "Slope"], materials=[grey, grey])

    narrow = ballast("DA_SYNTH_Ballast_Narrow", "SYNTH Narrow Ballast", 1.3, .05, .4, 1.5)
    wide = ballast("DA_SYNTH_Ballast_Wide", "SYNTH Wide Ballast", 1.6, .075, .55, 1.5)
    solid = new("Trackbeds", "DA_SYNTH_Slab_Solid", unreal.RailwayTrackbedDefinition, "SYNTH Solid Slab", form=forms.SLAB, datum=bottom,
                top_width_left_meters=1.3, top_width_right_meters=1.3, top_height_meters=0., depth_meters=.3,
                material_region_names=["Top"], materials=[slab])

    old = load("Visuals/DA_SYNTH_TrackVisual_1435_Ballast")
    for gauge, name, title, tie, spacing, bed in (
            (1.000, "1000_Steel", "SYNTH 1000 Steel Sleepers", sleeper, .6, narrow),
            (1.000, "1000_Timber", "SYNTH 1000 Timber Sleepers", load("Sleepers/DA_SYNTH_Sleeper"), .7, wide),
            (1.435, "1435_Steel", "SYNTH 1435 Steel Sleepers", sleeper, .6, narrow),
            (1.435, "1435_Concrete", "SYNTH 1435 Concrete Sleepers", load("Sleepers/DA_SYNTH_Concrete"), .65, wide),
            (1.435, "1435_Slab_Solid", "SYNTH 1435 Solid Slab", load("Sleepers/DA_SYNTH_Concrete"), .65, solid)):
        new("Visuals", "DA_SYNTH_TrackVisual_" + name, unreal.RailwayTrackVisualDefinition, title, nominal_gauge_meters=gauge,
            rail_profile=old.get_editor_property("rail_profile"), rail_materials=old.get_editor_property("rail_materials"),
            sleeper=tie, sleeper_spacing_meters=spacing, fasteners=old.get_editor_property("fasteners"), trackbed=bed)
    unreal.EditorAssetLibrary.delete_directory("/Game/ConstructionImport")
    unreal.log_warning("CONSTRUCTION EXAMPLES DONE")


main()
