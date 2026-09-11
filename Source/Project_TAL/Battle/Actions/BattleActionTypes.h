#pragma once

#include "CoreMinimal.h"
#include "BattleActionTypes.generated.h"

UENUM(BlueprintType)
enum class EBattleActionType : uint8
{
	BasicAttack,
	Skill,
	Guard,
	Wait,
	EndActivation
};

UENUM(BlueprintType)
enum class EBattleActionFailure : uint8
{
	None,
	BattleUnavailable,
	ActionInProgress,
	InvalidRequest,
	InvalidActivation,
	UnitUnavailable,
	BasicAttackAlreadyUsed,
	InsufficientActionPoints,
	GuardUnavailable,
	InvalidActionId
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FGuardDefinition
{
	GENERATED_BODY()

	// None과 경감률 0은 방어 불가를 뜻한다. 대체 부위를 자동 선택하지 않는다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Guard")
	FName PartId = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BaseDamageReduction = 0.0f;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleActionRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Action")
	FGuid UnitInstanceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Action")
	int32 ExpectedRoundNumber = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Action")
	EBattleActionType Type = EBattleActionType::BasicAttack;

	// 스킬만 사용한다. 다른 행동의 비용·종료 여부는 공통 규칙으로 결정한다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Action", meta = (ClampMin = "0"))
	int32 ActionPointCost = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Action")
	bool bEndsActivation = false;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FActionCommitResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Action")
	EBattleActionFailure Failure = EBattleActionFailure::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Action")
	int32 ActionPointDelta = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Action")
	int32 CurrentActionPoints = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Action")
	bool bActivationEnded = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Action")
	bool bBattleEnded = false;
};
