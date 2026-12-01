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
	const FSlateFontInfo InfoFont = FCoreStyle::GetDefaultFontStyle("Bold", 20);
	SAssignNew(PartInfoText, STextBlock).Font(InfoFont).ShadowOffset(FVector2D(1.0, 1.0)).Visibility(EVisibility::HitTestInvisible);
	SAssignNew(TargetInfoText, STextBlock).Font(InfoFont).ShadowOffset(FVector2D(1.0, 1.0)).Visibility(EVisibility::HitTestInvisible);
	RefreshDisplay();
	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(0.7f)[SNew(SSpacer).Visibility(EVisibility::HitTestInvisible)]
			+ SVerticalBox::Slot().FillHeight(0.3f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SelectionControls.ToSharedRef()]
				+ SVerticalBox::Slot().FillHeight(1.0f)[Super::RebuildWidget()]
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0.0f, 24.0f)[PartInfoText.ToSharedRef()]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(24.0f)[TargetInfoText.ToSharedRef()];
}

void UBattleHUDWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	SelectionControls.Reset();
	PartInfoText.Reset();
	TargetInfoText.Reset();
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

void UBattleHUDWidget::RefreshControls()
{
	if (PartInfoText) PartInfoText->SetText(FText::FromString(BuildPartInfo()));
	if (TargetInfoText) TargetInfoText->SetText(FText::FromString(BuildTargetInfo()));
	if (!SelectionControls) return;
	static const FTextBlockStyle ButtonTextStyle = FTextBlockStyle(FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
		.SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 16));
	SelectionControls->ClearChildren();
	const FBattleHUDAction* SelectedAttack = DisplayedFrame.Actions.FindByPredicate([this](const auto& Action)
	{
		return !SelectedAttackId.IsNone() && Action.SkillId == SelectedAttackId;
	});
	const FString AttackName = SelectedAttack ? SelectedAttack->Name.ToString() : FString();
	const FString Guide = !bTurnReady ? FString(TEXT("카메라 이동 중"))
		: TargetingStage == ETargetingStage::EnemySelect ? FString::Printf(TEXT("%s: 적을 클릭해 선택 / 우클릭·Esc 취소"), *AttackName)
		: TargetingStage == ETargetingStage::PartSelect ? FString::Printf(TEXT("%s: 부위 클릭·WASD로 선택, 같은 부위 다시 클릭 또는 F 실행 / 우클릭·Esc 취소"), *AttackName)
		: SelectedAttack ? FString::Printf(TEXT("직전 선택: %s / 공격·스킬을 눌러 대상 지정"), *AttackName)
		: FString(TEXT("공격·스킬을 눌러 대상 지정"));
	SelectionControls->AddSlot().AutoHeight()[SNew(STextBlock).TextStyle(&ButtonTextStyle).Text(FText::FromString(Guide))];
	// 카메라 도착 전에는 행동 줄을 숨긴다.
	if (!bTurnReady) return;
	const bool bMenu = TargetingStage == ETargetingStage::ActionMenu;
	const bool bAllyTurn = DisplayedFrame.Allies.ContainsByPredicate([this](const auto& Unit)
	{
		return Unit.UnitInstanceId == DisplayedFrame.CurrentUnitInstanceId && !Unit.bDead;
	});
	for (const FBattleHUDAction& Action : DisplayedFrame.Actions)
	{
		// 공격·스킬은 대상에 따라 실행 가능 여부가 바뀌므로 아군 차례면 대상 지정은 열어 둔다.
		const bool bTargeted = (Action.Type == EBattleActionType::BasicAttack || Action.Type == EBattleActionType::Skill)
			&& !Action.SkillId.IsNone();
		const FString Label = bTargeted && Action.SkillId == SelectedAttackId
			? Action.Name.ToString() + TEXT(" (선택됨)") : Action.Name.ToString();
		// 확정 키(F)가 버튼 재클릭으로 먹히지 않도록 버튼은 포커스를 받지 않는다.
		SelectionControls->AddSlot().AutoHeight()
		[
			SNew(SButton).TextStyle(&ButtonTextStyle).IsFocusable(false).Text(FText::FromString(Label))
			.IsEnabled(bMenu && (bTargeted ? bAllyTurn && !IsBlockedByActor(Action) : Action.bAvailable)).ToolTipText(Action.Reason)
			.OnClicked_Lambda([WeakThis = TWeakObjectPtr<UBattleHUDWidget>(this), Id = Action.SkillId, Type = Action.Type, bTargeted]()
			{
				if (UBattleHUDWidget* Widget = WeakThis.Get())
				{
					if (bTargeted) Widget->BeginTargeting(Id);
					else if (Widget->bTurnReady) Widget->OnBasicActionRequested.Broadcast(Type);
				}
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
	if (TargetingStage != ETargetingStage::PartSelect || !Enemy.UnitInstanceId.IsValid()) return FString();
	return FString::Printf(TEXT("%s  HP %d/%d"), *Enemy.Name.ToString(), Enemy.HP, Enemy.MaxHP);
}

void UBattleHUDWidget::SetHUDFrame(const FBattleHUDFrame& Frame)
{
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
	if (InputPresentation) InputPresentation->FocusSelection(InputTargeting->GetSelection());
	RefreshControls();
	return true;
}

void UBattleHUDWidget::CancelTargeting()
{
	// 취소는 Runtime을 부르지 않으므로 행동력·차례가 바뀌지 않는다.
	if (!bTurnReady || TargetingStage == ETargetingStage::ActionMenu) return;
	if (TargetingStage == ETargetingStage::PartSelect && !bAutoTargeted)
	{
		TargetingStage = ETargetingStage::EnemySelect; // 확대 구도 유지
	}
	else
	{
		// 직전 공격·스킬 선택 표시는 유지한다.
		TargetingStage = ETargetingStage::ActionMenu;
		bAutoTargeted = false;
		if (InputPresentation) InputPresentation->ReturnToTurnView();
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
	RefreshControls();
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
#include "Battle/Runtime/UnitDefinition.h"
#include "Equipment/PartyEquipmentState.h"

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
	return true;
}
#endif
