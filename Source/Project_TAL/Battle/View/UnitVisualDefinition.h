#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UnitVisualTypes.h"
#include "UnitVisualDefinition.generated.h"

class UUnitDefinition;
class UMaterialInterface;

UCLASS(BlueprintType)
class PROJECT_TAL_API UUnitVisualDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Unit")
	TObjectPtr<UUnitDefinition> UnitDefinition;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Parts")
	TObjectPtr<UMaterialInterface> SelectedPartMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Unit")
	FTransform UnitFocusLocalTransform;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Parts", meta = (TitleProperty = "VisualPartId"))
	TArray<FVisualPartDefinition> Parts;

	const FVisualPartDefinition* FindVisualPart(FName VisualPartId) const;
	bool ValidateDefinition(FString& OutError) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
