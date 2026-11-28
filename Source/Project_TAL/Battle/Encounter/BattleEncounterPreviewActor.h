#pragma once

#include "CoreMinimal.h"
#include "Battle/Camera/BattleCameraActor.h"
#include "Battle/Placement/BattleSlotTypes.h"
#include "BattleEncounterPreviewActor.generated.h"

class UBattleEncounterDefinition;
class UUnitVisualDefinition;
class ABattleSlotAnchor;
class ABattleUnitViewActor;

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
	UFUNCTION(CallInEditor, Category = "Encounter Preview", meta = (DisplayName = "Refresh Preview")) void RefreshPreview();
	UFUNCTION(CallInEditor, Category = "Encounter Preview", meta = (DisplayName = "Frame All Units")) void FrameAllUnits();
	virtual bool IsEditorOnly() const override { return true; }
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
#endif
};
