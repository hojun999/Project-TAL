#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UnitVisualTypes.h"
#include "BattleUnitViewActor.generated.h"

class UPaperFlipbook;
class USceneComponent;
class UUnitVisualDefinition;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnUnitVisualPlaybackFinished, bool);

UCLASS(BlueprintType)
class PROJECT_TAL_API ABattleUnitViewActor : public AActor
{
	GENERATED_BODY()

public:
	ABattleUnitViewActor();

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	bool InitializeView(FGuid InUnitInstanceId, UUnitVisualDefinition* InDefinition, const FTransform& SlotTransform);

	UFUNCTION(BlueprintPure, Category = "Unit View")
	FGuid GetUnitInstanceId() const { return UnitInstanceId; }

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	bool SetGameplayPartState(FName GameplayPartId, EPartState State);

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	bool SeverGameplayPart(FName GameplayPartId);

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	void SetSelectedGameplayPart(FName GameplayPartId);

	// 주 부위는 범위에 있으면 MainRangePartMaterial, 없으면 SelectedPartMaterial. 범위의 나머지는 RangePartMaterial.
	void SetHighlightedGameplayParts(FName MainPartId, const TArray<FName>& RangePartIds);

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	bool PlayAction();

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	bool PlayHit(FName GameplayPartId);

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	bool PlayDeath();

	UFUNCTION(BlueprintPure, Category = "Unit View")
	bool GetGameplayPartFocusTransform(FName GameplayPartId, FTransform& OutWorldTransform) const;

	UFUNCTION(BlueprintPure, Category = "Unit View")
	bool GetUnitFocusTransform(FTransform& OutWorldTransform) const;

	// WASD 부위 탐색 기준점: Focus 시각 파츠 위치의 유닛 로컬 X(cm). 숨김 여부와 무관하다.
	UFUNCTION(BlueprintPure, Category = "Unit View")
	bool GetSelectionAnchorX(FName GameplayPartId, double& OutLocalX) const;

	// OutVisualPartId: 맞은 시각 파츠 ID(부위 설정 에디터용, 선택).
	bool TraceGameplayPart(const FVector& Start, const FVector& End, FName& OutPartId, double& OutDistance, FName* OutVisualPartId = nullptr) const;
	bool GetGameplayPartDamageLocation(FName GameplayPartId, FVector& OutLocation) const;
	// 부위 그림 전체의 월드 범위. 절단 뒤에도 숨겨진 원래 부위 범위를 돌려준다.
	bool GetGameplayPartBounds(FName GameplayPartId, FBox& OutBounds) const;

	// 현재 차례 표시 대상인가. 기본은 꺼짐이다. 화면에는 HUD가 머리 위 화살표로 그린다.
	void SetTurnMarker(bool bVisible);
	bool IsTurnMarkerVisible() const;
	// 스프라이트 파츠 경계의 위 끝·가로 가운데 월드 위치(머리 위 화살표 기준점). 파츠가 없으면 액터 위치.
	FVector GetSpriteTopLocation() const;

	// 아군 백뷰: true로 두면 FVisualPartDefinition의 Back* Flipbook이 있는 상태에서만 그 Flipbook을 쓴다.
	// Back* Flipbook이 비어 있으면 기존 정면 Flipbook을 그대로 쓴다(임시 자산 유지).
	void SetUseBackView(bool bInUseBackView);
	bool IsUsingBackView() const { return bUseBackView; }

#if WITH_EDITOR
	FName FindPreviewVisualPartId(const USceneComponent* Component) const;
	void ApplyPreviewPartTransforms();
	// 미리보기 파츠의 현재 상대 Transform에서 RenderLayer 깊이 오프셋을 빼 원본 자산에 기록할 값을 만든다.
	FTransform RemovePreviewRenderOffset(FName VisualPartId, FTransform RelativeTransform) const;
#endif

	FOnUnitVisualPlaybackFinished OnPlaybackFinished;

private:
	enum class EPlayback : uint8
	{
		None,
		Action,
		Hit,
		Death
	};

	UPROPERTY(VisibleAnywhere, Category = "Unit View")
	TObjectPtr<USceneComponent> ViewRoot;

	UPROPERTY(Transient)
	TObjectPtr<UUnitVisualDefinition> Definition;

	UPROPERTY(Transient)
	FGuid UnitInstanceId;

	UPROPERTY(Transient)
	TMap<FName, FVisualPartRuntime> RuntimeParts;

	// 파츠별로 더한 RenderLayer 깊이 오프셋(부모 공간). Layer 차이가 0인 파츠는 없다.
	TMap<FName, FVector> PartRenderOffsets;

	EPlayback ActivePlayback = EPlayback::None;
	TSet<FName> ActiveParticipants;
	bool bDeathAccepted = false;
	bool bInitialized = false;
	bool bReplacingPlayback = false;
	bool bEndingPlay = false;
	bool bUseBackView = false;
	bool bTurnMarker = false;
	bool bWarnedMissingRangeMaterial = false;

	void ClearView();
	void ApplyPartTransforms();
	UPaperFlipbook* GetStateFlipbook(const FVisualPartDefinition& Part, EPartState State) const;
	bool RequestPlayback(EPlayback Playback, FName GameplayPartId);
	void FinishPlayback(bool bCompleted);
	void RestoreVisualPart(FName VisualPartId);

	UFUNCTION()
	void HandleFlipbookFinished();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FUnitViewTest;
	friend class FPartRenderOrderTest;
	friend class FRangeHighlightMaterialTest;
	friend class FBattlePresentationTest;
#endif
};
