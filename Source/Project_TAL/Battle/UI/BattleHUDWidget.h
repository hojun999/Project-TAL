#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "BattleHUDTypes.h"
#include "BattleHUDWidget.generated.h"

class UTextBlock;
class UProgressBar;
class SWrapBox;
class SBorder;
class STextBlock;
class SHorizontalBox;
class SBattleBodyDiagram;
class UBattlePresentation;
class UBattleTargetingController;
class UBattleRuntime;
class UInputComponent;
enum class EPartMoveDirection : uint8;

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

	// 하단 HUD 막대가 차지하는 화면 높이 비율. 카메라 AttachCamera의 HUDHeightFraction도 이 값을 쓴다.
	UFUNCTION(BlueprintPure, Category = "Battle HUD")
	static float GetBottomBarHeightFraction() { return 0.25f; }

	UFUNCTION(BlueprintCallable, Category = "Battle HUD")
	void InitializeWorldInput(UBattlePresentation* Presentation, UBattleTargetingController* Targeting, UBattleRuntime* Runtime);

	UFUNCTION(BlueprintCallable, Category = "Battle HUD")
	void ShutdownWorldInput();

	// Presentation이 행동 재생(공격·피격)을 기다리는 동안 false, 끝나면 true로 알린다. false면 행동 줄을 숨기고 입력을 무시한다.
	void SetTurnReady(bool bInReady);

	// 적 행동이 시작될 때 Presentation이 부른다. 피격 목록을 비우고 유효한 아군이면 넣는다.
	void BeginHitView(FGuid AllyUnitInstanceId);
	// 아군이 맞을 때 Presentation이 부른다. 피격 목록에 없으면 더한다.
	void AddHitAlly(FGuid AllyUnitInstanceId);

	void AddDamageNumber(FGuid UnitInstanceId, FName PartId, const FVector& WorldLocation, int32 Amount, bool bSmall);
	void AddFloatingText(FGuid UnitInstanceId, FName PartId, const FVector& WorldLocation, const FString& Text, bool bSmall);

	// 하단 HUD 위 중앙에 어나운스 문구를 띄운다. Seconds가 음수면 AnnounceSeconds를 쓴다. 호출마다 수명이 초기화된다.
	UFUNCTION(BlueprintCallable, Category = "Battle HUD|Announce")
	void ShowAnnounce(FText Message, float Seconds = -1.0f);

	// ShowAnnounce 호출에서 Seconds<0일 때 쓸 기본 수명(초).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle HUD|Announce", meta = (ClampMin = "0.1"))
	float AnnounceSeconds = 2.0f;

	// 테스트용 조회. 남은 수명(초). 0이면 접힘.
	float GetAnnounceLifetime() const { return AnnounceLifetime; }

	// 머리 위 아래 방향 화살표(적 선택 후보 적·현재 차례 아군 공용). 화면 조정용 임시값(px)이며 게임 규칙이 아니다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle HUD|Marker Arrow", meta = (ClampMin = "1"))
	float MarkerArrowHeight = 48.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle HUD|Marker Arrow", meta = (ClampMin = "1"))
	float MarkerArrowWidth = 32.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle HUD|Marker Arrow", meta = (ClampMin = "0.5"))
	float MarkerArrowThickness = 5.0f;
	// 스프라이트 위 끝에서 화살표 끝까지의 화면 거리.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle HUD|Marker Arrow", meta = (ClampMin = "0"))
	float MarkerArrowGap = 14.0f;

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
	// 켜면 기존 디버그 요약(라운드·아군 전원·부위 상세·파괴 누적·행동 목록)을 화면 왼쪽 위에 보인다.
	UPROPERTY(EditAnywhere, Category = "Battle HUD|Debug") bool bShowDebugSummary = false;
	void RefreshDisplay();
	// Slate 화면 구성. 테스트가 UMG 없이 배치를 검사할 수 있게 RebuildWidget에서 분리했다.
	TSharedRef<SWidget> BuildLayout(const TSharedRef<SWidget>& DebugSummary);
	TSharedPtr<SBorder> BottomBar;
	TSharedPtr<SWrapBox> ButtonRow;
	TSharedPtr<STextBlock> GuideText;
	TSharedPtr<STextBlock> FeedbackLine;
	TSharedPtr<STextBlock> AllyInfoText;
	TSharedPtr<STextBlock> PartInfoText;
	TSharedPtr<STextBlock> TargetInfoText;
	TSharedPtr<STextBlock> AnnounceText;
	// 왼쪽 칸 6부위 도식(TASK-57). 매 Tick Runtime에서 다시 읽는다.
	TSharedPtr<SBattleBodyDiagram> BodyDiagram;
	// 도식에 보이는 아군. 현재 차례 아군 → 직전 표시 아군 → 첫 아군 순으로 정한다(bTurnReady와 무관).
	FGuid DiagramUnitId;
	void RefreshDiagram();
	// 피격 표시(TASK-82). 적 행동의 피격 아군(들어온 순서). 비어 있지 않으면 피격 중이고 아군 차례 입력이 열리면 비운다.
	TArray<FGuid> HitAllyIds;
	// 2명 이상 피격 행에 보이는 순서(구도 1 왼쪽→오른쪽). HitDiagrams와 같은 순서다.
	TArray<FGuid> HitRowUnitIds;
	TSharedPtr<SHorizontalBox> HitDiagramRow;
	TArray<TSharedPtr<SBattleBodyDiagram>> HitDiagrams;
	bool IsHitView() const { return !HitAllyIds.IsEmpty(); }
	bool IsPartyHitView() const { return HitAllyIds.Num() >= 2; }
	// Runtime 현재 행동이 진행 중이고 그 유닛이 아군인가. Runtime이 없으면 false.
	bool IsAllyActivation(FGuid* OutCurrent = nullptr) const;
	// HitAllyIds를 정렬해 HitRowUnitIds에 두고 피격 행 위젯을 다시 만든다. 위젯이 없으면 ID만 정리한다.
	void RebuildHitRow();
	// 지금 보이는 도식(단일: 큰 도식, 2명 이상: 피격 행) 중 호버 부위가 있는 도식. 없으면 nullptr.
	const SBattleBodyDiagram* GetHoveredDiagram() const;
	// 부위 툴팁 내용(인물명·부위명·HP·바). 호버 부위가 없으면 false.
	bool ReadHoveredPart(FText* OutPerson, FText* OutName, FText* OutHP, float* OutFraction, FLinearColor* OutColor) const;
	// 보이는 도식은 커서 좌표로, 숨은 도식은 빈 값으로 호버를 다시 정한다.
	void UpdateDiagramHover(TOptional<FVector2D> CursorScreen);
	// 적 선택 단계 A◀·D▶ 버튼(하단 HUD 위 영역 좌우 끝).
	TSharedPtr<SWidget> LeftDirectionButton;
	TSharedPtr<SWidget> RightDirectionButton;
	// 현재 어나운스 문구의 남은 수명(초). 0이면 접힘.
	float AnnounceLifetime = 0.0f;
	void ClearAnnounce();
	void RefreshControls();
	// 하단 가운데 버튼 한 개. Slate 없이 테스트할 수 있게 내용과 동작을 데이터로 둔다.
	enum class EMenuButton : uint8 { Attack, SkillMenu, BasicAction, Skill, Back };
	struct FMenuButton
	{
		EMenuButton Kind = EMenuButton::Attack;
		EBattleActionType Type = EBattleActionType::BasicAttack;
		FName SkillId = NAME_None;
		FString Label;
		FText ToolTip;
		bool bEnabled = false;
	};
	TArray<FMenuButton> BuildMenuButtons() const;
	void PressMenuButton(const FMenuButton& Button);
	static FText BuildActionToolTip(const FBattleHUDAction& Action);
	FString BuildAllyInfo() const;
	FString BuildGuide() const;
	// 하단 가운데가 스킬 목록인가(GDD-014 05). 차례가 바뀌거나 행동이 받아들여지면 기본 메뉴로 돌아간다.
	bool bSkillMenu = false;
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
	// 적 선택 단계의 후보 적(구도 1에서 W/A/S/D·◀▶·클릭으로 옮기고 F·재클릭으로 확정). Runtime 상태가 아니다.
	FGuid CandidateEnemyId;
	void SelectAttack(FName SkillId);
	void BeginTargeting(FName SkillId);
	bool EnterPartSelect(FGuid EnemyId, bool bAuto);
	void HandleWorldSelection(const struct FBattleTargetSelection& Hit);
	void CancelTargeting();
	void ConfirmAttack();
	void OnConfirmKey();
	// F 확정 본문: 카메라 이동 중이면 무시, 적 선택이면 후보 확정, 부위 선택이면 공격 확정.
	void HandleConfirm();
	void BindBattleKeys(UInputComponent* Input);
	void OnCancelKey();
	void SelectWorldPart();
	// W/A/S/D 키 → HandleDirection. A◀·D▶ 버튼도 같은 HandleDirection을 부른다.
	void OnDirectionKey(FKey Key);
	static EPartMoveDirection KeyToDirection(const FKey& Key);
	void HandleDirection(EPartMoveDirection Direction);
	void SelectCandidateByDirection(EPartMoveDirection Direction);
	void MovePartByDirection(EPartMoveDirection Direction);
	bool IsLivingEnemy(const FGuid& UnitId) const;
	FGuid FindFirstCandidate() const;
	// 적 선택 단계에서 후보가 무효(사망 등)면 가장 작은 생존 슬롯 적으로 다시 정한다.
	void RefreshCandidate();
	// 적 선택 단계이고 입력 가능할 때만 A◀·D▶ 버튼을 보인다.
	bool ShouldShowDirectionButtons() const;
	// 화살표를 그릴 후보 적. 적 선택 단계가 아니면 무효 GUID.
	FGuid GetCandidateArrowUnitId() const;
	// 화살표를 그릴 현재 차례 아군(Presentation의 차례 표시 대상). 단계와 무관하다.
	FGuid GetTurnArrowUnitId() const;
	// 이번 프레임에 머리 위 화살표를 그릴 유닛들(후보 적, 차례 아군). 모두 같은 DrawMarkerArrow로 그린다.
	TArray<FGuid> GetMarkerArrowUnitIds() const;
	// 스프라이트 위 끝의 화면 좌표 Top에서 화살표 선(세로 줄, 아래 꺾쇠)을 만든다. MarkerArrow* 값 하나만 쓴다.
	void BuildMarkerArrowLines(const FVector2D& Top, TArray<FVector2f>& OutShaft, TArray<FVector2f>& OutHead) const;
	// 유닛 머리 위에 화살표를 그린다. 투영 실패·화면 밖이면 그리지 않고 false.
	bool DrawMarkerArrow(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		const FWidgetStyle& InWidgetStyle, const FGuid& UnitId) const;
	bool CanUseWorldInput() const;
	bool IsKeyboardTyping() const;
	bool IsPointerOverBattleWorld() const;
	bool FindPointerPart(struct FBattleTargetSelection& Selection, const FGuid& OnlyUnitId = FGuid()) const;
	FString BuildPartInfo() const;
	FString BuildTargetInfo() const;
	// 부위 선택 단계에서 선택 행동이 전체 공격이면 Runtime과 같은 규칙의 범위 부위, 아니면 빈 목록.
	TArray<FName> BuildRangePartIds() const;
	// 대상 지정 중(적 선택·부위 선택)이고 지금 차례 유닛이 공격 유닛일 때만 그 유닛의 부위 효과 배지.
	TArray<FBattleHUDPartEffect> GetVisiblePartEffects() const;
	// 부위 위 효과 배지 1개의 화면 사각형(이 위젯의 로컬 좌표). Tick에서 갱신하고 Paint·툴팁이 읽는다.
	struct FPartEffectBadge
	{
		FBattleHUDPartEffect Effect;
		FSlateRect Rect;
	};
	TArray<FPartEffectBadge> PartEffectBadges;
	int32 HoveredBadgeIndex = INDEX_NONE;
	// 배지 부위 상단을 투영해 PartEffectBadges·HoveredBadgeIndex를 다시 만든다. CursorLocal이 없으면 호버 없음.
	void UpdatePartEffectBadges(const FGeometry& Geometry, TOptional<FVector2D> CursorLocal);
	// 투영이 끝난 부위 상단 목록으로 배지 사각형과 호버를 정한다. 위 75% 영역 밖은 건너뛴다(투영 없이 테스트 가능).
	void ArrangePartEffectBadges(const TArray<TPair<FBattleHUDPartEffect, FVector2D>>& PartTops, const FVector2D& Size,
		TOptional<FVector2D> CursorLocal);
	static FSlateRect GetBadgeRect(const FVector2D& PartTop, int32 Index);
	int32 FindBadgeAt(const FVector2D& LocalPosition) const;
	TSharedPtr<SBorder> PartEffectToolTip;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FBattleHUDSelectionTest;
	friend class FBattleTargetingFlowTest;
	friend class FBattlePresentationTest;
	friend class FBattleHUDLayoutTest;
	friend class FBattleAnnounceLifetimeTest;
	friend class FBattleUnitNavigationTest;
	friend class FBattlePartDiagramTest;
	friend class FBattleBloomToolTipTest;
	friend class FBattleTargetRangeTest;
	friend class FBattlePartEffectStackTest;
	friend class FBattleHitViewTest;
	friend class FBattleHitOrderTest;
#endif
};
