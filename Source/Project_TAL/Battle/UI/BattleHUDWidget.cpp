#include "BattleHUDWidget.h"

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
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"
#include "Battle/View/BattlePresentation.h"
#include "Battle/View/BattleUnitViewActor.h"
#include "Battle/Targeting/BattleTargetingController.h"
#include "Battle/Runtime/BattleRuntime.h"
#include "Components/InputComponent.h"
#include "GameFramework/PlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"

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
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	UVerticalBox* Panel = WidgetTree->ConstructWidget<UVerticalBox>();
	WidgetTree->RootWidget = Scroll;
	Scroll->AddChild(Panel);
	Summary = WidgetTree->ConstructWidget<UTextBlock>();
	PrimaryLabel = WidgetTree->ConstructWidget<UTextBlock>();
	PrimaryBar = WidgetTree->ConstructWidget<UProgressBar>();
	FeedbackText = WidgetTree->ConstructWidget<UTextBlock>();
	Panel->AddChild(Summary);
	Panel->AddChild(PrimaryLabel);
	Panel->AddChild(PrimaryBar);
	Panel->AddChild(FeedbackText);
	Summary->SetAutoWrapText(true);
	FeedbackText->SetAutoWrapText(true);
	SAssignNew(SelectionControls, SVerticalBox);
	RefreshDisplay();
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(0.7f)[SNew(SSpacer).Visibility(EVisibility::HitTestInvisible)]
		+ SVerticalBox::Slot().FillHeight(0.3f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SelectionControls.ToSharedRef()]
			+ SVerticalBox::Slot().FillHeight(1.0f)[Super::RebuildWidget()]
		];
}

void UBattleHUDWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	SelectionControls.Reset();
}

void UBattleHUDWidget::RefreshControls()
{
	if (!SelectionControls) return;
	static const FTextBlockStyle ButtonTextStyle = FTextBlockStyle(FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
		.SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 16));
	SelectionControls->ClearChildren();
	TSharedRef<SHorizontalBox> Units = SNew(SHorizontalBox);
	for (const FBattleHUDUnit& Unit : DisplayedFrame.Enemies)
	{
		Units->AddSlot().AutoWidth().Padding(2.0f)
		[
			SNew(SButton).TextStyle(&ButtonTextStyle).IsEnabled(!Unit.bDead)
			.Text(FText::FromString(FString::Printf(TEXT("%s%s [%s]"),
				Unit.UnitInstanceId == DisplayedFrame.SelectedEnemy.UnitInstanceId ? TEXT("▶ ") : TEXT(""),
				*Unit.Name.ToString(), *Unit.UnitInstanceId.ToString().Left(8))))
			.OnClicked_Lambda([WeakThis = TWeakObjectPtr<UBattleHUDWidget>(this), Id = Unit.UnitInstanceId]()
			{
				if (UBattleHUDWidget* Widget = WeakThis.Get()) Widget->OnUnitSelected.Broadcast(Id);
				return FReply::Handled();
			})
		];
	}
	SelectionControls->AddSlot().AutoHeight()[Units];
	TSharedRef<SHorizontalBox> Parts = SNew(SHorizontalBox);
	for (const FBattleHUDPart& Part : DisplayedFrame.SelectedEnemy.Parts)
	{
		if (Part.State == EPartState::Severed) continue;
		Parts->AddSlot().AutoWidth().Padding(2.0f)
		[
			SNew(SButton).TextStyle(&ButtonTextStyle).IsEnabled(!DisplayedFrame.SelectedEnemy.bDead && Part.State != EPartState::Severed)
			.Text(FText::FromString(FString::Printf(TEXT("%s%s%s"),
				Part.PartId == DisplayedFrame.SelectedPartId ? TEXT("▶ ") : TEXT(""),
				*(Part.Name.IsEmpty() ? Part.PartId.ToString() : Part.Name.ToString()), Part.bProtected ? TEXT(" (보호됨)") : TEXT(""))))
			.OnClicked_Lambda([WeakThis = TWeakObjectPtr<UBattleHUDWidget>(this), Id = Part.PartId]()
			{
				if (UBattleHUDWidget* Widget = WeakThis.Get()) Widget->OnPartSelected.Broadcast(Id);
				return FReply::Handled();
			})
		];
	}
	SelectionControls->AddSlot().AutoHeight()[Parts];
	const FBattleHUDAction* SelectedAttack = DisplayedFrame.Actions.FindByPredicate([this](const auto& Action)
	{
		return !SelectedAttackId.IsNone() && Action.SkillId == SelectedAttackId;
	});
	SelectionControls->AddSlot().AutoHeight()[SNew(STextBlock).TextStyle(&ButtonTextStyle)
		.Text(FText::FromString(SelectedAttack ? FString::Printf(TEXT("선택 공격: %s / 부위 클릭 후 F 실행"), *SelectedAttack->Name.ToString())
			: TEXT("공격과 부위를 선택한 뒤 F 실행")))];
	for (const FBattleHUDAction& Action : DisplayedFrame.Actions)
	{
		TSharedRef<SHorizontalBox> ActionRow = SNew(SHorizontalBox);
		if ((Action.Type == EBattleActionType::BasicAttack || Action.Type == EBattleActionType::Skill) && !Action.SkillId.IsNone())
		{
			const bool bAllyTurn = DisplayedFrame.Allies.ContainsByPredicate([this](const auto& Unit)
			{
				return Unit.UnitInstanceId == DisplayedFrame.CurrentUnitInstanceId && !Unit.bDead;
			});
			ActionRow->AddSlot().AutoWidth()[SNew(SButton).TextStyle(&ButtonTextStyle).IsEnabled(bAllyTurn)
				.Text(FText::FromString(Action.SkillId == SelectedAttackId ? TEXT("선택됨") : TEXT("선택")))
				.OnClicked_Lambda([WeakThis = TWeakObjectPtr<UBattleHUDWidget>(this), Id = Action.SkillId]()
				{
					if (UBattleHUDWidget* Widget = WeakThis.Get()) Widget->SelectAttack(Id);
					return FReply::Handled();
				})];
		}
		ActionRow->AddSlot().FillWidth(1.0f)
		[
			SNew(SButton).TextStyle(&ButtonTextStyle).Text(Action.Name).IsEnabled(Action.bAvailable).ToolTipText(Action.Reason)
			.OnClicked_Lambda([WeakThis = TWeakObjectPtr<UBattleHUDWidget>(this), Id = Action.SkillId, Type = Action.Type]()
			{
				if (UBattleHUDWidget* Widget = WeakThis.Get())
				{
					if (Type == EBattleActionType::BasicAttack) Widget->OnBasicAttackRequested.Broadcast(Id);
					else if (Type == EBattleActionType::Skill) Widget->OnSkillRequested.Broadcast(Id);
					else Widget->OnBasicActionRequested.Broadcast(Type);
				}
				return FReply::Handled();
			})
		];
		SelectionControls->AddSlot().AutoHeight()[ActionRow];
	}
}

void UBattleHUDWidget::SetHUDFrame(const FBattleHUDFrame& Frame)
{
	if (Frame.CurrentUnitInstanceId != SelectedAttackActor || Frame.RoundNumber != SelectedAttackRound)
	{
		SelectedAttackId = NAME_None;
		SelectedAttackActor.Invalidate();
		SelectedAttackRound = 0;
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
	BattleInput->BindKey(EKeys::F, IE_Pressed, this, &UBattleHUDWidget::ConfirmAttack);
	BattleInput->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &UBattleHUDWidget::SelectWorldPart);
	for (const FKey Key : {EKeys::W, EKeys::A, EKeys::S, EKeys::D})
	{
		BattleInput->BindKey(Key, IE_Pressed, this, &UBattleHUDWidget::MoveSelectedPart);
	}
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
}

void UBattleHUDWidget::NativeDestruct()
{
	ShutdownWorldInput();
	DamageNumbers.Reset();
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
	const FGeometry PlayerGeometry = UWidgetLayoutLibrary::GetPlayerScreenWidgetGeometry(Player);
	const auto FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	for (const FDamageNumber& Number : DamageNumbers)
	{
		FVector2D Position;
		if (!UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Player, Number.WorldLocation, Position, true)) continue;
		Position = AllottedGeometry.AbsoluteToLocal(PlayerGeometry.LocalToAbsolute(Position));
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

bool UBattleHUDWidget::FindPointerPart(FBattleTargetSelection& Selection) const
{
	FVector Origin, Direction;
	return IsPointerOverBattleWorld() && GetOwningPlayer()->DeprojectMousePositionToWorld(Origin, Direction)
		&& InputPresentation->TraceEnemyPart(Origin, Origin + Direction * 100000.0, Selection);
}

void UBattleHUDWidget::UpdatePointerHighlight()
{
	if (!InputPresentation || !InputTargeting) return;
	FBattleTargetSelection Hover;
	InputPresentation->HighlightSelection(FindPointerPart(Hover) ? Hover : InputTargeting->GetSelection());
}

void UBattleHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	for (FDamageNumber& Number : DamageNumbers) Number.Age += InDeltaTime;
	DamageNumbers.RemoveAll([this](const FDamageNumber& Number) { return Number.Age >= DamageLifetime; });
	UpdatePointerHighlight();
}

void UBattleHUDWidget::SelectWorldPart()
{
	FBattleTargetSelection Hover;
	if (FindPointerPart(Hover)) InputTargeting->SelectPart(Hover.UnitInstanceId, Hover.PartId);
}

void UBattleHUDWidget::MoveSelectedPart(const FKey Key)
{
	if (!CanUseWorldInput()) return;
	TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetKeyboardFocusedWidget();
	if (Focus && Focus->GetTypeAsString().Contains(TEXT("EditableText"))) return;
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
	if (!CanUseWorldInput() || SelectedAttackId.IsNone()) return;
	TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetKeyboardFocusedWidget();
	if (Focus && Focus->GetTypeAsString().Contains(TEXT("EditableText"))) return;
	FBattleRoundState Round;
	FGuid Actor;
	InputRuntime->GetCurrentRoundView(Round, Actor);
	if (!Round.bActivationInProgress || Actor != SelectedAttackActor || Round.RoundNumber != SelectedAttackRound) return;
	const FBattleTargetSelection Target = InputTargeting->GetSelection();
	if (!Target.UnitInstanceId.IsValid() || Target.PartId.IsNone()) return;
	const FBattleHUDAction* Action = DisplayedFrame.Actions.FindByPredicate([this](const auto& Item)
	{
		return Item.SkillId == SelectedAttackId;
	});
	if (!Action) return;
	if (Action->Type == EBattleActionType::BasicAttack) OnBasicAttackRequested.Broadcast(SelectedAttackId);
	else if (Action->Type == EBattleActionType::Skill) OnSkillRequested.Broadcast(SelectedAttackId);
}

void UBattleHUDWidget::SetFeedback(const FText& Feedback)
{
	DisplayedFeedback = Feedback;
	if (FeedbackText) FeedbackText->SetText(Feedback);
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
	Text += TEXT("\n생존 행동 순서 (속도)\n");
	for (const FBattleHUDOrderEntry& Entry : DisplayedFrame.Order)
	{
		Text += FString::Printf(TEXT("%s%s [%s] %.2f%s\n"), Entry.bCurrent ? TEXT("▶ ") : TEXT(""),
			*Entry.Name.ToString(), *Entry.UnitInstanceId.ToString(), Entry.FinalSpeed, Entry.bCompleted ? TEXT(" (완료)") : TEXT(""));
	}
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
	FeedbackText->SetText(DisplayedFeedback);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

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
#endif
