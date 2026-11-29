#pragma once

#include "CoreMinimal.h"
#include "Battle/Parts/PartRuntimeTypes.h"
#include "Battle/Placement/BattleSlotTypes.h"
#include "Equipment/EquipmentTypes.h"
#include "BattleRuntimeTypes.generated.h"

class UUnitDefinition;

enum class EBattleDamageKind : uint8
{
	Direct,
	Connected,
	DisabledDispersion,
	DamagedDispersion,
	Bleeding,
	Severing,
	Miss
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FFractureRuntime
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Status Effect")
	int32 RemainingActivations = 0;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBleedRuntime
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Status Effect")
	FName SourcePartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Status Effect")
	int32 RemainingActivations = 0;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FStagePartState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Stage Part")
	FName PartId = NAME_None;

	UPROPERTY(BlueprintReadWrite, Category = "Stage Part")
	int32 CurrentHP = 0;

	UPROPERTY(BlueprintReadWrite, Category = "Stage Part")
	EPartState State = EPartState::Normal;

	UPROPERTY(BlueprintReadWrite, Category = "Stage Part")
	TMap<EAttackType, int32> TypeAccumulations = {
		{EAttackType::Blunt, 0},
		{EAttackType::Slash, 0}
	};
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FStageUnitState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Stage Unit")
	FGuid UnitInstanceId;

	UPROPERTY(BlueprintReadWrite, Category = "Stage Unit")
	int32 CurrentTotalHP = 0;

	UPROPERTY(BlueprintReadWrite, Category = "Stage Unit")
	int32 CurrentActionPoints = 0;

	UPROPERTY(BlueprintReadWrite, Category = "Stage Unit")
	TArray<FStagePartState> Parts;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FPartRuntime
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Part")
	bool bProtected = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Part")
	FName PartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Part")
	int32 CurrentHP = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Part")
	EPartState State = EPartState::Normal;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Part")
	TMap<EAttackType, int32> TypeAccumulations = {
		{EAttackType::Blunt, 0},
		{EAttackType::Slash, 0}
	};

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Status Effect")
	FFractureRuntime Fracture;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FEquipmentSnapshot
{
	GENERATED_BODY()

	// P18이 Snapshot을 채울 때 true로 설정한다.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	bool bIsSet = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	FGuid WeaponInstanceId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	FName WeaponDefinitionId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	FName WeaponClassId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	EAttackType WeaponAttackType = EAttackType::Blunt;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	float WeaponDamageMultiplier = 1.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	float WeaponAccuracyModifier = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	FWeaponOperationProfile WeaponOperationProfile;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	TMap<FName, float> ArmorDefenseModifiers;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleUnitRuntime
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Unit")
	TObjectPtr<UUnitDefinition> Definition = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Unit")
	FGuid UnitInstanceId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Unit")
	FBattleSlotId SlotId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Unit")
	int32 CurrentTotalHP = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Action Points")
	int32 CurrentActionPoints = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Action Points")
	int32 MaxActionPoints = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Action Points")
	int32 StageEntryActionPoints = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Unit")
	bool bIsGuarding = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Battle Unit")
	TArray<FPartRuntime> Parts;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Status Effect")
	TArray<FBleedRuntime> Bleeds;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	FEquipmentSnapshot EquipmentSnapshot;

	const FPartRuntime* FindPart(FName PartId) const;
	bool IsDead() const;
};
