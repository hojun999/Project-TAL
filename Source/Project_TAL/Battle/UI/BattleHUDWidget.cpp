#include "BattleHUDWidget.h"
#include "Project_TAL.h"

#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Fonts/FontMeasure.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"
#include "Battle/View/BattlePresentation.h"
#include "Battle/View/BattleUnitViewActor.h"
#include "Battle/Targeting/BattleTargetingController.h"
#include "Battle/Runtime/BattleRuntime.h"
#include "Battle/Runtime/UnitDefinition.h"
#include "Components/InputComponent.h"
#include "GameFramework/PlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectIterator.h"

namespace
{
	const TCHAR* TypeName(EAttackType Type)
	{
		return Type == EAttackType::Blunt ? TEXT("타격") : TEXT("참격");
	}

	const TCHAR* StateName(EPartState State)
	{
		switch (State)
		{
		case EPartState::Normal: return TEXT("정상");
		case EPartState::Disabled: return TEXT("무력화");
		case EPartState::Damaged: return TEXT("손상");
		default: return TEXT("절단");
		}
	}

	void AppendUnit(FString& Text, const FBattleHUDUnit& Unit, FName SelectedPartId)
	{
		Text += FString::Printf(TEXT("%s%s [%s] HP %d/%d%s"), Unit.bCurrent ? TEXT("▶ 현재 차례 ") : TEXT(""),
			*Unit.Name.ToString(), *Unit.UnitInstanceId.ToString(), Unit.HP, Unit.MaxHP, Unit.bDead ? TEXT(" (사망)") : TEXT(""));
		if (Unit.bShowAP) Text += FString::Printf(TEXT(" / AP %d/%d"), Unit.AP, Unit.MaxAP);
		Text += FString::Printf(TEXT("\n장비 Snapshot: 무기 피해 ×%.2f / 명중 보정 %+.2f\n"),
			Unit.WeaponDamageMultiplier, Unit.WeaponAccuracyModifier);
		for (const FBattleHUDPart& Part : Unit.Parts)
		{
			Text += FString::Printf(TEXT("  %s%s (%s) HP %d/%d / %s%s / 방어 %.2f + 장비 %.2f = %.2f\n"),
				Part.PartId == SelectedPartId ? TEXT("[선택] ") : TEXT(""), *Part.Name.ToString(), *Part.PartId.ToString(),
				Part.HP, Part.MaxHP, StateName(Part.State), Part.bProtected ? TEXT(" / 보호") : TEXT(""),
				Part.BaseDefense, Part.SnapshotDefense, Part.EffectiveDefense);
			for (int32 Index = 0; Index < Part.Destruction.Num(); ++Index)
			{
				const FBattleHUDDestruction& Type = Part.Destruction[Index];
				Text += FString::Printf(TEXT("    %s%s %d/%d%s\n"), Index == Part.PrimaryDestructionIndex ? TEXT("주요 ") : TEXT(""),
					TypeName(Type.Type), Type.Accumulation, Type.Threshold, Type.bCanDestroy ? TEXT("") : TEXT(" (파괴 불가)"));
			}
		}
	}
}

TSharedRef<SWidget> UBattleHUDWidget::RebuildWidget()
{
	// 디버그 요약(UMG): bShowDebugSummary일 때만 화면 왼쪽 위에 보인다.
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	UVerticalBox* Panel = WidgetTree->ConstructWidget<UVerticalBox>();
	WidgetTree->RootWidget = Scroll;
	Scroll->AddChild(Panel);
	Summary = WidgetTree->ConstructWidget<UTextBlock>();
	PrimaryLabel = WidgetTree->ConstructWidget<UTextBlock>();
	PrimaryBar = WidgetTree->ConstructWidget<UProgressBar>();
	Panel->AddChild(Summary);
	Panel->AddChild(PrimaryLabel);
	Panel->AddChild(PrimaryBar);
	Summary->SetAutoWrapText(true);
	return BuildLayout(Super::RebuildWidget());
}

TSharedRef<SWidget> UBattleHUDWidget::BuildLayout(const TSharedRef<SWidget>& DebugSummary)
{
	// 글꼴 크기·바탕 알파는 화면 조정용 임시값이다.
	const FSlateFontInfo InfoFont = FCoreStyle::GetDefaultFontStyle("Regular", 18);
	const FSlateFontInfo LineFont = FCoreStyle::GetDefaultFontStyle("Regular", 16);
	SAssignNew(PartInfoText, STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 20)).ShadowOffset(FVector2D(1.0, 1.0))
		.Visibility(EVisibility::HitTestInvisible);
	SAssignNew(AllyInfoText, STextBlock).Font(InfoFont).ShadowOffset(FVector2D(1.0, 1.0));
	SAssignNew(TargetInfoText, STextBlock).Font(InfoFont).ShadowOffset(FVector2D(1.0, 1.0)).AutoWrapText(true);
	SAssignNew(GuideText, STextBlock).Font(LineFont).AutoWrapText(true);
	SAssignNew(FeedbackLine, STextBlock).Font(LineFont).ColorAndOpacity(FLinearColor(1.0f, 0.75f, 0.3f)).AutoWrapText(true);
	SAssignNew(ButtonRow, SWrapBox).UseAllottedSize(true);
	SAssignNew(AnnounceText, STextBlock)
		.Font(FCoreStyle::GetDefaultFontStyle("Bold", 22))
		.ColorAndOpacity(FSlateColor(FLinearColor::White))
		.ShadowOffset(FVector2D(1.0, 1.0))
		.ShadowColorAndOpacity(FLinearColor::Black)
		.Visibility(EVisibility::Collapsed);
	RefreshDisplay();
	const float BarHeight = GetBottomBarHeightFraction();
	// 위 칸은 항상 빈 자리로 둔다. 접으면(Collapsed) 하단 막대가 화면 전체를 차지한다.
	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.0f - BarHeight)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().FillHeight(1.0f)[SNew(SSpacer).Visibility(EVisibility::HitTestInvisible)]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					AnnounceText.ToSharedRef()
				]
			]
			+ SVerticalBox::Slot().FillHeight(BarHeight)
			[
				SAssignNew(BottomBar, SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.6f)).Padding(12.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(0.28f).Padding(4.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[AllyInfoText.ToSharedRef()]
						// 6부위 도식 자리(TASK-57). 임시 120×160.
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f)[SNew(SBox).WidthOverride(120.0f).HeightOverride(160.0f)]
					]
					+ SHorizontalBox::Slot().FillWidth(0.44f).Padding(4.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[GuideText.ToSharedRef()]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)[FeedbackLine.ToSharedRef()]
						+ SVerticalBox::Slot().AutoHeight()[ButtonRow.ToSharedRef()]
					]
					+ SHorizontalBox::Slot().FillWidth(0.28f).Padding(4.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(LineFont).Text(FText::FromString(TEXT("선택 대상")))]
						+ SVerticalBox::Slot().AutoHeight()[TargetInfoText.ToSharedRef()]
					]
				]
			]
		]
		// 디버그 요약: bShowDebugSummary일 때만 화면 왼쪽 위에 보인다.
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(8.0f)
		[
			SNew(SBox).WidthOverride(560.0f).MaxDesiredHeight(480.0f)
			.Visibility(bShowDebugSummary ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed)
			[
				DebugSummary
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0.0f, 24.0f)[PartInfoText.ToSharedRef()];
}

void UBattleHUDWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	BottomBar.Reset();
	ButtonRow.Reset();
	GuideText.Reset();
	FeedbackLine.Reset();
	AllyInfoText.Reset();
	PartInfoText.Reset();
	TargetInfoText.Reset();
	AnnounceText.Reset();
}

void UBattleHUDWidget::ShowAnnounce(FText Message, float Seconds)
{
	// Slate 위젯이 아직 없어도 수명은 설정한다. 수명이 양수면 Tick 시작·Clear에서 실제 표시를 정리한다.
	const float UseSeconds = (Seconds < 0.0f) ? AnnounceSeconds : Seconds;
	AnnounceLifetime = FMath::Max(0.01f, UseSeconds);
	if (AnnounceText.IsValid())
	{
		AnnounceText->SetText(Message);
		// 표시하되 입력은 가리지 않는다.
		AnnounceText->SetVisibility(EVisibility::HitTestInvisible);
	}
}

void UBattleHUDWidget::ClearAnnounce()
{
	AnnounceLifetime = 0.0f;
	if (AnnounceText.IsValid())
	{
		AnnounceText->SetText(FText::GetEmpty());
		AnnounceText->SetVisibility(EVisibility::Collapsed);
	}
}

bool UBattleHUDWidget::IsBlockedByActor(const FBattleHUDAction& Action) const
{
	if (!InputRuntime) return false;
	FBattleRoundState Round;
	FGuid Current;
	InputRuntime->GetCurrentRoundView(Round, Current);
	if (Action.Type == EBattleActionType::BasicAttack && Round.bBasicAttackUsed) return true;
	const FBattleUnitRuntime* Actor = InputRuntime->FindUnitRuntime(DisplayedFrame.CurrentUnitInstanceId);
	return Actor && Actor->Definition && Actor->Definition->bUsesActionPoints && Actor->CurrentActionPoints < Action.APCost;
}

FText UBattleHUDWidget::BuildActionToolTip(const FBattleHUDAction& Action)
{
	// 설명 + (불가면) 다음 줄에 사유. 설명이 비면 사유만.
	const FString Reason = Action.bAvailable ? FString() : Action.Reason.ToString();
	const FString Description = Action.Description.ToString();
	return FText::FromString(Description.IsEmpty() ? Reason : Reason.IsEmpty() ? Description : Description + TEXT("\n") + Reason);
}

TArray<UBattleHUDWidget::FMenuButton> UBattleHUDWidget::BuildMenuButtons() const
{
	TArray<FMenuButton> Buttons;
	// 카메라 도착 전에는 행동 줄을 숨긴다.
	if (!bTurnReady) return Buttons;
	const bool bMenu = TargetingStage == ETargetingStage::ActionMenu;
	const bool bAllyTurn = DisplayedFrame.Allies.ContainsByPredicate([this](const auto& Unit)
	{
		return Unit.UnitInstanceId == DisplayedFrame.CurrentUnitInstanceId && !Unit.bDead;
	});
	// 공격·스킬은 대상에 따라 실행 가능 여부가 바뀌므로 행동하는 유닛 쪽 사유가 없으면 대상 지정은 열어 둔다.
	const auto AddTargeted = [&](const EMenuButton Kind, const FBattleHUDAction& Action, const FString& Label)
	{
		FMenuButton& Button = Buttons.AddDefaulted_GetRef();
		Button.Kind = Kind;
		Button.Type = Action.Type;
		Button.SkillId = Action.SkillId;
		Button.Label = Label;
		Button.ToolTip = BuildActionToolTip(Action);
		Button.bEnabled = bMenu && bAllyTurn && !Action.SkillId.IsNone() && !IsBlockedByActor(Action);
	};
	if (bSkillMenu)
	{
		for (const FBattleHUDAction& Action : DisplayedFrame.Actions)
		{
			if (Action.Type != EBattleActionType::Skill || Action.SkillId.IsNone()) continue;
			AddTargeted(EMenuButton::Skill, Action, Action.SkillId == SelectedAttackId
				? Action.Name.ToString() + TEXT(" (선택됨)") : Action.Name.ToString());
		}
		FMenuButton& Back = Buttons.AddDefaulted_GetRef();
		Back.Kind = EMenuButton::Back;
		Back.Label = TEXT("뒤로");
		Back.bEnabled = bMenu;
		return Buttons;
	}
	const FBattleHUDAction* Attack = DisplayedFrame.Actions.FindByPredicate([](const auto& Action)
	{
		return Action.Type == EBattleActionType::BasicAttack && !Action.SkillId.IsNone();
	});
	if (Attack) AddTargeted(EMenuButton::Attack, *Attack, TEXT("공격"));
	else Buttons.AddDefaulted_GetRef().Label = TEXT("공격");
	FMenuButton& Skills = Buttons.AddDefaulted_GetRef();
	Skills.Kind = EMenuButton::SkillMenu;
	Skills.Label = TEXT("스킬");
	Skills.bEnabled = bMenu && bAllyTurn && DisplayedFrame.Actions.ContainsByPredicate([](const auto& Action)
	{
		return Action.Type == EBattleActionType::Skill && !Action.SkillId.IsNone();
	});
	for (const EBattleActionType Type : {EBattleActionType::Guard, EBattleActionType::Wait, EBattleActionType::EndActivation})
	{
		const FBattleHUDAction* Action = DisplayedFrame.Actions.FindByPredicate([Type](const auto& Item) { return Item.Type == Type; });
		FMenuButton& Button = Buttons.AddDefaulted_GetRef();
		Button.Kind = EMenuButton::BasicAction;
		Button.Type = Type;
		Button.Label = Type == EBattleActionType::Guard ? TEXT("방어") : Type == EBattleActionType::Wait ? TEXT("대기") : TEXT("차례 종료");
		if (!Action) continue;
		Button.ToolTip = BuildActionToolTip(*Action);
		Button.bEnabled = bMenu && Action->bAvailable;
	}
	return Buttons;
}

void UBattleHUDWidget::PressMenuButton(const FMenuButton& Button)
{
	if (!Button.bEnabled || !bTurnReady) return;
	switch (Button.Kind)
	{
	case EMenuButton::Attack:
	case EMenuButton::Skill: BeginTargeting(Button.SkillId); return;
	case EMenuButton::SkillMenu: bSkillMenu = true; break;
	case EMenuButton::Back: bSkillMenu = false; break;
	case EMenuButton::BasicAction: OnBasicActionRequested.Broadcast(Button.Type); return;
	}
	RefreshControls();
}

FString UBattleHUDWidget::BuildAllyInfo() const
{
	const FBattleHUDUnit* Ally = DisplayedFrame.Allies.FindByPredicate([this](const auto& Unit)
	{
		return Unit.UnitInstanceId == DisplayedFrame.CurrentUnitInstanceId;
	});
	if (!Ally) return TEXT("—");
	FString Text = FString::Printf(TEXT("%s\nHP %d/%d"), *Ally->Name.ToString(), Ally->HP, Ally->MaxHP);
	if (Ally->bShowAP) Text += FString::Printf(TEXT("\n행동력 %d/%d"), Ally->AP, Ally->MaxAP);
	return Text;
}

FString UBattleHUDWidget::BuildGuide() const
{
	const FBattleHUDAction* SelectedAttack = DisplayedFrame.Actions.FindByPredicate([this](const auto& Action)
	{
		return !SelectedAttackId.IsNone() && Action.SkillId == SelectedAttackId;
	});
	const FString AttackName = SelectedAttack ? SelectedAttack->Name.ToString() : FString();
	return !bTurnReady ? FString(TEXT("행동 재생 중"))
		: TargetingStage == ETargetingStage::EnemySelect ? FString::Printf(TEXT("%s: 적을 클릭해 선택 / 우클릭·Esc 취소"), *AttackName)
		: TargetingStage == ETargetingStage::PartSelect ? FString::Printf(TEXT("%s: 부위 클릭·WASD로 선택, 선택된 부위 다시 좌클릭 또는 F로 실행 / 우클릭·Esc 취소"), *AttackName)
		: bSkillMenu ? (SelectedAttack ? FString::Printf(TEXT("직전 선택: %s / 스킬을 골라 대상 지정"), *AttackName) : FString(TEXT("스킬을 골라 대상 지정")))
		: SelectedAttack ? FString::Printf(TEXT("직전 선택: %s / 공격·스킬을 눌러 대상 지정"), *AttackName)
		: FString(TEXT("공격·스킬을 눌러 대상 지정"));
}

void UBattleHUDWidget::RefreshControls()
{
	if (PartInfoText) PartInfoText->SetText(FText::FromString(BuildPartInfo()));
	if (TargetInfoText) TargetInfoText->SetText(FText::FromString(BuildTargetInfo()));
	if (AllyInfoText) AllyInfoText->SetText(FText::FromString(BuildAllyInfo()));
	if (GuideText) GuideText->SetText(FText::FromString(BuildGuide()));
	if (FeedbackLine) FeedbackLine->SetText(DisplayedFeedback);
	if (!ButtonRow) return;
	static const FTextBlockStyle ButtonTextStyle = FTextBlockStyle(FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
		.SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 16));
	ButtonRow->ClearChildren();
	for (const FMenuButton& Button : BuildMenuButtons())
	{
		// 확정 키(F)가 버튼 재클릭으로 먹히지 않도록 버튼은 포커스를 받지 않는다. 비활성 버튼은 회색으로 남는다.
		ButtonRow->AddSlot().Padding(4.0f)
		[
			SNew(SButton).TextStyle(&ButtonTextStyle).IsFocusable(false).Text(FText::FromString(Button.Label))
			.IsEnabled(Button.bEnabled).ToolTipText(Button.ToolTip)
			.OnClicked_Lambda([WeakThis = TWeakObjectPtr<UBattleHUDWidget>(this), Button]()
			{
				if (UBattleHUDWidget* Widget = WeakThis.Get()) Widget->PressMenuButton(Button);
				return FReply::Handled();
			})
		];
	}
}

FString UBattleHUDWidget::BuildPartInfo() const
{
	if (TargetingStage != ETargetingStage::PartSelect) return FString();
	const FBattleHUDPart* Part = DisplayedFrame.SelectedEnemy.Parts.FindByPredicate([this](const auto& Candidate)
	{
		return Candidate.PartId == DisplayedFrame.SelectedPartId;
	});
	if (!Part) return FString();
	return FString::Printf(TEXT("%s  HP %d/%d%s"), *(Part->Name.IsEmpty() ? Part->PartId.ToString() : Part->Name.ToString()),
		Part->HP, Part->MaxHP, Part->bProtected ? TEXT(" (보호됨)") : TEXT(""));
}

FString UBattleHUDWidget::BuildTargetInfo() const
{
	const FBattleHUDUnit& Enemy = DisplayedFrame.SelectedEnemy;
	if (TargetingStage != ETargetingStage::PartSelect || !Enemy.UnitInstanceId.IsValid()) return TEXT("—");
	return FString::Printf(TEXT("%s  HP %d/%d"), *Enemy.Name.ToString(), Enemy.HP, Enemy.MaxHP);
}

void UBattleHUDWidget::SetHUDFrame(const FBattleHUDFrame& Frame)
{
	// 차례가 바뀌면 기본 메뉴로 돌아가고 이전 차례의 사유 문구를 지운다.
	if (Frame.CurrentUnitInstanceId != DisplayedFrame.CurrentUnitInstanceId || Frame.RoundNumber != DisplayedFrame.RoundNumber)
	{
		bSkillMenu = false;
		DisplayedFeedback = FText::GetEmpty();
	}
	if (Frame.CurrentUnitInstanceId != SelectedAttackActor || Frame.RoundNumber != SelectedAttackRound)
	{
		SelectedAttackId = NAME_None;
		SelectedAttackActor.Invalidate();
		SelectedAttackRound = 0;
		TargetingStage = ETargetingStage::ActionMenu;
		bAutoTargeted = false;
	}
	DisplayedFrame = Frame;
	RefreshDisplay();
}

void UBattleHUDWidget::InitializeWorldInput(UBattlePresentation* Presentation,
	UBattleTargetingController* Targeting, UBattleRuntime* Runtime)
{
	ShutdownWorldInput();
	DamageNumbers.Reset();
	APlayerController* Player = GetOwningPlayer();
	if (!Player || !Presentation || !Targeting || !Runtime) return;
	InputPresentation = Presentation;
	InputTargeting = Targeting;
	InputRuntime = Runtime;
	Presentation->SetDamageHUD(this);
	BattleInput = NewObject<UInputComponent>(Player);
	BattleInput->bBlockInput = true;
	BattleInput->RegisterComponent();
	BindBattleKeys(BattleInput);
	Player->PushInputComponent(BattleInput);
	BattleEndHandle = Runtime->OnBattleEnded.AddWeakLambda(this, [this](EBattleResult) { ShutdownWorldInput(); });
}

void UBattleHUDWidget::ShutdownWorldInput()
{
	if (InputRuntime) InputRuntime->OnBattleEnded.Remove(BattleEndHandle);
	if (InputPresentation)
	{
		InputPresentation->HighlightSelection(FBattleTargetSelection());
		InputPresentation->SetDamageHUD(nullptr);
	}
	if (BattleInput)
	{
		if (APlayerController* Player = GetOwningPlayer()) Player->PopInputComponent(BattleInput);
		BattleInput->DestroyComponent();
	}
	BattleInput = nullptr;
	InputRuntime = nullptr;
	InputPresentation = nullptr;
	InputTargeting = nullptr;
	SelectedAttackId = NAME_None;
	SelectedAttackActor.Invalidate();
	SelectedAttackRound = 0;
	TargetingStage = ETargetingStage::ActionMenu;
	bAutoTargeted = false;
	bSkillMenu = false;
}

void UBattleHUDWidget::NativeDestruct()
{
	ShutdownWorldInput();
	DamageNumbers.Reset();
	AnnounceLifetime = 0.0f;
	Super::NativeDestruct();
}

void UBattleHUDWidget::AddDamageNumber(const FGuid UnitInstanceId, const FName PartId,
	const FVector& WorldLocation, const int32 Amount, const bool bSmall)
{
	if (Amount > 0) AddFloatingText(UnitInstanceId, PartId, WorldLocation, FString::FromInt(Amount), bSmall);
}

void UBattleHUDWidget::AddFloatingText(const FGuid UnitInstanceId, const FName PartId,
	const FVector& WorldLocation, const FString& Text, const bool bSmall)
{
	if (Text.IsEmpty() || WorldLocation.ContainsNaN()) return;
	for (FDamageNumber& Number : DamageNumbers)
	{
		if (Number.UnitInstanceId == UnitInstanceId && Number.PartId == PartId)
		{
			Number.StackOffset += DamageFontSize + DamageGap;
		}
	}
	FDamageNumber& Number = DamageNumbers.AddDefaulted_GetRef();
	Number.UnitInstanceId = UnitInstanceId;
	Number.PartId = PartId;
	Number.WorldLocation = WorldLocation;
	Number.Text = Text;
	Number.bSmall = bSmall;
}

int32 UBattleHUDWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, const int32 LayerId,
	const FWidgetStyle& InWidgetStyle, const bool bParentEnabled) const
{
	const int32 TopLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements,
		LayerId, InWidgetStyle, bParentEnabled);
	APlayerController* Player = GetOwningPlayer();
	if (!Player || DamageNumbers.IsEmpty() || !FSlateApplication::IsInitialized()) return TopLayer;
	const auto FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	for (const FDamageNumber& Number : DamageNumbers)
	{
		FVector2D Position;
		// 뷰포트를 채우는 이 위젯의 로컬 좌표 = DPI 배율을 뺀 뷰포트 위젯 좌표이므로 그대로 쓴다.
		if (!UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Player, Number.WorldLocation, Position, true)) continue;
		const float Progress = FMath::Clamp(Number.Age / DamageLifetime, 0.0f, 1.0f);
		const int32 FontSize = Number.bSmall
			? FMath::Clamp(FMath::RoundToInt(DamageFontSize * SecondaryDamageScale), 1, DamageFontSize - 1) : DamageFontSize;
		const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", FontSize);
		const FVector2D Size = FontMeasure->Measure(Number.Text, Font);
		Position -= FVector2D(Size.X * 0.5, Size.Y + DamageGap + Number.StackOffset + DamageRise * Progress);
		FLinearColor Color = InWidgetStyle.GetColorAndOpacityTint();
		Color.A *= 1.0f - Progress;
		FSlateDrawElement::MakeText(OutDrawElements, TopLayer + 1,
			AllottedGeometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position + FVector2D(1.0, 1.0))),
			Number.Text, Font, ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, Color.A));
		FSlateDrawElement::MakeText(OutDrawElements, TopLayer + 2,
			AllottedGeometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position)),
			Number.Text, Font, ESlateDrawEffect::None, Color);
	}
	return TopLayer + 2;
}

bool UBattleHUDWidget::CanUseWorldInput() const
{
	return IsVisible() && InputRuntime && InputPresentation && InputPresentation->IsReady() && InputTargeting
		&& InputRuntime->GetBattlePhase() == EBattlePhase::InProgress && GetOwningPlayer()
		&& FSlateApplication::IsInitialized() && FSlateApplication::Get().IsActive();
}

bool UBattleHUDWidget::IsPointerOverBattleWorld() const
{
	if (!CanUseWorldInput()) return false;
	FSlateApplication& Slate = FSlateApplication::Get();
	// 하단 HUD 막대 위는 월드 클릭으로 치지 않는다.
	const FGeometry& Geometry = GetCachedGeometry();
	if (Geometry.GetLocalSize().Y > 0.0
		&& Geometry.AbsoluteToLocal(Slate.GetCursorPos()).Y >= Geometry.GetLocalSize().Y * (1.0 - GetBottomBarHeightFraction())) return false;
	const FWidgetPath Path = Slate.LocateWindowUnderMouse(Slate.GetCursorPos(), Slate.GetInteractiveTopLevelWindows());
	bool bViewport = false;
	for (int32 Index = 0; Index < Path.Widgets.Num(); ++Index)
	{
		const FString Type = Path.Widgets[Index].Widget->GetTypeAsString();
		if (Type.Contains(TEXT("Button")) || Type.Contains(TEXT("Scroll")) || Type.Contains(TEXT("EditableText"))) return false;
		bViewport |= Type == TEXT("SViewport");
	}
	return bViewport;
}

bool UBattleHUDWidget::FindPointerPart(FBattleTargetSelection& Selection, const FGuid& OnlyUnitId) const
{
	FVector Origin, Direction;
	return IsPointerOverBattleWorld() && GetOwningPlayer()->DeprojectMousePositionToWorld(Origin, Direction)
		&& InputPresentation->TraceEnemyPart(Origin, Origin + Direction * 100000.0, Selection, OnlyUnitId);
}

void UBattleHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	for (FDamageNumber& Number : DamageNumbers) Number.Age += InDeltaTime;
	DamageNumbers.RemoveAll([this](const FDamageNumber& Number) { return Number.Age >= DamageLifetime; });
	if (AnnounceLifetime > 0.0f)
	{
		AnnounceLifetime -= InDeltaTime;
		if (AnnounceLifetime <= 0.0f) ClearAnnounce();
	}
	// 마우스 호버에는 반응하지 않고, 부위 선택 단계의 현재 선택만 강조한다.
	if (InputPresentation && InputTargeting)
	{
		InputPresentation->HighlightSelection(TargetingStage == ETargetingStage::PartSelect
			? InputTargeting->GetSelection() : FBattleTargetSelection());
	}
}

void UBattleHUDWidget::SetTurnReady(const bool bInReady)
{
	if (bTurnReady == bInReady) return;
	bTurnReady = bInReady;
	RefreshControls();
}

void UBattleHUDWidget::SelectWorldPart()
{
	// 부위 선택 단계는 선택한 적만 검사한다. 앞에 선 다른 적에 광선이 먼저 맞아 클릭이 버려지는 것을 막는다.
	const FGuid OnlyUnit = TargetingStage == ETargetingStage::PartSelect && InputTargeting
		? InputTargeting->GetSelection().UnitInstanceId : FGuid();
	FBattleTargetSelection Hit;
	if (FindPointerPart(Hit, OnlyUnit)) HandleWorldSelection(Hit);
}

void UBattleHUDWidget::HandleWorldSelection(const FBattleTargetSelection& Hit)
{
	if (!bTurnReady || !InputTargeting) return;
	if (TargetingStage == ETargetingStage::EnemySelect)
	{
		// 적을 고른 클릭이 맞힌 부위를 바로 선택한다(기억된 부위 대신).
		EnterPartSelect(Hit.UnitInstanceId, false);
		if (TargetingStage == ETargetingStage::PartSelect && !Hit.PartId.IsNone()) InputTargeting->SelectPart(Hit.UnitInstanceId, Hit.PartId);
	}
	// 부위 선택 단계는 선택한 적의 몸체만 받는다. 이미 선택된 부위를 다시 누르면 확정, 다른 부위면 선택만 바꾼다.
	else if (TargetingStage == ETargetingStage::PartSelect
		&& Hit.UnitInstanceId == InputTargeting->GetSelection().UnitInstanceId)
	{
		if (Hit.PartId == InputTargeting->GetSelection().PartId) ConfirmAttack();
		else InputTargeting->SelectPart(Hit.UnitInstanceId, Hit.PartId);
	}
}

void UBattleHUDWidget::BeginTargeting(const FName SkillId)
{
	if (!bTurnReady || TargetingStage != ETargetingStage::ActionMenu) return;
	SelectAttack(SkillId);
	if (SelectedAttackId != SkillId) return;
	TArray<FGuid> Living;
	for (const FBattleHUDUnit& Enemy : DisplayedFrame.Enemies)
	{
		if (!Enemy.bDead) Living.Add(Enemy.UnitInstanceId);
	}
	SetFeedback(FText::GetEmpty());
	if (Living.Num() == 1) EnterPartSelect(Living[0], true);
	else if (Living.Num() > 1) TargetingStage = ETargetingStage::EnemySelect;
	RefreshControls();
}

bool UBattleHUDWidget::EnterPartSelect(const FGuid EnemyId, const bool bAuto)
{
	const bool bEnemy = InputRuntime && InputRuntime->GetEnemies().ContainsByPredicate([EnemyId](const FBattleUnitRuntime& Unit)
	{
		return Unit.UnitInstanceId == EnemyId && !Unit.IsDead();
	});
	// SelectUnit이 적별 마지막 부위 기억과 무효 대체를 처리한다.
	if (!bEnemy || !InputTargeting || InputTargeting->SelectUnit(EnemyId) != EBattleTargetSelectionFailure::None) return false;
	TargetingStage = ETargetingStage::PartSelect;
	bAutoTargeted = bAuto;
	if (InputPresentation) InputPresentation->FocusEnemy(EnemyId);
	RefreshControls();
	return true;
}

void UBattleHUDWidget::CancelTargeting()
{
	// 취소는 Runtime을 부르지 않으므로 행동력·차례가 바뀌지 않는다.
	if (!bTurnReady || TargetingStage == ETargetingStage::ActionMenu) return;
	if (TargetingStage == ETargetingStage::PartSelect && !bAutoTargeted)
	{
		TargetingStage = ETargetingStage::EnemySelect; // 적 포커스 유지
	}
	else
	{
		// 직전 공격·스킬 선택 표시는 유지한다.
		TargetingStage = ETargetingStage::ActionMenu;
		bAutoTargeted = false;
		if (InputPresentation) InputPresentation->ReleaseFocus();
	}
	RefreshControls();
}

bool UBattleHUDWidget::IsKeyboardTyping() const
{
	TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetKeyboardFocusedWidget();
	return Focus && Focus->GetTypeAsString().Contains(TEXT("EditableText"));
}

void UBattleHUDWidget::BindBattleKeys(UInputComponent* Input)
{
	// 확정은 F 또는 선택된 부위 재클릭. Space는 바인딩하지 않는다.
	Input->BindKey(EKeys::F, IE_Pressed, this, &UBattleHUDWidget::OnConfirmKey);
	// PIE에서 Esc는 에디터 기본 '플레이 중지' 단축키와 겹친다. 패키지 빌드에는 영향 없음.
	Input->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &UBattleHUDWidget::OnCancelKey);
	Input->BindKey(EKeys::Escape, IE_Pressed, this, &UBattleHUDWidget::OnCancelKey);
	Input->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &UBattleHUDWidget::SelectWorldPart);
	for (const FKey Key : {EKeys::W, EKeys::A, EKeys::S, EKeys::D})
	{
		Input->BindKey(Key, IE_Pressed, this, &UBattleHUDWidget::MoveSelectedPart);
	}
}

void UBattleHUDWidget::OnConfirmKey()
{
	if (CanUseWorldInput() && !IsKeyboardTyping()) ConfirmAttack();
}

void UBattleHUDWidget::OnCancelKey()
{
	if (CanUseWorldInput() && !IsKeyboardTyping()) CancelTargeting();
}

void UBattleHUDWidget::MoveSelectedPart(const FKey Key)
{
	if (!bTurnReady || TargetingStage != ETargetingStage::PartSelect || !CanUseWorldInput() || IsKeyboardTyping()) return;
	const FGuid UnitId = InputTargeting->GetSelection().UnitInstanceId;
	const ABattleUnitViewActor* View = InputPresentation->GetUnitView(UnitId);
	const bool bEnemy = InputRuntime->GetEnemies().ContainsByPredicate([UnitId](const FBattleUnitRuntime& Unit)
	{
		return Unit.UnitInstanceId == UnitId;
	});
	if (!View || !bEnemy) return;
	const EPartMoveDirection Direction = Key == EKeys::W ? EPartMoveDirection::Up
		: Key == EKeys::S ? EPartMoveDirection::Down
		: Key == EKeys::A ? EPartMoveDirection::Left : EPartMoveDirection::Right;
	InputTargeting->MovePart(Direction, [View](const FName PartId, double& OutX)
	{
		return View->GetSelectionAnchorX(PartId, OutX);
	});
}

void UBattleHUDWidget::SelectAttack(const FName SkillId)
{
	const FBattleHUDAction* Action = DisplayedFrame.Actions.FindByPredicate([SkillId](const auto& Item)
	{
		return Item.SkillId == SkillId && (Item.Type == EBattleActionType::BasicAttack || Item.Type == EBattleActionType::Skill);
	});
	if (!Action || !DisplayedFrame.CurrentUnitInstanceId.IsValid()) return;
	SelectedAttackId = SkillId;
	SelectedAttackActor = DisplayedFrame.CurrentUnitInstanceId;
	SelectedAttackRound = DisplayedFrame.RoundNumber;
	RefreshControls();
}

void UBattleHUDWidget::ConfirmAttack()
{
	if (!bTurnReady || TargetingStage != ETargetingStage::PartSelect || !InputRuntime || !InputTargeting
		|| SelectedAttackId.IsNone()) return;
	// 부위 선택 단계에서 확정이 실패하면 항상 사유를 보여 주고 부위 선택에 머문다.
	const FText CannotExecute = FText::FromString(TEXT("실행할 수 없음"));
	const auto Fail = [this](const FText& Reason, const TCHAR* Condition)
	{
		if (Condition) UE_LOG(LogProject_TAL, Warning, TEXT("ConfirmAttack 실패: %s"), Condition);
		SetFeedback(Reason);
	};
	FBattleRoundState Round;
	FGuid Actor;
	InputRuntime->GetCurrentRoundView(Round, Actor);
	if (!Round.bActivationInProgress) return Fail(FText::FromString(TEXT("행동 차례가 아님")), TEXT("activation not in progress"));
	if (Actor != SelectedAttackActor) return Fail(FText::FromString(TEXT("행동 차례가 바뀜")), TEXT("actor changed"));
	if (Round.RoundNumber != SelectedAttackRound) return Fail(FText::FromString(TEXT("라운드가 바뀜")), TEXT("round changed"));
	const FBattleTargetSelection Target = InputTargeting->GetSelection();
	if (!Target.UnitInstanceId.IsValid() || Target.PartId.IsNone())
		return Fail(FText::FromString(TEXT("대상 없음")), TEXT("invalid target"));
	const FBattleHUDAction* Action = DisplayedFrame.Actions.FindByPredicate([this](const auto& Item)
	{
		return Item.SkillId == SelectedAttackId;
	});
	if (!Action) return Fail(CannotExecute, TEXT("selected action missing from HUD frame"));
	// 불가 행동(AP 부족·보호됨 등)은 프레임 대상과 상관없이 사유를 보여 주고 요청을 보내지 않는다.
	if (!Action->bAvailable) return Fail(Action->Reason.IsEmpty() ? CannotExecute : Action->Reason, nullptr);
	// 요청 처리(BP의 ExecuteSkill)는 동기다. Runtime이 행동을 받아들이면 OnActionPrepared가 방송되므로
	// 그때만 행동 메뉴로 돌아간다. 거절되면 부위 선택과 포커스 구도를 유지한다.
	// 전투 종료로 방송 중 InputRuntime이 비워질 수 있어 지역 참조로 바인딩을 해제한다.
	TWeakObjectPtr<UBattleRuntime> Runtime = InputRuntime;
	bool bAccepted = false;
	const FDelegateHandle AcceptedHandle = Runtime->OnActionPrepared.AddLambda(
		[&bAccepted](FGuid, FGuid, FName) { bAccepted = true; });
	if (Action->Type == EBattleActionType::BasicAttack) OnBasicAttackRequested.Broadcast(SelectedAttackId);
	else if (Action->Type == EBattleActionType::Skill) OnSkillRequested.Broadcast(SelectedAttackId);
	if (UBattleRuntime* Alive = Runtime.Get()) Alive->OnActionPrepared.Remove(AcceptedHandle);
	if (TargetingStage != ETargetingStage::PartSelect) return;
	if (!bAccepted) return Fail(CannotExecute, TEXT("request not accepted by runtime"));
	TargetingStage = ETargetingStage::ActionMenu;
	bAutoTargeted = false;
	bSkillMenu = false;
	RefreshControls();
}

void UBattleHUDWidget::SetFeedback(const FText& Feedback)
{
	DisplayedFeedback = Feedback;
	if (FeedbackLine) FeedbackLine->SetText(Feedback);
}

void UBattleHUDWidget::RefreshDisplay()
{
	RefreshControls();
	if (!Summary) return;
	FString Text = FString::Printf(TEXT("라운드 %d\n아군\n"), DisplayedFrame.RoundNumber);
	for (const FBattleHUDUnit& Ally : DisplayedFrame.Allies) AppendUnit(Text, Ally, NAME_None);
	Text += TEXT("\n선택 적\n");
	if (DisplayedFrame.SelectedEnemy.UnitInstanceId.IsValid())
	{
		AppendUnit(Text, DisplayedFrame.SelectedEnemy, DisplayedFrame.SelectedPartId);
	}
	else Text += TEXT("선택 없음\n");
	Text += TEXT("\n행동 / 스킬\n");
	for (const FBattleHUDAction& Action : DisplayedFrame.Actions)
	{
		Text += FString::Printf(TEXT("%s / AP 비용 %d / %s\n"), *Action.Name.ToString(), Action.APCost,
			Action.bAvailable ? TEXT("사용 가능") : *Action.Reason.ToString());
	}
	Summary->SetText(FText::FromString(Text));
	const FBattleHUDPart* Part = DisplayedFrame.SelectedEnemy.Parts.FindByPredicate([this](const auto& Candidate)
	{
		return Candidate.PartId == DisplayedFrame.SelectedPartId;
	});
	const bool bShowBar = Part && Part->Destruction.IsValidIndex(Part->PrimaryDestructionIndex);
	PrimaryBar->SetVisibility(bShowBar ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (bShowBar)
	{
		const FBattleHUDDestruction& Type = Part->Destruction[Part->PrimaryDestructionIndex];
		PrimaryBar->SetPercent(Type.BarFraction);
		PrimaryLabel->SetText(FText::FromString(FString::Printf(TEXT("선택 부위 주요 %s: %d/%d — Threshold 초과 시 파괴"),
			TypeName(Type.Type), Type.Accumulation, Type.Threshold)));
	}
	else
	{
		PrimaryBar->SetPercent(0.0f);
		PrimaryLabel->SetText(FText::FromString(Part ? TEXT("선택 부위: 파괴 불가") : TEXT("선택 부위 없음")));
	}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "BattleHUDLibrary.h"
#include "Battle/Runtime/UnitDefinition.h"
#include "Battle/Camera/BattleCameraActor.h"
#include "Battle/Encounter/BattleEncounterDefinition.h"
#include "Battle/Placement/BattleSlotAnchor.h"
#include "Battle/Placement/BattleSlotLayoutDefinition.h"
#include "Battle/Placement/BattleUnitLayoutDefinition.h"
#include "Battle/View/UnitVisualDefinition.h"
#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Equipment/PartyEquipmentState.h"
#include "PaperFlipbook.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleHUDSelectionTest, "ProjectTAL.P23.AttackSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleHUDSelectionTest::RunTest(const FString& Parameters)
{
	UBattleHUDWidget* HUD = NewObject<UBattleHUDWidget>();
	FBattleHUDFrame Frame;
	Frame.CurrentUnitInstanceId = FGuid::NewGuid();
	Frame.RoundNumber = 1;
	FBattleHUDAction& Action = Frame.Actions.AddDefaulted_GetRef();
	Action.SkillId = TEXT("test_attack");
	Action.Type = EBattleActionType::Skill;
	Action.bAvailable = false;
	HUD->SetHUDFrame(Frame);
	HUD->SelectAttack(Action.SkillId);
	TestEqual(TEXT("대상 미선택과 실행 불가 상태에서도 공격 선택"), HUD->SelectedAttackId, Action.SkillId);
	Frame.SelectedEnemy.UnitInstanceId = FGuid::NewGuid();
	Frame.SelectedPartId = TEXT("head");
	HUD->SetHUDFrame(Frame);
	TestEqual(TEXT("대상 변경과 프레임 갱신 뒤 공격 보존"), HUD->SelectedAttackId, Action.SkillId);
	++Frame.RoundNumber;
	HUD->SetHUDFrame(Frame);
	TestTrue(TEXT("라운드 변경 시 선택 해제"), HUD->SelectedAttackId.IsNone());
	HUD->SelectAttack(Action.SkillId);
	Frame.CurrentUnitInstanceId = FGuid::NewGuid();
	HUD->SetHUDFrame(Frame);
	TestTrue(TEXT("행동자 변경 시 선택 해제"), HUD->SelectedAttackId.IsNone());
	HUD->SelectAttack(Action.SkillId);
	HUD->ShutdownWorldInput();
	TestTrue(TEXT("종료 시 선택 해제"), HUD->SelectedAttackId.IsNone());
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleTargetingFlowTest, "ProjectTAL.P56.TargetingFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleTargetingFlowTest::RunTest(const FString& Parameters)
{
	using EStage = UBattleHUDWidget::ETargetingStage;
	const auto MakeUnit = [](const float Speed)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->DisplayName = FText::FromString(TEXT("P56 적"));
		Unit->MaxTotalHP = 10;
		Unit->Speed = Speed;
		Unit->InitialTargetPartId = TEXT("core");
		FPartDefinition& Part = Unit->Parts.AddDefaulted_GetRef();
		Part.PartId = TEXT("core");
		Part.DisplayName = FText::FromString(TEXT("몸통"));
		Part.MaxHP = 10;
		Part.bCorePart = true;
		FPartDefinition& Arm = Unit->Parts.AddDefaulted_GetRef();
		Arm.PartId = TEXT("arm");
		Arm.DisplayName = FText::FromString(TEXT("팔"));
		Arm.MaxHP = 5;
		Unit->DeathConditions.AddDefaulted_GetRef().Type = EDeathConditionType::TotalHPDepleted;
		return Unit;
	};
	UUnitDefinition* AllyDefinition = MakeUnit(100.0f);
	UUnitDefinition* EnemyDefinition = MakeUnit(0.0f);
	UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
	FBattleParticipantInput Ally;
	Ally.Definition = AllyDefinition;
	Ally.PartyEquipmentState = Party;
	Ally.CharacterId = FGuid::NewGuid();
	Party->RegisterCharacter(Ally.CharacterId, AllyDefinition);
	FBattleParticipantInput Enemy;
	Enemy.Definition = EnemyDefinition;
	UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
	FGuid ActorId;
	int32 RoundNumber = 0;
	if (!TestTrue(TEXT("1:2 전투와 아군 차례 시작"), Runtime->StartBattle({Ally}, {Enemy, Enemy}, 56)
		&& Runtime->BeginCurrentActivation(ActorId, RoundNumber)
		&& Runtime->GetAllies()[0].UnitInstanceId == ActorId)) return false;
	TArray<FGuid> EnemyIds;
	Runtime->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);
	UBattleTargetingController* Targeting = NewObject<UBattleTargetingController>();
	Targeting->Initialize(Runtime);
	UBattleHUDWidget* HUD = NewObject<UBattleHUDWidget>();
	HUD->InputRuntime = Runtime;
	HUD->InputTargeting = Targeting;

	FBattleHUDFrame Frame;
	Frame.CurrentUnitInstanceId = ActorId;
	Frame.RoundNumber = RoundNumber;
	FBattleHUDUnit& AllyView = Frame.Allies.AddDefaulted_GetRef();
	AllyView.UnitInstanceId = ActorId;
	for (const FGuid& Id : EnemyIds)
	{
		FBattleHUDUnit& EnemyView = Frame.Enemies.AddDefaulted_GetRef();
		EnemyView.UnitInstanceId = Id;
		EnemyView.Name = FText::FromString(TEXT("P56 적"));
		EnemyView.HP = EnemyView.MaxHP = 10;
	}
	FBattleHUDAction& Skill = Frame.Actions.AddDefaulted_GetRef();
	Skill.Type = EBattleActionType::Skill;
	Skill.SkillId = TEXT("p56_skill");
	Skill.bAvailable = false;
	Skill.Reason = FText::FromString(TEXT("보호됨"));
	HUD->SetHUDFrame(Frame);

	int32 RuntimeActions = 0;
	Runtime->OnActionPrepared.AddLambda([&RuntimeActions](FGuid, FGuid, FName) { ++RuntimeActions; });
	const int32 StartAP = Runtime->GetAllies()[0].CurrentActionPoints;

	// 카메라 도착 전에는 대상 지정·클릭·확정·취소를 모두 무시한다.
	HUD->SetTurnReady(false);
	HUD->BeginTargeting(Skill.SkillId);
	TestTrue(TEXT("준비 전 대상 지정 무시"), HUD->TargetingStage == EStage::ActionMenu && HUD->SelectedAttackId.IsNone());
	HUD->SetTurnReady(true);

	// 공격·스킬 버튼 비활성: 행동하는 유닛 쪽 사유(AP 부족)만 끈다. 대상 쪽 사유(보호됨)만 있으면 켠다.
	FBattleHUDAction Costly = Skill;
	Costly.APCost = StartAP + 1;
	TestTrue(TEXT("AP가 부족한 스킬 버튼은 비활성"), HUD->IsBlockedByActor(Costly));
	TestFalse(TEXT("대상 쪽 사유(보호됨)만 있는 스킬은 활성"), HUD->IsBlockedByActor(Skill));

	// 확정 키: F만 바인딩하고 Space는 바인딩하지 않는다.
	UInputComponent* Keys = NewObject<UInputComponent>();
	HUD->BindBattleKeys(Keys);
	const auto IsBound = [Keys, HUD](const FKey& Key)
	{
		return Keys->KeyBindings.ContainsByPredicate([&Key, HUD](const FInputKeyBinding& Binding)
		{
			return Binding.Chord.Key == Key && Binding.KeyDelegate.IsBoundToObject(HUD);
		});
	};
	TestFalse(TEXT("Space로는 확정되지 않음(바인딩 없음)"), IsBound(EKeys::SpaceBar));
	TestTrue(TEXT("F로 확정(OnConfirmKey 바인딩)"), IsBound(EKeys::F));

	// 확정 시도 여부는 불가 사유 표시로 본다. HUD 프레임이 대상 부위로 계산돼 있으면 확정 시 '보호됨'이 뜬다.
	Frame.SelectedEnemy = Frame.Enemies[1];
	Frame.SelectedPartId = TEXT("arm");
	HUD->SetHUDFrame(Frame);
	HUD->DisplayedFeedback = FText::GetEmpty();

	// 적 2명: 적 선택 → 적2의 팔 클릭 → 부위 선택(첫 클릭은 확정 아님)
	HUD->BeginTargeting(Skill.SkillId);
	TestTrue(TEXT("적 2명이면 적 선택 단계"), HUD->TargetingStage == EStage::EnemySelect);
	FBattleTargetSelection Hit;
	Hit.UnitInstanceId = EnemyIds[1];
	Hit.PartId = TEXT("arm");
	HUD->HandleWorldSelection(Hit);
	TestTrue(TEXT("적2 클릭 → 부위 선택·적2의 클릭한 부위 선택"), HUD->TargetingStage == EStage::PartSelect
		&& Targeting->GetSelection().UnitInstanceId == EnemyIds[1] && Targeting->GetSelection().PartId == TEXT("arm")
		&& !HUD->bAutoTargeted);
	TestTrue(TEXT("적 선택 단계의 첫 클릭으로는 확정 안 함"), HUD->DisplayedFeedback.IsEmpty());

	// 다른 부위 클릭은 선택만 바꾼다.
	Frame.SelectedPartId = TEXT("core");
	HUD->SetHUDFrame(Frame);
	Hit.PartId = TEXT("core");
	HUD->HandleWorldSelection(Hit);
	TestTrue(TEXT("다른 부위 클릭 → 선택만 변경"), Targeting->GetSelection().PartId == TEXT("core")
		&& HUD->DisplayedFeedback.IsEmpty() && HUD->TargetingStage == EStage::PartSelect);

	// 같은 부위를 다시 클릭하면 확정한다(실행 불가라 사유 표시 후 부위 선택 유지).
	HUD->HandleWorldSelection(Hit);
	TestTrue(TEXT("같은 부위 재클릭 → 확정 시도"), HUD->DisplayedFeedback.ToString() == TEXT("보호됨")
		&& HUD->TargetingStage == EStage::PartSelect);
	HUD->DisplayedFeedback = FText::GetEmpty();

	// 프레임 대상(팔)이 지금 선택(몸통)과 달라도 불가 행동 확정은 사유를 보이고 부위 선택에 머문다.
	Frame.SelectedPartId = TEXT("arm");
	HUD->SetHUDFrame(Frame);
	HUD->ConfirmAttack();
	TestTrue(TEXT("프레임 대상 불일치여도 불가 행동 확정은 사유 표시·부위 선택 유지"),
		HUD->DisplayedFeedback.ToString() == TEXT("보호됨") && HUD->TargetingStage == EStage::PartSelect
		&& RuntimeActions == 0);
	HUD->DisplayedFeedback = FText::GetEmpty();
	Hit.UnitInstanceId = EnemyIds[0];
	HUD->HandleWorldSelection(Hit);
	TestEqual(TEXT("부위 선택 중 다른 적 클릭은 무시"), Targeting->GetSelection().UnitInstanceId, EnemyIds[1]);

	// 우하단·상단 텍스트
	Frame.SelectedEnemy = Frame.Enemies[1];
	FBattleHUDPart& PartView = Frame.SelectedEnemy.Parts.AddDefaulted_GetRef();
	PartView.PartId = TEXT("core");
	PartView.Name = FText::FromString(TEXT("몸통"));
	PartView.HP = 7;
	PartView.MaxHP = 10;
	Frame.SelectedPartId = TEXT("core");
	HUD->SetHUDFrame(Frame);
	TestTrue(TEXT("상단 부위명·부위 HP"), HUD->BuildPartInfo().Contains(TEXT("몸통")) && HUD->BuildPartInfo().Contains(TEXT("7/10")));
	TestTrue(TEXT("우하단 대상명·전체 HP"), HUD->BuildTargetInfo().Contains(TEXT("P56 적")) && HUD->BuildTargetInfo().Contains(TEXT("10/10")));

	// 실행 불가(보호됨) 대상은 확정해도 부위 선택에 머문다.
	HUD->ConfirmAttack();
	TestTrue(TEXT("실행 불가 확정은 부위 선택 유지"), HUD->TargetingStage == EStage::PartSelect);

	// 취소 3회: 부위 선택 → 적 선택 → 행동 메뉴 → (변화 없음)
	HUD->CancelTargeting();
	TestTrue(TEXT("복수 적 부위 선택 취소 → 적 선택"), HUD->TargetingStage == EStage::EnemySelect);
	HUD->CancelTargeting();
	TestTrue(TEXT("적 선택 취소 → 행동 메뉴"), HUD->TargetingStage == EStage::ActionMenu);
	TestEqual(TEXT("완전 취소 후 직전 스킬 선택 유지"), HUD->SelectedAttackId, Skill.SkillId);
	HUD->CancelTargeting();
	TestTrue(TEXT("행동 메뉴 취소는 변화 없음"), HUD->TargetingStage == EStage::ActionMenu);
	FBattleRoundState Round;
	FGuid CurrentId;
	Runtime->GetCurrentRoundView(Round, CurrentId);
	TestTrue(TEXT("취소 3회 Runtime 호출·행동력·차례 변화 없음"), RuntimeActions == 0
		&& Runtime->GetAllies()[0].CurrentActionPoints == StartAP && CurrentId == ActorId
		&& Round.RoundNumber == RoundNumber && Round.bActivationInProgress);

	// 실행 가능 대상 확정 → 행동 메뉴로 돌아간다.
	Frame.Actions[0].bAvailable = true;
	HUD->SetHUDFrame(Frame);
	HUD->BeginTargeting(Skill.SkillId);
	Hit.UnitInstanceId = EnemyIds[1];
	HUD->HandleWorldSelection(Hit);
	HUD->ConfirmAttack();
	TestTrue(TEXT("요청이 Runtime에 받아들여지지 않으면 부위 선택 유지"), HUD->TargetingStage == EStage::PartSelect
		&& RuntimeActions == 0);
	HUD->CancelTargeting();
	HUD->CancelTargeting();

	// 적 1명: 자동 지정 → 부위 선택, 취소하면 행동 메뉴이고 다시 열리지 않는다.
	TestTrue(TEXT("적1 사망"), Runtime->ChangeTotalHP(EnemyIds[0], -10));
	Frame.Enemies[0].bDead = true;
	HUD->SetHUDFrame(Frame);
	HUD->BeginTargeting(Skill.SkillId);
	TestTrue(TEXT("적 1명이면 자동 지정 → 부위 선택"), HUD->TargetingStage == EStage::PartSelect && HUD->bAutoTargeted
		&& Targeting->GetSelection().UnitInstanceId == EnemyIds[1]);
	HUD->CancelTargeting();
	TestTrue(TEXT("단일 적 부위 선택 취소 → 행동 메뉴"), HUD->TargetingStage == EStage::ActionMenu);
	HUD->SetHUDFrame(Frame);
	TestTrue(TEXT("프레임 갱신 뒤에도 부위 선택 재진입 없음"), HUD->TargetingStage == EStage::ActionMenu);

	// 차례가 바뀌면 행동 메뉴로 초기화한다.
	HUD->BeginTargeting(Skill.SkillId);
	Frame.CurrentUnitInstanceId = FGuid::NewGuid();
	HUD->SetHUDFrame(Frame);
	TestTrue(TEXT("차례 변경 시 행동 메뉴·선택 해제"), HUD->TargetingStage == EStage::ActionMenu && HUD->SelectedAttackId.IsNone());
	HUD->ShutdownWorldInput();

	// TASK-85: presentation을 붙이면 대상 지정 단계가 적 포커스를 바꾼다.
	{
		const auto MakeViewUnit = [](const float Speed)
		{
			UUnitDefinition* Unit = NewObject<UUnitDefinition>();
			Unit->DisplayName = FText::FromString(TEXT("P56 표시 유닛"));
			Unit->MaxTotalHP = 10;
			Unit->Speed = Speed;
			Unit->InitialTargetPartId = TEXT("core");
			FPartDefinition& Part = Unit->Parts.AddDefaulted_GetRef();
			Part.PartId = TEXT("core");
			Part.MaxHP = 10;
			Part.bCorePart = true;
			Part.VisualPartIds = {TEXT("core")};
			Unit->DeathConditions.AddDefaulted_GetRef().Type = EDeathConditionType::TotalHPDepleted;
			UPaperFlipbook* Flipbook = NewObject<UPaperFlipbook>();
			{
				FScopedFlipbookMutator Mutator(Flipbook);
				Mutator.FramesPerSecond = 10.0f;
				Mutator.KeyFrames.AddDefaulted_GetRef().FrameRun = 1;
			}
			UUnitVisualDefinition* Visual = NewObject<UUnitVisualDefinition>();
			Visual->UnitDefinition = Unit;
			FVisualPartDefinition& VisualPart = Visual->Parts.AddDefaulted_GetRef();
			VisualPart.VisualPartId = TEXT("core");
			VisualPart.GameplayPartId = TEXT("core");
			VisualPart.bGameplayPartFocus = true;
			VisualPart.NormalFlipbook = VisualPart.DisabledFlipbook = VisualPart.DamagedFlipbook = Flipbook;
			VisualPart.ActionFlipbook = VisualPart.HitFlipbook = VisualPart.DeathFlipbook = Flipbook;
			return Visual;
		};
		UUnitVisualDefinition* AllyVisual = MakeViewUnit(100.0f);
		UUnitVisualDefinition* EnemyVisual = MakeViewUnit(0.0f);
		FBattleParticipantInput ViewAlly;
		ViewAlly.Definition = AllyVisual->UnitDefinition;
		ViewAlly.PartyEquipmentState = Party;
		ViewAlly.CharacterId = FGuid::NewGuid();
		Party->RegisterCharacter(ViewAlly.CharacterId, ViewAlly.Definition);
		FBattleParticipantInput ViewEnemy;
		ViewEnemy.Definition = EnemyVisual->UnitDefinition;
		UBattleRuntime* ViewRuntime = NewObject<UBattleRuntime>();
		FGuid ViewActor;
		int32 ViewRound = 0;
		if (!TestTrue(TEXT("표시 1:2 전투와 아군 차례 시작"), ViewRuntime->StartBattle({ViewAlly}, {ViewEnemy, ViewEnemy}, 85)
			&& ViewRuntime->BeginCurrentActivation(ViewActor, ViewRound) && ViewRuntime->GetAllies()[0].UnitInstanceId == ViewActor)) return false;
		TArray<FGuid> ViewEnemies;
		ViewRuntime->GetUnitInstanceIds(EBattleSide::Enemy, ViewEnemies);
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		const auto AddAnchor = [World](const EBattleSide Side, const int32 Index, const FVector& Location)
		{
			ABattleSlotAnchor* Anchor = World->SpawnActor<ABattleSlotAnchor>();
			Anchor->SlotId.Side = Side;
			Anchor->SlotId.Index = Index;
			Anchor->SetActorLocation(Location);
		};
		AddAnchor(EBattleSide::Ally, 0, FVector(-40.0, 190.0, 0.0));
		AddAnchor(EBattleSide::Enemy, 0, FVector(-315.0, -190.0, 0.0));
		AddAnchor(EBattleSide::Enemy, 1, FVector(15.0, -190.0, 0.0));
		TArray<FBattleUnitViewSpawnRequest> Requests;
		for (const FGuid& Id : {ViewActor, ViewEnemies[0], ViewEnemies[1]})
		{
			FBattleUnitViewSpawnRequest& Request = Requests.AddDefaulted_GetRef();
			Request.UnitInstanceId = Id;
			Request.VisualDefinition = Id == ViewActor ? AllyVisual : EnemyVisual;
			Request.ViewActorClass = ABattleUnitViewActor::StaticClass();
		}
		UBattlePresentation* Presentation = NewObject<UBattlePresentation>();
		FBattlePresentationInitResult InitResult;
		ABattleCameraActor* Camera = World->SpawnActor<ABattleCameraActor>();
		Camera->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Perspective);
		Camera->GetCameraComponent()->SetFieldOfView(50.0f);
		// TASK-86: AttachCamera는 Encounter 하나만 받는다. 수동 지정 Encounter를 만들어 쓴다.
		UBattleEncounterDefinition* ViewEncounter = NewObject<UBattleEncounterDefinition>();
		ViewEncounter->StageMap = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Engine/Transient.TransientWorld")));
		ViewEncounter->SlotLayout = NewObject<UBattleSlotLayoutDefinition>();
		ViewEncounter->UnitLayout = NewObject<UBattleUnitLayoutDefinition>();
		for (int32 EnemyIndex = 0; EnemyIndex < 2; ++EnemyIndex)
		{
			FBattleSlotPosition& Slot = ViewEncounter->SlotLayout->Slots.AddDefaulted_GetRef();
			Slot.SlotId.Side = EBattleSide::Enemy;
			Slot.SlotId.Index = EnemyIndex;
			Slot.Position = FVector(EnemyIndex * 100.0, -200.0, 0.0);
			FBattleUnitPlacement& Unit = ViewEncounter->UnitLayout->Units.AddDefaulted_GetRef();
			Unit.SlotId = Slot.SlotId;
			Unit.RelativeTransform = FTransform::Identity;
		}
		ViewEncounter->EnemyVisuals = {EnemyVisual, EnemyVisual};
		ViewEncounter->OverallCamera.Location = FVector(-800.0, 600.0, 180.0);
		ViewEncounter->OverallCamera.Rotation = FRotator(-8.0, -90.0, 0.0);
		ViewEncounter->OverallCamera.Projection = ECameraProjectionMode::Perspective;
		ViewEncounter->OverallCamera.FOV = 50.0f;
		ViewEncounter->OverallCamera.OrthoWidth = 1200.0f;
		for (int32 EnemyIndex = 0; EnemyIndex < 2; ++EnemyIndex)
		{
			FBattleCameraState Focus = ViewEncounter->OverallCamera;
			Focus.Rotation.Yaw += (EnemyIndex + 1) * 10.0f;
			ViewEncounter->FocusCameras.Add(Focus);
		}
		if (TestTrue(TEXT("표시 Presentation·카메라 준비"), Presentation->Initialize(World, ViewRuntime, Requests, InitResult)
			&& Presentation->AttachCamera(Camera, ViewEncounter)))
		{
			UBattleTargetingController* ViewTargeting = NewObject<UBattleTargetingController>();
			ViewTargeting->Initialize(ViewRuntime);
			UBattleHUDWidget* ViewHUD = NewObject<UBattleHUDWidget>();
			ViewHUD->InputRuntime = ViewRuntime;
			ViewHUD->InputTargeting = ViewTargeting;
			ViewHUD->InputPresentation = Presentation;
			Presentation->SetDamageHUD(ViewHUD);
			FBattleHUDFrame ViewFrame;
			ViewFrame.CurrentUnitInstanceId = ViewActor;
			ViewFrame.RoundNumber = ViewRound;
			ViewFrame.Allies.AddDefaulted_GetRef().UnitInstanceId = ViewActor;
			for (const FGuid& Id : ViewEnemies)
			{
				FBattleHUDUnit& EnemyView = ViewFrame.Enemies.AddDefaulted_GetRef();
				EnemyView.UnitInstanceId = Id;
				EnemyView.HP = EnemyView.MaxHP = 10;
			}
			ViewFrame.Actions.Add(Frame.Actions[0]);
			ViewHUD->SetHUDFrame(ViewFrame);
			TestTrue(TEXT("표시 아군 차례"), Presentation->BeginTurnView(ViewActor) && ViewHUD->bTurnReady);

			// 적 2명: 적 선택 단계는 포커스 없음 → 적 클릭 시 포커스.
			ViewHUD->BeginTargeting(Skill.SkillId);
			TestTrue(TEXT("적 선택 단계는 포커스 없음"), ViewHUD->TargetingStage == EStage::EnemySelect && !Presentation->FocusedUnitId.IsValid());
			FBattleTargetSelection ViewHit;
			ViewHit.UnitInstanceId = ViewEnemies[1];
			ViewHit.PartId = TEXT("core");
			ViewHUD->HandleWorldSelection(ViewHit);
			TestTrue(TEXT("적 클릭 → 부위 선택·그 적 포커스"), ViewHUD->TargetingStage == EStage::PartSelect
				&& Presentation->FocusedUnitId == ViewEnemies[1]);
			// 취소 1: 부위 선택 → 적 선택은 포커스 유지.
			ViewHUD->CancelTargeting();
			TestTrue(TEXT("부위 선택 취소 → 적 선택·포커스 유지"), ViewHUD->TargetingStage == EStage::EnemySelect
				&& Presentation->FocusedUnitId == ViewEnemies[1]);
			// 취소 2: 행동 메뉴로 가면 해제.
			ViewHUD->CancelTargeting();
			TestTrue(TEXT("적 선택 취소 → 행동 메뉴·포커스 해제"), ViewHUD->TargetingStage == EStage::ActionMenu
				&& !Presentation->FocusedUnitId.IsValid());

			// 적 1명: 공격·스킬을 누르는 즉시 포커스, 취소하면 해제.
			TestTrue(TEXT("표시 적1 사망"), ViewRuntime->ChangeTotalHP(ViewEnemies[0], -10));
			ViewFrame.Enemies[0].bDead = true;
			ViewHUD->SetHUDFrame(ViewFrame);
			ViewHUD->BeginTargeting(Skill.SkillId);
			TestTrue(TEXT("적 1명이면 즉시 포커스"), ViewHUD->TargetingStage == EStage::PartSelect
				&& Presentation->FocusedUnitId == ViewEnemies[1]);
			ViewHUD->CancelTargeting();
			TestTrue(TEXT("단일 적 취소 → 행동 메뉴·포커스 해제"), ViewHUD->TargetingStage == EStage::ActionMenu
				&& !Presentation->FocusedUnitId.IsValid());
			ViewHUD->ShutdownWorldInput();
		}
		Presentation->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleHUDLayoutTest, "ProjectTAL.P85.HUDLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleHUDLayoutTest::RunTest(const FString& Parameters)
{
	using EStage = UBattleHUDWidget::ETargetingStage;
	using EKind = UBattleHUDWidget::EMenuButton;
	UUnitDefinition* Definition = NewObject<UUnitDefinition>();
	Definition->DisplayName = FText::FromString(TEXT("P85 유닛"));
	Definition->MaxTotalHP = 10;
	Definition->Speed = 100.0f;
	Definition->InitialTargetPartId = TEXT("core");
	Definition->MaxActionPoints = 4;
	Definition->InitialActionPoints = 2;
	FPartDefinition& Part = Definition->Parts.AddDefaulted_GetRef();
	Part.PartId = TEXT("core");
	Part.MaxHP = 10;
	Part.bCorePart = true;
	Definition->DeathConditions.AddDefaulted_GetRef().Type = EDeathConditionType::TotalHPDepleted;
	UUnitDefinition* EnemyDefinition = DuplicateObject(Definition, GetTransientPackage());
	EnemyDefinition->Speed = 0.0f;
	UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
	FBattleParticipantInput Ally;
	Ally.Definition = Definition;
	Ally.PartyEquipmentState = Party;
	Ally.CharacterId = FGuid::NewGuid();
	Party->RegisterCharacter(Ally.CharacterId, Definition);
	FBattleParticipantInput Enemy;
	Enemy.Definition = EnemyDefinition;
	UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
	FGuid ActorId;
	int32 RoundNumber = 0;
	if (!TestTrue(TEXT("1:2 전투와 아군 차례 시작"), Runtime->StartBattle({Ally}, {Enemy, Enemy}, 85)
		&& Runtime->BeginCurrentActivation(ActorId, RoundNumber)
		&& Runtime->GetAllies()[0].UnitInstanceId == ActorId)) return false;
	TArray<FGuid> EnemyIds;
	Runtime->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);
	UBattleTargetingController* Targeting = NewObject<UBattleTargetingController>();
	Targeting->Initialize(Runtime);
	UBattleHUDWidget* HUD = NewObject<UBattleHUDWidget>();
	HUD->InputRuntime = Runtime;
	HUD->InputTargeting = Targeting;
	const int32 StartAP = Runtime->GetAllies()[0].CurrentActionPoints;
	if (!TestTrue(TEXT("시작 AP ≥ 1 (비용 1 스킬 사용 가능)"), StartAP >= 1)) return false;

	FBattleHUDFrame Frame;
	Frame.CurrentUnitInstanceId = ActorId;
	Frame.RoundNumber = RoundNumber;
	FBattleHUDUnit& AllyView = Frame.Allies.AddDefaulted_GetRef();
	AllyView.UnitInstanceId = ActorId;
	AllyView.Name = FText::FromString(TEXT("P85 아군"));
	AllyView.HP = 7;
	AllyView.MaxHP = 10;
	AllyView.bShowAP = true;
	AllyView.AP = 3;
	AllyView.MaxAP = 4;
	for (const FGuid& Id : EnemyIds)
	{
		FBattleHUDUnit& EnemyView = Frame.Enemies.AddDefaulted_GetRef();
		EnemyView.UnitInstanceId = Id;
		EnemyView.Name = FText::FromString(TEXT("P85 적"));
		EnemyView.HP = EnemyView.MaxHP = 10;
	}
	FBattleHUDOrderEntry& Order = Frame.Order.AddDefaulted_GetRef();
	Order.UnitInstanceId = ActorId;
	Order.Name = FText::FromString(TEXT("P85 순서표시"));
	const auto AddAction = [&Frame](const EBattleActionType Type, const TCHAR* Id, const TCHAR* Name, const TCHAR* Description,
		const int32 Cost, const bool bAvailable, const TCHAR* Reason) -> FBattleHUDAction&
	{
		FBattleHUDAction& Action = Frame.Actions.AddDefaulted_GetRef();
		Action.Type = Type;
		Action.SkillId = Id ? FName(Id) : NAME_None;
		Action.Name = FText::FromString(Name);
		Action.Description = FText::FromString(Description);
		Action.APCost = Cost;
		Action.bAvailable = bAvailable;
		Action.Reason = FText::FromString(Reason);
		return Action;
	};
	AddAction(EBattleActionType::BasicAttack, TEXT("p85_attack"), TEXT("기본 공격"), TEXT(""), 0, true, TEXT(""));
	AddAction(EBattleActionType::Skill, TEXT("p85_skill"), TEXT("베기"), TEXT("부위 하나를 벤다."), 1, true, TEXT(""));
	AddAction(EBattleActionType::Skill, TEXT("p85_costly"), TEXT("큰 베기"), TEXT("부위 하나를 크게 벤다."), StartAP + 1, false, TEXT("AP 부족"));
	AddAction(EBattleActionType::Skill, TEXT("p85_nodesc"), TEXT("설명 없음"), TEXT(""), StartAP + 1, false, TEXT("AP 부족"));
	AddAction(EBattleActionType::Guard, nullptr, TEXT("방어"), TEXT("방어 설명"), 1, true, TEXT(""));
	AddAction(EBattleActionType::Wait, nullptr, TEXT("대기"), TEXT("대기 설명"), 0, true, TEXT(""));
	AddAction(EBattleActionType::EndActivation, nullptr, TEXT("차례 종료"), TEXT("종료 설명"), 0, true, TEXT(""));
	HUD->SetHUDFrame(Frame);

	// 왼쪽: 현재 아군 이름·HP·AP / 오른쪽: 비선택 시 '—' / 행동 순서는 어디에도 없음
	const FString AllyInfo = HUD->BuildAllyInfo();
	TestTrue(TEXT("왼쪽 칸 아군 이름·HP·행동력"), AllyInfo.Contains(TEXT("P85 아군")) && AllyInfo.Contains(TEXT("HP 7/10"))
		&& AllyInfo.Contains(TEXT("행동력 3/4")));
	TestEqual(TEXT("오른쪽 칸 비선택 시 —"), HUD->BuildTargetInfo(), FString(TEXT("—")));
	TArray<UBattleHUDWidget::FMenuButton> Buttons = HUD->BuildMenuButtons();
	bool bOrderShown = AllyInfo.Contains(TEXT("순서표시")) || HUD->BuildGuide().Contains(TEXT("순서표시"));
	for (const auto& Button : Buttons) bOrderShown |= Button.Label.Contains(TEXT("순서표시"));
	TestFalse(TEXT("행동 순서 표시 없음"), bOrderShown);

	// 가운데: 버튼 5개 순서와 연결
	const TArray<FString> Labels = {TEXT("공격"), TEXT("스킬"), TEXT("방어"), TEXT("대기"), TEXT("차례 종료")};
	if (!TestEqual(TEXT("기본 메뉴 버튼 5개"), Buttons.Num(), 5)) return false;
	for (int32 Index = 0; Index < Labels.Num(); ++Index)
	{
		TestEqual(FString::Printf(TEXT("버튼 %d 이름"), Index), Buttons[Index].Label, Labels[Index]);
		TestTrue(FString::Printf(TEXT("버튼 %d 활성"), Index), Buttons[Index].bEnabled);
	}
	TestTrue(TEXT("공격 = 첫 기본공격"), Buttons[0].Kind == EKind::Attack && Buttons[0].SkillId == TEXT("p85_attack"));
	TestTrue(TEXT("방어·대기·차례 종료 연결"), Buttons[2].Type == EBattleActionType::Guard
		&& Buttons[3].Type == EBattleActionType::Wait && Buttons[4].Type == EBattleActionType::EndActivation
		&& Buttons[4].Kind == EKind::BasicAction);
	TestEqual(TEXT("차례 종료 툴팁 = 설명"), Buttons[4].ToolTip.ToString(), FString(TEXT("종료 설명")));

	// AP 갱신
	Frame.Allies[0].AP = 2;
	HUD->SetHUDFrame(Frame);
	TestTrue(TEXT("AP 감소가 왼쪽 칸에 반영"), HUD->BuildAllyInfo().Contains(TEXT("행동력 2/4")));

	// 사유 문구: 표시, 대상 지정 시작 시 비움
	HUD->SetFeedback(FText::FromString(TEXT("AP 부족")));
	TestEqual(TEXT("사유 문구 표시"), HUD->DisplayedFeedback.ToString(), FString(TEXT("AP 부족")));
	HUD->PressMenuButton(Buttons[0]);
	TestTrue(TEXT("공격 → 적 선택 단계"), HUD->TargetingStage == EStage::EnemySelect && HUD->SelectedAttackId == TEXT("p85_attack"));
	TestTrue(TEXT("대상 지정 시작 시 사유 문구 비움"), HUD->DisplayedFeedback.IsEmpty());
	HUD->CancelTargeting();
	TestTrue(TEXT("기본 공격 취소 → 기본 메뉴"), HUD->TargetingStage == EStage::ActionMenu && !HUD->bSkillMenu);

	// 스킬 목록: 회색·툴팁·뒤로
	HUD->PressMenuButton(HUD->BuildMenuButtons()[1]);
	TestTrue(TEXT("스킬 → 스킬 목록"), HUD->bSkillMenu);
	Buttons = HUD->BuildMenuButtons();
	if (!TestEqual(TEXT("스킬 3개 + 뒤로"), Buttons.Num(), 4)) return false;
	TestTrue(TEXT("목록은 스킬만(기본공격·방어 제외)"), Buttons[0].SkillId == TEXT("p85_skill") && Buttons[1].SkillId == TEXT("p85_costly")
		&& Buttons[2].SkillId == TEXT("p85_nodesc") && Buttons[3].Kind == EKind::Back);
	TestTrue(TEXT("AP 충분 + 비용 1 스킬 활성"), Buttons[0].bEnabled);
	TestEqual(TEXT("사용 가능 스킬 툴팁 = 설명"), Buttons[0].ToolTip.ToString(), FString(TEXT("부위 하나를 벤다.")));
	TestFalse(TEXT("AP 부족 스킬 회색"), Buttons[1].bEnabled);
	TestEqual(TEXT("불가 스킬 툴팁 = 설명 + 사유"), Buttons[1].ToolTip.ToString(), FString(TEXT("부위 하나를 크게 벤다.\nAP 부족")));
	TestEqual(TEXT("설명이 비면 사유만"), Buttons[2].ToolTip.ToString(), FString(TEXT("AP 부족")));
	HUD->PressMenuButton(Buttons[1]);
	TestTrue(TEXT("회색 스킬은 대상 지정 안 함"), HUD->TargetingStage == EStage::ActionMenu && HUD->SelectedAttackId != TEXT("p85_costly"));
	HUD->PressMenuButton(Buttons[0]);
	TestTrue(TEXT("스킬 → 적 선택"), HUD->TargetingStage == EStage::EnemySelect && HUD->SelectedAttackId == TEXT("p85_skill"));
	HUD->CancelTargeting();
	TestTrue(TEXT("스킬 적 선택 취소 → 스킬 목록, 직전 스킬 표시"), HUD->TargetingStage == EStage::ActionMenu && HUD->bSkillMenu
		&& HUD->BuildMenuButtons()[0].Label.Contains(TEXT("(선택됨)")));
	HUD->PressMenuButton(HUD->BuildMenuButtons().Last());
	TestTrue(TEXT("뒤로 → 기본 메뉴"), !HUD->bSkillMenu && HUD->BuildMenuButtons().Num() == 5);

	// 차례가 바뀌면 기본 메뉴·사유 문구 초기화
	HUD->PressMenuButton(HUD->BuildMenuButtons()[1]);
	HUD->SetFeedback(FText::FromString(TEXT("실행할 수 없음")));
	Frame.CurrentUnitInstanceId = FGuid::NewGuid();
	HUD->SetHUDFrame(Frame);
	TestTrue(TEXT("차례 변경 시 기본 메뉴·사유 문구 비움"), !HUD->bSkillMenu && HUD->DisplayedFeedback.IsEmpty());

	// 사유 문구 A안: 성공은 빈 문구, 실패는 사유만. BP 순서(SetHUDFrame 다음 SetFeedback(성공))를 재현해도 노란 줄이 빈다.
	FActionCommitResult ActionOk;
	ActionOk.bActivationEnded = true;
	FActionCommitResult ActionFail;
	ActionFail.Failure = EBattleActionFailure::InsufficientActionPoints;
	FSkillExecutionResult SkillOk;
	SkillOk.bEffectsCalculated = true;
	SkillOk.DirectResults.AddDefaulted();
	FSkillExecutionResult SkillFail;
	SkillFail.Failure = ESkillExecutionFailure::Protected;
	TestTrue(TEXT("행동 성공 → 빈 문구"), UBattleHUDLibrary::BuildActionFeedback(ActionOk).IsEmpty());
	TestEqual(TEXT("행동 실패 → 사유만"), UBattleHUDLibrary::BuildActionFeedback(ActionFail).ToString(), FString(TEXT("AP 부족")));
	TestTrue(TEXT("스킬 성공 → 빈 문구"), UBattleHUDLibrary::BuildSkillFeedback(SkillOk).IsEmpty());
	TestEqual(TEXT("스킬 실패 → 사유만"), UBattleHUDLibrary::BuildSkillFeedback(SkillFail).ToString(), FString(TEXT("보호됨")));
	HUD->SetFeedback(FText::FromString(TEXT("AP 부족")));
	Frame.CurrentUnitInstanceId = FGuid::NewGuid();
	HUD->SetHUDFrame(Frame);
	HUD->SetFeedback(UBattleHUDLibrary::BuildActionFeedback(ActionOk));
	TestTrue(TEXT("BP 순서: 차례 넘긴 뒤 성공 문구를 써도 노란 줄이 빔"), HUD->DisplayedFeedback.IsEmpty());
	TestEqual(TEXT("현재 아군이 아니면 왼쪽 칸 —"), HUD->BuildAllyInfo(), FString(TEXT("—")));
	TestFalse(TEXT("아군 차례가 아니면 공격 비활성"), HUD->BuildMenuButtons()[0].bEnabled);
	HUD->ShutdownWorldInput();

	// 실제 크기(1280×720)로 배치: 하단 막대 칸은 디버그 요약을 켜든 끄든 아래쪽 25%에만 있다.
	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
	{
		AddError(TEXT("Slate 렌더러가 없어 배치 검사를 실행할 수 없음"));
		return false;
	}
	const TFunction<bool(const TSharedRef<SWidget>&, const FGeometry&, const SWidget*, FGeometry&)> FindGeometry =
		[&FindGeometry](const TSharedRef<SWidget>& Widget, const FGeometry& Geometry, const SWidget* Target, FGeometry& Out)
	{
		if (&Widget.Get() == Target)
		{
			Out = Geometry;
			return true;
		}
		FArrangedChildren Children(EVisibility::All);
		Widget->ArrangeChildren(Geometry, Children);
		for (int32 Index = 0; Index < Children.Num(); ++Index)
		{
			if (FindGeometry(Children[Index].Widget, Children[Index].Geometry, Target, Out)) return true;
		}
		return false;
	};
	const FVector2D Screen(1280.0, 720.0);
	for (const bool bDebug : {false, true})
	{
		UBattleHUDWidget* LayoutHUD = NewObject<UBattleHUDWidget>();
		LayoutHUD->bShowDebugSummary = bDebug;
		const TSharedRef<SWidget> Root = LayoutHUD->BuildLayout(SNew(SBox).HeightOverride(2000.0f));
		Root->SlatePrepass(1.0f);
		FGeometry Bar;
		const TCHAR* Label = bDebug ? TEXT("디버그 요약 켬") : TEXT("디버그 요약 끔");
		if (!TestTrue(FString::Printf(TEXT("%s: 하단 막대 배치됨"), Label),
			FindGeometry(Root, FGeometry::MakeRoot(Screen, FSlateLayoutTransform()), LayoutHUD->BottomBar.Get(), Bar))) continue;
		const float Fraction = UBattleHUDWidget::GetBottomBarHeightFraction();
		TestEqual(FString::Printf(TEXT("%s: 막대 높이 25%%"), Label), float(Bar.GetAbsoluteSize().Y), float(Screen.Y) * Fraction, 1.0f);
		TestEqual(FString::Printf(TEXT("%s: 막대 위쪽 = 화면 75%% 지점"), Label), float(Bar.GetAbsolutePosition().Y), float(Screen.Y) * (1.0f - Fraction), 1.0f);
		TestEqual(FString::Printf(TEXT("%s: 막대 폭 = 화면 폭"), Label), float(Bar.GetAbsoluteSize().X), float(Screen.X), 1.0f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleAnnounceLifetimeTest, "ProjectTAL.P83.BattleAnnounce.Lifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleAnnounceLifetimeTest::RunTest(const FString& Parameters)
{
	UBattleHUDWidget* HUD = NewObject<UBattleHUDWidget>();
	// Rebuild 없이 수명 상태만 검증한다(Slate 포인터는 선택적).
	TestEqual(TEXT("초기 수명 0"), HUD->GetAnnounceLifetime(), 0.0f);

	HUD->ShowAnnounce(FText::FromString(TEXT("TEST1")), 1.0f);
	TestEqual(TEXT("ShowAnnounce로 수명 설정"), HUD->GetAnnounceLifetime(), 1.0f);

	// 두 번째 호출이 수명을 덮어쓴다.
	HUD->ShowAnnounce(FText::FromString(TEXT("TEST2")), 3.0f);
	TestEqual(TEXT("두 번째 호출이 수명을 덮어씀"), HUD->GetAnnounceLifetime(), 3.0f);

	// Seconds<0이면 AnnounceSeconds를 쓴다.
	HUD->AnnounceSeconds = 2.5f;
	HUD->ShowAnnounce(FText::FromString(TEXT("TEST3")), -1.0f);
	TestEqual(TEXT("음수 Seconds는 기본값(AnnounceSeconds) 사용"), HUD->GetAnnounceLifetime(), 2.5f);

	// 수명 하한(0.01) 적용.
	HUD->ShowAnnounce(FText::FromString(TEXT("TEST4")), 0.0f);
	TestEqual(TEXT("0초 호출은 0.01초로 보정"), HUD->GetAnnounceLifetime(), 0.01f);

	HUD->ClearAnnounce();
	TestEqual(TEXT("ClearAnnounce로 수명 0"), HUD->GetAnnounceLifetime(), 0.0f);
	return true;
}
#endif

#if WITH_EDITOR || !UE_BUILD_SHIPPING
// 월드의 뷰포트에 올라간 모든 BattleHUDWidget에 어나운스를 보낸다. 디버그 전용 콘솔 명령.
// 사용법: TAL.BattleAnnounce "message" [seconds]
static FAutoConsoleCommandWithWorldAndArgs GTalBattleAnnounceCommand(
	TEXT("TAL.BattleAnnounce"),
	TEXT("Shows a battle announce text on all active BattleHUDWidgets. Usage: TAL.BattleAnnounce \"message\" [seconds]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(
		[](const TArray<FString>& Args, UWorld* World)
		{
			if (!World || Args.Num() == 0) return;
			const FString Message = Args[0];
			float Seconds = -1.0f;
			if (Args.Num() >= 2) LexFromString(Seconds, *Args[1]);
			int32 Hits = 0;
			for (TObjectIterator<UBattleHUDWidget> It; It; ++It)
			{
				UBattleHUDWidget* Widget = *It;
				if (!IsValid(Widget) || Widget->GetWorld() != World || !Widget->IsInViewport()) continue;
				Widget->ShowAnnounce(FText::FromString(Message), Seconds);
				++Hits;
			}
			UE_LOG(LogProject_TAL, Log, TEXT("TAL.BattleAnnounce: %d widget(s) 적용 '%s' (seconds=%.3f)"),
				Hits, *Message, Seconds);
		}
	)
);
#endif
