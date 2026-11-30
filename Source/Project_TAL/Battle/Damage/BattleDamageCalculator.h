#pragma once

#include "CoreMinimal.h"
#include "Battle/Parts/PartRuntimeTypes.h"
#include "BattleDamageCalculator.generated.h"

struct PROJECT_TAL_API FDirectDamageInput
{
	double SkillDamage = 0.0;
	double AttackerModifier = 1.0;
	double EquipmentModifier = 1.0;
	double WeaponOperationModifier = 1.0;
	double BodyStateModifier = 1.0;
	double EffectiveDefense = 0.0;
	double AttackTypeMultiplier = 1.0;
	double GuardReduction = 0.0;
	FGuid TargetUnitInstanceId;
	FName TargetPartId = NAME_None;
	EAttackType AttackType = EAttackType::Blunt;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FDirectDamageResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	FGuid TargetUnitInstanceId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	FName TargetPartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	EAttackType AttackType = EAttackType::Blunt;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	double SkillDamage = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	double AfterAttackerModifier = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	double AfterEquipmentModifier = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	double AfterWeaponOperationModifier = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	double AfterBodyStateModifier = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	double AfterDefense = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	double AfterAttackTypeMultiplier = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	double AfterGuardReduction = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	int32 FinalDamage = 0;
};

UENUM(BlueprintType)
enum class ESecondaryDamageType : uint8
{
	Connected,
	DisabledDispersion,
	DamagedDispersion
};

struct PROJECT_TAL_API FSecondaryDamageInput
{
	int32 FinalDirectDamage = 0;
	double ConnectionCoefficient = 0.0;
	FName StartingPartId = NAME_None;
	ESecondaryDamageType DamageType = ESecondaryDamageType::DisabledDispersion;
	TArray<FName> ReceiverPartIds;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FSecondaryDamageResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Secondary Damage")
	FName StartingPartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Secondary Damage")
	FName ReceiverPartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Secondary Damage")
	ESecondaryDamageType DamageType = ESecondaryDamageType::DisabledDispersion;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Secondary Damage")
	bool bProtected = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Secondary Damage")
	int32 AllocatedDamage = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Secondary Damage")
	int32 AppliedDamage = 0;
};

struct PROJECT_TAL_API FSecondaryDamageAllocation
{
	FName StartingPartId = NAME_None;
	FName ReceiverPartId = NAME_None;
	ESecondaryDamageType DamageType = ESecondaryDamageType::DisabledDispersion;
	int32 AllocatedDamage = 0;
};

class PROJECT_TAL_API FBattleDamageCalculator
{
public:
	static bool CalculateDirectDamage(const FDirectDamageInput& Input, FDirectDamageResult& OutResult);
	static bool CalculateSecondaryDamage(const FSecondaryDamageInput& Input,
		TArray<FSecondaryDamageAllocation>& OutAllocations);
};
