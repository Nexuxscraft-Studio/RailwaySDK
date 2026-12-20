#pragma once
#include "EditorValidatorBase.h"
#include "RailwayVisualValidator.generated.h"

UCLASS()
class URailwayVisualValidator final : public UEditorValidatorBase
{
	GENERATED_BODY()
public:
	virtual bool CanValidateAsset_Implementation(const FAssetData&, UObject*, FDataValidationContext&) const override;
	virtual EDataValidationResult ValidateLoadedAsset_Implementation(const FAssetData&, UObject*, FDataValidationContext&) override;
};
