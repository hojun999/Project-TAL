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

// 목중 가지 효과 입력(잎·열매·꽃). 모든 칸 0 = 꺼짐. 값은 습득 노드 표에서 정수로 바꿔 채운다(배율은 백분율).
USTRUCT(BlueprintType)
struct PROJECT_TAL_API FGajiCombatEffects
{
	GENERATED_BODY()

	// 집중 잎: 착용자 모든 부위의 유효 방어 보정
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gaji")
	int32 FocusDefenseBonus = 0;

	// 전환 잎: 착용자 속도 보정(행동 순서·회피)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gaji")
	int32 SwitchSpeedBonus = 0;

	// 집중 열매: 같은 집중 표적에 명중한 뒤 주 부위 직접 타격 명중 보정
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gaji")
	int32 FocusAccuracyBonus = 0;

	// 집중 꽃: 발동 행동의 누적 또는 분산 배율(%). 0 = 꺼짐
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gaji")
	int32 FocusBloomPercent = 0;

	// 집중 꽃: 같은 표적에 몇 번째 명중 행동에서 발동하는지
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gaji")
	int32 FocusBloomTriggerCount = 0;

	// 전환 열매: 전환 행동의 주 부위 직접 타격 명중 보정
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gaji")
	int32 SwitchAccuracyBonus = 0;

	// 전환 꽃: 전환 행동의 타격 파괴 누적 배율(%). 0 = 꺼짐
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gaji")
	int32 SwitchBloomPercent = 0;
};

// 유닛별 가지 판정 상태. 전투 시작 때 항상 초기값이고 스테이지 사이에 넘기지 않는다.
USTRUCT(BlueprintType)
struct PROJECT_TAL_API FGajiCombatState
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Gaji")
	FGuid FocusUnitId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Gaji")
	FName FocusPartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Gaji")
	int32 FocusStack = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Gaji")
	bool bFocusFruitReady = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Gaji")
	FGuid LastUnitId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Gaji")
	FName LastPartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Gaji")
	int32 FocusBloomActivations = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Gaji")
	int32 SwitchBloomActivations = 0;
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

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Gaji")
	FGajiCombatEffects GajiEffects;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Gaji")
	FGajiCombatState GajiState;

	const FPartRuntime* FindPart(FName PartId) const;
	bool IsDead() const;
};
