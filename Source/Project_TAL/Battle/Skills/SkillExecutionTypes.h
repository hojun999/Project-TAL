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
	StatusEffectCalculated = 5,
	ActionCommitted = 6
};

// 이번 공격 행동에서 발동한 가지 꽃. 주 부위 명중이 있는 꽃 행동만 None이 아니다.
UENUM(BlueprintType)
enum class EGajiBloomKind : uint8
{
	None,
	FocusAccumulation,
	FocusDispersion,
	Switch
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

	// 1~1000, 0은 판정 안 함.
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

	// 주 부위 한정이 아닌 외부 조건 명중 보정. 모든 직접 타격의 명중 합에 더하기만 한다.
	// 가지 열매 보정은 Runtime이 내부에서 계산하므로 이 칸으로 넘기지 않는다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skill Execution")
	float ConditionalAccuracyBonus = 0.0f;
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
	double DamageMultiplier = 1.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body State")
	float AccuracyModifier = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body State")
	int32 RemainingPartCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body State")
	int32 HitCount = 1;
};

struct FBattleUnitRuntime;

// 검증된 스킬과 지정 부위의 보정만 계산한다. 최소 개수와 타격 수 정책은 호출자가 소유한다.
PROJECT_TAL_API bool CalculateBodyStateModifiers(const FBattleUnitRuntime& Unit, const USkillDefinition& Skill,
	TConstArrayView<FName> PartIds, FBodyStateModifierResult& OutResult);

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FStatusEffectApplyResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Status Effect")
	FName SourcePartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Status Effect")
	bool bFractureRolled = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Status Effect")
	float FractureRoll = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Status Effect")
	bool bFractureApplied = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Status Effect")
	bool bBleedingRolled = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Status Effect")
	float BleedingRoll = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Status Effect")
	bool bBleedingApplied = false;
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
	TArray<FStatusEffectApplyResult> StatusEffectResults;

	// 꽃 행동에서 보정받은 주 부위 명중 타격이면 true. 타격 표현용.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	bool bGajiBloomApplied = false;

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

	// 행동당 1개. 발동 행동 표현·집계용.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	EGajiBloomKind GajiBloom = EGajiBloomKind::None;

	// 요청이 거절되면 false, Miss를 포함해 실행에 성공하면 true다.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	bool bEffectsCalculated = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skill Execution")
	FActionCommitResult CommitResult;
};
