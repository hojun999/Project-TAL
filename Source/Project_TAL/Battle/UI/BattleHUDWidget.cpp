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
#include "Widgets/SCanvas.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "SBattleBodyDiagram.h"
#include "BattleHUDLibrary.h"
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
#include "Algo/Count.h"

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
	// A◀·D▶: 적 선택 단계이고 입력 가능할 때만 보인다. 확정 키(F)가 버튼 재클릭으로 먹히지 않도록 포커스를 받지 않는다.
	static const FTextBlockStyle DirectionTextStyle = FTextBlockStyle(FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
		.SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 20));
	const TWeakObjectPtr<UBattleHUDWidget> WeakThis(this);
	const auto MakeDirectionButton = [&WeakThis](const TCHAR* Label, const EPartMoveDirection Direction) -> TSharedRef<SWidget>
	{
		return SNew(SButton).TextStyle(&DirectionTextStyle).IsFocusable(false).Text(FText::FromString(Label))
			.ContentPadding(FMargin(12.0f, 8.0f))
			.Visibility_Lambda([WeakThis]()
			{
				const UBattleHUDWidget* Widget = WeakThis.Get();
				return Widget && Widget->ShouldShowDirectionButtons() ? EVisibility::Visible : EVisibility::Collapsed;
			})
			.OnClicked_Lambda([WeakThis, Direction]()
			{
				if (UBattleHUDWidget* Widget = WeakThis.Get()) Widget->HandleDirection(Direction);
				return FReply::Handled();
			});
	};
	LeftDirectionButton = MakeDirectionButton(TEXT("A◀"), EPartMoveDirection::Left);
	RightDirectionButton = MakeDirectionButton(TEXT("D▶"), EPartMoveDirection::Right);
	SAssignNew(BodyDiagram, SBattleBodyDiagram);
	// 2명 이상 피격 행(TASK-82). 아군 도식은 RebuildHitRow가 채운다.
	SAssignNew(HitDiagramRow, SHorizontalBox)
		.Visibility_Lambda([WeakThis]()
		{
			const UBattleHUDWidget* Widget = WeakThis.Get();
			return Widget && Widget->IsPartyHitView() ? EVisibility::Visible : EVisibility::Collapsed;
		});
	RebuildHitRow();
	// 부위 툴팁: 보이는 도식에서 호버한 부위를 매 프레임 다시 읽어 열린 채로 갱신한다. 크기·글꼴·위치는 임시값.
	const auto ReadToolTip = [WeakThis](FText* OutPerson, FText* OutName, FText* OutHP, float* OutFraction, FLinearColor* OutColor)
	{
		const UBattleHUDWidget* Widget = WeakThis.Get();
		return Widget && Widget->ReadHoveredPart(OutPerson, OutName, OutHP, OutFraction, OutColor);
	};
	const TSharedRef<SWidget> PartToolTip = SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.6f)).Padding(8.0f)
		.Visibility_Lambda([ReadToolTip]() { return ReadToolTip(nullptr, nullptr, nullptr, nullptr, nullptr) ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Font(LineFont).ShadowOffset(FVector2D(1.0, 1.0))
				.Text_Lambda([ReadToolTip]() { FText Person; ReadToolTip(&Person, nullptr, nullptr, nullptr, nullptr); return Person; })
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 18)).ShadowOffset(FVector2D(1.0, 1.0))
				.Text_Lambda([ReadToolTip]() { FText Name; ReadToolTip(nullptr, &Name, nullptr, nullptr, nullptr); return Name; })
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Font(LineFont).ShadowOffset(FVector2D(1.0, 1.0))
				.Text_Lambda([ReadToolTip]() { FText HP; ReadToolTip(nullptr, nullptr, &HP, nullptr, nullptr); return HP; })
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
			[
				SNew(SBox).WidthOverride(160.0f).HeightOverride(12.0f)
				[
					SNew(SProgressBar)
					.Percent_Lambda([ReadToolTip]() { float Fraction = 0.0f; ReadToolTip(nullptr, nullptr, nullptr, &Fraction, nullptr); return TOptional<float>(Fraction); })
					.FillColorAndOpacity_Lambda([ReadToolTip]() { FLinearColor Color = FLinearColor::Black; ReadToolTip(nullptr, nullptr, nullptr, nullptr, &Color); return FSlateColor(Color); })
				]
			]
		];
	// 집중 꽃 스택 툴팁: 호버한 배지 오른쪽 8px. 글꼴·바탕·여백은 임시값.
	const auto ReadHoveredBadge = [WeakThis]() -> const FPartEffectBadge*
	{
		const UBattleHUDWidget* Widget = WeakThis.Get();
		return Widget && Widget->PartEffectBadges.IsValidIndex(Widget->HoveredBadgeIndex)
			? &Widget->PartEffectBadges[Widget->HoveredBadgeIndex] : nullptr;
	};
	SAssignNew(PartEffectToolTip, SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.8f)).Padding(8.0f)
		.Visibility_Lambda([ReadHoveredBadge]() { return ReadHoveredBadge() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
		[
			SNew(STextBlock).Font(LineFont)
			.Text_Lambda([ReadHoveredBadge]() { const FPartEffectBadge* Badge = ReadHoveredBadge(); return Badge ? Badge->Effect.ToolTip : FText::GetEmpty(); })
		];
	const TWeakPtr<SBorder> WeakBadgeToolTip = PartEffectToolTip;
	RefreshDisplay();
	const float BarHeight = GetBottomBarHeightFraction();
	// 위 칸은 항상 빈 자리로 둔다. 접으면(Collapsed) 하단 막대가 화면 전체를 차지한다.
	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.0f - BarHeight)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().FillHeight(1.0f)[SNew(SSpacer).Visibility(EVisibility::HitTestInvisible)]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 0.0f, 0.0f, 8.0f)
					[
						AnnounceText.ToSharedRef()
					]
				]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(16.0f, 0.0f)[LeftDirectionButton.ToSharedRef()]
				// 부위 툴팁: 하단 막대 바로 위 왼쪽.
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(16.0f, 0.0f, 0.0f, 8.0f)[PartToolTip]
				+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(16.0f, 0.0f)[RightDirectionButton.ToSharedRef()]
			]
			+ SVerticalBox::Slot().FillHeight(BarHeight)
			[
				SAssignNew(BottomBar, SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.6f)).Padding(12.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(0.28f).Padding(4.0f)
					[
						SNew(SOverlay)
						+ SOverlay::Slot()
						[
							// 6부위 도식(TASK-57) + 아군 정보. 도식 108×144는 임시값(막대 안쪽 높이 148에 맞춤). 2명 이상 피격이면 숨긴다.
							SNew(SHorizontalBox)
							.Visibility_Lambda([WeakThis]()
							{
								const UBattleHUDWidget* Widget = WeakThis.Get();
								return Widget && Widget->IsPartyHitView() ? EVisibility::Collapsed : EVisibility::Visible;
							})
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
							[
								SNew(SBox).WidthOverride(108.0f).HeightOverride(144.0f)[BodyDiagram.ToSharedRef()]
							]
							+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Top).Padding(8.0f, 0.0f, 0.0f, 0.0f)[AllyInfoText.ToSharedRef()]
						]
						// 2명 이상 피격: 작은 도식을 왼쪽→오른쪽으로 나란히.
						+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top)[HitDiagramRow.ToSharedRef()]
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
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0.0f, 24.0f)[PartInfoText.ToSharedRef()]
		// 맨 위 층: 스택 배지 툴팁. 클릭을 막지 않는다.
		+ SOverlay::Slot()
		[
			SNew(SCanvas).Visibility(EVisibility::HitTestInvisible)
			+ SCanvas::Slot()
			.Position_Lambda([ReadHoveredBadge]()
			{
				const FPartEffectBadge* Badge = ReadHoveredBadge();
				return Badge ? FVector2D(Badge->Rect.Right + 8.0, Badge->Rect.Top) : FVector2D::ZeroVector;
			})
			.Size_Lambda([WeakBadgeToolTip]()
			{
				const TSharedPtr<SBorder> ToolTip = WeakBadgeToolTip.Pin();
				return ToolTip ? ToolTip->GetDesiredSize() : FVector2D::ZeroVector;
			})
			[
				PartEffectToolTip.ToSharedRef()
			]
		];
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
	BodyDiagram.Reset();
	HitDiagramRow.Reset();
	HitDiagrams.Reset();
	LeftDirectionButton.Reset();
	RightDirectionButton.Reset();
	PartEffectToolTip.Reset();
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
	// 설명 + (불가면) 사유 + (있으면) 꽃 문구를 줄바꿈으로 잇는다. 빈 값은 건너뛴다.
	FString Text;
	for (const FString& Line : {Action.Description.ToString(), Action.bAvailable ? FString() : Action.Reason.ToString(), Action.BloomText.ToString()})
	{
		if (Line.IsEmpty()) continue;
		if (!Text.IsEmpty()) Text += TEXT("\n");
		Text += Line;
	}
	return FText::FromString(Text);
}

TArray<UBattleHUDWidget::FMenuButton> UBattleHUDWidget::BuildMenuButtons() const
{
	TArray<FMenuButton> Buttons;
	// 카메라 도착 전·피격 중에는 행동 줄을 숨긴다.
	if (!bTurnReady || IsHitView()) return Buttons;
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
	if (!Button.bEnabled || !bTurnReady || IsHitView()) return;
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
	// 피격 중에는 이름만 보인다(HP·행동력 없음).
	if (IsHitView()) return InputRuntime ? UBattleHUDLibrary::BuildHUDUnit(InputRuntime, HitAllyIds[0]).Name.ToString() : FString(TEXT("—"));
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
	return IsHitView() ? FString(TEXT("피격 중"))
		: !bTurnReady ? FString(TEXT("행동 재생 중"))
		: TargetingStage == ETargetingStage::EnemySelect ? FString::Printf(TEXT("%s: 적 클릭·WASD·◀▶로 고르고 F 또는 다시 클릭해 확정 / 우클릭·Esc 취소"), *AttackName)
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
	// 적 선택 단계는 후보 적을 보여 준다.
	if (TargetingStage == ETargetingStage::EnemySelect)
	{
		const FBattleHUDUnit* Candidate = DisplayedFrame.Enemies.FindByPredicate([this](const FBattleHUDUnit& Unit)
		{
			return CandidateEnemyId.IsValid() && Unit.UnitInstanceId == CandidateEnemyId;
		});
		return Candidate ? FString::Printf(TEXT("%s  HP %d/%d"), *Candidate->Name.ToString(), Candidate->HP, Candidate->MaxHP)
			: FString(TEXT("—"));
	}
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
		CandidateEnemyId.Invalidate();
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
	CandidateEnemyId.Invalidate();
	DiagramUnitId.Invalidate();
	HitAllyIds.Reset();
	RebuildHitRow();
	PartEffectBadges.Reset();
	HoveredBadgeIndex = INDEX_NONE;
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
	if (!Player) return TopLayer;
	// 머리 위 아래 방향 화살표: 적 선택 후보 적, 현재 차례 아군. 둘 다 같은 DrawMarkerArrow(같은 크기·색)로 그린다.
	// 글자 '▼'는 기본 글꼴에 없을 수 있어 쓰지 않는다. 매 프레임 다시 투영하므로 카메라가 움직여도 유닛을 따라간다.
	for (const FGuid& ArrowUnit : GetMarkerArrowUnitIds())
	{
		DrawMarkerArrow(AllottedGeometry, OutDrawElements, TopLayer, InWidgetStyle, ArrowUnit);
	}
	// 집중 꽃 스택 배지: Tick에서 정한 사각형에 바탕 상자 + 스택 숫자. 크기·색·글꼴은 임시값.
	if (!PartEffectBadges.IsEmpty() && FSlateApplication::IsInitialized())
	{
		const FSlateFontInfo BadgeFont = FCoreStyle::GetDefaultFontStyle("Bold", 18);
		const auto BadgeMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const float Alpha = InWidgetStyle.GetColorAndOpacityTint().A;
		for (const FPartEffectBadge& Badge : PartEffectBadges)
		{
			const FVector2D BoxSize = Badge.Rect.GetSize();
			FSlateDrawElement::MakeBox(OutDrawElements, TopLayer + 1,
				AllottedGeometry.ToPaintGeometry(BoxSize, FSlateLayoutTransform(FVector2D(Badge.Rect.GetTopLeft()))),
				FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, 0.6f * Alpha));
			const FString Number = FString::FromInt(Badge.Effect.Stack);
			const FVector2D TextSize = BadgeMeasure->Measure(Number, BadgeFont);
			FSlateDrawElement::MakeText(OutDrawElements, TopLayer + 2,
				AllottedGeometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(FVector2D(Badge.Rect.GetCenter()) - TextSize * 0.5)),
				Number, BadgeFont, ESlateDrawEffect::None, FLinearColor(1.0f, 1.0f, 1.0f, Alpha));
		}
	}
	if (DamageNumbers.IsEmpty() || !FSlateApplication::IsInitialized()) return TopLayer + 2;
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
	RefreshCandidate();
	// 아군 차례 입력이 열리면 피격 표시를 끝낸다. BP 호출 순서·BeginTurnView 성공 여부와 무관하게 매 Tick 확인한다.
	if (IsHitView() && bTurnReady && IsAllyActivation())
	{
		HitAllyIds.Reset();
		RebuildHitRow();
		RefreshControls();
	}
	RefreshDiagram();
	// 표시 인물·배치가 바뀌어도 마우스를 움직이지 않은 채 커서 아래 도식을 다시 읽는다.
	UpdateDiagramHover(FSlateApplication::IsInitialized() && FSlateApplication::Get().IsActive()
		? TOptional<FVector2D>(FSlateApplication::Get().GetCursorPos()) : TOptional<FVector2D>());
	// 마우스 호버에는 반응하지 않고, 부위 선택 단계의 현재 선택만 강조한다. 전체 공격이면 범위도 함께(깜빡임은 재질이 한다).
	if (InputPresentation && InputTargeting)
	{
		InputPresentation->HighlightTargetRange(TargetingStage == ETargetingStage::PartSelect
			? InputTargeting->GetSelection() : FBattleTargetSelection(), BuildRangePartIds());
	}
	TOptional<FVector2D> CursorLocal;
	if (FSlateApplication::IsInitialized() && CanUseWorldInput())
	{
		CursorLocal = MyGeometry.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos());
	}
	UpdatePartEffectBadges(MyGeometry, CursorLocal);
}

TArray<FName> UBattleHUDWidget::BuildRangePartIds() const
{
	TArray<FName> PartIds;
	if (TargetingStage != ETargetingStage::PartSelect || !InputTargeting || !InputRuntime) return PartIds;
	const FBattleHUDAction* Action = DisplayedFrame.Actions.FindByPredicate([this](const FBattleHUDAction& Item)
	{
		return Item.SkillId == SelectedAttackId && (Item.Type == EBattleActionType::BasicAttack || Item.Type == EBattleActionType::Skill);
	});
	const FBattleTargetSelection Selection = InputTargeting->GetSelection();
	const FBattleUnitRuntime* Target = InputRuntime->FindUnitRuntime(Selection.UnitInstanceId);
	if (Action && Action->TargetMode == ESkillTargetMode::All && Target)
	{
		UBattleRuntime::CollectTargetPartIds(*Target, Selection.PartId, ESkillTargetMode::All, PartIds);
	}
	return PartIds;
}

TArray<FBattleHUDPartEffect> UBattleHUDWidget::GetVisiblePartEffects() const
{
	if (TargetingStage == ETargetingStage::ActionMenu || !InputRuntime
		|| InputRuntime->GetBattlePhase() != EBattlePhase::InProgress) return {};
	FBattleRoundState Round;
	FGuid Current;
	InputRuntime->GetCurrentRoundView(Round, Current);
	const FBattleUnitRuntime* Actor = Round.bActivationInProgress && Current == SelectedAttackActor
		? InputRuntime->FindUnitRuntime(Current) : nullptr;
	return Actor ? UBattleHUDLibrary::BuildPartEffects(*Actor) : TArray<FBattleHUDPartEffect>();
}

void UBattleHUDWidget::UpdatePartEffectBadges(const FGeometry& Geometry, const TOptional<FVector2D> CursorLocal)
{
	TArray<TPair<FBattleHUDPartEffect, FVector2D>> PartTops;
	APlayerController* Player = GetOwningPlayer();
	for (const FBattleHUDPartEffect& Effect : GetVisiblePartEffects())
	{
		const ABattleUnitViewActor* View = InputPresentation ? InputPresentation->GetUnitView(Effect.UnitInstanceId) : nullptr;
		FVector Location;
		FVector2D Top;
		// 피해 숫자·화살표와 같은 투영. 투영 실패·View 없음이면 건너뛴다.
		if (!Player || !View || !View->GetGameplayPartDamageLocation(Effect.PartId, Location)
			|| !UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Player, Location, Top, true)) continue;
		PartTops.Emplace(Effect, Top);
	}
	ArrangePartEffectBadges(PartTops, Geometry.GetLocalSize(), CursorLocal);
}

void UBattleHUDWidget::ArrangePartEffectBadges(const TArray<TPair<FBattleHUDPartEffect, FVector2D>>& PartTops,
	const FVector2D& Size, const TOptional<FVector2D> CursorLocal)
{
	PartEffectBadges.Reset();
	const double WorldBottom = Size.Y * (1.0 - GetBottomBarHeightFraction());
	for (const TPair<FBattleHUDPartEffect, FVector2D>& Entry : PartTops)
	{
		const FVector2D& Top = Entry.Value;
		// 화면 밖이거나 하단 HUD 막대 영역이면 그리지 않는다.
		if (Top.X < 0.0 || Top.Y < 0.0 || Top.X > Size.X || Top.Y > WorldBottom) continue;
		const int32 SamePart = Algo::CountIf(PartEffectBadges, [&Entry](const FPartEffectBadge& Badge)
		{
			return Badge.Effect.UnitInstanceId == Entry.Key.UnitInstanceId && Badge.Effect.PartId == Entry.Key.PartId;
		});
		PartEffectBadges.Add({Entry.Key, GetBadgeRect(Top, SamePart)});
	}
	HoveredBadgeIndex = CursorLocal ? FindBadgeAt(*CursorLocal) : INDEX_NONE;
}

FSlateRect UBattleHUDWidget::GetBadgeRect(const FVector2D& PartTop, const int32 Index)
{
	// 임시값: 28×28, 부위 상단 위 6px, 같은 부위 다음 배지는 오른쪽 4px 간격.
	constexpr double BadgeSize = 28.0;
	const double Left = PartTop.X - BadgeSize * 0.5 + Index * (BadgeSize + 4.0);
	const double Bottom = PartTop.Y - 6.0;
	return FSlateRect(FVector2D(Left, Bottom - BadgeSize), FVector2D(Left + BadgeSize, Bottom));
}

int32 UBattleHUDWidget::FindBadgeAt(const FVector2D& LocalPosition) const
{
	return PartEffectBadges.IndexOfByPredicate([&LocalPosition](const FPartEffectBadge& Badge)
	{
		return Badge.Rect.ContainsPoint(LocalPosition);
	});
}

bool UBattleHUDWidget::IsAllyActivation(FGuid* OutCurrent) const
{
	if (!InputRuntime) return false;
	// 현재 차례 판정은 BuildHUDFrame과 같다(행동 진행 중일 때만 현재 유닛).
	FBattleRoundState Round;
	FGuid Current;
	InputRuntime->GetCurrentRoundView(Round, Current);
	const bool bAlly = Round.bActivationInProgress && Current.IsValid()
		&& InputRuntime->GetAllies().ContainsByPredicate([&Current](const FBattleUnitRuntime& Unit) { return Unit.UnitInstanceId == Current; });
	if (bAlly && OutCurrent) *OutCurrent = Current;
	return bAlly;
}

void UBattleHUDWidget::RefreshDiagram()
{
	if (!BodyDiagram || !InputRuntime) return;
	const TArray<FBattleUnitRuntime>& Allies = InputRuntime->GetAllies();
	const auto IsAlly = [&Allies](const FGuid& Id)
	{
		return Id.IsValid() && Allies.ContainsByPredicate([&Id](const FBattleUnitRuntime& Unit) { return Unit.UnitInstanceId == Id; });
	};
	FGuid Current;
	// 단일 피격이면 피격 아군을 아군 차례보다 먼저 보인다.
	if (IsHitView() && !IsPartyHitView()) DiagramUnitId = HitAllyIds[0];
	else if (IsAllyActivation(&Current)) DiagramUnitId = Current;
	else if (!IsAlly(DiagramUnitId)) DiagramUnitId = Allies.IsEmpty() ? FGuid() : Allies[0].UnitInstanceId;
	BodyDiagram->SetUnit(UBattleHUDLibrary::BuildHUDUnit(InputRuntime, DiagramUnitId));
	if (!IsPartyHitView()) return;
	for (int32 Index = 0; Index < HitDiagrams.Num() && Index < HitRowUnitIds.Num(); ++Index)
	{
		if (HitDiagrams[Index]) HitDiagrams[Index]->SetUnit(UBattleHUDLibrary::BuildHUDUnit(InputRuntime, HitRowUnitIds[Index]));
	}
}

void UBattleHUDWidget::BeginHitView(const FGuid AllyUnitInstanceId)
{
	HitAllyIds.Reset();
	if (AllyUnitInstanceId.IsValid()) HitAllyIds.Add(AllyUnitInstanceId);
	RebuildHitRow();
	RefreshControls();
}

void UBattleHUDWidget::AddHitAlly(const FGuid AllyUnitInstanceId)
{
	// 같은 아군이 여러 번 맞아도 행을 다시 만들지 않는다(호버 유지).
	if (!AllyUnitInstanceId.IsValid() || HitAllyIds.Contains(AllyUnitInstanceId)) return;
	HitAllyIds.Add(AllyUnitInstanceId);
	RebuildHitRow();
	RefreshControls();
}

void UBattleHUDWidget::RebuildHitRow()
{
	HitRowUnitIds = HitAllyIds;
	if (InputPresentation) InputPresentation->SortUnitsLeftToRight(HitRowUnitIds);
	HitDiagrams.Reset();
	if (!HitDiagramRow) return;
	HitDiagramRow->ClearChildren();
	// 작은 도식 72×96(큰 도식의 2/3)·이름 Regular 16·간격 8은 임시값. 폭 72 고정으로 이름이 길어도 4명이 왼쪽 칸에 들어간다.
	const FSlateFontInfo NameFont = FCoreStyle::GetDefaultFontStyle("Regular", 16);
	for (int32 Index = 0; Index < HitRowUnitIds.Num(); ++Index)
	{
		const TSharedRef<SBattleBodyDiagram> Diagram = SNew(SBattleBodyDiagram);
		HitDiagrams.Add(Diagram);
		const FText Name = InputRuntime ? UBattleHUDLibrary::BuildHUDUnit(InputRuntime, HitRowUnitIds[Index]).Name : FText::GetEmpty();
		HitDiagramRow->AddSlot().AutoWidth().Padding(Index == 0 ? 0.0f : 8.0f, 0.0f, 0.0f, 0.0f)
		[
			SNew(SBox).WidthOverride(72.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Font(NameFont).ShadowOffset(FVector2D(1.0, 1.0)).Text(Name)
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				]
				+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).WidthOverride(72.0f).HeightOverride(96.0f)[Diagram]]
			]
		];
	}
}

const SBattleBodyDiagram* UBattleHUDWidget::GetHoveredDiagram() const
{
	if (!IsPartyHitView()) return BodyDiagram && BodyDiagram->GetHoveredPart() ? BodyDiagram.Get() : nullptr;
	for (const TSharedPtr<SBattleBodyDiagram>& Diagram : HitDiagrams)
	{
		if (Diagram && Diagram->GetHoveredPart()) return Diagram.Get();
	}
	return nullptr;
}

bool UBattleHUDWidget::ReadHoveredPart(FText* OutPerson, FText* OutName, FText* OutHP, float* OutFraction, FLinearColor* OutColor) const
{
	const SBattleBodyDiagram* Diagram = GetHoveredDiagram();
	const FBattleHUDPart* Part = Diagram ? Diagram->GetHoveredPart() : nullptr;
	if (!Part) return false;
	FText Name, HP;
	float Fraction = 0.0f;
	UBattleHUDLibrary::BuildPartToolTip(*Part, Name, HP, Fraction);
	if (OutPerson) *OutPerson = Diagram->GetUnit().Name;
	if (OutName) *OutName = Name;
	if (OutHP) *OutHP = HP;
	if (OutFraction) *OutFraction = Fraction;
	if (OutColor) *OutColor = UBattleHUDLibrary::GetConditionColor(UBattleHUDLibrary::GetPartCondition(*Part));
	return true;
}

void UBattleHUDWidget::UpdateDiagramHover(const TOptional<FVector2D> CursorScreen)
{
	const bool bParty = IsPartyHitView();
	if (BodyDiagram) BodyDiagram->UpdateHover(BodyDiagram->GetTickSpaceGeometry(), bParty ? TOptional<FVector2D>() : CursorScreen);
	for (const TSharedPtr<SBattleBodyDiagram>& Diagram : HitDiagrams)
	{
		if (Diagram) Diagram->UpdateHover(Diagram->GetTickSpaceGeometry(), bParty ? CursorScreen : TOptional<FVector2D>());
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
		// 다른 적 클릭은 후보만 바꾼다(카메라는 구도 1 그대로). 후보를 다시 클릭하면 확정한다.
		if (Hit.UnitInstanceId != CandidateEnemyId)
		{
			if (!IsLivingEnemy(Hit.UnitInstanceId)) return;
			CandidateEnemyId = Hit.UnitInstanceId;
			RefreshControls();
			return;
		}
		// 확정 클릭이 맞힌 부위를 바로 선택한다(기억된 부위 대신).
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
	else if (Living.Num() > 1)
	{
		// 적 선택 단계는 구도 1 고정. 처음 후보는 살아 있는 적 중 슬롯 번호가 가장 작은 적이다.
		TargetingStage = ETargetingStage::EnemySelect;
		CandidateEnemyId = FindFirstCandidate();
	}
	RefreshControls();
}

bool UBattleHUDWidget::EnterPartSelect(const FGuid EnemyId, const bool bAuto)
{
	// SelectUnit이 적별 마지막 부위 기억과 무효 대체를 처리한다.
	if (!IsLivingEnemy(EnemyId) || !InputTargeting || InputTargeting->SelectUnit(EnemyId) != EBattleTargetSelectionFailure::None) return false;
	TargetingStage = ETargetingStage::PartSelect;
	bAutoTargeted = bAuto;
	// 부위 선택에서 적 선택으로 돌아오면 이 적을 후보로 유지한다.
	CandidateEnemyId = EnemyId;
	if (InputPresentation) InputPresentation->FocusEnemy(EnemyId);
	RefreshControls();
	return true;
}

void UBattleHUDWidget::CancelTargeting()
{
	// 취소는 Runtime을 부르지 않으므로 행동력·차례가 바뀌지 않는다. 카메라 이동 중에도 막지 않는다.
	if (!bTurnReady || TargetingStage == ETargetingStage::ActionMenu) return;
	if (TargetingStage == ETargetingStage::PartSelect && !bAutoTargeted)
	{
		// 적 선택으로 돌아오면 구도 1로 복귀하고, 방금 그 적을 후보로 유지한다.
		TargetingStage = ETargetingStage::EnemySelect;
		const FGuid Selected = InputTargeting ? InputTargeting->GetSelection().UnitInstanceId : FGuid();
		CandidateEnemyId = IsLivingEnemy(Selected) ? Selected : IsLivingEnemy(CandidateEnemyId) ? CandidateEnemyId : FindFirstCandidate();
		if (InputPresentation) InputPresentation->ReleaseFocus();
	}
	else
	{
		// 직전 공격·스킬 선택 표시는 유지한다.
		TargetingStage = ETargetingStage::ActionMenu;
		bAutoTargeted = false;
		CandidateEnemyId.Invalidate();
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
	// 누를 때 1회만(IE_Pressed). 길게 눌러도 반복(IE_Repeat)하지 않는다.
	for (const FKey Key : {EKeys::W, EKeys::A, EKeys::S, EKeys::D})
	{
		Input->BindKey(Key, IE_Pressed, this, &UBattleHUDWidget::OnDirectionKey);
	}
}

void UBattleHUDWidget::OnConfirmKey()
{
	if (CanUseWorldInput() && !IsKeyboardTyping()) HandleConfirm();
}

void UBattleHUDWidget::HandleConfirm()
{
	// 구도 1↔2 이동 중에는 F를 무시한다(연타로 공격이 바로 나가는 것 방지).
	if (!bTurnReady || (InputPresentation && InputPresentation->IsCameraMoving())) return;
	if (TargetingStage == ETargetingStage::EnemySelect)
	{
		if (IsLivingEnemy(CandidateEnemyId)) EnterPartSelect(CandidateEnemyId, false);
	}
	else if (TargetingStage == ETargetingStage::PartSelect) ConfirmAttack();
}

void UBattleHUDWidget::OnCancelKey()
{
	if (CanUseWorldInput() && !IsKeyboardTyping()) CancelTargeting();
}

void UBattleHUDWidget::OnDirectionKey(const FKey Key)
{
	if (CanUseWorldInput() && !IsKeyboardTyping()) HandleDirection(KeyToDirection(Key));
}

EPartMoveDirection UBattleHUDWidget::KeyToDirection(const FKey& Key)
{
	return Key == EKeys::W ? EPartMoveDirection::Up
		: Key == EKeys::S ? EPartMoveDirection::Down
		: Key == EKeys::A ? EPartMoveDirection::Left : EPartMoveDirection::Right;
}

void UBattleHUDWidget::HandleDirection(const EPartMoveDirection Direction)
{
	// 재생 대기·카메라 이동 중에는 방향 입력을 무시한다. 도착하면 다시 받는다.
	if (!bTurnReady || !InputTargeting || !InputRuntime || (InputPresentation && InputPresentation->IsCameraMoving())) return;
	if (TargetingStage == ETargetingStage::EnemySelect) SelectCandidateByDirection(Direction);
	else if (TargetingStage == ETargetingStage::PartSelect) MovePartByDirection(Direction);
}

void UBattleHUDWidget::SelectCandidateByDirection(const EPartMoveDirection Direction)
{
	// 후보만 옮긴다. 카메라·Runtime은 건드리지 않는다. 연결이 없는 방향이면 아무 일도 하지 않는다.
	if (TargetingStage != ETargetingStage::EnemySelect || !InputPresentation) return;
	const FGuid From = IsLivingEnemy(CandidateEnemyId) ? CandidateEnemyId : FindFirstCandidate();
	const FGuid Next = InputPresentation->ResolveEnemyByDirection(From, Direction);
	if (!Next.IsValid() || Next == CandidateEnemyId) return;
	CandidateEnemyId = Next;
	RefreshControls();
}

void UBattleHUDWidget::MovePartByDirection(const EPartMoveDirection Direction)
{
	if (TargetingStage != ETargetingStage::PartSelect || !InputPresentation || !InputTargeting || !InputRuntime) return;
	const FGuid UnitId = InputTargeting->GetSelection().UnitInstanceId;
	const ABattleUnitViewActor* View = InputPresentation->GetUnitView(UnitId);
	const bool bEnemy = InputRuntime->GetEnemies().ContainsByPredicate([UnitId](const FBattleUnitRuntime& Unit)
	{
		return Unit.UnitInstanceId == UnitId;
	});
	if (!View || !bEnemy) return;
	InputTargeting->MovePart(Direction, [View](const FName PartId, double& OutX)
	{
		return View->GetSelectionAnchorX(PartId, OutX);
	});
}

bool UBattleHUDWidget::IsLivingEnemy(const FGuid& UnitId) const
{
	return UnitId.IsValid() && InputRuntime && InputRuntime->GetEnemies().ContainsByPredicate([&UnitId](const FBattleUnitRuntime& Unit)
	{
		return Unit.UnitInstanceId == UnitId && !Unit.IsDead();
	});
}

FGuid UBattleHUDWidget::FindFirstCandidate() const
{
	return InputPresentation ? InputPresentation->FindFirstLivingEnemy() : FGuid();
}

void UBattleHUDWidget::RefreshCandidate()
{
	if (TargetingStage != ETargetingStage::EnemySelect || IsLivingEnemy(CandidateEnemyId)) return;
	const FGuid Next = FindFirstCandidate();
	if (Next == CandidateEnemyId) return;
	CandidateEnemyId = Next;
	RefreshControls();
}

bool UBattleHUDWidget::ShouldShowDirectionButtons() const
{
	return bTurnReady && TargetingStage == ETargetingStage::EnemySelect;
}

FGuid UBattleHUDWidget::GetCandidateArrowUnitId() const
{
	return TargetingStage == ETargetingStage::EnemySelect ? CandidateEnemyId : FGuid();
}

FGuid UBattleHUDWidget::GetTurnArrowUnitId() const
{
	return InputPresentation ? InputPresentation->GetTurnMarkerUnitId() : FGuid();
}

TArray<FGuid> UBattleHUDWidget::GetMarkerArrowUnitIds() const
{
	TArray<FGuid> Ids;
	for (const FGuid& Id : {GetCandidateArrowUnitId(), GetTurnArrowUnitId()})
	{
		if (Id.IsValid()) Ids.AddUnique(Id);
	}
	return Ids;
}

void UBattleHUDWidget::BuildMarkerArrowLines(const FVector2D& Top, TArray<FVector2f>& OutShaft, TArray<FVector2f>& OutHead) const
{
	// 화살표 끝은 스프라이트 위 끝에서 MarkerArrowGap 위. 세로 줄 길이 MarkerArrowHeight, 꺾쇠 폭 MarkerArrowWidth(45도).
	const FVector2f Tip(float(Top.X), float(Top.Y) - MarkerArrowGap);
	const float HalfWidth = MarkerArrowWidth * 0.5f;
	OutShaft = {FVector2f(Tip.X, Tip.Y - MarkerArrowHeight), Tip};
	OutHead = {FVector2f(Tip.X - HalfWidth, Tip.Y - HalfWidth), Tip, FVector2f(Tip.X + HalfWidth, Tip.Y - HalfWidth)};
}

bool UBattleHUDWidget::DrawMarkerArrow(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements,
	const int32 LayerId, const FWidgetStyle& InWidgetStyle, const FGuid& UnitId) const
{
	APlayerController* Player = GetOwningPlayer();
	FVector TopLocation;
	FVector2D Top;
	if (!Player || !UnitId.IsValid() || !InputPresentation || !InputPresentation->GetUnitTopLocation(UnitId, TopLocation)
		|| !UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Player, TopLocation, Top, true)) return false;
	// 화면 밖(예: 구도 2에서 화면 밖 아군)이면 그리지 않는다.
	const FVector2D Size = AllottedGeometry.GetLocalSize();
	if (Top.X < 0.0 || Top.Y < 0.0 || Top.X > Size.X || Top.Y > Size.Y) return false;
	TArray<FVector2f> Shaft, Head;
	BuildMarkerArrowLines(Top, Shaft, Head);
	const float Alpha = InWidgetStyle.GetColorAndOpacityTint().A;
	for (const bool bShadow : {true, false})
	{
		// 검정 그림자를 1px 어긋나게 먼저 그려 배경과 구분한다.
		const FSlateLayoutTransform Offset(bShadow ? FVector2D(1.0, 1.0) : FVector2D::ZeroVector);
		const FLinearColor Color = bShadow ? FLinearColor(0.0f, 0.0f, 0.0f, Alpha) : FLinearColor(1.0f, 1.0f, 1.0f, Alpha);
		const int32 Layer = LayerId + (bShadow ? 1 : 2);
		for (const TArray<FVector2f>* Points : {&Shaft, &Head})
		{
			FSlateDrawElement::MakeLines(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(Offset),
				*Points, ESlateDrawEffect::None, Color, true, MarkerArrowThickness);
		}
	}
	return true;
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
	CandidateEnemyId.Invalidate();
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
	// TASK-81: 적 선택 단계의 첫 클릭은 후보 지정, 같은 적 재클릭이 확정이다.
	HUD->HandleWorldSelection(Hit);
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
	// TASK-81: 후보 지정 클릭 + 확정 클릭.
	HUD->HandleWorldSelection(Hit);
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
			// TASK-81: 첫 클릭은 후보 지정, 같은 적 재클릭이 확정이다.
			ViewHUD->HandleWorldSelection(ViewHit);
			ViewHUD->HandleWorldSelection(ViewHit);
			TestTrue(TEXT("적 클릭 → 부위 선택·그 적 포커스"), ViewHUD->TargetingStage == EStage::PartSelect
				&& Presentation->FocusedUnitId == ViewEnemies[1]);
			// 취소 1: 부위 선택 → 적 선택은 구도 1로 복귀(포커스 해제)하고 그 적을 후보로 유지한다(TASK-81).
			ViewHUD->CancelTargeting();
			TestTrue(TEXT("부위 선택 취소 → 적 선택·구도 1 복귀·후보 유지"), ViewHUD->TargetingStage == EStage::EnemySelect
				&& !Presentation->FocusedUnitId.IsValid() && ViewHUD->CandidateEnemyId == ViewEnemies[1]);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleUnitNavigationTest, "ProjectTAL.P81.UnitNavigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleUnitNavigationTest::RunTest(const FString& Parameters)
{
	using EStage = UBattleHUDWidget::ETargetingStage;
	using D = EPartMoveDirection;
	const auto MakeLinks = [](const int32 Up, const int32 Down, const int32 Left, const int32 Right)
	{
		FBattleEnemyLinks Links;
		Links.Up = Up;
		Links.Down = Down;
		Links.Left = Left;
		Links.Right = Right;
		return Links;
	};

	// 1. 상태 없는 함수: 가장 작은 생존 슬롯, 연결 이동, 연결 없음 무동작, 사망 건너뛰기, 고리 방지, 범위 밖 무동작.
	{
		const TArray<FBattleEnemyLinks> Links = {MakeLinks(-1, -1, -1, 1), MakeLinks(-1, -1, 0, 2), MakeLinks(-1, -1, 1, -1)};
		TSet<int32> Dead;
		const auto Alive = [&Dead](const int32 Slot) { return !Dead.Contains(Slot); };
		TestEqual(TEXT("가장 작은 생존 슬롯"), FindFirstSelectableSlot(3, Alive), 0);
		Dead.Add(0);
		TestEqual(TEXT("슬롯 0 사망이면 슬롯 1"), FindFirstSelectableSlot(3, Alive), 1);
		Dead = TSet<int32>{0, 1, 2};
		TestEqual(TEXT("모두 사망이면 없음"), FindFirstSelectableSlot(3, Alive), int32(INDEX_NONE));
		Dead.Reset();
		TestEqual(TEXT("D 연결 이동"), ResolveEnemyLink(Links, 0, D::Right, Alive), 1);
		TestEqual(TEXT("A 연결 이동"), ResolveEnemyLink(Links, 2, D::Left, Alive), 1);
		TestEqual(TEXT("오른쪽 끝 D는 연결 없음"), ResolveEnemyLink(Links, 2, D::Right, Alive), int32(INDEX_NONE));
		TestEqual(TEXT("W 연결 없음"), ResolveEnemyLink(Links, 1, D::Up, Alive), int32(INDEX_NONE));
		TestEqual(TEXT("S 연결 없음"), ResolveEnemyLink(Links, 1, D::Down, Alive), int32(INDEX_NONE));
		Dead.Add(1);
		TestEqual(TEXT("D 사망 적 건너뛰기"), ResolveEnemyLink(Links, 0, D::Right, Alive), 2);
		TestEqual(TEXT("A 사망 적 건너뛰기"), ResolveEnemyLink(Links, 2, D::Left, Alive), 0);
		Dead.Add(2);
		TestEqual(TEXT("건너뛴 끝에 생존 적 없으면 무동작"), ResolveEnemyLink(Links, 0, D::Right, Alive), int32(INDEX_NONE));
		// 고리 0→1→2→0: 1·2가 사망이면 기준으로 돌아오므로 무동작.
		const TArray<FBattleEnemyLinks> Ring = {MakeLinks(-1, -1, -1, 1), MakeLinks(-1, -1, -1, 2), MakeLinks(-1, -1, -1, 0)};
		Dead = TSet<int32>{1, 2};
		TestEqual(TEXT("기준을 지나는 고리에서 끝남"), ResolveEnemyLink(Ring, 0, D::Right, Alive), int32(INDEX_NONE));
		// 기준 밖 고리 1↔2: 적 수만큼만 따라가고 끝남.
		const TArray<FBattleEnemyLinks> Loop = {MakeLinks(-1, -1, -1, 1), MakeLinks(-1, -1, -1, 2), MakeLinks(-1, -1, -1, 1)};
		TestEqual(TEXT("기준 밖 고리에서도 끝남"), ResolveEnemyLink(Loop, 0, D::Right, Alive), int32(INDEX_NONE));
		Dead.Reset();
		TestEqual(TEXT("범위 밖 기준은 무동작"), ResolveEnemyLink(Links, 3, D::Right, Alive), int32(INDEX_NONE));
		TestEqual(TEXT("기준 없음(-1)은 무동작"), ResolveEnemyLink(Links, INDEX_NONE, D::Right, Alive), int32(INDEX_NONE));
		const TArray<FBattleEnemyLinks> OutOfRange = {MakeLinks(-1, -1, -1, 5)};
		TestEqual(TEXT("범위 밖 연결값은 무동작"), ResolveEnemyLink(OutOfRange, 0, D::Right, Alive), int32(INDEX_NONE));
		TestEqual(TEXT("빈 연결은 무동작"), ResolveEnemyLink(TArray<FBattleEnemyLinks>(), 0, D::Right, Alive), int32(INDEX_NONE));
	}

	// 테스트용 유닛 외형: 부위 core·arm(선택 계층 한 줄: core, arm).
	const auto MakeVisual = [](const float Speed, const TCHAR* Name)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->DisplayName = FText::FromString(Name);
		Unit->MaxTotalHP = 10;
		Unit->Speed = Speed;
		Unit->InitialTargetPartId = TEXT("core");
		FPartDefinition& Core = Unit->Parts.AddDefaulted_GetRef();
		Core.PartId = TEXT("core");
		Core.MaxHP = 10;
		Core.bCorePart = true;
		Core.VisualPartIds = {TEXT("core")};
		FPartDefinition& Arm = Unit->Parts.AddDefaulted_GetRef();
		Arm.PartId = TEXT("arm");
		Arm.MaxHP = 5;
		Arm.VisualPartIds = {TEXT("arm")};
		Unit->PartSelectionLayers.AddDefaulted_GetRef().PartIds = {TEXT("core"), TEXT("arm")};
		Unit->DeathConditions.AddDefaulted_GetRef().Type = EDeathConditionType::TotalHPDepleted;
		UPaperFlipbook* Flipbook = NewObject<UPaperFlipbook>();
		{
			FScopedFlipbookMutator Mutator(Flipbook);
			Mutator.FramesPerSecond = 10.0f;
			Mutator.KeyFrames.AddDefaulted_GetRef().FrameRun = 1;
		}
		UUnitVisualDefinition* Visual = NewObject<UUnitVisualDefinition>();
		Visual->UnitDefinition = Unit;
		for (const TCHAR* PartId : {TEXT("core"), TEXT("arm")})
		{
			FVisualPartDefinition& VisualPart = Visual->Parts.AddDefaulted_GetRef();
			VisualPart.VisualPartId = PartId;
			VisualPart.GameplayPartId = PartId;
			VisualPart.bGameplayPartFocus = true;
			VisualPart.NormalFlipbook = VisualPart.DisabledFlipbook = VisualPart.DamagedFlipbook = Flipbook;
			VisualPart.ActionFlipbook = VisualPart.HitFlipbook = VisualPart.DeathFlipbook = Flipbook;
		}
		return Visual;
	};
	UUnitVisualDefinition* AllyVisual = MakeVisual(100.0f, TEXT("P81 아군"));
	UUnitVisualDefinition* EnemyVisual = MakeVisual(0.0f, TEXT("P81 적"));

	// 적 3명: E0·E1은 구도 1 시야 안, E2는 시야 밖. 연결 E0↔E1↔E2(좌우).
	const double EnemyX[3] = {-200.0, 200.0, 2000.0};
	const FVector AllyLocation(0.0, 190.0, 0.0);
	UBattleEncounterDefinition* Encounter = NewObject<UBattleEncounterDefinition>();
	Encounter->StageMap = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Engine/Transient.TransientWorld")));
	Encounter->SlotLayout = NewObject<UBattleSlotLayoutDefinition>();
	Encounter->UnitLayout = NewObject<UBattleUnitLayoutDefinition>();
	Encounter->OverallCamera.Location = FVector(0.0, 800.0, 100.0);
	Encounter->OverallCamera.Rotation = FRotator(0.0, -90.0, 0.0);
	Encounter->OverallCamera.Projection = ECameraProjectionMode::Perspective;
	Encounter->OverallCamera.FOV = 50.0f;
	Encounter->OverallCamera.OrthoWidth = 1200.0f;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		FBattleSlotPosition& Slot = Encounter->SlotLayout->Slots.AddDefaulted_GetRef();
		Slot.SlotId.Side = EBattleSide::Enemy;
		Slot.SlotId.Index = Index;
		Slot.Position = FVector(EnemyX[Index], -190.0, 0.0);
		FBattleUnitPlacement& Unit = Encounter->UnitLayout->Units.AddDefaulted_GetRef();
		Unit.SlotId = Slot.SlotId;
		Unit.RelativeTransform = FTransform::Identity;
		Encounter->EnemyVisuals.Add(EnemyVisual);
		FBattleCameraState Focus = Encounter->OverallCamera;
		Focus.Location = FVector(EnemyX[Index], 300.0, 100.0);
		Encounter->FocusCameras.Add(Focus);
	}

	// 2. Encounter 검증: 빈 배열 허용, 길이 불일치·범위 밖·자기 연결 거절.
	FString Error;
	TestTrue(TEXT("EnemyLinks 빈 배열 허용"), Encounter->ValidateDefinition(Error));
	Encounter->EnemyLinks = {MakeLinks(-1, -1, -1, 1), MakeLinks(-1, -1, 0, -1)};
	TestFalse(TEXT("EnemyLinks 길이 불일치 거절"), Encounter->ValidateDefinition(Error));
	Encounter->EnemyLinks = {MakeLinks(-1, -1, -1, 1), MakeLinks(-1, -1, 0, 3), MakeLinks(-1, -1, 1, -1)};
	TestFalse(TEXT("EnemyLinks 범위 밖(적 수 이상) 거절"), Encounter->ValidateDefinition(Error));
	Encounter->EnemyLinks = {MakeLinks(-2, -1, -1, 1), MakeLinks(-1, -1, 0, 2), MakeLinks(-1, -1, 1, -1)};
	TestFalse(TEXT("EnemyLinks 범위 밖(-1 미만) 거절"), Encounter->ValidateDefinition(Error));
	Encounter->EnemyLinks = {MakeLinks(-1, -1, -1, 1), MakeLinks(-1, -1, 0, 1), MakeLinks(-1, -1, 1, -1)};
	TestFalse(TEXT("EnemyLinks 자기 자신 연결 거절"), Encounter->ValidateDefinition(Error));
	Encounter->EnemyLinks = {MakeLinks(-1, -1, -1, 1), MakeLinks(-1, -1, 0, 2), MakeLinks(-1, -1, 1, -1)};
	if (!TestTrue(TEXT("EnemyLinks 올바른 좌우 연결 허용"), Encounter->ValidateDefinition(Error))) return false;

	// E2는 구도 1 시야각 밖, E0·E1은 안(카메라 정면과 적 방향 사이 각도 vs FOV/2).
	const auto AngleTo = [&Encounter](const FVector& Target)
	{
		const FVector Forward = Encounter->OverallCamera.Rotation.Vector();
		return FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct(Forward, (Target - Encounter->OverallCamera.Location).GetSafeNormal())));
	};
	const double HalfFOV = Encounter->OverallCamera.FOV * 0.5;
	TestTrue(TEXT("E0·E1은 구도 1 시야 안"), AngleTo(FVector(EnemyX[0], -190.0, 0.0)) < HalfFOV
		&& AngleTo(FVector(EnemyX[1], -190.0, 0.0)) < HalfFOV);
	TestTrue(TEXT("E2는 구도 1 시야 밖"), AngleTo(FVector(EnemyX[2], -190.0, 0.0)) > HalfFOV);

	// 3. HUD 통합
	UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
	FBattleParticipantInput Ally;
	Ally.Definition = AllyVisual->UnitDefinition;
	Ally.PartyEquipmentState = Party;
	Ally.CharacterId = FGuid::NewGuid();
	Party->RegisterCharacter(Ally.CharacterId, Ally.Definition);
	FBattleParticipantInput Enemy;
	Enemy.Definition = EnemyVisual->UnitDefinition;
	UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
	FGuid ActorId;
	int32 RoundNumber = 0;
	if (!TestTrue(TEXT("1:3 전투와 아군 차례 시작"), Runtime->StartBattle({Ally}, {Enemy, Enemy, Enemy}, 81)
		&& Runtime->BeginCurrentActivation(ActorId, RoundNumber) && Runtime->GetAllies()[0].UnitInstanceId == ActorId)) return false;
	TArray<FGuid> Ids;
	Runtime->GetUnitInstanceIds(EBattleSide::Enemy, Ids);
	TArray<FGuid> E;
	E.SetNum(3);
	for (const FGuid& Id : Ids)
	{
		FBattleSlotId Slot;
		if (Runtime->GetSlotId(Id, Slot) && E.IsValidIndex(Slot.Index)) E[Slot.Index] = Id;
	}
	if (!TestTrue(TEXT("적 슬롯 0·1·2 확인"), E[0].IsValid() && E[1].IsValid() && E[2].IsValid())) return false;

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
	AddAnchor(EBattleSide::Ally, 0, AllyLocation);
	for (int32 Index = 0; Index < 3; ++Index) AddAnchor(EBattleSide::Enemy, Index, FVector(EnemyX[Index], -190.0, 0.0));
	TArray<FBattleUnitViewSpawnRequest> Requests;
	for (const FGuid& Id : {ActorId, E[0], E[1], E[2]})
	{
		FBattleUnitViewSpawnRequest& Request = Requests.AddDefaulted_GetRef();
		Request.UnitInstanceId = Id;
		Request.VisualDefinition = Id == ActorId ? AllyVisual : EnemyVisual;
		Request.ViewActorClass = ABattleUnitViewActor::StaticClass();
	}
	UBattlePresentation* Presentation = NewObject<UBattlePresentation>();
	FBattlePresentationInitResult InitResult;
	ABattleCameraActor* Camera = World->SpawnActor<ABattleCameraActor>();
	Camera->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Perspective);
	Camera->GetCameraComponent()->SetFieldOfView(50.0f);
	if (TestTrue(TEXT("Presentation·카메라 준비"), Presentation->Initialize(World, Runtime, Requests, InitResult)
		&& Presentation->AttachCamera(Camera, Encounter)))
	{
		UBattleTargetingController* Targeting = NewObject<UBattleTargetingController>();
		Targeting->Initialize(Runtime);
		UBattleHUDWidget* HUD = NewObject<UBattleHUDWidget>();
		HUD->InputRuntime = Runtime;
		HUD->InputTargeting = Targeting;
		HUD->InputPresentation = Presentation;
		Presentation->SetDamageHUD(HUD);
		FBattleHUDFrame Frame;
		Frame.CurrentUnitInstanceId = ActorId;
		Frame.RoundNumber = RoundNumber;
		Frame.Allies.AddDefaulted_GetRef().UnitInstanceId = ActorId;
		for (int32 Index = 0; Index < 3; ++Index)
		{
			FBattleHUDUnit& EnemyView = Frame.Enemies.AddDefaulted_GetRef();
			EnemyView.UnitInstanceId = E[Index];
			EnemyView.Name = FText::FromString(FString::Printf(TEXT("P81 적%d"), Index));
			EnemyView.HP = EnemyView.MaxHP = 10;
		}
		FBattleHUDAction& Skill = Frame.Actions.AddDefaulted_GetRef();
		Skill.Type = EBattleActionType::Skill;
		Skill.SkillId = TEXT("p81_skill");
		Skill.bAvailable = false;
		Skill.Reason = FText::FromString(TEXT("보호됨"));
		HUD->SetHUDFrame(Frame);
		// 머리 위 화살표 기본 크기(후보·차례 공용 값 하나).
		const UBattleHUDWidget* Defaults = GetDefault<UBattleHUDWidget>();
		TestTrue(TEXT("화살표 기본값 높이 48·폭 32·두께 5·간격 14"), Defaults->MarkerArrowHeight == 48.0f && Defaults->MarkerArrowWidth == 32.0f
			&& Defaults->MarkerArrowThickness == 5.0f && Defaults->MarkerArrowGap == 14.0f);
		TestFalse(TEXT("아군 차례 전에는 차례 화살표 없음"), HUD->GetTurnArrowUnitId().IsValid());
		TestTrue(TEXT("아군 차례 화면"), Presentation->BeginTurnView(ActorId) && HUD->bTurnReady);
		Camera->Tick(0.26f);
		// 현재 차례 아군 화살표(고리 대체): 대상은 SetTurnMarker(true)가 걸린 현재 아군.
		TestEqual(TEXT("차례 화살표 대상 = 현재 아군"), HUD->GetTurnArrowUnitId(), ActorId);
		TestTrue(TEXT("행동 메뉴에서는 차례 화살표만 그림"), HUD->GetMarkerArrowUnitIds() == TArray<FGuid>{ActorId});
		TestFalse(TEXT("적은 차례 표시 대상이 되지 않음"), Presentation->BeginTurnView(E[0]) || HUD->GetTurnArrowUnitId() == E[0]);
		if (ABattleUnitViewActor* AllyView = Presentation->GetUnitView(ActorId))
		{
			AllyView->SetTurnMarker(false);
			TestFalse(TEXT("차례 표시가 꺼지면 차례 화살표 없음"), HUD->GetTurnArrowUnitId().IsValid() || AllyView->IsTurnMarkerVisible());
			AllyView->SetTurnMarker(true);
		}
		TestEqual(TEXT("차례 표시를 다시 켜면 현재 아군"), HUD->GetTurnArrowUnitId(), ActorId);

		int32 RuntimeActions = 0;
		Runtime->OnActionPrepared.AddLambda([&RuntimeActions](FGuid, FGuid, FName) { ++RuntimeActions; });
		const int32 StartAP = Runtime->GetAllies()[0].CurrentActionPoints;
		const FVector Overall = Encounter->OverallCamera.Location;
		const auto AtOverall = [Camera, Overall]() { return !Camera->IsMoving() && Camera->GetActorLocation().Equals(Overall, 0.01); };

		// 행동 메뉴에서는 방향 입력 무시.
		HUD->HandleDirection(D::Right);
		TestTrue(TEXT("행동 메뉴 방향 입력 무시"), HUD->TargetingStage == EStage::ActionMenu && !HUD->CandidateEnemyId.IsValid());

		// TC-00: 적 선택 진입 → 후보 E0(가장 작은 생존 슬롯), 구도 1·이동 없음, 화살표·'선택 대상' 칸 E0.
		HUD->BeginTargeting(Skill.SkillId);
		TestTrue(TEXT("TC-00 적 선택 진입 → 후보 E0"), HUD->TargetingStage == EStage::EnemySelect && HUD->CandidateEnemyId == E[0]);
		TestTrue(TEXT("TC-00 구도 1·이동 없음·포커스 없음"), AtOverall() && !Presentation->FocusedUnitId.IsValid());
		FVector Top;
		TestTrue(TEXT("TC-00 화살표 대상 E0·머리 위 위치 있음"), HUD->GetCandidateArrowUnitId() == E[0]
			&& Presentation->GetUnitTopLocation(E[0], Top) && !Top.ContainsNaN());
		TestFalse(TEXT("없는 유닛은 머리 위 위치 없음"), Presentation->GetUnitTopLocation(FGuid::NewGuid(), Top));
		TestTrue(TEXT("TC-00 '선택 대상' 칸 E0"), HUD->BuildTargetInfo().Contains(TEXT("P81 적0")) && HUD->BuildTargetInfo().Contains(TEXT("10/10")));
		TestTrue(TEXT("적 선택 단계에서 A◀·D▶ 표시"), HUD->ShouldShowDirectionButtons());
		// 후보·차례 화살표는 같은 DrawMarkerArrow·같은 크기 값(MarkerArrow*)으로 그린다.
		const TArray<FGuid> ArrowUnits = HUD->GetMarkerArrowUnitIds();
		TestTrue(TEXT("적 선택 단계는 후보 E0·차례 아군 화살표를 함께 그림"), ArrowUnits.Num() == 2
			&& ArrowUnits.Contains(E[0]) && ArrowUnits.Contains(ActorId));
		{
			TArray<FVector2f> Shaft, Head;
			HUD->BuildMarkerArrowLines(FVector2D(100.0, 200.0), Shaft, Head);
			const auto MatchesSize = [&]()
			{
				const float TipY = 200.0f - HUD->MarkerArrowGap;
				return Shaft.Num() == 2 && Head.Num() == 3 && FMath::IsNearlyEqual(Shaft[1].Y, TipY)
					&& FMath::IsNearlyEqual(Shaft[1].Y - Shaft[0].Y, HUD->MarkerArrowHeight)
					&& FMath::IsNearlyEqual(Head[2].X - Head[0].X, HUD->MarkerArrowWidth) && Head[1] == Shaft[1];
			};
			TestTrue(TEXT("화살표 선 = MarkerArrow 높이·폭·간격"), MatchesSize());
			HUD->MarkerArrowHeight = 60.0f;
			HUD->MarkerArrowWidth = 40.0f;
			HUD->BuildMarkerArrowLines(FVector2D(100.0, 200.0), Shaft, Head);
			TestTrue(TEXT("크기 값 하나를 바꾸면 화살표 선도 바뀜(공용 값)"), MatchesSize());
			HUD->MarkerArrowHeight = Defaults->MarkerArrowHeight;
			HUD->MarkerArrowWidth = Defaults->MarkerArrowWidth;
		}

		// TC-01: D → 후보 E1, 카메라 그대로.
		HUD->HandleDirection(D::Right);
		TestTrue(TEXT("TC-01 D → 후보 E1·카메라 구도 1 유지"), HUD->CandidateEnemyId == E[1] && AtOverall()
			&& HUD->TargetingStage == EStage::EnemySelect && HUD->BuildTargetInfo().Contains(TEXT("P81 적1")));
		// TC-02: D → 후보 E2(구도 1 시야 밖).
		HUD->HandleDirection(D::Right);
		TestTrue(TEXT("TC-02 D → 시야 밖 E2 후보"), HUD->CandidateEnemyId == E[2] && AtOverall());
		// 연결 없는 방향은 무동작.
		HUD->HandleDirection(D::Right);
		HUD->HandleDirection(D::Up);
		HUD->HandleDirection(D::Down);
		TestTrue(TEXT("연결 없는 방향 무동작"), HUD->CandidateEnemyId == E[2] && HUD->TargetingStage == EStage::EnemySelect && AtOverall());

		// TC-03: 버튼 경로 = 키 경로. A 키 매핑과 A◀ 버튼이 같은 결과.
		TestTrue(TEXT("키 매핑 W/A/S/D"), UBattleHUDWidget::KeyToDirection(EKeys::W) == D::Up && UBattleHUDWidget::KeyToDirection(EKeys::S) == D::Down
			&& UBattleHUDWidget::KeyToDirection(EKeys::A) == D::Left && UBattleHUDWidget::KeyToDirection(EKeys::D) == D::Right);
		HUD->HandleDirection(UBattleHUDWidget::KeyToDirection(EKeys::A));
		const FGuid ByKey = HUD->CandidateEnemyId;
		HUD->HandleDirection(UBattleHUDWidget::KeyToDirection(EKeys::D));
		if (FSlateApplication::IsInitialized())
		{
			HUD->BuildLayout(SNew(SBox));
			TestTrue(TEXT("TC-03 A◀·D▶ 버튼 표시"), HUD->LeftDirectionButton.IsValid() && HUD->RightDirectionButton.IsValid()
				&& HUD->LeftDirectionButton->GetVisibility() == EVisibility::Visible
				&& HUD->RightDirectionButton->GetVisibility() == EVisibility::Visible);
			StaticCastSharedPtr<SButton>(HUD->LeftDirectionButton)->SimulateClick();
			TestTrue(TEXT("TC-03 A◀ 버튼 = A 키 결과"), ByKey == E[1] && HUD->CandidateEnemyId == ByKey);
			StaticCastSharedPtr<SButton>(HUD->RightDirectionButton)->SimulateClick();
			TestEqual(TEXT("TC-03 D▶ 버튼 = D 키 결과"), HUD->CandidateEnemyId, E[2]);
		}
		else AddError(TEXT("Slate가 없어 버튼 경로를 검사할 수 없음"));

		// TC-04: W/A/S/D는 누를 때 1회(IE_Pressed)만 바인딩, 반복(IE_Repeat) 바인딩 없음.
		UInputComponent* Keys = NewObject<UInputComponent>();
		HUD->BindBattleKeys(Keys);
		for (const FKey& Key : {EKeys::W, EKeys::A, EKeys::S, EKeys::D})
		{
			int32 Pressed = 0, Other = 0;
			for (const FInputKeyBinding& Binding : Keys->KeyBindings)
			{
				if (Binding.Chord.Key != Key) continue;
				(Binding.KeyEvent == IE_Pressed && Binding.KeyDelegate.IsBoundToObject(HUD) ? Pressed : Other) += 1;
			}
			TestTrue(FString::Printf(TEXT("TC-04 %s는 IE_Pressed 1개만"), *Key.ToString()), Pressed == 1 && Other == 0);
		}

		// TC-06: 다른 적 클릭 → 후보만 변경, 후보 재클릭 → 확정(맞힌 부위 선택).
		FBattleTargetSelection Hit;
		Hit.UnitInstanceId = E[0];
		Hit.PartId = TEXT("arm");
		HUD->HandleWorldSelection(Hit);
		TestTrue(TEXT("TC-06 다른 적 클릭 → 후보만 변경"), HUD->CandidateEnemyId == E[0] && HUD->TargetingStage == EStage::EnemySelect
			&& AtOverall() && !Presentation->FocusedUnitId.IsValid());
		HUD->HandleWorldSelection(Hit);
		TestTrue(TEXT("TC-06 후보 재클릭 → 확정·맞힌 부위 선택·구도 2 이동"), HUD->TargetingStage == EStage::PartSelect
			&& Targeting->GetSelection().UnitInstanceId == E[0] && Targeting->GetSelection().PartId == TEXT("arm")
			&& Presentation->FocusedUnitId == E[0] && Camera->IsMoving());
		HUD->CancelTargeting();
		TestTrue(TEXT("취소 → 적 선택·후보 E0"), HUD->TargetingStage == EStage::EnemySelect && HUD->CandidateEnemyId == E[0]);
		Camera->Tick(0.26f);

		// F 확정 → 부위 선택·구도 2 이동 시작·화살표·버튼 숨김.
		HUD->HandleDirection(D::Right);
		TestEqual(TEXT("D → 후보 E1"), HUD->CandidateEnemyId, E[1]);
		HUD->HandleConfirm();
		TestTrue(TEXT("F → 부위 선택·E1 포커스·구도 2 이동 중"), HUD->TargetingStage == EStage::PartSelect
			&& Targeting->GetSelection().UnitInstanceId == E[1] && Targeting->GetSelection().PartId == TEXT("core")
			&& Presentation->FocusedUnitId == E[1] && Presentation->IsCameraMoving());
		TestTrue(TEXT("부위 선택 단계는 후보 화살표·A◀·D▶ 숨김"), !HUD->GetCandidateArrowUnitId().IsValid() && !HUD->ShouldShowDirectionButtons());
		TestTrue(TEXT("부위 선택 단계에도 차례 아군 화살표는 유지"), HUD->GetMarkerArrowUnitIds() == TArray<FGuid>{ActorId});
		// TC-05: 이동 중 W/A/S/D·F 무시.
		HUD->DisplayedFeedback = FText::GetEmpty();
		HUD->HandleDirection(D::Right);
		HUD->HandleConfirm();
		TestTrue(TEXT("TC-05 이동 중 D·F 무시"), Targeting->GetSelection().PartId == TEXT("core") && HUD->DisplayedFeedback.IsEmpty()
			&& HUD->TargetingStage == EStage::PartSelect);
		Camera->Tick(0.26f);
		TestTrue(TEXT("TC-05 구도 2 도착"), !Camera->IsMoving()
			&& Camera->GetActorLocation().Equals(Encounter->FocusCameras[1].Location, 0.01));
		HUD->HandleDirection(D::Right);
		TestEqual(TEXT("TC-05 도착 후 D → 부위 이동"), Targeting->GetSelection().PartId, FName(TEXT("arm")));
		HUD->HandleDirection(D::Left);
		HUD->HandleConfirm();
		TestTrue(TEXT("TC-05 도착 후 F → 확정 시도(불가 사유 표시)"), Targeting->GetSelection().PartId == TEXT("core")
			&& HUD->DisplayedFeedback.ToString() == TEXT("보호됨") && HUD->TargetingStage == EStage::PartSelect);
		HUD->DisplayedFeedback = FText::GetEmpty();

		// TC-07: 취소 → 적 선택, 구도 1로 이동, 후보 유지. 이동 중 방향 입력 무시.
		HUD->CancelTargeting();
		TestTrue(TEXT("TC-07 취소 → 적 선택·포커스 해제·구도 1로 이동·후보 E1 유지"), HUD->TargetingStage == EStage::EnemySelect
			&& !Presentation->FocusedUnitId.IsValid() && Camera->IsMoving() && HUD->CandidateEnemyId == E[1]
			&& HUD->GetCandidateArrowUnitId() == E[1]);
		HUD->HandleDirection(D::Right);
		TestEqual(TEXT("TC-05 구도 1 이동 중 방향 입력 무시"), HUD->CandidateEnemyId, E[1]);
		Camera->Tick(0.26f);
		TestTrue(TEXT("TC-07 구도 1 도착"), AtOverall());

		// 재생 대기(bTurnReady=false) 중 방향·확정 무시.
		HUD->SetTurnReady(false);
		HUD->HandleDirection(D::Right);
		HUD->HandleConfirm();
		TestTrue(TEXT("재생 대기 중 방향·F 무시"), HUD->CandidateEnemyId == E[1] && HUD->TargetingStage == EStage::EnemySelect
			&& !HUD->ShouldShowDirectionButtons());
		HUD->SetTurnReady(true);

		// 후보 사망 → 가장 작은 생존 슬롯. 사망 적은 방향 탐색에서 건너뛴다.
		TestTrue(TEXT("E1 사망"), Runtime->ChangeTotalHP(E[1], -10));
		HUD->RefreshCandidate();
		TestEqual(TEXT("후보 사망 → 가장 작은 생존 슬롯 E0"), HUD->CandidateEnemyId, E[0]);
		HUD->HandleDirection(D::Right);
		TestEqual(TEXT("D: 사망 E1 건너뛰고 E2"), HUD->CandidateEnemyId, E[2]);
		HUD->HandleDirection(D::Left);
		TestEqual(TEXT("A: 사망 E1 건너뛰고 E0"), HUD->CandidateEnemyId, E[0]);
		FBattleTargetSelection DeadHit;
		DeadHit.UnitInstanceId = E[1];
		DeadHit.PartId = TEXT("core");
		HUD->HandleWorldSelection(DeadHit);
		TestEqual(TEXT("사망 적은 클릭으로 후보가 되지 않음"), HUD->CandidateEnemyId, E[0]);

		// 행동 메뉴로 취소하면 후보를 비운다.
		HUD->CancelTargeting();
		TestTrue(TEXT("적 선택 취소 → 행동 메뉴·후보 비움"), HUD->TargetingStage == EStage::ActionMenu && !HUD->CandidateEnemyId.IsValid());

		// TC-08: 전 과정 Runtime 행동 0회, AP·현재 행동자·라운드 불변.
		FBattleRoundState Round;
		FGuid CurrentId;
		Runtime->GetCurrentRoundView(Round, CurrentId);
		TestTrue(TEXT("TC-08 AP·차례·라운드 불변, 행동 요청 0회"), RuntimeActions == 0
			&& Runtime->GetAllies()[0].CurrentActionPoints == StartAP && CurrentId == ActorId
			&& Round.RoundNumber == RoundNumber && Round.bActivationInProgress);
		HUD->ShutdownWorldInput();
	}
	Presentation->Shutdown();
	TestFalse(TEXT("Presentation 종료 뒤 차례 표시 대상 없음"), Presentation->GetTurnMarkerUnitId().IsValid());
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}
#include "SBattleBodyDiagram.h"
#include "Battle/Skills/SkillDefinition.h"
#include "Gaji/GajiSubsystem.h"

namespace
{
	const FName P57PartIds[6] = {TEXT("p57_head"), TEXT("p57_torso"), TEXT("p57_l_arm"), TEXT("p57_r_arm"), TEXT("p57_l_leg"), TEXT("p57_r_leg")};
	const TCHAR* P57PartNames[6] = {TEXT("머리"), TEXT("몸통"), TEXT("왼팔"), TEXT("오른팔"), TEXT("왼다리"), TEXT("오른다리")};
	const EEquipmentSlot P57Slots[6] = {EEquipmentSlot::Head, EEquipmentSlot::Torso, EEquipmentSlot::LeftArm,
		EEquipmentSlot::RightArm, EEquipmentSlot::LeftLeg, EEquipmentSlot::RightLeg};
	constexpr int32 P57RightArmSlot = 3;

	// 6부위가 장비 칸에 모두 매핑된 아군(부위 HP 100, 파괴 없음, 연결 없음).
	UUnitDefinition* MakeP57Ally(const TCHAR* Name, const float Speed)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->DisplayName = FText::FromString(Name);
		Unit->MaxTotalHP = 1000;
		Unit->Speed = Speed;
		Unit->InitialTargetPartId = P57PartIds[1];
		for (int32 Index = 0; Index < 6; ++Index)
		{
			FPartDefinition& Part = Unit->Parts.AddDefaulted_GetRef();
			Part.PartId = P57PartIds[Index];
			Part.DisplayName = FText::FromString(P57PartNames[Index]);
			Part.MaxHP = 100;
			Unit->EquipmentSlotPartIds.Add(P57Slots[Index], P57PartIds[Index]);
		}
		Unit->DeathConditions.AddDefaulted_GetRef().Type = EDeathConditionType::TotalHPDepleted;
		return Unit;
	}

	FBattleParticipantInput MakeP57AllyInput(UUnitDefinition* Definition, UPartyEquipmentState* Party)
	{
		FBattleParticipantInput Input;
		Input.Definition = Definition;
		Input.PartyEquipmentState = Party;
		Input.CharacterId = FGuid::NewGuid();
		Party->RegisterCharacter(Input.CharacterId, Definition);
		return Input;
	}

	bool FindP57Geometry(const TSharedRef<SWidget>& Widget, const FGeometry& Geometry, const SWidget* Target, FGeometry& Out)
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
			if (FindP57Geometry(Children[Index].Widget, Children[Index].Geometry, Target, Out)) return true;
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattlePartDiagramTest, "ProjectTAL.P57.PartDiagram",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattlePartDiagramTest::RunTest(const FString& Parameters)
{
	using ECond = EBattleHUDPartCondition;
	// H2-01~03: 상태 경계(정수 비교)와 색.
	struct FConditionCase { int32 HP; int32 MaxHP; EPartState State; ECond Expected; const TCHAR* Label; };
	for (const FConditionCase& Case : {
		FConditionCase{10, 10, EPartState::Normal, ECond::Healthy, TEXT("10/10 초록")},
		FConditionCase{9, 10, EPartState::Normal, ECond::Healthy, TEXT("9/10 초록")},
		FConditionCase{8, 10, EPartState::Normal, ECond::Wounded, TEXT("8/10 노랑")},
		FConditionCase{3, 10, EPartState::Normal, ECond::Wounded, TEXT("3/10 노랑")},
		FConditionCase{2, 10, EPartState::Normal, ECond::Critical, TEXT("2/10 빨강")},
		FConditionCase{1, 10, EPartState::Normal, ECond::Critical, TEXT("1/10 빨강")},
		FConditionCase{0, 10, EPartState::Normal, ECond::Disabled, TEXT("0/10 검정")},
		FConditionCase{10, 10, EPartState::Disabled, ECond::Disabled, TEXT("무력화 검정")},
		FConditionCase{10, 10, EPartState::Damaged, ECond::Disabled, TEXT("손상 검정")},
		FConditionCase{0, 10, EPartState::Severed, ECond::Severed, TEXT("절단 X")},
		FConditionCase{0, 0, EPartState::Normal, ECond::Disabled, TEXT("최대 HP 0 검정")}})
	{
		FBattleHUDPart Part;
		Part.HP = Case.HP;
		Part.MaxHP = Case.MaxHP;
		Part.State = Case.State;
		TestTrue(Case.Label, UBattleHUDLibrary::GetPartCondition(Part) == Case.Expected);
	}
	TestTrue(TEXT("초록 색"), UBattleHUDLibrary::GetConditionColor(ECond::Healthy).Equals(FLinearColor(0.2f, 0.85f, 0.25f)));
	TestTrue(TEXT("노랑 색"), UBattleHUDLibrary::GetConditionColor(ECond::Wounded).Equals(FLinearColor(1.0f, 0.85f, 0.1f)));
	TestTrue(TEXT("빨강 색"), UBattleHUDLibrary::GetConditionColor(ECond::Critical).Equals(FLinearColor(0.95f, 0.15f, 0.15f)));
	TestTrue(TEXT("검정 색"), UBattleHUDLibrary::GetConditionColor(ECond::Disabled).Equals(FLinearColor::Black));

	// 자산 매핑: 목중·박무사의 6칸이 모두 있는 부위로 풀리고 이름이 있다.
	for (const TCHAR* Path : {TEXT("/Game/DataAssets/UnitDefinition/Ally/UDA_Mokjung.UDA_Mokjung"),
		TEXT("/Game/DataAssets/UnitDefinition/Ally/UDA_BakMusa.UDA_BakMusa")})
	{
		const UUnitDefinition* Definition = LoadObject<UUnitDefinition>(nullptr, Path);
		if (!TestNotNull(FString::Printf(TEXT("%s 로드"), Path), Definition)) continue;
		for (int32 Index = 0; Index < 6; ++Index)
		{
			const FName* PartId = Definition->EquipmentSlotPartIds.Find(P57Slots[Index]);
			const FPartDefinition* Part = PartId ? Definition->FindPartDefinition(*PartId) : nullptr;
			TestTrue(FString::Printf(TEXT("%s 도식 칸 %d → 이름 있는 부위"), Path, Index), Part && !Part->DisplayName.IsEmpty());
		}
	}

	// H2-04: BuildLayout 도식에 합성 이벤트로 OnMouseMove를 직접 부른다(OS 입력 아님).
	UBattleHUDWidget* HUD = NewObject<UBattleHUDWidget>();
	const TSharedRef<SWidget> Root = HUD->BuildLayout(SNew(SBox));
	if (!TestTrue(TEXT("도식 생성"), HUD->BodyDiagram.IsValid())) return false;
	SBattleBodyDiagram& Diagram = *HUD->BodyDiagram;
	const FVector2D DiagramSize(108.0, 144.0);
	const auto Hover = [&Diagram, DiagramSize](const int32 Slot)
	{
		const FVector2D Local = Slot == INDEX_NONE ? FVector2D(1.0, 1.0) : SBattleBodyDiagram::GetSlotRect(Slot).GetCenter() * DiagramSize;
		const FPointerEvent Event(0, Local, Local, TSet<FKey>(), EKeys::Invalid, 0.0f, FModifierKeysState());
		Diagram.OnMouseMove(FGeometry::MakeRoot(DiagramSize, FSlateLayoutTransform()), Event);
	};
	const auto ReadToolTip = [&Diagram](FString& OutName, FString& OutHP, float& OutFraction)
	{
		const FBattleHUDPart* Part = Diagram.GetHoveredPart();
		if (!Part) return false;
		FText Name, HP;
		UBattleHUDLibrary::BuildPartToolTip(*Part, Name, HP, OutFraction);
		OutName = Name.ToString();
		OutHP = HP.ToString();
		return true;
	};
	{
		FBattleHUDUnit View;
		View.UnitInstanceId = FGuid::NewGuid();
		for (int32 Index = 0; Index < 6; ++Index)
		{
			View.BodyDiagramPartIds.Add(P57PartIds[Index]);
			FBattleHUDPart& Part = View.Parts.AddDefaulted_GetRef();
			Part.PartId = P57PartIds[Index];
			Part.Name = FText::FromString(P57PartNames[Index]);
			Part.HP = Index == P57RightArmSlot ? 4 : 10;
			Part.MaxHP = 10;
		}
		View.BodyDiagramPartIds[0] = NAME_None;
		Diagram.SetUnit(View);
		Hover(P57RightArmSlot);
		FString Name, HP;
		float Fraction = 0.0f;
		TestTrue(TEXT("H2-04 오른팔 칸 호버(화면 왼쪽 팔)"), Diagram.GetHoveredPart() && Diagram.GetHoveredPart()->PartId == P57PartIds[P57RightArmSlot]
			&& SBattleBodyDiagram::GetSlotRect(P57RightArmSlot).GetCenter().X < 0.5);
		if (TestTrue(TEXT("H2-04 툴팁 내용 있음"), ReadToolTip(Name, HP, Fraction)))
		{
			TestEqual(TEXT("H2-04 부위명"), Name, FString(TEXT("오른팔")));
			TestEqual(TEXT("H2-04 HP 글자"), HP, FString(TEXT("HP 4/10")));
			TestEqual(TEXT("H2-04 바 비율"), Fraction, 0.4f, 0.0001f);
		}
		Hover(0);
		TestNull(TEXT("매핑 없는 칸은 호버 없음"), Diagram.GetHoveredPart());
		Hover(INDEX_NONE);
		TestNull(TEXT("칸 밖은 호버 없음"), Diagram.GetHoveredPart());
		Hover(P57RightArmSlot);
		Diagram.OnMouseLeave(FPointerEvent());
		TestNull(TEXT("마우스가 나가면 호버 없음"), Diagram.GetHoveredPart());
	}

	// 배치: 1280×720 배율 1에서 도식이 하단 막대 안에 들어간다.
	if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
	{
		Root->SlatePrepass(1.0f);
		const FGeometry Screen = FGeometry::MakeRoot(FVector2D(1280.0, 720.0), FSlateLayoutTransform());
		FGeometry Bar, DiagramGeometry;
		if (TestTrue(TEXT("배치: 막대·도식 찾음"), FindP57Geometry(Root, Screen, HUD->BottomBar.Get(), Bar)
			&& FindP57Geometry(Root, Screen, HUD->BodyDiagram.Get(), DiagramGeometry)))
		{
			const FSlateRect BarRect = Bar.GetLayoutBoundingRect();
			const FSlateRect DiagramRect = DiagramGeometry.GetLayoutBoundingRect();
			TestTrue(TEXT("배치: 도식 크기 108×144"), DiagramRect.GetSize().Equals(FVector2D(108.0, 144.0), 0.5));
			TestTrue(TEXT("배치: 도식이 하단 막대 안"), DiagramRect.Left >= BarRect.Left && DiagramRect.Right <= BarRect.Right
				&& DiagramRect.Top >= BarRect.Top && DiagramRect.Bottom <= BarRect.Bottom);
		}
	}
	else AddError(TEXT("Slate 렌더러가 없어 배치 검사를 실행할 수 없음"));

	// H2-05~07: 실제 Runtime. 아군 A(속도 100) → 적 E(50) → 아군 B(1) 순서.
	const FName HandIds[3] = {TEXT("p57_hand_a"), TEXT("p57_hand_b"), TEXT("p57_hand_c")};
	UUnitDefinition* Attacker = NewObject<UUnitDefinition>();
	Attacker->MaxTotalHP = 1000;
	Attacker->Speed = 50.0f;
	Attacker->Accuracy = 82.0f;
	Attacker->MaxActionPoints = 10;
	Attacker->InitialActionPoints = 10;
	for (const FName HandId : HandIds)
	{
		FPartDefinition& Part = Attacker->Parts.AddDefaulted_GetRef();
		Part.PartId = HandId;
		Part.MaxHP = 100;
	}
	Attacker->InitialTargetPartId = HandIds[0];
	Attacker->DeathConditions.AddDefaulted_GetRef().Type = EDeathConditionType::TotalHPDepleted;
	USkillDefinition* Blunt3 = NewObject<USkillDefinition>();
	Blunt3->SkillId = TEXT("P57Blunt3");
	Blunt3->DisplayName = FText::FromString(TEXT("P57 3타"));
	Blunt3->AttackType = EAttackType::Blunt;
	Blunt3->BaseDamage = 20.0f;
	Blunt3->ActionPointCost = 1;
	Blunt3->bAlwaysHits = true;
	Blunt3->TargetMode = ESkillTargetMode::Single;
	Blunt3->UsageParts.PartIds = {HandIds[0], HandIds[1], HandIds[2]};
	Blunt3->UsageParts.bUseRemainingPartCountAsHitCount = true;
	UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
	FBattleParticipantInput EnemyInput;
	EnemyInput.Definition = Attacker;
	UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
	if (!TestTrue(TEXT("2:1 전투 시작"), Runtime->StartBattle({MakeP57AllyInput(MakeP57Ally(TEXT("P57 아군 A"), 100.0f), Party),
		MakeP57AllyInput(MakeP57Ally(TEXT("P57 아군 B"), 1.0f), Party)}, {EnemyInput}, 57))) return false;
	const FGuid AllyA = Runtime->GetAllies()[0].UnitInstanceId;
	const FGuid AllyB = Runtime->GetAllies()[1].UnitInstanceId;
	const FGuid EnemyId = Runtime->GetEnemies()[0].UnitInstanceId;
	const auto EndActivation = [Runtime](const FGuid& UnitId, const int32 Round)
	{
		FBattleRoundState View;
		FGuid Current;
		Runtime->GetCurrentRoundView(View, Current);
		if (!View.bActivationInProgress) return true;
		FBattleActionRequest Request;
		Request.UnitInstanceId = UnitId;
		Request.ExpectedRoundNumber = Round;
		Request.Type = EBattleActionType::EndActivation;
		FActionCommitResult Result;
		return Runtime->ExecuteBasicAction(Request, Result);
	};
	HUD->InputRuntime = Runtime;
	// 행동 재생 중(bTurnReady=false)에도 도식은 갱신된다.
	HUD->bTurnReady = false;
	HUD->RefreshDiagram();
	TestEqual(TEXT("차례 전: 첫 아군 표시"), HUD->DiagramUnitId, AllyA);
	FGuid ActiveId;
	int32 Round = 0;
	if (!TestTrue(TEXT("A 차례"), Runtime->BeginCurrentActivation(ActiveId, Round) && ActiveId == AllyA)) return false;
	HUD->RefreshDiagram();
	TestTrue(TEXT("A 차례: A 표시, 도식 칸 = 장비 칸 매핑"), Diagram.GetUnit().UnitInstanceId == AllyA
		&& Diagram.GetUnit().BodyDiagramPartIds == TArray<FName>(P57PartIds, 6));
	Hover(P57RightArmSlot);
	FString Name, HP;
	float Fraction = 0.0f;
	TestTrue(TEXT("A 오른팔 호버 툴팁"), ReadToolTip(Name, HP, Fraction) && Name == TEXT("오른팔") && HP == TEXT("HP 100/100"));

	// H2-06: 적 차례·bTurnReady=false에서도 직전 아군 데이터와 호버 툴팁 유지.
	if (!TestTrue(TEXT("A 차례 종료 → E 차례"), EndActivation(AllyA, Round) && Runtime->BeginCurrentActivation(ActiveId, Round)
		&& ActiveId == EnemyId)) return false;
	HUD->RefreshDiagram();
	TestTrue(TEXT("H2-06 적 차례에도 직전 아군 A 표시"), HUD->DiagramUnitId == AllyA && Diagram.GetUnit().UnitInstanceId == AllyA);
	TestTrue(TEXT("H2-06 적 차례에도 호버 툴팁 유지"), ReadToolTip(Name, HP, Fraction) && HP == TEXT("HP 100/100"));

	// H2-05: 3타 스킬. 알림은 HP 변경 전에 오므로 매 알림의 툴팁 HP는 한 박자 늦다.
	TArray<FString> HitHP;
	const FDelegateHandle HitHandle = Runtime->OnUnitHit.AddLambda([&](const FGuid UnitId, const FName PartId)
	{
		HUD->RefreshDiagram();
		FString HitName, HitText;
		float HitFraction = 0.0f;
		HitHP.Add(UnitId == AllyA && PartId == P57PartIds[P57RightArmSlot] && ReadToolTip(HitName, HitText, HitFraction) ? HitText : FString());
	});
	FSkillExecutionRequest Request;
	Request.Skill = Blunt3;
	Request.UnitInstanceId = EnemyId;
	Request.ExpectedRoundNumber = Round;
	Request.TargetUnitInstanceId = AllyA;
	Request.TargetPartId = P57PartIds[P57RightArmSlot];
	FSkillExecutionResult Result;
	const bool bExecuted = Runtime->ExecuteSkill(Request, Result);
	Runtime->OnUnitHit.Remove(HitHandle);
	if (!TestTrue(TEXT("H2-05 3타 실행"), bExecuted)) return false;
	FPartRuntime ArmAfter;
	Runtime->GetPartRuntime(AllyA, P57PartIds[P57RightArmSlot], ArmAfter);
	const int32 Lost = 100 - ArmAfter.CurrentHP;
	const int32 PerHit = Lost / 3;
	if (TestTrue(TEXT("H2-05 3타 모두 같은 피해로 명중"), HitHP.Num() == 3 && PerHit > 0 && Lost == PerHit * 3))
	{
		for (int32 Index = 0; Index < 3; ++Index)
		{
			TestEqual(FString::Printf(TEXT("H2-05 %d타 알림 시점 툴팁 HP(변경 전 값)"), Index + 1), HitHP[Index],
				FString::Printf(TEXT("HP %d/100"), 100 - PerHit * Index));
		}
	}
	HUD->RefreshDiagram();
	TestTrue(TEXT("H2-05 실행 뒤 툴팁 HP = 최종값"), ReadToolTip(Name, HP, Fraction)
		&& HP == FString::Printf(TEXT("HP %d/100"), ArmAfter.CurrentHP));
	// 3타 피해(기본 20씩)로 100 → 40 근처가 되어 초록에서 바뀐다.
	TestTrue(TEXT("H2-05 상태색 반영(초록에서 바뀜)"), Diagram.GetHoveredPart()
		&& UBattleHUDLibrary::GetPartCondition(*Diagram.GetHoveredPart()) != ECond::Healthy);

	// H2-07: 오른팔 호버 중 차례가 B로 넘어가면 툴팁이 B의 오른팔 값.
	if (!TestTrue(TEXT("E 차례 종료 → B 차례"), EndActivation(EnemyId, Round) && Runtime->BeginCurrentActivation(ActiveId, Round)
		&& ActiveId == AllyB)) return false;
	HUD->RefreshDiagram();
	TestTrue(TEXT("H2-07 B 표시"), HUD->DiagramUnitId == AllyB && Diagram.GetUnit().UnitInstanceId == AllyB);
	TestTrue(TEXT("H2-07 툴팁 = B 오른팔"), ReadToolTip(Name, HP, Fraction) && Name == TEXT("오른팔") && HP == TEXT("HP 100/100")
		&& Diagram.GetHoveredPart()->State == EPartState::Normal);
	HUD->ShutdownWorldInput();
	TestFalse(TEXT("ShutdownWorldInput은 표시 아군만 비움"), HUD->DiagramUnitId.IsValid());
	TestTrue(TEXT("ShutdownWorldInput 뒤에도 도식 내용 유지"), Diagram.GetUnit().UnitInstanceId == AllyB);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleBloomToolTipTest, "ProjectTAL.P57.BloomToolTip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleBloomToolTipTest::RunTest(const FString& Parameters)
{
	// 툴팁 이어 붙이기: 빈 값은 건너뛰고 앞 줄바꿈이 없다. 꽃 문구가 비면 기존 결과와 같다.
	{
		FBattleHUDAction Action;
		Action.bAvailable = true;
		Action.BloomText = FText::FromString(TEXT("꽃"));
		TestEqual(TEXT("설명·사유 없으면 꽃 문구만"), UBattleHUDWidget::BuildActionToolTip(Action).ToString(), FString(TEXT("꽃")));
		Action.Description = FText::FromString(TEXT("설명"));
		Action.bAvailable = false;
		Action.Reason = FText::FromString(TEXT("사유"));
		TestEqual(TEXT("설명 + 사유 + 꽃"), UBattleHUDWidget::BuildActionToolTip(Action).ToString(), FString(TEXT("설명\n사유\n꽃")));
		Action.BloomText = FText::GetEmpty();
		TestEqual(TEXT("꽃 없으면 기존과 같음"), UBattleHUDWidget::BuildActionToolTip(Action).ToString(), FString(TEXT("설명\n사유")));
	}

	const auto ExpectedText = [](const TCHAR* NodeId)
	{
		const FGajiNodeDefinition* Node = UGajiSubsystem::FindNodeDefinition(NodeId);
		return Node ? FString::Printf(TEXT("%s\n효과: %s\n조건: %s"), *Node->DisplayName.ToString(),
			*Node->EffectText.ToString(), *Node->ConditionText.ToString()) : FString();
	};
	USkillDefinition* Basic = NewObject<USkillDefinition>();
	Basic->SkillId = TEXT("p57_basic");
	Basic->DisplayName = FText::FromString(TEXT("기본 공격"));
	Basic->ActionType = EBattleActionType::BasicAttack;
	Basic->AttackType = EAttackType::Blunt;
	Basic->BaseDamage = 10.0f;
	USkillDefinition* Slash = NewObject<USkillDefinition>();
	Slash->SkillId = TEXT("p57_slash");
	Slash->DisplayName = FText::FromString(TEXT("베기"));
	Slash->Description = FText::FromString(TEXT("부위 하나를 벤다."));
	Slash->ActionType = EBattleActionType::Skill;
	Slash->AttackType = EAttackType::Slash;
	Slash->BaseDamage = 10.0f;
	Slash->ActionPointCost = 1;
	UUnitDefinition* EnemyDefinition = MakeP57Ally(TEXT("P57 적"), 0.0f);
	EnemyDefinition->EquipmentSlotPartIds.Reset();

	// H2-11~14: 행동하는 유닛의 Runtime 가지 효과로 꽃 문구를 고른다.
	struct FBloomCase { const TCHAR* Label; FGajiCombatEffects Effects; const TCHAR* NodeId; };
	FGajiCombatEffects Focus;
	Focus.FocusBloomPercent = 200;
	Focus.FocusBloomTriggerCount = 3;
	FGajiCombatEffects Switch;
	Switch.SwitchBloomPercent = 140;
	for (const FBloomCase& Case : {FBloomCase{TEXT("집중 꽃"), Focus, TEXT("MJ_FOCUS_FLOWER")},
		FBloomCase{TEXT("전환 꽃"), Switch, TEXT("MJ_SWITCH_FLOWER")}})
	{
		UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
		FBattleParticipantInput Wearer = MakeP57AllyInput(MakeP57Ally(TEXT("P57 착용자"), 100.0f), Party);
		Wearer.GajiEffects = Case.Effects;
		FBattleParticipantInput Other = MakeP57AllyInput(MakeP57Ally(TEXT("P57 박무사 역할"), 50.0f), Party);
		FBattleParticipantInput EnemyInput;
		EnemyInput.Definition = EnemyDefinition;
		UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
		FGuid ActiveId;
		int32 Round = 0;
		if (!TestTrue(FString::Printf(TEXT("%s: 전투 시작"), Case.Label), Runtime->StartBattle({Wearer, Other}, {EnemyInput}, 57)
			&& Runtime->BeginCurrentActivation(ActiveId, Round))) continue;
		const FGuid WearerId = Runtime->GetAllies()[0].UnitInstanceId;
		const FGuid OtherId = Runtime->GetAllies()[1].UnitInstanceId;
		const FString Expected = ExpectedText(Case.NodeId);
		const FBattleHUDFrame Frame = UBattleHUDLibrary::BuildHUDFrame(Runtime, WearerId, FGuid(), NAME_None, {Basic, Slash}, nullptr);
		if (!TestEqual(FString::Printf(TEXT("%s: 행동 5개(공격·스킬·방어·대기·종료)"), Case.Label), Frame.Actions.Num(), 5)) continue;
		TestTrue(FString::Printf(TEXT("%s: 문구에 이름·효과·조건"), Case.Label), !Expected.IsEmpty() && Expected.Contains(TEXT("효과: "))
			&& Expected.Contains(TEXT("조건: ")) && Expected.StartsWith(UGajiSubsystem::FindNodeDefinition(Case.NodeId)->DisplayName.ToString()));
		TestEqual(FString::Printf(TEXT("%s: 기본 공격 문구 = 고정 문구만(스택·예측 숫자 없음)"), Case.Label), Frame.Actions[0].BloomText.ToString(), Expected);
		TestEqual(FString::Printf(TEXT("%s: 스킬(참격 포함) 문구"), Case.Label), Frame.Actions[1].BloomText.ToString(), Expected);
		for (int32 Index = 2; Index < Frame.Actions.Num(); ++Index)
		{
			TestTrue(FString::Printf(TEXT("%s: 방어·대기·종료는 문구 없음 %d"), Case.Label, Index), Frame.Actions[Index].BloomText.IsEmpty());
		}
		UBattleHUDWidget* HUD = NewObject<UBattleHUDWidget>();
		HUD->SetHUDFrame(Frame);
		TArray<UBattleHUDWidget::FMenuButton> Buttons = HUD->BuildMenuButtons();
		if (TestEqual(FString::Printf(TEXT("%s: 기본 메뉴 버튼 수 유지"), Case.Label), Buttons.Num(), 5))
		{
			TestTrue(FString::Printf(TEXT("%s: 공격 버튼 툴팁 끝에 꽃 문구"), Case.Label), Buttons[0].ToolTip.ToString().EndsWith(Expected));
			TestFalse(FString::Printf(TEXT("%s: 방어 버튼 툴팁에는 없음"), Case.Label), Buttons[2].ToolTip.ToString().Contains(Expected));
		}
		HUD->bSkillMenu = true;
		Buttons = HUD->BuildMenuButtons();
		if (TestEqual(FString::Printf(TEXT("%s: 스킬 목록 버튼 수 유지"), Case.Label), Buttons.Num(), 2))
		{
			TestTrue(FString::Printf(TEXT("%s: 스킬 버튼 툴팁 = 설명 다음 꽃 문구"), Case.Label),
				Buttons[0].ToolTip.ToString().StartsWith(TEXT("부위 하나를 벤다.\n")) && Buttons[0].ToolTip.ToString().EndsWith(Expected));
		}
		// 가지 효과 0(미습득·박무사)은 문구가 없다.
		const FBattleHUDFrame OtherFrame = UBattleHUDLibrary::BuildHUDFrame(Runtime, OtherId, FGuid(), NAME_None, {Basic, Slash}, nullptr);
		for (const FBattleHUDAction& Action : OtherFrame.Actions)
		{
			TestTrue(FString::Printf(TEXT("%s: 효과 0 유닛은 문구 없음"), Case.Label), Action.BloomText.IsEmpty());
		}
	}
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleTargetRangeTest, "ProjectTAL.P52.TargetRange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleTargetRangeTest::RunTest(const FString& Parameters)
{
	using EStage = UBattleHUDWidget::ETargetingStage;
	UUnitDefinition* EnemyDefinition = MakeP57Ally(TEXT("P52 적"), 0.0f);
	EnemyDefinition->EquipmentSlotPartIds.Reset();
	UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
	FBattleParticipantInput AllyInput = MakeP57AllyInput(MakeP57Ally(TEXT("P52 아군"), 100.0f), Party);
	FBattleParticipantInput EnemyInput;
	EnemyInput.Definition = EnemyDefinition;
	UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
	FGuid ActorId;
	int32 Round = 0;
	if (!TestTrue(TEXT("P52 전투 시작"), Runtime->StartBattle({AllyInput}, {EnemyInput}, 52)
		&& Runtime->BeginCurrentActivation(ActorId, Round) && ActorId == Runtime->GetAllies()[0].UnitInstanceId)) return false;
	const FGuid EnemyId = Runtime->GetEnemies()[0].UnitInstanceId;
	const FName Torso = P57PartIds[1];
	const FName LeftLeg = P57PartIds[4];
	TestTrue(TEXT("P52 왼다리 절단"), Runtime->SetPartState(EnemyId, LeftLeg, EPartState::Severed));
	TArray<FName> Expected;
	for (const FName PartId : P57PartIds)
	{
		if (PartId != LeftLeg) Expected.Add(PartId);
	}
	Expected.Sort(FNameLexicalLess());

	// TC-52-01 Runtime 범위 규칙
	const FBattleUnitRuntime& Enemy = *Runtime->FindUnitRuntime(EnemyId);
	TArray<FName> PartIds;
	UBattleRuntime::CollectTargetPartIds(Enemy, Torso, ESkillTargetMode::All, PartIds);
	TestTrue(TEXT("P52 전체 = 절단 제외 전부(이름순)"), PartIds == Expected);
	UBattleRuntime::CollectTargetPartIds(Enemy, Torso, ESkillTargetMode::Single, PartIds);
	TestTrue(TEXT("P52 단일 = 주 부위"), PartIds == TArray<FName>{Torso});
	UBattleRuntime::CollectTargetPartIds(Enemy, TEXT("p52_none"), ESkillTargetMode::All, PartIds);
	TestTrue(TEXT("P52 없는 부위(전체) = 빈 목록"), PartIds.IsEmpty());
	UBattleRuntime::CollectTargetPartIds(Enemy, TEXT("p52_none"), ESkillTargetMode::Horizontal, PartIds);
	TestTrue(TEXT("P52 없는 부위(가로) = 빈 목록"), PartIds.IsEmpty());
	UBattleRuntime::CollectTargetPartIds(Enemy, LeftLeg, ESkillTargetMode::All, PartIds);
	TestTrue(TEXT("P52 절단된 주 부위 = 빈 목록"), PartIds.IsEmpty());

	// BuildHUDFrame이 스킬의 대상 방식을 넘긴다.
	USkillDefinition* AllSkill = NewObject<USkillDefinition>();
	AllSkill->SkillId = TEXT("p52_all");
	AllSkill->ActionType = EBattleActionType::Skill;
	AllSkill->TargetMode = ESkillTargetMode::All;
	USkillDefinition* SingleSkill = NewObject<USkillDefinition>();
	SingleSkill->SkillId = TEXT("p52_single");
	SingleSkill->ActionType = EBattleActionType::Skill;
	const FBattleHUDFrame Frame = UBattleHUDLibrary::BuildHUDFrame(Runtime, ActorId, EnemyId, Torso, {AllSkill, SingleSkill}, nullptr);
	if (!TestTrue(TEXT("P52 행동 4개 이상"), Frame.Actions.Num() >= 4)) return false;
	TestTrue(TEXT("P52 행동 대상 방식 = 스킬 정의"), Frame.Actions[0].TargetMode == ESkillTargetMode::All
		&& Frame.Actions[1].TargetMode == ESkillTargetMode::Single && Frame.Actions[2].TargetMode == ESkillTargetMode::Single);

	// HUD 범위 목록: 부위 선택 + 전체 행동일 때만.
	UBattleTargetingController* Targeting = NewObject<UBattleTargetingController>();
	Targeting->Initialize(Runtime);
	UBattleHUDWidget* HUD = NewObject<UBattleHUDWidget>();
	HUD->InputRuntime = Runtime;
	HUD->InputTargeting = Targeting;
	HUD->SetHUDFrame(Frame);
	TestTrue(TEXT("P52 몸통 선택"), Targeting->SelectPart(EnemyId, Torso) == EBattleTargetSelectionFailure::None);
	HUD->SelectedAttackId = AllSkill->SkillId;
	HUD->TargetingStage = EStage::PartSelect;
	const TArray<FName> Range = HUD->BuildRangePartIds();
	TestTrue(TEXT("P52 HUD 부위 선택 + 전체 = 범위 전부"), Range == Expected);
	TestTrue(TEXT("P52 HUD 범위에 주 부위 포함"), Range.Contains(Targeting->GetSelection().PartId));
	HUD->TargetingStage = EStage::EnemySelect;
	TestTrue(TEXT("P52 HUD 적 선택 단계 = 빈 목록"), HUD->BuildRangePartIds().IsEmpty());
	HUD->TargetingStage = EStage::PartSelect;
	HUD->SelectedAttackId = SingleSkill->SkillId;
	TestTrue(TEXT("P52 HUD 단일 행동 = 빈 목록"), HUD->BuildRangePartIds().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattlePartEffectStackTest, "ProjectTAL.P52.PartEffectStack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattlePartEffectStackTest::RunTest(const FString& Parameters)
{
	using EStage = UBattleHUDWidget::ETargetingStage;
	// P51과 같은 구성: 적 공격자(무기 조건 없음, 항상 명중)가 아군 대상의 Root를 친다.
	const FName RootId(TEXT("Root"));
	const FName HandId(TEXT("Hand"));
	const auto MakePart = [](const FName PartId)
	{
		FPartDefinition Part;
		Part.PartId = PartId;
		Part.DisplayName = FText::FromName(PartId);
		Part.MaxHP = 10000;
		Part.AttackTypes.FindChecked(EAttackType::Blunt).bCanDestroy = true;
		Part.AttackTypes.FindChecked(EAttackType::Blunt).DestructionResistance = 72;
		return Part;
	};
	UUnitDefinition* Attacker = NewObject<UUnitDefinition>();
	Attacker->MaxTotalHP = 100000;
	Attacker->Speed = 100.0f;
	Attacker->Accuracy = 82.0f;
	Attacker->bUsesActionPoints = true;
	Attacker->MaxActionPoints = 50;
	Attacker->InitialActionPoints = 50;
	Attacker->Parts.Add(MakePart(HandId));
	Attacker->InitialTargetPartId = HandId;
	Attacker->Guard.PartId = HandId;
	Attacker->Guard.BaseDamageReduction = 0.5f;
	UUnitDefinition* Target = NewObject<UUnitDefinition>();
	Target->MaxTotalHP = 100000;
	Target->Speed = 11.0f;
	Target->Defense = 10.0f;
	Target->bUsesActionPoints = true;
	Target->MaxActionPoints = 10;
	Target->InitialActionPoints = 10;
	Target->Parts.Add(MakePart(RootId));
	Target->InitialTargetPartId = RootId;
	USkillDefinition* Hit = NewObject<USkillDefinition>();
	Hit->SkillId = TEXT("P52Hit");
	Hit->DisplayName = FText::FromString(TEXT("P52Hit"));
	Hit->AttackType = EAttackType::Blunt;
	Hit->BaseDamage = 20.0f;
	Hit->ActionPointCost = 1;
	Hit->bAlwaysHits = true;
	Hit->UsageParts.PartIds.Add(HandId);

	struct FP52Battle
	{
		UBattleRuntime* Runtime = nullptr;
		FGuid AttackerId;
		TArray<FGuid> TargetIds;
		int32 Round = 0;
	};
	const auto StartBattle = [&](const FGajiCombatEffects& Effects, const int32 TargetCount)
	{
		FP52Battle Battle;
		UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
		UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>(Runtime);
		TArray<FBattleParticipantInput> Targets;
		for (int32 Index = 0; Index < TargetCount; ++Index)
		{
			FBattleParticipantInput& Input = Targets.AddDefaulted_GetRef();
			Input.Definition = Target;
			Input.PartyEquipmentState = Party;
			Input.CharacterId = FGuid::NewGuid();
			Party->RegisterCharacter(Input.CharacterId, Target);
		}
		FBattleParticipantInput AttackerInput;
		AttackerInput.Definition = Attacker;
		AttackerInput.GajiEffects = Effects;
		FGuid ActiveId;
		if (!TestTrue(TEXT("P52 전투 시작"), Runtime->StartBattle(Targets, {AttackerInput}, 52)
			&& Runtime->BeginCurrentActivation(ActiveId, Battle.Round) && ActiveId == Runtime->GetEnemies()[0].UnitInstanceId)) return Battle;
		Battle.Runtime = Runtime;
		Battle.AttackerId = ActiveId;
		for (const FBattleUnitRuntime& Unit : Runtime->GetAllies()) Battle.TargetIds.Add(Unit.UnitInstanceId);
		return Battle;
	};
	const auto Execute = [&](const FP52Battle& Battle, const FGuid& TargetId, const TCHAR* Label)
	{
		FSkillExecutionRequest Request;
		Request.Skill = Hit;
		Request.UnitInstanceId = Battle.AttackerId;
		Request.ExpectedRoundNumber = Battle.Round;
		Request.TargetUnitInstanceId = TargetId;
		Request.TargetPartId = RootId;
		FSkillExecutionResult Result;
		const bool bExecuted = Battle.Runtime->ExecuteSkill(Request, Result);
		return TestTrue(FString::Printf(TEXT("P52 %s 실행(실패 %d/%d)"), Label, int32(Result.Failure), int32(Result.CommitResult.Failure)), bExecuted);
	};
	const auto Effects = [](const FP52Battle& Battle)
	{
		return UBattleHUDLibrary::BuildPartEffects(*Battle.Runtime->FindUnitRuntime(Battle.AttackerId));
	};

	FGajiCombatEffects Focus;
	Focus.FocusBloomPercent = 200;
	Focus.FocusBloomTriggerCount = 3;
	const FGajiNodeDefinition* FocusNode = UGajiSubsystem::FindNodeDefinition(TEXT("MJ_FOCUS_FLOWER"));
	const FP52Battle Battle = StartBattle(Focus, 2);
	if (!Battle.Runtime || !TestNotNull(TEXT("P52 집중 꽃 노드"), FocusNode)) return false;
	const FGuid TargetId = Battle.TargetIds[0];
	TestTrue(TEXT("P52 TC02 스택 0이면 배지 없음"), Effects(Battle).IsEmpty());

	UBattleHUDWidget* HUD = NewObject<UBattleHUDWidget>();
	HUD->InputRuntime = Battle.Runtime;
	HUD->SelectedAttackActor = Battle.AttackerId;
	HUD->TargetingStage = EStage::PartSelect;

	// TC-52-02·06: 스택 1, 적 2마리 같은 부위 ID여도 집중 대상 1개뿐.
	Execute(Battle, TargetId, TEXT("1번째"));
	TArray<FBattleHUDPartEffect> Result = Effects(Battle);
	if (TestEqual(TEXT("P52 TC06 배지 1개"), Result.Num(), 1))
	{
		TestTrue(TEXT("P52 TC02 스택 1·집중 대상 부위"), Result[0].Stack == 1 && Result[0].UnitInstanceId == TargetId
			&& Result[0].PartId == RootId);
	}
	TestEqual(TEXT("P52 TC08 부위 선택 중 보임"), HUD->GetVisiblePartEffects().Num(), 1);
	HUD->TargetingStage = EStage::EnemySelect;
	TestEqual(TEXT("P52 TC08 적 선택 중 보임"), HUD->GetVisiblePartEffects().Num(), 1);
	HUD->TargetingStage = EStage::ActionMenu;
	TestTrue(TEXT("P52 TC08 행동 메뉴에서는 없음"), HUD->GetVisiblePartEffects().IsEmpty());
	HUD->TargetingStage = EStage::PartSelect;
	HUD->SelectedAttackActor = TargetId;
	TestTrue(TEXT("P52 TC08 지금 차례가 공격 유닛이 아니면 없음"), HUD->GetVisiblePartEffects().IsEmpty());
	HUD->SelectedAttackActor = Battle.AttackerId;

	// TC-52-03·05: 스택 2 숫자와 툴팁(현재 상태만, 예측 숫자 없음).
	Execute(Battle, TargetId, TEXT("2번째"));
	Result = HUD->GetVisiblePartEffects();
	if (TestEqual(TEXT("P52 TC03 배지 1개"), Result.Num(), 1))
	{
		TestEqual(TEXT("P52 TC03 스택 2"), Result[0].Stack, 2);
		const FString ToolTip = Result[0].ToolTip.ToString();
		TestTrue(TEXT("P52 TC05 툴팁 집중 2/3·남은 1번·효과"), ToolTip.Contains(TEXT("집중 2/3"))
			&& ToolTip.Contains(TEXT("1번 더")) && ToolTip.Contains(TEXT("효과:")));
		TestEqual(TEXT("P52 TC05 툴팁 = 고정 문구 + 현재 스택만"), ToolTip, FString::Printf(
			TEXT("집중 2/3\n같은 부위에 1번 더 직접 명중하면 발동\n효과: %s"), *FocusNode->EffectText.ToString()));

		// 배지 사각형과 호버(투영은 PIE에서만 되므로 투영 결과를 직접 넣는다).
		const FVector2D Size(1000.0, 1000.0);
		const FVector2D PartTop(400.0, 300.0);
		HUD->ArrangePartEffectBadges({{Result[0], PartTop}}, Size, FVector2D(400.0, 280.0));
		TestTrue(TEXT("P52 TC05 배지 안 좌표 → 호버 0"), HUD->PartEffectBadges.Num() == 1 && HUD->HoveredBadgeIndex == 0);
		TestTrue(TEXT("P52 배지는 부위 상단 위 6px·28px"), HUD->PartEffectBadges.Num() == 1
			&& FMath::IsNearlyEqual(HUD->PartEffectBadges[0].Rect.Bottom, 294.0f)
			&& FMath::IsNearlyEqual(HUD->PartEffectBadges[0].Rect.GetSize().X, 28.0f));
		HUD->ArrangePartEffectBadges({{Result[0], PartTop}}, Size, FVector2D(600.0, 600.0));
		TestEqual(TEXT("P52 TC05 배지 밖 좌표 → 호버 없음"), HUD->HoveredBadgeIndex, int32(INDEX_NONE));
		HUD->ArrangePartEffectBadges({{Result[0], FVector2D(400.0, 800.0)}}, Size, FVector2D(400.0, 780.0));
		TestTrue(TEXT("P52 하단 HUD 영역 부위는 배지 없음"), HUD->PartEffectBadges.IsEmpty() && HUD->HoveredBadgeIndex == INDEX_NONE);
		HUD->ArrangePartEffectBadges({{Result[0], FVector2D(-10.0, 300.0)}}, Size, {});
		TestTrue(TEXT("P52 화면 밖 부위는 배지 없음"), HUD->PartEffectBadges.IsEmpty());

		// TC-52-07: 대상 지정 취소 뒤 갱신하면 배지·호버가 비워진다.
		HUD->ArrangePartEffectBadges({{Result[0], PartTop}}, Size, FVector2D(400.0, 280.0));
		HUD->bAutoTargeted = true;
		HUD->CancelTargeting();
		HUD->UpdatePartEffectBadges(FGeometry(), FVector2D(400.0, 280.0));
		TestTrue(TEXT("P52 TC07 취소 뒤 배지 없음"), HUD->TargetingStage == EStage::ActionMenu
			&& HUD->PartEffectBadges.IsEmpty() && HUD->HoveredBadgeIndex == INDEX_NONE);
		HUD->TargetingStage = EStage::PartSelect;
	}

	// TC-52-04·07: 스택 2에서 발동 → 다음 대상 지정 때 배지 없음.
	Execute(Battle, TargetId, TEXT("3번째 발동"));
	TestTrue(TEXT("P52 TC04 발동 뒤 배지 없음"), HUD->GetVisiblePartEffects().IsEmpty());
	HUD->ArrangePartEffectBadges({{FBattleHUDPartEffect(), FVector2D(400.0, 300.0)}}, FVector2D(1000.0, 1000.0), FVector2D(400.0, 280.0));
	HUD->UpdatePartEffectBadges(FGeometry(), FVector2D(400.0, 280.0));
	TestTrue(TEXT("P52 TC07 스택 0 뒤 갱신하면 배지 없음"), HUD->PartEffectBadges.IsEmpty() && HUD->HoveredBadgeIndex == INDEX_NONE);
	HUD->ArrangePartEffectBadges({{FBattleHUDPartEffect(), FVector2D(400.0, 300.0)}}, FVector2D(1000.0, 1000.0), FVector2D(400.0, 280.0));
	HUD->ShutdownWorldInput();
	TestTrue(TEXT("P52 TC07 입력 종료 뒤 배지 없음"), HUD->PartEffectBadges.IsEmpty() && HUD->HoveredBadgeIndex == INDEX_NONE);

	// TC-52-02: 전환 경로만 습득하면 배지 없음.
	FGajiCombatEffects Switch;
	Switch.SwitchBloomPercent = 140;
	const FP52Battle SwitchBattle = StartBattle(Switch, 1);
	if (SwitchBattle.Runtime && Execute(SwitchBattle, SwitchBattle.TargetIds[0], TEXT("전환")))
	{
		TestTrue(TEXT("P52 TC02 전환 꽃만 = 배지 없음"), Effects(SwitchBattle).IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleHitViewTest, "ProjectTAL.P82.HitView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleHitViewTest::RunTest(const FString& Parameters)
{
	using EStage = UBattleHUDWidget::ETargetingStage;
	using EMenu = UBattleHUDWidget::EMenuButton;
	const FGeometry TickGeometry = FGeometry::MakeRoot(FVector2D(1280.0, 720.0), FSlateLayoutTransform());
	const FGeometry Screen = TickGeometry;
	const bool bSlate = FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer();

	// Runtime 없는 HUD(P20·P53처럼 NewObject만): 피격 함수·Tick이 안전하다.
	{
		UBattleHUDWidget* Bare = NewObject<UBattleHUDWidget>();
		Bare->BeginHitView(FGuid::NewGuid());
		Bare->AddHitAlly(FGuid::NewGuid());
		Bare->NativeTick(TickGeometry, 0.016f);
		TestTrue(TEXT("Runtime 없는 HUD: 피격 2명 유지·이름 칸 '—'·버튼 없음·행 위젯 없음"), Bare->IsPartyHitView()
			&& Bare->BuildAllyInfo() == TEXT("—") && Bare->BuildMenuButtons().IsEmpty() && Bare->HitDiagrams.IsEmpty()
			&& Bare->HitRowUnitIds.Num() == 2);
	}

	// 실제 Runtime 2:1(P57과 같은 구성). 아군 A(속도 100) → 적 E(50) → 아군 B(1).
	const FName HandIds[3] = {TEXT("p82_hand_a"), TEXT("p82_hand_b"), TEXT("p82_hand_c")};
	UUnitDefinition* Attacker = NewObject<UUnitDefinition>();
	Attacker->MaxTotalHP = 1000;
	Attacker->Speed = 50.0f;
	Attacker->Accuracy = 82.0f;
	Attacker->MaxActionPoints = 10;
	Attacker->InitialActionPoints = 10;
	for (const FName HandId : HandIds)
	{
		FPartDefinition& Part = Attacker->Parts.AddDefaulted_GetRef();
		Part.PartId = HandId;
		Part.MaxHP = 100;
	}
	Attacker->InitialTargetPartId = HandIds[0];
	Attacker->DeathConditions.AddDefaulted_GetRef().Type = EDeathConditionType::TotalHPDepleted;
	USkillDefinition* Blunt3 = NewObject<USkillDefinition>();
	Blunt3->SkillId = TEXT("P82Blunt3");
	Blunt3->DisplayName = FText::FromString(TEXT("P82 3타"));
	Blunt3->AttackType = EAttackType::Blunt;
	Blunt3->BaseDamage = 20.0f;
	Blunt3->ActionPointCost = 1;
	Blunt3->bAlwaysHits = true;
	Blunt3->TargetMode = ESkillTargetMode::Single;
	Blunt3->UsageParts.PartIds = {HandIds[0], HandIds[1], HandIds[2]};
	Blunt3->UsageParts.bUseRemainingPartCountAsHitCount = true;
	USkillDefinition* Basic = NewObject<USkillDefinition>();
	Basic->SkillId = TEXT("p82_basic");
	Basic->DisplayName = FText::FromString(TEXT("기본 공격"));
	Basic->ActionType = EBattleActionType::BasicAttack;
	Basic->AttackType = EAttackType::Blunt;
	Basic->BaseDamage = 10.0f;
	UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
	FBattleParticipantInput EnemyInput;
	EnemyInput.Definition = Attacker;
	UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
	if (!TestTrue(TEXT("2:1 전투 시작"), Runtime->StartBattle({MakeP57AllyInput(MakeP57Ally(TEXT("P57 아군 A"), 100.0f), Party),
		MakeP57AllyInput(MakeP57Ally(TEXT("P57 아군 B"), 1.0f), Party)}, {EnemyInput}, 82))) return false;
	const FGuid AllyA = Runtime->GetAllies()[0].UnitInstanceId;
	const FGuid AllyB = Runtime->GetAllies()[1].UnitInstanceId;
	const FGuid EnemyId = Runtime->GetEnemies()[0].UnitInstanceId;
	const auto EndActivation = [Runtime](const FGuid& UnitId, const int32 Round)
	{
		FBattleActionRequest Request;
		Request.UnitInstanceId = UnitId;
		Request.ExpectedRoundNumber = Round;
		Request.Type = EBattleActionType::EndActivation;
		FActionCommitResult Result;
		return Runtime->ExecuteBasicAction(Request, Result);
	};

	UBattleHUDWidget* HUD = NewObject<UBattleHUDWidget>();
	const TSharedRef<SWidget> Root = HUD->BuildLayout(SNew(SBox));
	if (!TestTrue(TEXT("도식·피격 행 생성"), HUD->BodyDiagram.IsValid() && HUD->HitDiagramRow.IsValid())) return false;
	HUD->InputRuntime = Runtime;
	SBattleBodyDiagram& Big = *HUD->BodyDiagram;
	const FVector2D BigSize(108.0, 144.0);
	const FVector2D SmallSize(72.0, 96.0);
	// 합성 이벤트로 OnMouseMove를 직접 부른다(OS 입력 아님).
	const auto HoverAt = [](SBattleBodyDiagram& Diagram, const FVector2D& Size, const int32 Slot)
	{
		const FVector2D Local = SBattleBodyDiagram::GetSlotRect(Slot).GetCenter() * Size;
		const FPointerEvent Event(0, Local, Local, TSet<FKey>(), EKeys::Invalid, 0.0f, FModifierKeysState());
		Diagram.OnMouseMove(FGeometry::MakeRoot(Size, FSlateLayoutTransform()), Event);
	};
	struct FTip { FString Person, Name, HP; float Fraction = 0.0f; };
	FTip Tip;
	const auto Read = [HUD](FTip& Out)
	{
		FText Person, Name, HP;
		if (!HUD->ReadHoveredPart(&Person, &Name, &HP, &Out.Fraction, nullptr)) return false;
		Out.Person = Person.ToString();
		Out.Name = Name.ToString();
		Out.HP = HP.ToString();
		return true;
	};
	// 보임 속성은 Prepass 때 갱신되므로 먼저 Prepass한다(Slate 렌더러가 없으면 검사 불가).
	const auto RowVisibility = [HUD, &Root, bSlate]()
	{
		if (bSlate) Root->SlatePrepass(1.0f);
		return HUD->HitDiagramRow->GetVisibility();
	};
	// 기존 [큰 도식][아군 정보] 층(큰 도식 SBox의 부모).
	const auto BigLayerCollapsed = [HUD, &Root, bSlate]()
	{
		if (bSlate) Root->SlatePrepass(1.0f);
		const TSharedPtr<SWidget> Box = HUD->BodyDiagram->GetParentWidget();
		const TSharedPtr<SWidget> Layer = Box ? Box->GetParentWidget() : nullptr;
		return Layer && Layer->GetVisibility() == EVisibility::Collapsed;
	};

	// A 차례: 큰 도식 A 오른팔 호버.
	FGuid ActiveId;
	int32 Round = 0;
	if (!TestTrue(TEXT("A 차례"), Runtime->BeginCurrentActivation(ActiveId, Round) && ActiveId == AllyA)) return false;
	HUD->SetHUDFrame(UBattleHUDLibrary::BuildHUDFrame(Runtime, AllyA, FGuid(), NAME_None, {Basic}, nullptr));
	HUD->RefreshDiagram();
	HoverAt(Big, BigSize, P57RightArmSlot);
	TestTrue(TEXT("A 차례: 툴팁 첫 줄 인물명 A·오른팔"), Read(Tip) && Tip.Person == TEXT("P57 아군 A") && Tip.Name == TEXT("오른팔")
		&& Tip.HP == TEXT("HP 100/100"));
	TestEqual(TEXT("A 차례 기본 버튼 5개"), HUD->BuildMenuButtons().Num(), 5);

	// TC-피격-01: 적 차례에 B 단일 피격.
	if (!TestTrue(TEXT("A 종료 → E 차례"), EndActivation(AllyA, Round) && Runtime->BeginCurrentActivation(ActiveId, Round)
		&& ActiveId == EnemyId)) return false;
	HUD->SetTurnReady(false);
	HUD->BeginHitView(AllyB);
	HUD->RefreshDiagram();
	TestTrue(TEXT("TC-01 큰 도식 = B"), HUD->DiagramUnitId == AllyB && Big.GetUnit().UnitInstanceId == AllyB);
	TestTrue(TEXT("TC-01 열린 툴팁 = B 이름·B 오른팔 값"), Read(Tip) && Tip.Person == TEXT("P57 아군 B") && Tip.Name == TEXT("오른팔")
		&& Tip.HP == TEXT("HP 100/100"));
	const FString HitInfo = HUD->BuildAllyInfo();
	TestTrue(TEXT("TC-01 왼쪽 칸 = B 이름만(HP·행동력 없음)"), HitInfo == TEXT("P57 아군 B")
		&& HUD->AllyInfoText->GetText().ToString() == HitInfo && !HitInfo.Contains(TEXT("HP")) && !HitInfo.Contains(TEXT("행동력")));
	TestTrue(TEXT("TC-01 2명 행 숨김·큰 도식 층 보임"), RowVisibility() == EVisibility::Collapsed && !BigLayerCollapsed());

	// TC-피격-04: 피격 중에는 bTurnReady=true여도 버튼이 없고 입력을 무시한다.
	HUD->bTurnReady = true;
	TestTrue(TEXT("TC-04 피격 중 버튼 데이터 없음"), HUD->BuildMenuButtons().IsEmpty());
	UBattleHUDWidget::FMenuButton AttackButton;
	AttackButton.Kind = EMenu::Attack;
	AttackButton.Type = EBattleActionType::BasicAttack;
	AttackButton.SkillId = Basic->SkillId;
	AttackButton.bEnabled = true;
	HUD->PressMenuButton(AttackButton);
	UBattleHUDWidget::FMenuButton SkillButton;
	SkillButton.Kind = EMenu::SkillMenu;
	SkillButton.bEnabled = true;
	HUD->PressMenuButton(SkillButton);
	TestTrue(TEXT("TC-04 공격·스킬 버튼 입력 무시"), HUD->TargetingStage == EStage::ActionMenu && !HUD->bSkillMenu
		&& HUD->SelectedAttackId.IsNone());
	TestEqual(TEXT("TC-04 안내 문구"), HUD->BuildGuide(), FString(TEXT("피격 중")));
	HUD->RefreshControls();
	TestEqual(TEXT("TC-04 실제 버튼 줄 비어 있음"), HUD->ButtonRow->GetChildren()->Num(), 0);
	HUD->bTurnReady = false;

	// TC-피격-02: 2명 피격 → 작은 도식 2개 행.
	HUD->AddHitAlly(AllyA);
	HUD->RefreshDiagram();
	TestTrue(TEXT("TC-02 2명 행 보임·큰 도식 층 숨김"), HUD->IsPartyHitView() && RowVisibility() == EVisibility::Visible
		&& BigLayerCollapsed());
	bool bRowData = HUD->HitDiagrams.Num() == 2 && HUD->HitRowUnitIds.Num() == 2 && HUD->HitDiagramRow->GetChildren()->Num() == 2
		&& HUD->HitRowUnitIds.Contains(AllyA) && HUD->HitRowUnitIds.Contains(AllyB);
	for (int32 Index = 0; bRowData && Index < 2; ++Index)
	{
		bRowData = HUD->HitDiagrams[Index]->GetUnit().UnitInstanceId == HUD->HitRowUnitIds[Index]
			&& HUD->HitDiagrams[Index]->GetUnit().BodyDiagramPartIds == TArray<FName>(P57PartIds, 6);
	}
	TestTrue(TEXT("TC-02 작은 도식 2개 = 각 아군 데이터"), bRowData);
	TestFalse(TEXT("TC-02 숨은 큰 도식의 호버는 툴팁에 쓰지 않음"), Read(Tip));
	if (!bRowData) return false;
	const SBattleBodyDiagram* FirstSmall = HUD->HitDiagrams[0].Get();
	HUD->AddHitAlly(AllyA);
	TestTrue(TEXT("같은 아군 재피격은 목록·행 그대로"), HUD->HitAllyIds.Num() == 2 && HUD->HitDiagrams[0].Get() == FirstSmall);

	// TC-피격-05: 작은 도식 B 오른팔 호버.
	SBattleBodyDiagram& SmallB = *HUD->HitDiagrams[HUD->HitRowUnitIds.IndexOfByKey(AllyB)];
	HoverAt(SmallB, SmallSize, P57RightArmSlot);
	TestTrue(TEXT("TC-05 작은 도식 B 오른팔 툴팁"), Read(Tip) && Tip.Person == TEXT("P57 아군 B") && Tip.Name == TEXT("오른팔")
		&& Tip.HP == TEXT("HP 100/100"));

	// TC-피격-06: 툴팁을 연 채 B 오른팔에 필중 3타. 알림은 HP 변경 전에 오므로 한 박자 늦다(57 H2-05와 같음).
	TArray<FString> HitHP;
	const FDelegateHandle HitHandle = Runtime->OnUnitHit.AddLambda([&](const FGuid UnitId, const FName PartId)
	{
		HUD->RefreshDiagram();
		FTip HitTip;
		HitHP.Add(UnitId == AllyB && PartId == P57PartIds[P57RightArmSlot] && Read(HitTip) && HitTip.Person == TEXT("P57 아군 B")
			? HitTip.HP : FString());
	});
	FSkillExecutionRequest Request;
	Request.Skill = Blunt3;
	Request.UnitInstanceId = EnemyId;
	Request.ExpectedRoundNumber = Round;
	Request.TargetUnitInstanceId = AllyB;
	Request.TargetPartId = P57PartIds[P57RightArmSlot];
	FSkillExecutionResult Result;
	const bool bExecuted = Runtime->ExecuteSkill(Request, Result);
	Runtime->OnUnitHit.Remove(HitHandle);
	if (!TestTrue(TEXT("TC-06 3타 실행"), bExecuted)) return false;
	FPartRuntime ArmAfter;
	Runtime->GetPartRuntime(AllyB, P57PartIds[P57RightArmSlot], ArmAfter);
	const int32 Lost = 100 - ArmAfter.CurrentHP;
	const int32 PerHit = Lost / 3;
	if (TestTrue(TEXT("TC-06 3타 모두 같은 피해로 명중"), HitHP.Num() == 3 && PerHit > 0 && Lost == PerHit * 3))
	{
		for (int32 Index = 0; Index < 3; ++Index)
		{
			TestEqual(FString::Printf(TEXT("TC-06 %d타 알림 시점 작은 도식 툴팁 HP"), Index + 1), HitHP[Index],
				FString::Printf(TEXT("HP %d/100"), 100 - PerHit * Index));
		}
	}
	HUD->RefreshDiagram();
	TestTrue(TEXT("TC-06 실행 뒤 툴팁 HP = 최종값"), Read(Tip) && Tip.HP == FString::Printf(TEXT("HP %d/100"), ArmAfter.CurrentHP));
	const SBattleBodyDiagram* Hovered = HUD->GetHoveredDiagram();
	TestTrue(TEXT("TC-06 상태색 반영(초록에서 바뀜)"), Hovered && Hovered->GetHoveredPart()
		&& UBattleHUDLibrary::GetPartCondition(*Hovered->GetHoveredPart()) != EBattleHUDPartCondition::Healthy);

	// 커서 아래 갱신: 단일 → 2명 행 전환 뒤 같은 화면 좌표가 그 아래 작은 도식 부위를 읽는다. 숨은 큰 도식 호버는 지운다.
	if (bSlate)
	{
		HUD->BeginHitView(AllyB);
		HUD->RefreshDiagram();
		Root->SlatePrepass(1.0f);
		FGeometry BigGeometry;
		if (TestTrue(TEXT("커서: 큰 도식 배치 찾음"), FindP57Geometry(Root, Screen, HUD->BodyDiagram.Get(), BigGeometry)))
		{
			// 몸통 칸 중심: 작은 도식에서도 칸 안에 들도록 고른 좌표.
			const FVector2D Cursor = BigGeometry.LocalToAbsolute(SBattleBodyDiagram::GetSlotRect(1).GetCenter() * BigGeometry.GetLocalSize());
			Big.UpdateHover(BigGeometry, Cursor);
			TestTrue(TEXT("커서: 단일 피격 큰 도식 몸통"), Read(Tip) && Tip.Person == TEXT("P57 아군 B") && Tip.Name == TEXT("몸통"));
			HUD->AddHitAlly(AllyA);
			HUD->RefreshDiagram();
			Root->SlatePrepass(1.0f);
			bool bUnder = false;
			for (const TSharedPtr<SBattleBodyDiagram>& Small : HUD->HitDiagrams)
			{
				FGeometry SmallGeometry;
				if (!FindP57Geometry(Root, Screen, Small.Get(), SmallGeometry)) continue;
				const int32 Slot = SBattleBodyDiagram::FindSlotAt(SmallGeometry.AbsoluteToLocal(Cursor), SmallGeometry.GetLocalSize());
				if (Slot == INDEX_NONE) continue;
				Small->UpdateHover(SmallGeometry, Cursor);
				bUnder = Read(Tip) && Tip.Person == Small->GetUnit().Name.ToString() && Small->GetHoveredPart()
					&& Small->GetHoveredPart()->PartId == Small->GetUnit().BodyDiagramPartIds[Slot];
				break;
			}
			TestTrue(TEXT("커서: 2명 행 전환 뒤 같은 좌표 → 그 아래 작은 도식 부위"), bUnder);
			HUD->UpdateDiagramHover(Cursor);
			TestNull(TEXT("커서: 숨은 큰 도식 호버 지움"), Big.GetHoveredPart());
		}

		// 배치: 1280×720에서 이름이 긴 아군 4명 행의 작은 도식이 72×96이고 하단 막대·왼쪽 칸 안에 있다.
		UPartyEquipmentState* Party4 = NewObject<UPartyEquipmentState>();
		TArray<FBattleParticipantInput> Four;
		for (int32 Index = 0; Index < 4; ++Index) Four.Add(MakeP57AllyInput(MakeP57Ally(TEXT("가나다라마바사아"), 100.0f - Index), Party4));
		UBattleRuntime* Runtime4 = NewObject<UBattleRuntime>();
		if (TestTrue(TEXT("배치: 4:1 전투 시작"), Runtime4->StartBattle(Four, {EnemyInput}, 82)))
		{
			UBattleHUDWidget* LayoutHUD = NewObject<UBattleHUDWidget>();
			const TSharedRef<SWidget> LayoutRoot = LayoutHUD->BuildLayout(SNew(SBox));
			LayoutHUD->InputRuntime = Runtime4;
			LayoutHUD->BeginHitView(Runtime4->GetAllies()[0].UnitInstanceId);
			for (int32 Index = 1; Index < 4; ++Index) LayoutHUD->AddHitAlly(Runtime4->GetAllies()[Index].UnitInstanceId);
			LayoutHUD->RefreshDiagram();
			LayoutRoot->SlatePrepass(1.0f);
			FGeometry Bar, Guide;
			if (TestTrue(TEXT("배치: 막대·가운데 칸 찾음"), LayoutHUD->HitDiagrams.Num() == 4
				&& FindP57Geometry(LayoutRoot, Screen, LayoutHUD->BottomBar.Get(), Bar)
				&& FindP57Geometry(LayoutRoot, Screen, LayoutHUD->GuideText.Get(), Guide)))
			{
				const FSlateRect BarRect = Bar.GetLayoutBoundingRect();
				const double CenterLeft = Guide.GetLayoutBoundingRect().Left;
				for (int32 Index = 0; Index < 4; ++Index)
				{
					FGeometry SmallGeometry;
					const bool bFound = FindP57Geometry(LayoutRoot, Screen, LayoutHUD->HitDiagrams[Index].Get(), SmallGeometry);
					const FSlateRect Rect = SmallGeometry.GetLayoutBoundingRect();
					TestTrue(FString::Printf(TEXT("배치: 작은 도식 %d 크기 72×96"), Index), bFound && Rect.GetSize().Equals(SmallSize, 0.5));
					TestTrue(FString::Printf(TEXT("배치: 작은 도식 %d 하단 막대·왼쪽 칸 안"), Index), bFound && Rect.Left >= BarRect.Left
						&& Rect.Top >= BarRect.Top && Rect.Bottom <= BarRect.Bottom && Rect.Right <= CenterLeft);
				}
			}
		}
	}
	else AddError(TEXT("Slate 렌더러가 없어 커서·배치 검사를 실행할 수 없음"));

	// TC-피격-07: 복귀. 지금은 E 차례·2명 피격.
	HUD->SetTurnReady(true);
	HUD->NativeTick(TickGeometry, 0.016f);
	TestTrue(TEXT("TC-07 적 재생 끝(적 차례) Tick → 피격 표시 유지"), HUD->IsPartyHitView());
	if (!TestTrue(TEXT("E 종료 → B 차례"), EndActivation(EnemyId, Round) && Runtime->BeginCurrentActivation(ActiveId, Round)
		&& ActiveId == AllyB)) return false;
	HUD->SetHUDFrame(UBattleHUDLibrary::BuildHUDFrame(Runtime, AllyB, FGuid(), NAME_None, {Basic}, nullptr));
	// bTurnReady는 이미 true라 SetTurnReady(true)는 조기 반환한다. Tick이 복귀시킨다.
	HUD->NativeTick(TickGeometry, 0.016f);
	TestTrue(TEXT("TC-07 아군 차례 입력 열림 Tick → 피격 표시 끝·행 정리"), !HUD->IsHitView() && HUD->HitDiagrams.IsEmpty()
		&& HUD->HitDiagramRow->GetChildren()->Num() == 0);
	TestTrue(TEXT("TC-07 큰 도식 = 새 아군 B·큰 도식 층 보임"), HUD->DiagramUnitId == AllyB && Big.GetUnit().UnitInstanceId == AllyB
		&& !BigLayerCollapsed());
	TestTrue(TEXT("TC-07 왼쪽 칸 HP 복귀"), HUD->BuildAllyInfo().Contains(TEXT("HP")) && HUD->AllyInfoText->GetText().ToString().Contains(TEXT("HP")));
	TestEqual(TEXT("TC-07 실제 버튼 줄 = 기본 버튼 5개"), HUD->ButtonRow->GetChildren()->Num(), 5);
	HUD->SetTurnReady(false);
	HUD->BeginHitView(AllyA);
	HUD->NativeTick(TickGeometry, 0.016f);
	TestTrue(TEXT("TC-07 아군 차례라도 bTurnReady=false Tick → 유지"), HUD->IsHitView());
	HUD->SetTurnReady(true);
	HUD->NativeTick(TickGeometry, 0.016f);
	TestFalse(TEXT("TC-07 입력이 열리면 복귀"), HUD->IsHitView());

	// ShutdownWorldInput은 피격 목록과 행 자식까지 정리한다.
	HUD->BeginHitView(AllyB);
	HUD->AddHitAlly(AllyA);
	HUD->ShutdownWorldInput();
	TestTrue(TEXT("ShutdownWorldInput 뒤 피격 목록·작은 도식·행 자식 없음"), HUD->HitAllyIds.IsEmpty() && HUD->HitDiagrams.IsEmpty()
		&& HUD->HitDiagramRow->GetChildren()->Num() == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleHitOrderTest, "ProjectTAL.P82.HitOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleHitOrderTest::RunTest(const FString& Parameters)
{
	// 부위 core 하나인 외형(P81과 같은 방식).
	const auto MakeVisual = [](const TCHAR* Name)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->DisplayName = FText::FromString(Name);
		Unit->MaxTotalHP = 10;
		Unit->InitialTargetPartId = TEXT("core");
		FPartDefinition& Core = Unit->Parts.AddDefaulted_GetRef();
		Core.PartId = TEXT("core");
		Core.MaxHP = 10;
		Core.bCorePart = true;
		Core.VisualPartIds = {TEXT("core")};
		Unit->PartSelectionLayers.AddDefaulted_GetRef().PartIds = {TEXT("core")};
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
	UUnitVisualDefinition* EnemyVisual = MakeVisual(TEXT("P82 적"));
	const FVector EnemyLocation(0.0, -600.0, 0.0);
	// 손으로 만든 구도 1(적 1명). 위치·yaw만 바꾼다.
	const auto MakeEncounter = [EnemyVisual, EnemyLocation](const FVector& Location, const double Yaw)
	{
		UBattleEncounterDefinition* Encounter = NewObject<UBattleEncounterDefinition>();
		Encounter->StageMap = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Engine/Transient.TransientWorld")));
		Encounter->SlotLayout = NewObject<UBattleSlotLayoutDefinition>();
		Encounter->UnitLayout = NewObject<UBattleUnitLayoutDefinition>();
		Encounter->OverallCamera.Location = Location;
		Encounter->OverallCamera.Rotation = FRotator(0.0, Yaw, 0.0);
		Encounter->OverallCamera.Projection = ECameraProjectionMode::Perspective;
		Encounter->OverallCamera.FOV = 50.0f;
		Encounter->OverallCamera.OrthoWidth = 1200.0f;
		FBattleSlotPosition& Slot = Encounter->SlotLayout->Slots.AddDefaulted_GetRef();
		Slot.SlotId.Side = EBattleSide::Enemy;
		Slot.SlotId.Index = 0;
		Slot.Position = EnemyLocation;
		FBattleUnitPlacement& Unit = Encounter->UnitLayout->Units.AddDefaulted_GetRef();
		Unit.SlotId = Slot.SlotId;
		Unit.RelativeTransform = FTransform::Identity;
		Encounter->EnemyVisuals.Add(EnemyVisual);
		Encounter->FocusCameras.Add(Encounter->OverallCamera);
		return Encounter;
	};
	// 아군 슬롯 위치마다 앵커를 둔 월드·Runtime·Presentation. Allies는 슬롯 번호 순서.
	struct FScene
	{
		UWorld* World = nullptr;
		UBattleRuntime* Runtime = nullptr;
		UBattlePresentation* Presentation = nullptr;
		ABattleCameraActor* Camera = nullptr;
		TArray<FGuid> Allies;
		FGuid Enemy;
	};
	const auto OpenScene = [&MakeVisual, EnemyVisual, EnemyLocation](const TArray<FVector>& AllyLocations)
	{
		FScene Scene;
		UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
		TArray<FBattleParticipantInput> AllyInputs;
		TArray<UUnitVisualDefinition*> Visuals = {EnemyVisual};
		for (int32 Index = 0; Index < AllyLocations.Num(); ++Index)
		{
			Visuals.Add(MakeVisual(*FString::Printf(TEXT("P82 아군%d"), Index)));
			AllyInputs.Add(MakeP57AllyInput(Visuals.Last()->UnitDefinition, Party));
		}
		FBattleParticipantInput EnemyInput;
		EnemyInput.Definition = EnemyVisual->UnitDefinition;
		Scene.Runtime = NewObject<UBattleRuntime>();
		if (!Scene.Runtime->StartBattle(AllyInputs, {EnemyInput}, 82)) return Scene;
		Scene.Allies.SetNum(AllyLocations.Num());
		for (const FBattleUnitRuntime& Ally : Scene.Runtime->GetAllies())
		{
			if (Scene.Allies.IsValidIndex(Ally.SlotId.Index)) Scene.Allies[Ally.SlotId.Index] = Ally.UnitInstanceId;
		}
		Scene.Enemy = Scene.Runtime->GetEnemies()[0].UnitInstanceId;
		Scene.World = UWorld::CreateWorld(EWorldType::Game, false);
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(Scene.World);
		Scene.World->InitializeActorsForPlay(FURL());
		const auto AddAnchor = [&Scene](const EBattleSide Side, const int32 Index, const FVector& Location)
		{
			ABattleSlotAnchor* Anchor = Scene.World->SpawnActor<ABattleSlotAnchor>();
			Anchor->SlotId.Side = Side;
			Anchor->SlotId.Index = Index;
			Anchor->SetActorLocation(Location);
		};
		for (int32 Index = 0; Index < AllyLocations.Num(); ++Index) AddAnchor(EBattleSide::Ally, Index, AllyLocations[Index]);
		AddAnchor(EBattleSide::Enemy, 0, EnemyLocation);
		TArray<FBattleUnitViewSpawnRequest> Requests;
		for (const TArray<FBattleUnitRuntime>* Side : {&Scene.Runtime->GetAllies(), &Scene.Runtime->GetEnemies()})
		{
			for (const FBattleUnitRuntime& Unit : *Side)
			{
				FBattleUnitViewSpawnRequest& Spawn = Requests.AddDefaulted_GetRef();
				Spawn.UnitInstanceId = Unit.UnitInstanceId;
				UUnitVisualDefinition* const* Visual = Visuals.FindByPredicate([&Unit](const UUnitVisualDefinition* Candidate)
				{
					return Candidate->UnitDefinition == Unit.Definition;
				});
				Spawn.VisualDefinition = Visual ? *Visual : nullptr;
				Spawn.ViewActorClass = ABattleUnitViewActor::StaticClass();
			}
		}
		Scene.Presentation = NewObject<UBattlePresentation>();
		FBattlePresentationInitResult InitResult;
		Scene.Presentation->Initialize(Scene.World, Scene.Runtime, Requests, InitResult);
		Scene.Camera = Scene.World->SpawnActor<ABattleCameraActor>();
		return Scene;
	};
	const auto CloseScene = [](FScene& Scene)
	{
		if (Scene.Presentation) Scene.Presentation->Shutdown();
		if (!Scene.World) return;
		GEngine->DestroyWorldContext(Scene.World);
		Scene.World->DestroyWorld(false);
	};

	// TC-피격-03 보조: 손 앵커 A0(X −20)·A1(X −280).
	{
		FScene Scene = OpenScene({FVector(-20.0, 190.0, 0.0), FVector(-280.0, 190.0, 0.0)});
		if (TestTrue(TEXT("손 앵커: Presentation 준비"), Scene.Presentation && Scene.Presentation->IsReady() && Scene.Allies.Num() == 2
			&& Scene.Allies[0].IsValid() && Scene.Allies[1].IsValid()))
		{
			const FGuid A0 = Scene.Allies[0];
			const FGuid A1 = Scene.Allies[1];
			TArray<FGuid> Order = {A0, A1};
			Scene.Presentation->SortUnitsLeftToRight(Order);
			TestTrue(TEXT("구도 값이 없으면 들어온 순서"), Order == TArray<FGuid>{A0, A1});
			if (TestTrue(TEXT("yaw −90 구도 1 적용"), Scene.Presentation->AttachCamera(Scene.Camera, MakeEncounter(FVector(0.0, 800.0, 100.0), -90.0))))
			{
				Order = {A0, A1};
				Scene.Presentation->SortUnitsLeftToRight(Order);
				TestTrue(TEXT("yaw −90 → {A1, A0}"), Order == TArray<FGuid>{A1, A0});
				const FGuid Ghost = FGuid::NewGuid();
				Order = {Ghost, A0, A1};
				Scene.Presentation->SortUnitsLeftToRight(Order);
				TestTrue(TEXT("View 없는 유닛은 뒤"), Order == TArray<FGuid>{A1, A0, Ghost});
			}
			if (TestTrue(TEXT("yaw +90 구도 1 적용"), Scene.Presentation->AttachCamera(Scene.Camera, MakeEncounter(FVector(0.0, -800.0, 100.0), 90.0))))
			{
				Order = {A1, A0};
				Scene.Presentation->SortUnitsLeftToRight(Order);
				TestTrue(TEXT("yaw +90 → {A0, A1}"), Order == TArray<FGuid>{A0, A1});
			}

			// Presentation 경로: 적 행동 대상 A0 + 맞은 A1 → HUD 피격 2명, 행은 구도 1 순서.
			if (TestTrue(TEXT("yaw −90 구도 1 다시 적용"), Scene.Presentation->AttachCamera(Scene.Camera, MakeEncounter(FVector(0.0, 800.0, 100.0), -90.0))))
			{
				UBattleHUDWidget* HUD = NewObject<UBattleHUDWidget>();
				HUD->InputRuntime = Scene.Runtime;
				HUD->InputPresentation = Scene.Presentation;
				Scene.Presentation->SetDamageHUD(HUD);
				Scene.Presentation->HandleActionPrepared(Scene.Enemy, A0, TEXT("core"));
				TestTrue(TEXT("적 행동 시작 → 대상 A0 피격"), HUD->HitAllyIds == TArray<FGuid>{A0} && HUD->BuildGuide() == TEXT("피격 중"));
				Scene.Presentation->HandleUnitHit(A1, TEXT("core"));
				TestTrue(TEXT("맞은 A1 추가·행 순서 = 구도 1 왼쪽→오른쪽"), HUD->HitAllyIds == TArray<FGuid>({A0, A1})
					&& HUD->HitRowUnitIds == TArray<FGuid>({A1, A0}));
				HUD->BeginHitView(FGuid());
				Scene.Presentation->HandleActionPrepared(A0, Scene.Enemy, TEXT("core"));
				Scene.Presentation->HandleUnitHit(Scene.Enemy, TEXT("core"));
				TestFalse(TEXT("아군 행동은 피격 표시를 만들지 않음"), HUD->IsHitView());
				HUD->ShutdownWorldInput();
			}
		}
		CloseScene(Scene);
	}

	// TC-피격-03: 실제 Stage2 Encounter의 구도 1·아군 슬롯 위치.
	UBattleEncounterDefinition* Stage2 = LoadObject<UBattleEncounterDefinition>(nullptr,
		TEXT("/Game/DataAssets/Encounter/DA_Encounter_Stage2.DA_Encounter_Stage2"));
	if (TestNotNull(TEXT("Stage2 Encounter 로드"), Stage2) && TestNotNull(TEXT("Stage2 SlotLayout"), Stage2->SlotLayout.Get()))
	{
		TArray<FVector> AllyPositions;
		for (const FBattleSlotPosition& Slot : Stage2->SlotLayout->Slots)
		{
			if (Slot.SlotId.Side != EBattleSide::Ally || Slot.SlotId.Index < 0) continue;
			if (AllyPositions.Num() <= Slot.SlotId.Index) AllyPositions.SetNumZeroed(Slot.SlotId.Index + 1);
			AllyPositions[Slot.SlotId.Index] = Slot.Position;
		}
		if (TestTrue(TEXT("Stage2 아군 슬롯 2개 이상"), AllyPositions.Num() >= 2))
		{
			FScene Scene = OpenScene(AllyPositions);
			if (TestTrue(TEXT("Stage2: Presentation·구도 1 준비"), Scene.Presentation && Scene.Presentation->IsReady()
				&& Scene.Presentation->AttachCamera(Scene.Camera, Stage2)))
			{
				TArray<FGuid> Order = Scene.Allies;
				Scene.Presentation->SortUnitsLeftToRight(Order);
				// 정렬 구현과 따로, 구도 1 카메라 공간에서 화면 가로 좌표를 계산한다(원근이면 깊이로 나눔).
				const FBattleCameraState& Overall = Stage2->OverallCamera;
				const FRotationMatrix Axes(Overall.Rotation);
				const auto ScreenX = [&](const FGuid& Id)
				{
					const ABattleUnitViewActor* View = Scene.Presentation->GetUnitView(Id);
					const FVector Offset = View ? View->GetActorLocation() - Overall.Location : FVector::ZeroVector;
					const double Right = FVector::DotProduct(Offset, Axes.GetUnitAxis(EAxis::Y));
					return Overall.Projection == ECameraProjectionMode::Perspective
						? Right / FMath::Max(FVector::DotProduct(Offset, Axes.GetUnitAxis(EAxis::X)), UE_KINDA_SMALL_NUMBER) : Right;
				};
				bool bLeftToRight = Order.Num() == Scene.Allies.Num();
				FString Log;
				for (int32 Index = 0; Index < Order.Num(); ++Index)
				{
					if (Index > 0) bLeftToRight &= ScreenX(Order[Index - 1]) <= ScreenX(Order[Index]);
					Log += FString::Printf(TEXT(" 슬롯%d(화면 x %.3f)"), Scene.Allies.IndexOfByKey(Order[Index]), ScreenX(Order[Index]));
				}
				TestTrue(TEXT("Stage2: 정렬 = 구도 1 화면 왼쪽→오른쪽"), bLeftToRight);
				AddInfo(FString::Printf(TEXT("Stage2 피격 행 순서(왼쪽→오른쪽):%s"), *Log));
			}
			CloseScene(Scene);
		}
	}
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
