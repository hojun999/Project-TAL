#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "BattleSlotTypes.h"
#include "BattleUnitLayoutDefinition.generated.h"

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleUnitPlacement
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Unit Layout") FBattleSlotId SlotId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Unit Layout") FTransform RelativeTransform;
};

UCLASS(BlueprintType)
class PROJECT_TAL_API UBattleUnitLayoutDefinition : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Unit Layout") TArray<FBattleUnitPlacement> Units;
	bool ValidateDefinition(FString& Error) const;
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
