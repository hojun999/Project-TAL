#pragma once

#include "CoreMinimal.h"
#include "BattleRuntimeTypes.h"
#include "BattleSessionTypes.generated.h"

class UUnitDefinition;
class UPartyEquipmentState;

UENUM(BlueprintType)
enum class EBattlePhase : uint8
{
	NotStarted,
	InProgress,
	Finished
};

UENUM(BlueprintType)
enum class EBattleResult : uint8
{
	None,
	Victory,
	Defeat,
	Invalid
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleParticipantInput
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Participant")
	TObjectPtr<UUnitDefinition> Definition = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Participant")
	TObjectPtr<UPartyEquipmentState> PartyEquipmentState = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Participant")
	FGuid CharacterId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Participant")
	FStageUnitState StageState;

	// 기본값(모두 0)은 가지 효과 없음. 집중·전환을 동시에 켜면 StartBattle이 거절한다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Participant")
	FGajiCombatEffects GajiEffects;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleEndResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Result")
	EBattleResult Result = EBattleResult::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Result")
	TArray<FStageUnitState> AllyStates;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Result")
	TArray<FStageUnitState> EnemyStates;
};
