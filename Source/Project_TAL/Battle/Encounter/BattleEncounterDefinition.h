#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Battle/Placement/BattleSlotTypes.h"
#include "Battle/Runtime/BattleSessionTypes.h"
#include "BattleEncounterDefinition.generated.h"

class UBattleSlotLayoutDefinition;
class UBattleUnitLayoutDefinition;
class UBattleCameraPreset;
class UUnitVisualDefinition;

UCLASS(BlueprintType)
class PROJECT_TAL_API UBattleEncounterDefinition : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encounter") TSoftObjectPtr<UWorld> StageMap;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encounter") TObjectPtr<UBattleSlotLayoutDefinition> SlotLayout;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encounter") TObjectPtr<UBattleUnitLayoutDefinition> UnitLayout;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encounter") TObjectPtr<UBattleCameraPreset> CameraPreset;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encounter") TArray<TObjectPtr<UUnitVisualDefinition>> EnemyVisuals;

	UFUNCTION(BlueprintCallable, Category = "Encounter")
	bool BuildEnemyParticipants(TArray<FBattleParticipantInput>& Participants, FString& Error) const;
	UFUNCTION(BlueprintCallable, Category = "Encounter", meta = (WorldContext = "WorldContextObject"))
	bool ValidateForBattle(UObject* WorldContextObject, int32 AllyCount, FString& Error) const;
	bool ValidateDefinition(FString& Error) const;
	bool MatchesWorld(const UWorld* World) const;
	bool ResolveTransform(const FBattleSlotId& Slot, FTransform& Transform, FString& Error) const;
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
