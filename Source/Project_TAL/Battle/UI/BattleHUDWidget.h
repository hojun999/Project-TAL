#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "BattleHUDTypes.h"
#include "BattleHUDWidget.generated.h"

class UTextBlock;
class UProgressBar;
class SVerticalBox;
class UBattlePresentation;
class UBattleTargetingController;
class UBattleRuntime;
class UInputComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHUDUnitSelected, FGuid, UnitInstanceId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHUDPartSelected, FName, PartId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHUDBasicAttackRequested, FName, SkillId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHUDBasicActionRequested, EBattleActionType, ActionType);

UCLASS()
class PROJECT_TAL_API UBattleHUDWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category = "Battle HUD")
	void SetHUDFrame(const FBattleHUDFrame& Frame);

	UFUNCTION(BlueprintCallable, Category = "Battle HUD")
	void SetFeedback(const FText& Feedback);

	UFUNCTION(BlueprintCallable, Category = "Battle HUD")
	void InitializeWorldInput(UBattlePresentation* Presentation, UBattleTargetingController* Targeting, UBattleRuntime* Runtime);

	UFUNCTION(BlueprintCallable, Category = "Battle HUD")
	void ShutdownWorldInput();

	UPROPERTY(BlueprintAssignable) FOnHUDUnitSelected OnUnitSelected;
	UPROPERTY(BlueprintAssignable) FOnHUDPartSelected OnPartSelected;
	UPROPERTY(BlueprintAssignable) FOnHUDBasicAttackRequested OnBasicAttackRequested;
	UPROPERTY(BlueprintAssignable) FOnHUDBasicAttackRequested OnSkillRequested;
	UPROPERTY(BlueprintAssignable) FOnHUDBasicActionRequested OnBasicActionRequested;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeDestruct() override;

private:
	UPROPERTY(Transient) FBattleHUDFrame DisplayedFrame;
	UPROPERTY(Transient) FText DisplayedFeedback;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Summary;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PrimaryLabel;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> PrimaryBar;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> FeedbackText;
	void RefreshDisplay();
	TSharedPtr<SVerticalBox> SelectionControls;
	void RefreshControls();
	UPROPERTY(Transient) TObjectPtr<UBattlePresentation> InputPresentation;
	UPROPERTY(Transient) TObjectPtr<UBattleTargetingController> InputTargeting;
	UPROPERTY(Transient) TObjectPtr<UBattleRuntime> InputRuntime;
	UPROPERTY(Transient) TObjectPtr<UInputComponent> BattleInput;
	FName SelectedAttackId;
	FGuid SelectedAttackActor;
	int32 SelectedAttackRound = 0;
	FDelegateHandle BattleEndHandle;
	void SelectAttack(FName SkillId);
	void ConfirmAttack();
	void SelectWorldPart();
	bool CanUseWorldInput() const;
	bool IsPointerOverBattleWorld() const;
	bool FindPointerPart(struct FBattleTargetSelection& Selection) const;
	void UpdatePointerHighlight();
#if WITH_DEV_AUTOMATION_TESTS
	friend class FBattleHUDSelectionTest;
#endif
};
