#pragma once

#include "CoreMinimal.h"
#include "Battle/Placement/BattleSlotTypes.h"
#include "BattlePresentationTypes.generated.h"

class UUnitVisualDefinition;
class ABattleUnitViewActor;
class UNiagaraSystem;
class USoundBase;

// 가지 꽃 보정 명중 연출 1종(이펙트 + 효과음). 자산이 비면 그 부분만 건너뛴다.
USTRUCT()
struct PROJECT_TAL_API FGajiBloomCue
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> Effect = nullptr;

	// Niagara 사용자 변수 User.Color에 넣는 색.
	UPROPERTY()
	FLinearColor EffectColor = FLinearColor::White;

	UPROPERTY()
	float EffectScale = 1.0f;

	UPROPERTY()
	TObjectPtr<USoundBase> Sound = nullptr;

	UPROPERTY()
	float Volume = 1.0f;

	UPROPERTY()
	float Pitch = 1.0f;
};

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
