#pragma once

#include "CoreMinimal.h"
#include "Battle/Skills/SkillExecutionTypes.h"
#include "BattleHUDTypes.generated.h"

// 표시 값에는 Runtime, Definition, View 등 UObject 참조를 넣지 않는다.

// 6부위 도식의 부위 상태 색 단계(GDD-014 10절). 손상은 무력화와 같은 Disabled로 본다(임시값).
UENUM(BlueprintType)
enum class EBattleHUDPartCondition : uint8
{
	Healthy,
	Wounded,
	Critical,
	Disabled,
	Severed
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleHUDDestruction
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) EAttackType Type = EAttackType::Blunt;
	UPROPERTY(BlueprintReadOnly) bool bCanDestroy = false;
	UPROPERTY(BlueprintReadOnly) int32 Accumulation = 0;
	UPROPERTY(BlueprintReadOnly) int32 Threshold = 0;
	UPROPERTY(BlueprintReadOnly) float BarFraction = 0.0f;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleHUDPart
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName PartId = NAME_None;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) int32 HP = 0;
	UPROPERTY(BlueprintReadOnly) int32 MaxHP = 0;
	UPROPERTY(BlueprintReadOnly) EPartState State = EPartState::Normal;
	UPROPERTY(BlueprintReadOnly) bool bProtected = false;
	UPROPERTY(BlueprintReadOnly) float BaseDefense = 0.0f;
	UPROPERTY(BlueprintReadOnly) float SnapshotDefense = 0.0f;
	UPROPERTY(BlueprintReadOnly) float EffectiveDefense = 0.0f;
	UPROPERTY(BlueprintReadOnly) TArray<FBattleHUDDestruction> Destruction;
	UPROPERTY(BlueprintReadOnly) int32 PrimaryDestructionIndex = INDEX_NONE;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleHUDUnit
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FGuid UnitInstanceId;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) int32 HP = 0;
	UPROPERTY(BlueprintReadOnly) int32 MaxHP = 0;
	UPROPERTY(BlueprintReadOnly) bool bShowAP = false;
	UPROPERTY(BlueprintReadOnly) int32 AP = 0;
	UPROPERTY(BlueprintReadOnly) int32 MaxAP = 0;
	UPROPERTY(BlueprintReadOnly) bool bCurrent = false;
	UPROPERTY(BlueprintReadOnly) bool bDead = false;
	UPROPERTY(BlueprintReadOnly) float WeaponDamageMultiplier = 1.0f;
	UPROPERTY(BlueprintReadOnly) float WeaponAccuracyModifier = 0.0f;
	UPROPERTY(BlueprintReadOnly) TArray<FBattleHUDPart> Parts;
	// 6부위 도식 칸의 부위 ID. 순서 Head·Torso·LeftArm·RightArm·LeftLeg·RightLeg, 장비 칸 매핑이 없으면 None.
	UPROPERTY(BlueprintReadOnly) TArray<FName> BodyDiagramPartIds;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleHUDOrderEntry
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FGuid UnitInstanceId;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) float FinalSpeed = 0.0f;
	UPROPERTY(BlueprintReadOnly) bool bCurrent = false;
	UPROPERTY(BlueprintReadOnly) bool bCompleted = false;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleHUDAction
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) EBattleActionType Type = EBattleActionType::BasicAttack;
	UPROPERTY(BlueprintReadOnly) FName SkillId = NAME_None;
	UPROPERTY(BlueprintReadOnly) FText Name;
	// 툴팁 첫 줄. 스킬은 USkillDefinition::Description, 방어·대기·차례 종료는 고정 문구.
	UPROPERTY(BlueprintReadOnly) FText Description;
	UPROPERTY(BlueprintReadOnly) int32 APCost = 0;
	// 스킬 정의의 대상 방식. 방어·대기·차례 종료는 기본값 Single.
	UPROPERTY(BlueprintReadOnly) ESkillTargetMode TargetMode = ESkillTargetMode::Single;
	UPROPERTY(BlueprintReadOnly) bool bAvailable = false;
	UPROPERTY(BlueprintReadOnly) ESkillExecutionFailure SkillFailure = ESkillExecutionFailure::None;
	UPROPERTY(BlueprintReadOnly) EBattleActionFailure ActionFailure = EBattleActionFailure::None;
	UPROPERTY(BlueprintReadOnly) FText Reason;
	// 행동하는 유닛의 꽃 고정 문구(이름·효과·조건). 꽃이 없거나 공격·스킬이 아니면 빈 값.
	UPROPERTY(BlueprintReadOnly) FText BloomText;
};

// 부위 위 효과 배지 1개(지금은 집중 꽃 스택만). ToolTip은 현재 상태 문구이며 결과 예측을 넣지 않는다.
USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleHUDPartEffect
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FGuid UnitInstanceId;
	UPROPERTY(BlueprintReadOnly) FName PartId = NAME_None;
	UPROPERTY(BlueprintReadOnly) int32 Stack = 0;
	UPROPERTY(BlueprintReadOnly) FText ToolTip;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleHUDFrame
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) int32 RoundNumber = 0;
	UPROPERTY(BlueprintReadOnly) FGuid CurrentUnitInstanceId;
	UPROPERTY(BlueprintReadOnly) TArray<FBattleHUDUnit> Allies;
	UPROPERTY(BlueprintReadOnly) TArray<FBattleHUDUnit> Enemies;
	UPROPERTY(BlueprintReadOnly) FBattleHUDUnit SelectedEnemy;
	UPROPERTY(BlueprintReadOnly) FName SelectedPartId = NAME_None;
	UPROPERTY(BlueprintReadOnly) TArray<FBattleHUDOrderEntry> Order;
	UPROPERTY(BlueprintReadOnly) TArray<FBattleHUDAction> Actions;
};
