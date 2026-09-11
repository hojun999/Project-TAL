#pragma once

#include "CoreMinimal.h"
#include "Battle/Actions/BattleActionTypes.h"
#include "SkillDefinition.h"
#include "SkillExecutionTypes.generated.h"

UENUM(BlueprintType)
enum class ESkillExecutionFailure : uint8
{
	None,
	InvalidDefinition,
	InvalidRequest,
	UnsupportedTargetMode,
	UsagePartsUnavailable,
	InvalidTarget,
	TargetPartUnavailable,
	ActionRejected
};

UENUM(BlueprintType)
enum class ESkillExecutionStage : uint8
{
	DefinitionValidated,
	ActionPrepared,
	HitCalculationPending,
	DamageCalculationPending,
	PartStateCalculationPending,
	StatusEffectCalculationPending,
	ActionCommitted
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FSkillExecutionRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skill Execution")
	TObjectPtr<USkillDefinition> Skill = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skill Execution")
	FGuid UnitInstanceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skill Execution")
	int32 ExpectedRoundNumber = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skill Execution")
	FGuid TargetUnitInstanceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skill Execution")
	FName TargetPartId = NAME_None;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FSkillExecutionResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	ESkillExecutionFailure Failure = ESkillExecutionFailure::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	TObjectPtr<USkillDefinition> Skill = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FName SkillId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FGuid TargetUnitInstanceId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FName TargetPartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	TArray<ESkillExecutionStage> Stages;

	// P08/P09/P10/P13 계산 전이므로 false다. Pending 단계도 실제 효과가 계산되지 않았음을 뜻한다.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	bool bEffectsCalculated = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FActionCommitResult CommitResult;
};
