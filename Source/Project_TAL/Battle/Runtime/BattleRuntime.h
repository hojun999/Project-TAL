#pragma once

#include "CoreMinimal.h"
#include "BattleRuntimeTypes.h"
#include "BattleSessionTypes.h"
#include "Battle/Turns/BattleTurnTypes.h"
#include "UObject/Object.h"
#include "BattleRuntime.generated.h"

class UUnitDefinition;

UCLASS(BlueprintType)
class PROJECT_TAL_API UBattleRuntime : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool StartBattle(const TArray<FBattleParticipantInput>& AllyParticipants,
		const TArray<FBattleParticipantInput>& EnemyParticipants, int32 RandomSeed);

	UFUNCTION(BlueprintCallable, Category = "Battle Turn")
	bool BeginCurrentActivation(FGuid& OutUnitInstanceId, int32& OutRoundNumber);

	UFUNCTION(BlueprintCallable, Category = "Battle Turn")
	bool CompleteCurrentActivation(const FGuid& ExpectedUnitInstanceId, int32 ExpectedRoundNumber);

	UFUNCTION(BlueprintPure, Category = "Battle Turn")
	bool GetCurrentRoundView(FBattleRoundState& OutView, FGuid& OutCurrentUnitInstanceId) const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	EBattlePhase GetBattlePhase() const { return Phase; }

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool CanAcceptAction() const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool CanUnitAct(const FGuid& UnitInstanceId) const;

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	EBattleResult EvaluateBattleResult();

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool FinishBattle(FBattleEndResult& OutResult);

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	EBattleResult GetBattleResult() const { return Result; }

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool GetUnitRuntime(const FGuid& UnitInstanceId, FBattleUnitRuntime& OutRuntime) const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool GetPartRuntime(const FGuid& UnitInstanceId, FName PartId, FPartRuntime& OutPart) const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool GetSlotId(const FGuid& UnitInstanceId, FBattleSlotId& OutSlotId) const;

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool ChangeTotalHP(const FGuid& UnitInstanceId, int32 Delta);

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool ChangePartHP(const FGuid& UnitInstanceId, FName PartId, int32 Delta);

	bool SetPartTypeAccumulation(const FGuid& UnitInstanceId, FName PartId, EAttackType AttackType, int32 Value);
	bool SetPartState(const FGuid& UnitInstanceId, FName PartId, EPartState State);

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool ChangeActionPoints(const FGuid& UnitInstanceId, int32 Delta);

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool SetGuarding(const FGuid& UnitInstanceId, bool bIsGuarding);

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool IsUnitDead(const FGuid& UnitInstanceId) const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool BuildStageUnitState(const FGuid& UnitInstanceId, FStageUnitState& OutStageState) const;

	const FBattleUnitRuntime* FindUnitRuntime(const FGuid& UnitInstanceId) const;
	const TArray<FBattleUnitRuntime>& GetAllies() const { return Allies; }
	const TArray<FBattleUnitRuntime>& GetEnemies() const { return Enemies; }

private:
	UPROPERTY()
	EBattlePhase Phase = EBattlePhase::NotStarted;

	UPROPERTY()
	EBattleResult Result = EBattleResult::None;

	UPROPERTY()
	FBattleEndResult CachedEndResult;

	UPROPERTY()
	TArray<FBattleUnitRuntime> Allies;

	UPROPERTY()
	TArray<FBattleUnitRuntime> Enemies;

	UPROPERTY()
	FBattleRoundState RoundState;

	FRandomStream RandomStream;

	void Reset();
	FGuid CreateAllyRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
		const FEquipmentSnapshot& EquipmentSnapshot);
	FGuid CreateEnemyRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
		const FEquipmentSnapshot& EquipmentSnapshot);
	FGuid CreateUnitRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
		const FEquipmentSnapshot& EquipmentSnapshot, EBattleSide Side, TArray<FBattleUnitRuntime>& TargetUnits);
	bool StartNextRound();
	void RemoveDeadUnitsFromRound();
	FBattleUnitRuntime* FindMutableUnitRuntime(const FGuid& UnitInstanceId);
};
