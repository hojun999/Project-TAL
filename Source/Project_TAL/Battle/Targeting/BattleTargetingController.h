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

struct FPartSelectionLayer;

// W = Up(계층 -1), S = Down(+1), A = Left(배열 앞), D = Right(배열 뒤)
enum class EPartMoveDirection : uint8 { Up, Down, Left, Right };

// 상태 없는 WASD 부위 탐색. 이동 대상, 이동이 막히면 CurrentPartId(유지),
// 현재 부위가 행에 없거나 선택 불가이거나 행이 비면 NAME_None(동작 없음)을 돌려준다.
// W/S 기준 X 조회가 실패하면 유지한다.
PROJECT_TAL_API FName ResolvePartMove(const TArray<FPartSelectionLayer>& Layers, FName CurrentPartId,
	EPartMoveDirection Direction, TFunctionRef<bool(FName)> IsSelectable, TFunctionRef<bool(FName, double&)> GetAnchorX);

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
	// 현재 선택 유닛의 PartSelectionLayers로 한 칸 이동한다. 선택이 바뀌면 true.
	bool MovePart(EPartMoveDirection Direction, TFunctionRef<bool(FName, double&)> GetAnchorX);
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
