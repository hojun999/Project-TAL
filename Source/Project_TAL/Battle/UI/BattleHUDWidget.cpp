#include "BattleHUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"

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
		+ SVerticalBox::Slot().FillHeight(0.7f)[SNew(SSpacer)]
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
	for (const FBattleHUDAction& Action : DisplayedFrame.Actions)
	{
		if (Action.Type != EBattleActionType::BasicAttack || Action.SkillId.IsNone()) continue;
		SelectionControls->AddSlot().AutoHeight()
		[
			SNew(SButton).TextStyle(&ButtonTextStyle).Text(Action.Name).IsEnabled(Action.bAvailable).ToolTipText(Action.Reason)
			.OnClicked_Lambda([WeakThis = TWeakObjectPtr<UBattleHUDWidget>(this), Id = Action.SkillId]()
			{
				if (UBattleHUDWidget* Widget = WeakThis.Get()) Widget->OnBasicAttackRequested.Broadcast(Id);
				return FReply::Handled();
			})
		];
	}
}

void UBattleHUDWidget::SetHUDFrame(const FBattleHUDFrame& Frame)
{
	DisplayedFrame = Frame;
	RefreshDisplay();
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
