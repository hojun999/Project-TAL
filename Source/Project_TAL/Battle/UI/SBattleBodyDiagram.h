#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"
#include "BattleHUDTypes.h"

// 아군 한 명의 6부위 도식. 표시 복사본만 그리며 Runtime을 모른다. 칸 순서는 FBattleHUDUnit::BodyDiagramPartIds와 같다.
class PROJECT_TAL_API SBattleBodyDiagram : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SBattleBodyDiagram) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs) {}

	// 값이 바뀌었을 때만 다시 그린다.
	void SetUnit(const FBattleHUDUnit& InUnit);
	const FBattleHUDUnit& GetUnit() const { return Unit; }
	// 마우스가 올라간 칸의 부위. 없거나 매핑 없는 칸이면 nullptr.
	const FBattleHUDPart* GetHoveredPart() const { return FindSlotPart(HoveredSlot); }
	// 화면 좌표가 들어가는 칸으로 호버를 정한다. 값이 없으면 호버를 지운다. OnMouseMove도 이 함수를 쓴다.
	void UpdateHover(const FGeometry& MyGeometry, TOptional<FVector2D> ScreenPos);

	// 위젯 로컬 좌표가 들어가는 칸 번호(0~5). 칸 밖이면 INDEX_NONE.
	static int32 FindSlotAt(const FVector2D& LocalPos, const FVector2D& Size);
	// 칸의 정규화 사각형(0~1). 화면 왼쪽이 오른팔·오른다리(v4-04 시안). 임시값.
	static FBox2D GetSlotRect(int32 Slot);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;

protected:
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override { return FVector2D(108.0, 144.0); }

private:
	const FBattleHUDPart* FindSlotPart(int32 Slot) const;
	FBattleHUDUnit Unit;
	int32 HoveredSlot = INDEX_NONE;
};
