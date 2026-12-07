#pragma once

#include "CoreMinimal.h"
#include "Battle/Actions/BattleActionTypes.h"
#include "Battle/Parts/PartRuntimeTypes.h"
#include "Engine/DataAsset.h"
#include "SkillDefinition.generated.h"

UENUM(BlueprintType)
enum class ESkillTargetMode : uint8
{
	Single,
	Connected,
	Horizontal,
	All
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FSkillPartRequirement
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Usage Parts")
	TArray<FName> PartIds;

	// 부분 사용을 허용할 때만 실제 판정에 사용한다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Usage Parts", meta = (ClampMin = "1", EditCondition = "bAllowPartialUsage"))
	int32 MinimumRemainingCount = 1;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Usage Parts")
	bool bAllowPartialUsage = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Usage Parts")
	bool bUseRemainingPartCountAsHitCount = false;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FPartStatePenalty
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Body State")
	float DamageMultiplier = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Body State")
	float AccuracyModifier = 0.0f;
};

UCLASS(BlueprintType)
class PROJECT_TAL_API USkillDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	FName RequiredWeaponClassId = NAME_None;

	// 실제 장착 클래스 공급은 P18에서 연결한다.
	UFUNCTION(BlueprintPure, Category = "Equipment")
	bool IsWeaponClassAllowed(FName WeaponClassId) const;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Skill")
	FName SkillId = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Skill")
	FText DisplayName;

	// HUD 스킬 버튼 툴팁에 보이는 설명.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Skill", meta = (MultiLine = "true"))
	FText Description;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Action")
	EBattleActionType ActionType = EBattleActionType::Skill;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Damage")
	EAttackType AttackType = EAttackType::Blunt;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Damage", meta = (ClampMin = "0.0"))
	float BaseDamage = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target")
	ESkillTargetMode TargetMode = ESkillTargetMode::Single;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Usage Parts")
	FSkillPartRequirement UsageParts;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Body State")
	bool bOverrideBodyStatePenalties = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Body State", meta = (EditCondition = "bOverrideBodyStatePenalties"))
	FPartStatePenalty DisabledPenalty = {0.75f, -10.0f};

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Body State", meta = (EditCondition = "bOverrideBodyStatePenalties"))
	FPartStatePenalty DamagedPenalty = {0.50f, -20.0f};

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Action", meta = (ClampMin = "0"))
	int32 ActionPointCost = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hit")
	float HitChanceModifier = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hit")
	bool bAlwaysHits = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Status Effect", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FractureChance = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Status Effect", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BleedingChance = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Action")
	bool bEndsActivation = false;

	bool ValidateDefinition(FString& OutError) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
