#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "BattleHUDTypes.h"
#include "BattleHUDWidget.generated.h"

class UTextBlock;
class UProgressBar;

UCLASS()
class PROJECT_TAL_API UBattleHUDWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category = "Battle HUD")
	void SetHUDFrame(const FBattleHUDFrame& Frame);

	UFUNCTION(BlueprintCallable, Category = "Battle HUD")
	void SetFeedback(const FText& Feedback);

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
};
