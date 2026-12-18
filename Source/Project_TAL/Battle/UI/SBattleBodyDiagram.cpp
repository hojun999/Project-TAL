#include "SBattleBodyDiagram.h"

#include "BattleHUDLibrary.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace
{
	bool IsSamePart(const FBattleHUDPart& A, const FBattleHUDPart& B)
	{
		return A.PartId == B.PartId && A.HP == B.HP && A.MaxHP == B.MaxHP && A.State == B.State && A.Name.EqualTo(B.Name);
	}
}

void SBattleBodyDiagram::SetUnit(const FBattleHUDUnit& InUnit)
{
	const bool bSame = Unit.UnitInstanceId == InUnit.UnitInstanceId && Unit.BodyDiagramPartIds == InUnit.BodyDiagramPartIds
		&& Unit.Parts.Num() == InUnit.Parts.Num() && [&]
		{
			for (int32 Index = 0; Index < Unit.Parts.Num(); ++Index)
			{
				if (!IsSamePart(Unit.Parts[Index], InUnit.Parts[Index])) return false;
			}
			return true;
		}();
	Unit = InUnit;
	if (!bSame) Invalidate(EInvalidateWidgetReason::Paint);
}

FBox2D SBattleBodyDiagram::GetSlotRect(const int32 Slot)
{
	// 순서: Head, Torso, LeftArm, RightArm, LeftLeg, RightLeg (BodyDiagramPartIds와 같음).
	static const FBox2D Rects[6] = {
		FBox2D(FVector2D(0.38, 0.00), FVector2D(0.62, 0.17)),
		FBox2D(FVector2D(0.30, 0.19), FVector2D(0.70, 0.52)),
		FBox2D(FVector2D(0.72, 0.19), FVector2D(0.90, 0.55)),
		FBox2D(FVector2D(0.10, 0.19), FVector2D(0.28, 0.55)),
		FBox2D(FVector2D(0.51, 0.54), FVector2D(0.70, 1.00)),
		FBox2D(FVector2D(0.30, 0.54), FVector2D(0.49, 1.00)),
	};
	return Slot >= 0 && Slot < 6 ? Rects[Slot] : FBox2D(ForceInit);
}

int32 SBattleBodyDiagram::FindSlotAt(const FVector2D& LocalPos, const FVector2D& Size)
{
	if (Size.X <= 0.0 || Size.Y <= 0.0) return INDEX_NONE;
	const FVector2D Normalized = LocalPos / Size;
	for (int32 Slot = 0; Slot < 6; ++Slot)
	{
		if (GetSlotRect(Slot).IsInsideOrOn(Normalized)) return Slot;
	}
	return INDEX_NONE;
}

const FBattleHUDPart* SBattleBodyDiagram::FindSlotPart(const int32 Slot) const
{
	if (!Unit.BodyDiagramPartIds.IsValidIndex(Slot) || Unit.BodyDiagramPartIds[Slot].IsNone()) return nullptr;
	const FName PartId = Unit.BodyDiagramPartIds[Slot];
	return Unit.Parts.FindByPredicate([PartId](const FBattleHUDPart& Part) { return Part.PartId == PartId; });
}

int32 SBattleBodyDiagram::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, const int32 LayerId, const FWidgetStyle& InWidgetStyle, const bool bParentEnabled) const
{
	// 색·굵기는 화면 조정용 임시값이다. 배경판은 그리지 않는다.
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	const FLinearColor Fill(0.45f, 0.45f, 0.45f, 0.85f);
	constexpr float Thickness = 3.0f;
	const FVector2D Size = AllottedGeometry.GetLocalSize();
	const float Alpha = InWidgetStyle.GetColorAndOpacityTint().A;
	for (int32 Slot = 0; Slot < 6; ++Slot)
	{
		const FBox2D Rect = GetSlotRect(Slot);
		const FVector2f Min = FVector2f(Rect.Min * Size);
		const FVector2f Max = FVector2f(Rect.Max * Size);
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(Max - Min, FSlateLayoutTransform(Min)), White, ESlateDrawEffect::None,
			Fill.CopyWithNewOpacity(Fill.A * Alpha));
		const FBattleHUDPart* Part = FindSlotPart(Slot);
		if (!Part) continue;
		const EBattleHUDPartCondition Condition = UBattleHUDLibrary::GetPartCondition(*Part);
		const FLinearColor Outline = UBattleHUDLibrary::GetConditionColor(Condition).CopyWithNewOpacity(Alpha);
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(),
			TArray<FVector2f>{Min, FVector2f(Max.X, Min.Y), Max, FVector2f(Min.X, Max.Y), Min}, ESlateDrawEffect::None, Outline, true, Thickness);
		if (Condition == EBattleHUDPartCondition::Severed)
		{
			const FLinearColor Cross = FLinearColor::White.CopyWithNewOpacity(Alpha);
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(),
				TArray<FVector2f>{Min, Max}, ESlateDrawEffect::None, Cross, true, Thickness);
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(),
				TArray<FVector2f>{FVector2f(Max.X, Min.Y), FVector2f(Min.X, Max.Y)}, ESlateDrawEffect::None, Cross, true, Thickness);
		}
	}
	return LayerId + 1;
}

void SBattleBodyDiagram::UpdateHover(const FGeometry& MyGeometry, const TOptional<FVector2D> ScreenPos)
{
	const int32 Slot = ScreenPos ? FindSlotAt(MyGeometry.AbsoluteToLocal(*ScreenPos), MyGeometry.GetLocalSize()) : INDEX_NONE;
	// 매핑 없는 칸은 호버하지 않는다.
	HoveredSlot = FindSlotPart(Slot) ? Slot : INDEX_NONE;
}

FReply SBattleBodyDiagram::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	UpdateHover(MyGeometry, FVector2D(MouseEvent.GetScreenSpacePosition()));
	return FReply::Unhandled();
}

void SBattleBodyDiagram::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	SLeafWidget::OnMouseLeave(MouseEvent);
	HoveredSlot = INDEX_NONE;
}
