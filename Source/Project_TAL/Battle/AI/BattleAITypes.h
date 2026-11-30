#pragma once

#include "CoreMinimal.h"
#include "Battle/Skills/SkillExecutionTypes.h"
#include "BattleAITypes.generated.h"

UENUM(BlueprintType)
enum class EAIActionSource : uint8
{
	OwnSkill,
	Mimic
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FAIActionDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AI")
	EAIActionSource Source = EAIActionSource::OwnSkill;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AI")
	TObjectPtr<USkillDefinition> Skill = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AI")
	int32 Weight = 1;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AI")
	TMap<int32, int32> RemainingUsagePartCountWeights;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FRecordedPlayerAttack
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<USkillDefinition> Definition = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	EAttackType AttackType = EAttackType::Blunt;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	ESkillTargetMode TargetMode = ESkillTargetMode::Single;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	float BaseDamage = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	float FractureChance = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	float BleedingChance = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	int32 HitCount = 1;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FAIActionDecision
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	FGuid UnitInstanceId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	EAIActionSource Source = EAIActionSource::OwnSkill;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<USkillDefinition> Skill = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<USkillDefinition> MimickedDefinition = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	FGuid TargetUnitInstanceId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	FName TargetPartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	int32 ActionRoll = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	int32 MimicRecordRoll = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	int32 TargetUnitRoll = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	int32 TargetPartRoll = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	bool bWaited = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	FSkillExecutionResult SkillResult;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	FActionCommitResult BasicActionResult;
};
