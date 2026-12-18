#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Battle/Runtime/BattleRuntimeTypes.h"
#include "GajiSubsystem.generated.h"

class UBattleRuntime;

UENUM(BlueprintType)
enum class EGajiPath : uint8
{
	None,
	Focus,
	Switch
};

UENUM(BlueprintType)
enum class EGajiTier : uint8
{
	Root,
	Leaf,
	Fruit,
	Flower
};

UENUM(BlueprintType)
enum class EGajiEffectType : uint8
{
	None,
	Defense,
	Speed,
	AccuracySamePart,
	AccuracyPartSwitch,
	FocusBloom,
	SwitchBloom
};

// TryLearn·ResetAll 거절 사유. 검증 순서는 위에서 아래다(None 제외).
UENUM(BlueprintType)
enum class EGajiFailure : uint8
{
	None,
	UnknownNode,
	NotLearnable,
	InBattle,
	AlreadyLearned,
	PathLocked,
	PrerequisiteMissing
};

// 가지 노드 1개. 효과는 값만 들고 적용은 하지 않는다.
USTRUCT(BlueprintType)
struct PROJECT_TAL_API FGajiNodeDefinition
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Gaji")
	FName NodeId;

	UPROPERTY(BlueprintReadOnly, Category = "Gaji")
	EGajiPath Path = EGajiPath::None;

	UPROPERTY(BlueprintReadOnly, Category = "Gaji")
	EGajiTier Tier = EGajiTier::Root;

	UPROPERTY(BlueprintReadOnly, Category = "Gaji")
	TArray<FName> PrerequisiteNodeIds;

	UPROPERTY(BlueprintReadOnly, Category = "Gaji")
	EGajiEffectType EffectType = EGajiEffectType::None;

	UPROPERTY(BlueprintReadOnly, Category = "Gaji")
	float EffectValue = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Gaji")
	int32 EffectTriggerCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Gaji")
	FText DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "Gaji")
	FText EffectText;

	UPROPERTY(BlueprintReadOnly, Category = "Gaji")
	FText ConditionText;
};

// 목중 가지 습득 상태의 단독 소유자. 게임 실행 동안 하나만 살아 있고 저장하지 않는다.
UCLASS()
class PROJECT_TAL_API UGajiSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Gaji")
	static TArray<FGajiNodeDefinition> GetNodeDefinitions();

	static const FGajiNodeDefinition* FindNodeDefinition(FName NodeId);

	UFUNCTION(BlueprintPure, Category = "Gaji")
	EGajiFailure CanLearn(FName NodeId) const;

	UFUNCTION(BlueprintCallable, Category = "Gaji")
	EGajiFailure TryLearn(FName NodeId);

	UFUNCTION(BlueprintCallable, Category = "Gaji")
	EGajiFailure ResetAll();

	UFUNCTION(BlueprintPure, Category = "Gaji")
	bool IsLearned(FName NodeId) const;

	UFUNCTION(BlueprintPure, Category = "Gaji")
	TArray<FName> GetLearnedNodeIds() const;

	// 현재 습득 상태를 착용자 전투 입력으로 바꾼다. 습득하지 않은 칸은 0이다.
	UFUNCTION(BlueprintPure, Category = "Gaji")
	FGajiCombatEffects GetCombatEffects() const;

	UFUNCTION(BlueprintCallable, Category = "Gaji")
	void SetActiveBattle(UBattleRuntime* Runtime);

	UFUNCTION(BlueprintPure, Category = "Gaji")
	bool IsBattleInProgress() const;

private:
	UPROPERTY()
	TArray<FName> LearnedNodeIds;

	TWeakObjectPtr<UBattleRuntime> ActiveBattle;
};
