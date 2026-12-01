#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "BattleHUDTypes.h"
#include "BattleHUDWidget.generated.h"

class UTextBlock;
class UProgressBar;
class SVerticalBox;
class STextBlock;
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

	// Presentation이 차례 카메라 도착 전 false, 도착 후 true로 알린다. false면 행동 줄을 숨기고 입력을 무시한다.
	void SetTurnReady(bool bInReady);

	void AddDamageNumber(FGuid UnitInstanceId, FName PartId, const FVector& WorldLocation, int32 Amount, bool bSmall);
	void AddFloatingText(FGuid UnitInstanceId, FName PartId, const FVector& WorldLocation, const FString& Text, bool bSmall);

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
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	struct FDamageNumber
	{
		FGuid UnitInstanceId;
		FName PartId;
		FVector WorldLocation;
		FString Text;
		bool bSmall = false;
		float Age = 0.0f;
		float StackOffset = 0.0f;
	};
	TArray<FDamageNumber> DamageNumbers;
	// 화면 조정을 위한 구현 기본값이며 전투 기획 수치가 아니다.
	UPROPERTY(EditAnywhere, Category = "Battle HUD|Damage", meta = (ClampMin = "2")) int32 DamageFontSize = 28;
	UPROPERTY(EditAnywhere, Category = "Battle HUD|Damage", meta = (ClampMin = "0.1", ClampMax = "0.95")) float SecondaryDamageScale = 0.65f;
	UPROPERTY(EditAnywhere, Category = "Battle HUD|Damage", meta = (ClampMin = "0.01")) float DamageLifetime = 1.0f;
	UPROPERTY(EditAnywhere, Category = "Battle HUD|Damage", meta = (ClampMin = "0")) float DamageRise = 48.0f;
	UPROPERTY(EditAnywhere, Category = "Battle HUD|Damage", meta = (ClampMin = "0")) float DamageGap = 6.0f;
	UPROPERTY(Transient) FBattleHUDFrame DisplayedFrame;
	UPROPERTY(Transient) FText DisplayedFeedback;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Summary;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PrimaryLabel;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> PrimaryBar;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> FeedbackText;
	void RefreshDisplay();
	TSharedPtr<SVerticalBox> SelectionControls;
	TSharedPtr<STextBlock> PartInfoText;
	TSharedPtr<STextBlock> TargetInfoText;
	void RefreshControls();
	// 행동하는 유닛 쪽 사유(AP 부족·기본공격 사용)로 공격·스킬을 쓸 수 없는가. 대상 쪽 사유(보호됨 등)는 보지 않는다.
	bool IsBlockedByActor(const struct FBattleHUDAction& Action) const;
	UPROPERTY(Transient) TObjectPtr<UBattlePresentation> InputPresentation;
	UPROPERTY(Transient) TObjectPtr<UBattleTargetingController> InputTargeting;
	UPROPERTY(Transient) TObjectPtr<UBattleRuntime> InputRuntime;
	UPROPERTY(Transient) TObjectPtr<UInputComponent> BattleInput;
	FName SelectedAttackId;
	FGuid SelectedAttackActor;
	int32 SelectedAttackRound = 0;
	FDelegateHandle BattleEndHandle;
	// 대상 지정 단계: 행동 메뉴 → (적 2명 이상) 적 선택 → 부위 선택
	enum class ETargetingStage : uint8 { ActionMenu, EnemySelect, PartSelect };
	ETargetingStage TargetingStage = ETargetingStage::ActionMenu;
	// 단일 적 자동 지정으로 들어온 부위 선택이면 취소 시 행동 메뉴로 간다(재진입 순환 방지).
	bool bAutoTargeted = false;
	bool bTurnReady = true;
	void SelectAttack(FName SkillId);
	void BeginTargeting(FName SkillId);
	bool EnterPartSelect(FGuid EnemyId, bool bAuto);
	void HandleWorldSelection(const struct FBattleTargetSelection& Hit);
	void CancelTargeting();
	void ConfirmAttack();
	void OnConfirmKey();
	void BindBattleKeys(UInputComponent* Input);
	void OnCancelKey();
	void SelectWorldPart();
	void MoveSelectedPart(FKey Key);
	bool CanUseWorldInput() const;
	bool IsKeyboardTyping() const;
	bool IsPointerOverBattleWorld() const;
	bool FindPointerPart(struct FBattleTargetSelection& Selection, const FGuid& OnlyUnitId = FGuid()) const;
	FString BuildPartInfo() const;
	FString BuildTargetInfo() const;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FBattleHUDSelectionTest;
	friend class FBattleTargetingFlowTest;
	friend class FBattleTurnBackViewTest;
	friend class FBattlePresentationTest;
#endif
};
