#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Battle/Camera/BattleCameraPreset.h"
#include "Battle/Placement/BattleSlotTypes.h"
#include "Battle/Runtime/BattleSessionTypes.h"
#include "BattleEncounterDefinition.generated.h"

class UBattleSlotLayoutDefinition;
class UBattleUnitLayoutDefinition;
class UUnitVisualDefinition;

UCLASS(BlueprintType)
class PROJECT_TAL_API UBattleEncounterDefinition : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encounter") TSoftObjectPtr<UWorld> StageMap;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encounter") TObjectPtr<UBattleSlotLayoutDefinition> SlotLayout;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encounter") TObjectPtr<UBattleUnitLayoutDefinition> UnitLayout;
	// 평상시·공격 재생 중 쓰는 '전체 구도'. 작업자가 미리보기 액터로 손수 지정한다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encounter|Camera") FBattleCameraState OverallCamera;
	// 적 슬롯 번호별 '포커스 구도'. 배열 길이는 EnemyVisuals와 같아야 한다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encounter|Camera") TArray<FBattleCameraState> FocusCameras;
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
