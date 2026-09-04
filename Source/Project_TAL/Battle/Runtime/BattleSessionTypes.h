#pragma once

#include "CoreMinimal.h"
#include "BattleRuntimeTypes.h"
#include "BattleSessionTypes.generated.h"

class UUnitDefinition;

UENUM(BlueprintType)
enum class EBattlePhase : uint8
{
	NotStarted,
	InProgress,
	Finished
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleParticipantInput
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Participant")
	TObjectPtr<UUnitDefinition> Definition = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Participant")
	FStageUnitState StageState;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Participant")
	FEquipmentSnapshot EquipmentSnapshot;
};
