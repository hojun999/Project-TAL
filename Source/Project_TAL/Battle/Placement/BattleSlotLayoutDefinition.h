#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "BattleSlotTypes.h"
#include "BattleSlotLayoutDefinition.generated.h"

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleSlotPosition
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Slot Layout") FBattleSlotId SlotId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Slot Layout", meta = (Units = "cm")) FVector Position = FVector::ZeroVector;
};

UCLASS(BlueprintType)
class PROJECT_TAL_API UBattleSlotLayoutDefinition : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Slot Layout") TArray<FBattleSlotPosition> Slots;
	bool ValidateDefinition(FString& Error) const;
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
