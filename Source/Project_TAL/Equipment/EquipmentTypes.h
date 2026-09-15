#pragma once

#include "CoreMinimal.h"
#include "Battle/Parts/PartRuntimeTypes.h"
#include "EquipmentTypes.generated.h"

class UEquipmentDefinition;

UENUM(BlueprintType)
enum class EEquipmentType : uint8
{
	Weapon,
	Armor
};

UENUM(BlueprintType)
enum class EEquipmentSlot : uint8
{
	MainHand,
	Head,
	Torso,
	LeftArm,
	RightArm,
	LeftLeg,
	RightLeg
};

// 부위 상태 판정은 P17에서 수행한다. 정상 운용 보정은 1/0이다.
USTRUCT(BlueprintType)
struct PROJECT_TAL_API FWeaponOperationProfile
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Operation")
	TArray<FName> PrimaryPartIds;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Operation", meta = (ClampMin = "1"))
	int32 NormalRequiredPartCount = 1;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Operation", meta = (ClampMin = "1"))
	int32 MinimumRequiredPartCount = 1;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Operation", meta = (ClampMin = "0.0"))
	float MinimumDamageMultiplier = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Operation")
	float MinimumAccuracyModifier = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Operation")
	bool bAlternativeAllowed = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Operation", meta = (EditCondition = "bAlternativeAllowed", EditConditionHides))
	TArray<FName> AlternativePartIds;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Operation", meta = (ClampMin = "0.0", EditCondition = "bAlternativeAllowed", EditConditionHides))
	float AlternativeDamageMultiplier = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Operation", meta = (EditCondition = "bAlternativeAllowed", EditConditionHides))
	float AlternativeAccuracyModifier = 0.0f;

	bool Validate(FString& OutError) const;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FWeaponDefinitionData
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Weapon")
	FName WeaponClassId = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Weapon")
	EAttackType AttackType = EAttackType::Blunt;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Weapon", meta = (ClampMin = "0.0"))
	float DamageMultiplier = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Weapon")
	float AccuracyModifier = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Weapon")
	FWeaponOperationProfile OperationProfile;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FArmorDefinitionData
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Armor")
	FName ArmorClassId = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Armor", meta = (ClampMin = "0.0"))
	float DefenseModifier = 0.0f;
};

// 실제 소유 배열은 P16의 UPROPERTY에서 보관한다.
USTRUCT(BlueprintType)
struct PROJECT_TAL_API FEquipmentInstance
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	FGuid EquipmentInstanceId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	TObjectPtr<UEquipmentDefinition> Definition = nullptr;

	static bool CreateEquipmentInstance(UEquipmentDefinition* Definition,
		FEquipmentInstance& OutInstance, FString& OutError);
};
