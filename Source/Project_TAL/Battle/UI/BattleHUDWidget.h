#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "BattleHUDTypes.h"
#include "BattleHUDWidget.generated.h"

class UTextBlock;
class UProgressBar;
class SVerticalBox;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHUDUnitSelected, FGuid, UnitInstanceId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHUDPartSelected, FName, PartId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHUDBasicAttackRequested, FName, SkillId);

UCLASS()
class PROJECT_TAL_API UBattleHUDWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category = "Battle HUD")
	void SetHUDFrame(const FBattleHUDFrame& Frame);

	UFUNCTION(BlueprintCallable, Category = "Battle HUD")
	void SetFeedback(const FText& Feedback);

	UPROPERTY(BlueprintAssignable) FOnHUDUnitSelected OnUnitSelected;
	UPROPERTY(BlueprintAssignable) FOnHUDPartSelected OnPartSelected;
	UPROPERTY(BlueprintAssignable) FOnHUDBasicAttackRequested OnBasicAttackRequested;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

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
};
