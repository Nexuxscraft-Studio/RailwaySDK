#pragma once
#include "EditorValidatorBase.h"
#include "RailwayTurnoutValidator.generated.h"

/** The part of the data check that needs calculated geometry or loaded references: turnout definitions, and placed turnouts with their definitions. */
UCLASS()
class URailwayTurnoutValidator final : public UEditorValidatorBase
{
	GENERATED_BODY()
public:
	virtual bool CanValidateAsset_Implementation(const FAssetData&, UObject*, FDataValidationContext&) const override;
	virtual EDataValidationResult ValidateLoadedAsset_Implementation(const FAssetData&, UObject*, FDataValidationContext&) override;
};
