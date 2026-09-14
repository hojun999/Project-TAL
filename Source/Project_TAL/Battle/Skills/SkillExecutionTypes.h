#pragma once

#include "CoreMinimal.h"
#include "Battle/Actions/BattleActionTypes.h"
#include "Battle/Damage/BattleDamageCalculator.h"
#include "Battle/Parts/PartStateResolver.h"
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
	ActionRejected,
	Protected
};

UENUM(BlueprintType)
enum class ESkillExecutionStage : uint8
{
	DefinitionValidated = 0,
	ActionPrepared = 1,
	HitCalculated = 2,
	DamageCalculated = 3,
	PartStateCalculated = 4,
	StatusEffectCalculationPending = 5,
	ActionCommitted = 6
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FHitCheckResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hit Check")
	FGuid TargetUnitInstanceId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hit Check")
	FName TargetPartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hit Check")
	float HitChance = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hit Check")
	int32 Roll = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hit Check")
	bool bHit = false;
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

UENUM(BlueprintType)
enum class ESkillTargetOutcome : uint8
{
	Hit,
	Miss,
	Protected,
	Severed,
	UnitDead
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBodyStateModifierResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body State")
	EPartState WorstState = EPartState::Normal;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body State")
	FName SourcePartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body State")
	float DamageMultiplier = 1.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body State")
	float AccuracyModifier = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body State")
	int32 RemainingPartCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body State")
	int32 HitCount = 1;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FSkillDirectTargetResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	int32 HitIndex = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FGuid TargetUnitInstanceId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FName TargetPartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	ESkillTargetOutcome Outcome = ESkillTargetOutcome::Miss;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FHitCheckResult HitCheckResult;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FDirectDamageResult DirectDamageResult;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FPartStateTransitionResult PartStateTransitionResult;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	TArray<ESkillExecutionStage> Stages;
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

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	TArray<FSkillDirectTargetResult> DirectResults;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	TArray<FSecondaryDamageResult> SecondaryResults;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FBodyStateModifierResult BodyStateResult;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FHitCheckResult HitCheckResult;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FDirectDamageResult DirectDamageResult;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FPartStateTransitionResult PartStateTransitionResult;

	// P13 상태 효과 계산 전이므로 false다. 직접 피해와 부위 상태 계산 뒤에도 모든 효과 계산은 아직 끝나지 않았다.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	bool bEffectsCalculated = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FActionCommitResult CommitResult;
};
