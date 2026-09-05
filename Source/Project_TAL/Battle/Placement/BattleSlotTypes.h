#pragma once

#include "CoreMinimal.h"
#include "BattleSlotTypes.generated.h"

UENUM(BlueprintType)
enum class EBattleSide : uint8
{
	Ally,
	Enemy
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleSlotId
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Slot")
	EBattleSide Side = EBattleSide::Ally;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Slot", meta = (ClampMin = "0"))
	int32 Index = INDEX_NONE;

	bool IsValid() const
	{
		return (Side == EBattleSide::Ally || Side == EBattleSide::Enemy) && Index >= 0;
	}

	bool operator==(const FBattleSlotId& Other) const
	{
		return Side == Other.Side && Index == Other.Index;
	}
};
