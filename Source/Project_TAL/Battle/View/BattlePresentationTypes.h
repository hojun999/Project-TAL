#pragma once

#include "CoreMinimal.h"
#include "Battle/Placement/BattleSlotTypes.h"
#include "BattlePresentationTypes.generated.h"

class UUnitVisualDefinition;
class ABattleUnitViewActor;

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleUnitViewSpawnRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Presentation")
	FGuid UnitInstanceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Presentation")
	TObjectPtr<UUnitVisualDefinition> VisualDefinition = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Presentation")
	TSubclassOf<ABattleUnitViewActor> ViewActorClass;
};

UENUM(BlueprintType)
enum class EBattlePresentationFailure : uint8
{
	None,
	InvalidWorld,
	InvalidRuntime,
	InvalidRequest,
	DuplicateUnit,
	MissingUnit,
	InvalidVisualDefinition,
	MissingSlotAnchor,
	DuplicateSlotAnchor,
	SpawnFailed,
	InitializeViewFailed,
	InitialStateFailed
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattlePresentationInitResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Presentation")
	EBattlePresentationFailure Failure = EBattlePresentationFailure::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Presentation")
	FGuid UnitInstanceId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Presentation")
	FBattleSlotId SlotId;
};
