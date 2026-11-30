// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Battle/Actions/BattleActionTypes.h"
#include "Battle/AI/BattleAITypes.h"
#include "Battle/Parts/PartRuntimeTypes.h"
#include "Equipment/EquipmentTypes.h"
#include "Engine/DataAsset.h"
#include "UnitDefinition.generated.h"

UENUM(BlueprintType)
enum class EDeathConditionType : uint8
{
	TotalHPDepleted,
	AnyPartDepleted,
	AllPartsDepleted
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FDeathConditionDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Death")
	EDeathConditionType Type = EDeathConditionType::TotalHPDepleted;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Death")
	TArray<FName> PartIds;
};

// 전투 중 변하지 않는 한 개의 부위 정의
USTRUCT(BlueprintType)
struct PROJECT_TAL_API FPartDefinition
{
	GENERATED_BODY()

	// 부위를 식별하는 고유 ID
	// 예: Head, Body, RightLeg, Tentacle_01
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Part")
	FName PartId = NAME_None;

	// UI에 표시할 이름
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Part")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Part Protection")
	bool bProtectedByDefault = false;

	// 해당 부위의 최대 HP
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Part", meta = (ClampMin = "1"))
	int32 MaxHP = 1;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Part Defense")
	bool bOverrideDefense = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Part Defense", meta = (ClampMin = "0.0", EditCondition = "bOverrideDefense"))
	float DefenseOverride = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Part Attack Types")
	TMap<EAttackType, FPartTypeDefinition> AttackTypes = {
		{EAttackType::Blunt, FPartTypeDefinition()},
		{EAttackType::Slash, FPartTypeDefinition()}
	};

	// 부모 부위 ID, 루트는 NAME_None
	// 사람형 유닛에서는 일반적으로 Body가 루트
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Parts Hierarchy")
	FName ParentPartId = NAME_None;

	// 가로·전체 공격의 행 구분
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Parts Hierarchy", meta = (ClampMin = "0"))
	int32 HorizontalLayer = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Part")
	bool bCorePart = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Part")
	float PartEvasionModifier = 0.0f;

	// 해당 부위에 피해가 발생했을 때
	// 연결 피해를 받을 수 있는 직접 연결 부위들
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Connection Part")
	TArray<FName> ConnectedPartIds;

	// 함께 절단할 전체 목록. 직접 연결이나 ParentPartId에서 추론하지 않는다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Severing")
	TArray<FName> SeveredDependentPartIds;

	// 한 게임플레이 부위에 대응하는 복수 시각 파츠의 매핑 키.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Parts")
	TArray<FName> VisualPartIds;

	// 해당 부위가 받은 최종 직접 피해 중
	// 연결 부위 대미지 분산 전 총 피해 결정 계수
	// if) damage 100, ConnectionCoefficient = 0.3, 부위 개수 = 5
	// -> 100 * 0.3 = 30, 한 부위당 연결 피해 = 30 / 5 = 6
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Connection", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ConnectionCoefficient = 0.0f;
};

// WASD 부위 탐색의 한 선택 계층. 가로 공격용 HorizontalLayer와 별개다.
USTRUCT(BlueprintType)
struct PROJECT_TAL_API FPartSelectionLayer
{
	GENERATED_BODY()

	// 화면 좌→우 순서 (A = 앞쪽, D = 뒤쪽)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Part Selection", meta = (GetOptions = "GetPartIdOptions"))
	TArray<FName> PartIds;
};

UCLASS(BlueprintType)
class PROJECT_TAL_API UUnitDefinition : public UDataAsset
{
	GENERATED_BODY()
	
	// - 최대 전체 HP, 속도, 명중률, 회피율, 방어력, 행동력 사용 여부와 최대값 저장
	// - 유닛별 부위 Definition과 사망 조건 저장
	// - 김돌쇠, 박무사, 장산범은 동일 클래스의 서로 다른 DataAsset 인스턴스로 정의

public:
	// 빈 목록은 해당 종류의 장비를 허용하지 않는다. 장착 판정은 P16에서 수행한다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	TArray<FName> AllowedWeaponClassIds;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	TArray<FName> AllowedArmorClassIds;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	TMap<EEquipmentSlot, FName> EquipmentSlotPartIds;

	// 유닛 표시 이름
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Unit")
	FText DisplayName;

	// 유닛의 최대 전체 HP
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Unit", meta = (ClampMin = "1"))
	int32 MaxTotalHP = 1;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Unit", meta = (ClampMin = "0.0"))
	float Speed = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Unit", meta = (ClampMin = "0.0"))
	float Accuracy = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Unit", meta = (ClampMin = "0.0"))
	float EvasionRate = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Unit", meta = (ClampMin = "0.0"))
	float Defense = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Status Effect")
	bool bCanBleed = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attack Types", meta = (ClampMin = "0.0"))
	TMap<EAttackType, float> AttackTypeMultipliers = {
		{EAttackType::Blunt, 1.0f},
		{EAttackType::Slash, 1.0f}
	};

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Action Points")
	bool bUsesActionPoints = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Action Points", meta = (ClampMin = "0"))
	int32 MaxActionPoints = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Action Points", meta = (ClampMin = "0"))
	int32 InitialActionPoints = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Guard")
	FGuardDefinition Guard;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AI")
	TArray<FAIActionDefinition> AIActionOptions;

	// 해당 유닛을 구성하는 모든 부위
	// TitleProperty를 지정하면 에디터 배열 항목에 PartId 표시됨 -> 수정 쉬워짐
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Parts", meta = (TitleProperty = "PartId"))
	TArray<FPartDefinition> Parts;

	// 등록된 부위 중 작업자가 직접 선택한다. 자동 할당하지 않는다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Parts", meta = (GetOptions = "GetPartIdOptions"))
	FName InitialTargetPartId = NAME_None;

	// 행 번호가 선택 계층 값(0 = 머리). 비우면 WASD 부위 탐색을 쓰지 않는다. 값이 있으면 모든 부위가 정확히 한 번씩 들어간다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Parts")
	TArray<FPartSelectionLayer> PartSelectionLayers;

	// 빈 배열이면 기본으로 전체 HP가 0일 때 사망한다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Death")
	TArray<FDeathConditionDefinition> DeathConditions;

	const FPartDefinition* FindPartDefinition(FName PartId) const;
	bool ValidateDefinition(FString& OutError) const;

	UFUNCTION(BlueprintPure, Category = "Parts")
	bool GetPartDefinition(FName PartId, FPartDefinition& OutDefinition) const;

	// 장비 보정을 제외한 기본 방어력.
	UFUNCTION(BlueprintPure, Category = "Parts")
	bool GetPartBaseDefense(FName PartId, float& OutDefense) const;

	UFUNCTION(BlueprintPure, Category = "Parts")
	bool GetPartDamageMultiplier(FName PartId, EAttackType AttackType, float& OutMultiplier) const;

	UFUNCTION(BlueprintPure, Category = "Parts")
	bool GetInitialTargetPartId(FName& OutPartId) const;

	UFUNCTION()
	TArray<FString> GetPartIdOptions() const;

	// 부위 설정 에디터용. PartId를 Layer행의 Index 자리로 옮긴다(Index는 행 범위로 맞춤, Layer == 행 수면 맨 아래 새 행).
	// Layer가 [0, 행 수] 밖이거나 PartId가 None이면 바꾸지 않는다. 옮긴 뒤 빈 행은 지운다(아래 행 번호가 당겨짐).
	// 전 부위 포함 여부는 검사하지 않는다(ValidateDefinition 몫). 바뀌었으면 true.
	static bool MovePartInSelectionLayers(TArray<FPartSelectionLayer>& Layers, FName PartId, int32 Layer, int32 Index);

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
