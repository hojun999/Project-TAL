#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Battle/Parts/PartRuntimeTypes.h"
#include "Battle/Runtime/BattleSessionTypes.h"
#include "BattleTargetingController.generated.h"

class UBattleRuntime;
struct FBattleUnitRuntime;

UENUM(BlueprintType)
enum class EBattleTargetSelectionFailure : uint8
{
	None, BattleUnavailable, UnitUnavailable, PartUnavailable
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FBattleTargetSelection
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FGuid UnitInstanceId;
	UPROPERTY(BlueprintReadOnly) FName PartId = NAME_None;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBattleSelectionChanged, FBattleTargetSelection, Selection);

UCLASS(BlueprintType)
class PROJECT_TAL_API UBattleTargetingController : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category = "Battle Targeting")
	void Initialize(UBattleRuntime* InRuntime);
	UFUNCTION(BlueprintCallable, Category = "Battle Targeting")
	void Shutdown();
	UFUNCTION(BlueprintCallable, Category = "Battle Targeting")
	EBattleTargetSelectionFailure SelectUnit(FGuid UnitInstanceId);
	UFUNCTION(BlueprintCallable, Category = "Battle Targeting")
	EBattleTargetSelectionFailure SelectPart(FGuid UnitInstanceId, FName PartId);
	UFUNCTION(BlueprintCallable, Category = "Battle Targeting")
	void RefreshSelection();
	UFUNCTION(BlueprintPure, Category = "Battle Targeting")
	FBattleTargetSelection GetSelection() const { return Selection; }
	UPROPERTY(BlueprintAssignable) FOnBattleSelectionChanged OnSelectionChanged;
private:
	UPROPERTY(Transient) TObjectPtr<UBattleRuntime> Runtime;
	UPROPERTY(Transient) FBattleTargetSelection Selection;
	TMap<FGuid, FName> LastSelectedParts;
	FDelegateHandle PartHandle, DeathHandle, EndHandle;
	const FBattleUnitRuntime* FindSelectableUnit(FGuid UnitInstanceId) const;
	FName ResolvePart(const FBattleUnitRuntime& Unit) const;
	void ApplySelection(FGuid UnitInstanceId, FName PartId);
};
