#pragma once

#include "CoreMinimal.h"
#include "BattleRuntimeTypes.h"
#include "UObject/Object.h"
#include "BattleRuntime.generated.h"

class UUnitDefinition;

UCLASS(BlueprintType)
class PROJECT_TAL_API UBattleRuntime : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	void Reset();

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	FGuid CreateAllyRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
		const FEquipmentSnapshot& EquipmentSnapshot);

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	FGuid CreateEnemyRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
		const FEquipmentSnapshot& EquipmentSnapshot);

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool GetUnitRuntime(const FGuid& UnitInstanceId, FBattleUnitRuntime& OutRuntime) const;

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool ChangeTotalHP(const FGuid& UnitInstanceId, int32 Delta);

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool ChangePartHP(const FGuid& UnitInstanceId, FName PartId, int32 Delta);

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool ChangeActionPoints(const FGuid& UnitInstanceId, int32 Delta);

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool SetRoundSpeed(const FGuid& UnitInstanceId, float RoundSpeed);

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool SetGuarding(const FGuid& UnitInstanceId, bool bIsGuarding);

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool SetActivationComplete(const FGuid& UnitInstanceId, bool bActivationComplete);

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool IsUnitDead(const FGuid& UnitInstanceId) const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool BuildStageUnitState(const FGuid& UnitInstanceId, FStageUnitState& OutStageState) const;

	const FBattleUnitRuntime* FindUnitRuntime(const FGuid& UnitInstanceId) const;
	const TArray<FBattleUnitRuntime>& GetAllies() const { return Allies; }
	const TArray<FBattleUnitRuntime>& GetEnemies() const { return Enemies; }

private:
	UPROPERTY()
	TArray<FBattleUnitRuntime> Allies;

	UPROPERTY()
	TArray<FBattleUnitRuntime> Enemies;

	FGuid CreateUnitRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
		const FEquipmentSnapshot& EquipmentSnapshot, TArray<FBattleUnitRuntime>& TargetUnits);
	FBattleUnitRuntime* FindMutableUnitRuntime(const FGuid& UnitInstanceId);
};
