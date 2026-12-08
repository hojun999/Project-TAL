#pragma once

#include "CoreMinimal.h"
#include "Battle/Camera/BattleCameraActor.h"
#include "Battle/Placement/BattleSlotTypes.h"
#include "BattleEncounterPreviewActor.generated.h"

class UBattleEncounterDefinition;
class UUnitVisualDefinition;
class ABattleSlotAnchor;
class ABattleUnitViewActor;
struct FVisualPartDefinition;

UCLASS(NotBlueprintable)
class PROJECT_TAL_API ABattleEncounterPreviewActor : public ABattleCameraActor
{
	GENERATED_BODY()
public:
	ABattleEncounterPreviewActor();
	UPROPERTY(EditInstanceOnly, Category = "Encounter Preview") TObjectPtr<UBattleEncounterDefinition> Encounter;
	UPROPERTY(EditInstanceOnly, Category = "Encounter Preview") TArray<TObjectPtr<UUnitVisualDefinition>> AllyVisuals;
	UPROPERTY(VisibleInstanceOnly, Transient, Category = "Encounter Preview") FString PreviewStatus;
	UPROPERTY(EditInstanceOnly, Category = "Encounter Preview", meta = (ClampMin = "0.1")) float PreviewAspectRatio = 16.0f / 9.0f;
	UPROPERTY(EditInstanceOnly, Category = "Encounter Preview", meta = (ClampMin = "0", ClampMax = "0.99")) float PreviewHUDHeightFraction = 0.0f;
	// 어떤 구도를 뷰포트에서 미리볼지 고른다. 0 = Overall, 1..N = FocusCameras[i-1]. 뷰포트에서 액터를 옮기면 선택된 구도에 Transform이 역기록된다.
	UPROPERTY(EditInstanceOnly, Transient, Category = "Encounter Preview", meta = (GetOptions = "GetPreviewShotOptions", DisplayName = "Preview Shot"))
	FName PreviewShot;
	UFUNCTION(CallInEditor, Category = "Encounter Preview", meta = (DisplayName = "Refresh Preview")) void RefreshPreview();
	UFUNCTION(CallInEditor, Category = "Encounter Preview", meta = (DisplayName = "Frame All Units")) void FrameAllUnits();
	UFUNCTION()
	TArray<FString> GetPreviewShotOptions() const;
	virtual bool IsEditorOnly() const override { return true; }

#if WITH_EDITORONLY_DATA
	// 켜면 뷰포트에서 미리보기 유닛을 클릭할 때 그 부위를 고르고 이 액터를 다시 선택한다. 각 부위 기준점에 '계층·순번' 라벨도 그린다.
	// 끄면 기존처럼 유닛·파츠를 선택해 옮길 수 있다.
	UPROPERTY(EditInstanceOnly, Transient, Category = "Part Config", meta = (DisplayName = "Part Config Mode"))
	bool bPartConfigMode = false;
	// "슬롯/시각 파츠 ID". 겹친 부위는 여기서 고른다.
	UPROPERTY(EditInstanceOnly, Transient, Category = "Part Config", meta = (GetOptions = "GetPartConfigOptions"))
	FName SelectedPart;
	UPROPERTY(VisibleInstanceOnly, Transient, Category = "Part Config")
	FName SelectedVisualPartId;
	UPROPERTY(VisibleInstanceOnly, Transient, Category = "Part Config")
	FName SelectedGameplayPartId;
	// 시각 파츠의 RenderLayer. 클수록 카메라 쪽(앞)에 그린다.
	UPROPERTY(EditInstanceOnly, Transient, Category = "Part Config")
	int32 SelectedRenderLayer = 0;
	// 선택 계층(0 = 머리). -1은 행에 없음. 행 수와 같은 값이면 맨 아래 새 행. 비게 된 행은 지운다.
	UPROPERTY(EditInstanceOnly, Transient, Category = "Part Config")
	int32 SelectedSelectionLayer = -1;
	// 계층 안의 좌→우 순번. 범위를 넘으면 끝으로 맞춘다.
	UPROPERTY(EditInstanceOnly, Transient, Category = "Part Config")
	int32 SelectedSelectionIndex = -1;
	// 선택 기준점 = 이 부위 Focus 시각 파츠의 FocusLocalTransform 위치(파츠 로컬 cm). 카메라 Focus도 같이 움직인다.
	UPROPERTY(EditInstanceOnly, Transient, Category = "Part Config")
	double SelectedAnchorX = 0.0;
	UPROPERTY(EditInstanceOnly, Transient, Category = "Part Config")
	double SelectedAnchorZ = 0.0;
#endif
	UFUNCTION()
	TArray<FString> GetPartConfigOptions() const;
	// 선택한 유닛의 PartSelectionLayers가 비어 있을 때만 HorizontalLayer 묶음(작은 값 = 위)과 전투 화면 X 순서(좌→우)로 행을 채운다.
	// 초기값 용도다. 장산범 결정 계층(0 머리 / 1 몸통 / 2 앞다리 둘·꼬리·뒷다리 둘)과 다르므로 채운 뒤 계층을 고쳐야 한다.
	UFUNCTION(CallInEditor, Category = "Part Config", meta = (DisplayName = "Fill Selection Layers From HorizontalLayer"))
	void FillSelectionLayersFromHorizontalLayer();
#if WITH_EDITOR
	virtual bool CanEditChange(const FProperty* InProperty) const override;
	virtual void PostRegisterAllComponents() override;
	virtual void Destroyed() override;
	virtual void BeginDestroy() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }
	virtual void PostEditUndo() override;
private:
	struct FPreviewSlot
	{
		FBattleSlotId Slot;
		TWeakObjectPtr<ABattleSlotAnchor> Anchor;
	};
	struct FPreviewUnit
	{
		FBattleSlotId Slot;
		TWeakObjectPtr<ABattleUnitViewActor> View;
		TWeakObjectPtr<UUnitVisualDefinition> Visual;
	};
	TArray<FPreviewSlot> SlotHandles;
	TArray<FPreviewUnit> UnitHandles;
	TSet<TWeakObjectPtr<UUnitVisualDefinition>> ChangedVisuals;
	FDelegateHandle MovingHandle, MovedHandle, PropertyHandle, UndoHandle, PrePIEHandle, EndPIEHandle;
	FDelegateHandle SelectObjectHandle, SelectionChangedHandle, DrawLabelsHandle;
	TWeakObjectPtr<ABattleUnitViewActor> PendingPickView;
	FVector PendingPickStart = FVector::ZeroVector;
	FVector PendingPickEnd = FVector::ZeroVector;
	bool bUpdating = false;
	bool bRefreshPending = true;
	bool bPartTransformsPending = false;
	bool bRedrawPending = false;
	bool bSuspended = false;
	bool CanPreview(FString& Error) const;
	void ClearPreview();
	void UnbindEditor();
	void HandleActorMoved(AActor* Actor);
	void HandlePropertyChanged(UObject* Object, FPropertyChangedEvent& Event);
	void HandleUndo();
	void HandlePrePIE(bool bSimulating);
	void HandleEndPIE(bool bSimulating);
	bool VisualUses(const UUnitVisualDefinition* Visual, const UObject* Object) const;
	void NotifyAsset(UObject* Asset, FName PropertyName);
	FString MakePartOption(const FPreviewUnit& Unit, FName InVisualPartId) const;
	bool FindSelectedPart(const FPreviewUnit*& OutUnit, FVisualPartDefinition*& OutPart) const;
	void RefreshPartConfig();
	void ApplyPartConfigEdit(FName Property);
	void HandleSelectionChanged(UObject* Object);
	void PickPendingPart();
	void DrawPartLabels(class UCanvas* Canvas, class APlayerController* Controller);
#endif
};
