"""Read the disposable WorldFixture Geo package with the 005.1 editor. Never save it."""
import unreal as ue

asset = ue.load_asset("/Game/GeoWorld502/SyntheticGeo502.SyntheticGeo502")
if asset is None:
    ue.log("Geo502 legacy reader rejected the package")
else:
    schema = asset.get_editor_property("schema_version")
    ue.log(f"Geo502 legacy reader saw schema {schema}")
    if schema != 2:
        raise RuntimeError("The schema-1 reader mistook a schema-2 definition for schema 1")
    if asset.get_outermost() in ue.EditorLoadingAndSavingUtils.get_dirty_content_packages():
        raise RuntimeError("Legacy read dirtied the package")
    validator = ue.get_editor_subsystem(ue.EditorValidatorSubsystem)
    result, errors, warnings = validator.is_object_valid(asset, ue.DataValidationUsecase.MANUAL)
    messages = [str(error) for error in errors]
    ue.log(f"Geo502 legacy validation: {result} {messages}")
    if not any("SchemaVersion" in message for message in messages):
        raise RuntimeError("The old validator did not detect the incompatible schema")
