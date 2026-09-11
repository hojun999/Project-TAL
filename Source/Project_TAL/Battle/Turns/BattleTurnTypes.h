#pragma once

#include "CoreMinimal.h"
#include "Battle/Placement/BattleSlotTypes.h"
#include "BattleTurnTypes.generated.h"

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FRoundOrderEntry
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Turn")
	FGuid UnitInstanceId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Turn")
	FBattleSlotId SlotId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Turn")
	float BaseSpeed = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Turn")
	int32 RandomRoll = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Turn")
	float FinalSpeed = 0.0f;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleRoundState
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Turn")
	int32 RoundNumber = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Turn")
	TArray<FRoundOrderEntry> OrderedEntries;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Turn")
	int32 CurrentEntryIndex = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Turn")
	bool bActivationInProgress = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Turn")
	bool bBasicAttackUsed = false;
};
