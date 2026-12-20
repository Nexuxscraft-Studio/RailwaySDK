"""Run in isolated UE commandlets, first with schema 1, then twice with schema 2."""
import os
import unreal as ue

mode = os.environ["RAILWAY_GEO_FIXTURE"]
tools = ue.AssetToolsHelpers.get_asset_tools()
for suffix, token in [("Known", "EPSG:25832"), ("Unknown", "TEST:Unresolved")]:
    name = "SyntheticGeo" + suffix
    folder = "/Game/Geo502Fixture"
    path = folder + "/" + name
    if mode == "create":
        assert not ue.EditorAssetLibrary.does_asset_exist(path)
        factory = ue.DataAssetFactory()
        factory.set_editor_property("data_asset_class", ue.RailwayGeoDefinition)
        obj = tools.create_asset(name, folder, ue.RailwayGeoDefinition, factory)
        obj.set_editor_property("definition_id", name)
        obj.set_editor_property("display_name", name)
        obj.set_editor_property("latitude_degrees", 12.5)
        obj.set_editor_property("crs", token)
        obj.set_editor_property("vertical_datum", "TEST:UnknownHeight")
    else:
        obj = ue.load_asset(path)
        assert obj.get_editor_property("schema_version") == 2
        assert obj.get_editor_property("legacy_crs_text") == token
        assert obj.get_editor_property("legacy_vertical_datum_text") == "TEST:UnknownHeight"
        assert obj.get_editor_property("latitude_degrees") == 12.5
        assert obj.get_editor_property("origin_locked")
        assert obj.get_outermost() not in ue.EditorLoadingAndSavingUtils.get_dirty_content_packages()
    if mode != "verify":
        assert ue.EditorAssetLibrary.save_loaded_asset(obj, only_if_is_dirty=False)
    ue.log("Geo502 " + mode + " passed " + name)
