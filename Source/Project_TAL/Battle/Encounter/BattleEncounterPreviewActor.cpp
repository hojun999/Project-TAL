#include "BattleEncounterPreviewActor.h"
#include "BattleEncounterDefinition.h"
#include "Battle/Placement/BattleSlotLayoutDefinition.h"
#include "Battle/Placement/BattleUnitLayoutDefinition.h"
#include "Battle/Placement/BattleSlotAnchor.h"
#include "Battle/View/BattleUnitViewActor.h"
#include "Battle/View/UnitVisualDefinition.h"
#include "Battle/Runtime/UnitDefinition.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"

#if WITH_EDITOR
#include "Editor.h"
#include "EngineUtils.h"
#include "PaperFlipbook.h"
#include "PaperFlipbookComponent.h"
#include "PaperSprite.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"
#include "Debug/DebugDrawService.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "LevelEditorViewport.h"
#include "SceneInterface.h"
#include "SceneView.h"
#include "Selection.h"

namespace
{
	FString SlotLabel(const FBattleSlotId& Slot)
	{
		return FString::Printf(TEXT("%s %d"), Slot.Side == EBattleSide::Ally ? TEXT("Ally") : TEXT("Enemy"), Slot.Index);
	}

	const FName OverallShotName(TEXT("Overall"));
	FName FocusShotName(const int32 Index) { return FName(*FString::Printf(TEXT("Focus %d"), Index)); }

	bool FindSelectionSlot(const UUnitDefinition* Unit, const FName PartId, int32& OutLayer, int32& OutIndex)
	{
		OutLayer = OutIndex = INDEX_NONE;
		for (int32 Row = 0; Unit && Row < Unit->PartSelectionLayers.Num(); ++Row)
		{
			OutIndex = Unit->PartSelectionLayers[Row].PartIds.IndexOfByKey(PartId);
			if (OutIndex != INDEX_NONE) { OutLayer = Row; return true; }
		}
		return false;
	}

	FVisualPartDefinition* FindFocusPart(UUnitVisualDefinition* Visual, const FName GameplayPartId)
	{
		return Visual ? Visual->Parts.FindByPredicate([GameplayPartId](const FVisualPartDefinition& Part)
			{ return Part.GameplayPartId == GameplayPartId && Part.bGameplayPartFocus; }) : nullptr;
	}
}
#endif

ABattleEncounterPreviewActor::ABattleEncounterPreviewActor()
{
	bIsEditorOnlyActor = true;
	SetFlags(RF_DuplicateTransient);
#if WITH_EDITOR
	PrimaryActorTick.bStartWithTickEnabled = true;
#endif
}

void ABattleEncounterPreviewActor::RefreshPreview()
{
#if WITH_EDITOR
	if (bUpdating || bSuspended || !GetWorld() || GetWorld()->WorldType != EWorldType::Editor) return;
	TGuardValue<bool> Guard(bUpdating, true);
	bRefreshPending = false;
	if (!CanPreview(PreviewStatus)) { ClearPreview(); return; }
	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.OverrideLevel = GetLevel();
	// 임시 handle은 Undo에 보관하지 않는다. 원본 DataAsset만 Transaction에 기록한다.
	Params.ObjectFlags = RF_Transient | RF_DuplicateTransient;
	Params.bTemporaryEditorActor = true;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (int32 Index = SlotHandles.Num() - 1; Index >= 0; --Index)
	{
		if (!Encounter->SlotLayout->Slots.ContainsByPredicate([&](const auto& Entry) { return Entry.SlotId == SlotHandles[Index].Slot; }))
		{
			if (SlotHandles[Index].Anchor.IsValid()) GetWorld()->DestroyActor(SlotHandles[Index].Anchor.Get(), false, false);
			SlotHandles.RemoveAt(Index);
		}
	}
	for (const FBattleSlotPosition& Entry : Encounter->SlotLayout->Slots)
	{
		FPreviewSlot* Handle = SlotHandles.FindByPredicate([&](const auto& Candidate) { return Candidate.Slot == Entry.SlotId; });
		if (!Handle) { Handle = &SlotHandles.AddDefaulted_GetRef(); Handle->Slot = Entry.SlotId; }
		if (!Handle->Anchor.IsValid())
		{
			ABattleSlotAnchor* Anchor = GetWorld()->SpawnActor<ABattleSlotAnchor>(ABattleSlotAnchor::StaticClass(), FTransform(Entry.Position), Params);
			if (!Anchor) { PreviewStatus = TEXT("슬롯 미리보기 생성 실패"); ClearPreview(); return; }
			Anchor->bIsEditorOnlyActor = true;
			Anchor->bIsEditorPreviewActor = true;
			Anchor->SetActorLabel(FString::Printf(TEXT("Preview Slot %s %d"), Entry.SlotId.Side == EBattleSide::Ally ? TEXT("Ally") : TEXT("Enemy"), Entry.SlotId.Index), false);
			Handle->Anchor = Anchor;
		}
		Handle->Anchor->SlotId = Entry.SlotId;
		Handle->Anchor->SetActorTransform(FTransform(Entry.Position));
	}

	const auto VisualForSlot = [&](const FBattleSlotId& Slot) -> UUnitVisualDefinition*
	{
		const auto& Visuals = Slot.Side == EBattleSide::Ally ? AllyVisuals : Encounter->EnemyVisuals;
		return Visuals.IsValidIndex(Slot.Index) ? Visuals[Slot.Index].Get() : nullptr;
	};
	for (int32 Index = UnitHandles.Num() - 1; Index >= 0; --Index)
	{
		FPreviewUnit& Handle = UnitHandles[Index];
		if (Handle.Visual.Get() != VisualForSlot(Handle.Slot) || ChangedVisuals.Contains(Handle.Visual))
		{
			if (Handle.View.IsValid()) GetWorld()->DestroyActor(Handle.View.Get(), false, false);
			UnitHandles.RemoveAt(Index);
		}
	}
	for (EBattleSide Side : {EBattleSide::Ally, EBattleSide::Enemy})
	{
		const auto& Visuals = Side == EBattleSide::Ally ? AllyVisuals : Encounter->EnemyVisuals;
		for (int32 Index = 0; Index < Visuals.Num(); ++Index)
		{
			FBattleSlotId Slot; Slot.Side = Side; Slot.Index = Index;
			FTransform Transform;
			if (!Encounter->ResolveTransform(Slot, Transform, PreviewStatus)) { ClearPreview(); return; }
			FPreviewUnit* Handle = UnitHandles.FindByPredicate([&](const auto& Candidate) { return Candidate.Slot == Slot; });
			if (!Handle) { Handle = &UnitHandles.AddDefaulted_GetRef(); Handle->Slot = Slot; Handle->Visual = Visuals[Index].Get(); }
			if (!Handle->View.IsValid())
			{
				ABattleUnitViewActor* View = GetWorld()->SpawnActor<ABattleUnitViewActor>(ABattleUnitViewActor::StaticClass(), Transform, Params);
				if (View) Handle->View = View;
				if (!View || !View->InitializeView(FGuid::NewGuid(), Visuals[Index], Transform))
				{ PreviewStatus = TEXT("유닛 미리보기 생성 실패"); ClearPreview(); return; }
				View->bIsEditorOnlyActor = true;
				View->bIsEditorPreviewActor = true;
				View->SetActorLabel(FString::Printf(TEXT("Preview Unit %s %d"), Side == EBattleSide::Ally ? TEXT("Ally") : TEXT("Enemy"), Index), false);
				TInlineComponentArray<UPaperFlipbookComponent*> Components(View);
				for (UPaperFlipbookComponent* Component : Components)
				{
					Component->Stop();
					Component->SetPlaybackPositionInFrames(0, false);
					Component->SetComponentTickEnabled(false);
				}
			}
			Handle->View->SetActorTransform(Transform);
			Handle->View->ApplyPreviewPartTransforms();
		}
	}
	ChangedVisuals.Reset();
	bPartTransformsPending = false;
	RefreshPartConfig();
	// PreviewShot에 맞는 구도를 적용한다. 선택된 Shot이 Encounter 포커스 범위 밖이면 Overall로 되돌린다.
	int32 FocusIndex = INDEX_NONE;
	if (PreviewShot != OverallShotName)
	{
		for (int32 Index = 0; Index < Encounter->FocusCameras.Num(); ++Index)
			if (PreviewShot == FocusShotName(Index)) { FocusIndex = Index; break; }
	}
	const FBattleCameraState& ShotState = FocusIndex != INDEX_NONE ? Encounter->FocusCameras[FocusIndex] : Encounter->OverallCamera;
	if (ShotState.IsValid()) ApplyCamera(ShotState);
	GetCameraComponent()->SetAspectRatio(PreviewAspectRatio);
	const bool bFocusCountMatches = Encounter->FocusCameras.Num() == Encounter->EnemyVisuals.Num();
	PreviewStatus = bFocusCountMatches
		? TEXT("Preview Shot(Overall / Focus N)을 바꿔 가며 뷰포트에서 PreviewActor를 옮기면 해당 구도가 Encounter에 자동 저장됩니다. 디스크 저장은 Save All을 사용하세요.")
		: FString::Printf(TEXT("경고: FocusCameras(%d)와 EnemyVisuals(%d) 수가 다릅니다. 포커스 구도를 적 수에 맞춰 두세요."),
			Encounter->FocusCameras.Num(), Encounter->EnemyVisuals.Num());
	if (GEditor) GEditor->RedrawLevelEditingViewports();
#endif
}

TArray<FString> ABattleEncounterPreviewActor::GetPreviewShotOptions() const
{
	TArray<FString> Options;
	Options.Add(OverallShotName.ToString());
#if WITH_EDITOR
	if (Encounter)
	{
		for (int32 Index = 0; Index < Encounter->FocusCameras.Num(); ++Index)
			Options.Add(FocusShotName(Index).ToString());
	}
#endif
	return Options;
}

void ABattleEncounterPreviewActor::FrameAllUnits()
{
#if WITH_EDITOR
	RefreshPreview();
	FString Error;
	if (bSuspended || bUpdating || !CanPreview(Error)) { PreviewStatus = Error; return; }
	FBox Bounds(ForceInit);
	for (const FPreviewUnit& Handle : UnitHandles)
	{
		if (!Handle.View.IsValid()) continue;
		TInlineComponentArray<UPaperFlipbookComponent*> Components(Handle.View.Get());
		for (UPaperFlipbookComponent* Component : Components)
			if (Component->IsVisible()) Bounds += Component->Bounds.GetBox();
	}
	const FScopedTransaction Transaction(NSLOCTEXT("BattlePreview", "FrameUnits", "전투 전체 유닛에 카메라 맞추기"));
	TGuardValue<bool> Guard(bUpdating, true);
	if (!InitializeFraming(Bounds, PreviewAspectRatio, PreviewHUDHeightFraction))
	{ PreviewStatus = TEXT("카메라 자동 맞춤 설정 또는 유닛 Bounds가 유효하지 않습니다."); return; }
	// Frame All은 '전체 구도' 자동 맞춤이므로 결과를 Encounter.OverallCamera에 기록한다.
	Encounter->SetFlags(RF_Transactional);
	Encounter->Modify();
	Encounter->OverallCamera = CaptureCamera();
	PreviewShot = OverallShotName;
	NotifyAsset(Encounter, GET_MEMBER_NAME_CHECKED(UBattleEncounterDefinition, OverallCamera));
	SetActorTickEnabled(true);
#endif
}

TArray<FString> ABattleEncounterPreviewActor::GetPartConfigOptions() const
{
	TArray<FString> Options;
#if WITH_EDITOR
	for (const FPreviewUnit& Unit : UnitHandles)
		if (const UUnitVisualDefinition* Visual = Unit.Visual.Get())
			for (const FVisualPartDefinition& Part : Visual->Parts) Options.Add(MakePartOption(Unit, Part.VisualPartId));
#endif
	return Options;
}

void ABattleEncounterPreviewActor::FillSelectionLayersFromHorizontalLayer()
{
#if WITH_EDITOR
	const FPreviewUnit* Unit = nullptr;
	FVisualPartDefinition* Selected = nullptr;
	if (!FindSelectedPart(Unit, Selected) || !Unit->View.IsValid()) { PreviewStatus = TEXT("먼저 Part Config에서 부위를 선택하세요."); return; }
	UUnitDefinition* Definition = Unit->Visual->UnitDefinition;
	if (!Definition->PartSelectionLayers.IsEmpty())
	{ PreviewStatus = TEXT("PartSelectionLayers가 이미 있어 채우지 않았습니다. 다시 채우려면 원본 자산에서 비운 뒤 누르세요."); return; }
	// 전투 화면 좌→우 = 이 카메라 오른쪽 방향 성분의 오름차순.
	const FVector Right = GetCameraComponent()->GetRightVector();
	TMap<FName, double> ScreenX;
	for (const FPartDefinition& Part : Definition->Parts)
	{
		FTransform Focus;
		if (!Unit->View->GetGameplayPartFocusTransform(Part.PartId, Focus))
		{ PreviewStatus = FString::Printf(TEXT("%s의 Focus 시각 파츠가 없어 채우지 못했습니다."), *Part.PartId.ToString()); return; }
		ScreenX.Add(Part.PartId, FVector::DotProduct(Focus.GetLocation(), Right));
	}
	TArray<int32> HorizontalLayers;
	for (const FPartDefinition& Part : Definition->Parts) HorizontalLayers.AddUnique(Part.HorizontalLayer);
	HorizontalLayers.Sort();
	TArray<FPartSelectionLayer> Rows;
	for (const int32 Layer : HorizontalLayers)
	{
		TArray<FName>& Ids = Rows.AddDefaulted_GetRef().PartIds;
		for (const FPartDefinition& Part : Definition->Parts) if (Part.HorizontalLayer == Layer) Ids.Add(Part.PartId);
		Ids.StableSort([&ScreenX](const FName A, const FName B) { return ScreenX[A] < ScreenX[B]; });
	}
	const FScopedTransaction Transaction(NSLOCTEXT("BattlePreview", "FillSelectionLayers", "선택 계층 초기 행 채우기"));
	TGuardValue<bool> Guard(bUpdating, true);
	Definition->SetFlags(RF_Transactional);
	Definition->Modify();
	Definition->PartSelectionLayers = MoveTemp(Rows);
	NotifyAsset(Definition, GET_MEMBER_NAME_CHECKED(UUnitDefinition, PartSelectionLayers));
	RefreshPartConfig();
	PreviewStatus = TEXT("HorizontalLayer 묶음으로 초기 행을 채웠습니다. 결정된 선택 계층에 맞게 계층·순번을 고친 뒤 Save All 하세요.");
	bRedrawPending = true;
#endif
}

#if WITH_EDITOR
FString ABattleEncounterPreviewActor::MakePartOption(const FPreviewUnit& Unit, const FName InVisualPartId) const
{
	return SlotLabel(Unit.Slot) + TEXT("/") + InVisualPartId.ToString();
}

bool ABattleEncounterPreviewActor::FindSelectedPart(const FPreviewUnit*& OutUnit, FVisualPartDefinition*& OutPart) const
{
	OutUnit = nullptr;
	OutPart = nullptr;
	FString UnitLabel, PartLabel;
	if (!SelectedPart.ToString().Split(TEXT("/"), &UnitLabel, &PartLabel)) return false;
	const FName PartId(*PartLabel);
	for (const FPreviewUnit& Unit : UnitHandles)
	{
		UUnitVisualDefinition* Visual = Unit.Visual.Get();
		if (!Visual || !Visual->UnitDefinition || SlotLabel(Unit.Slot) != UnitLabel) continue;
		OutPart = Visual->Parts.FindByPredicate([PartId](const FVisualPartDefinition& Part) { return Part.VisualPartId == PartId; });
		OutUnit = OutPart ? &Unit : nullptr;
		return OutPart != nullptr;
	}
	return false;
}

void ABattleEncounterPreviewActor::RefreshPartConfig()
{
	SelectedVisualPartId = SelectedGameplayPartId = NAME_None;
	SelectedRenderLayer = 0;
	SelectedSelectionLayer = SelectedSelectionIndex = INDEX_NONE;
	SelectedAnchorX = SelectedAnchorZ = 0.0;
	const FPreviewUnit* Unit = nullptr;
	FVisualPartDefinition* Part = nullptr;
	if (!FindSelectedPart(Unit, Part)) return;
	SelectedVisualPartId = Part->VisualPartId;
	SelectedGameplayPartId = Part->GameplayPartId;
	SelectedRenderLayer = Part->RenderLayer;
	FindSelectionSlot(Unit->Visual->UnitDefinition, Part->GameplayPartId, SelectedSelectionLayer, SelectedSelectionIndex);
	if (const FVisualPartDefinition* Focus = FindFocusPart(Unit->Visual.Get(), Part->GameplayPartId))
	{
		SelectedAnchorX = Focus->FocusLocalTransform.GetLocation().X;
		SelectedAnchorZ = Focus->FocusLocalTransform.GetLocation().Z;
	}
}

void ABattleEncounterPreviewActor::ApplyPartConfigEdit(const FName Property)
{
	const FPreviewUnit* Unit = nullptr;
	FVisualPartDefinition* Part = nullptr;
	if (!FindSelectedPart(Unit, Part)) { RefreshPartConfig(); return; }
	UUnitVisualDefinition* Visual = Unit->Visual.Get();
	UUnitDefinition* Definition = Visual->UnitDefinition;
	// Details 편집 트랜잭션 안에서 불리므로 프록시 값과 원본 자산이 Undo 한 번에 함께 되돌아간다.
	const FScopedTransaction Transaction(NSLOCTEXT("BattlePreview", "EditPartConfig", "부위 설정 편집"));
	TGuardValue<bool> Guard(bUpdating, true);
	if (Property == GET_MEMBER_NAME_CHECKED(ThisClass, SelectedRenderLayer))
	{
		Visual->SetFlags(RF_Transactional);
		Visual->Modify();
		Part->RenderLayer = SelectedRenderLayer;
		NotifyAsset(Visual, GET_MEMBER_NAME_CHECKED(UUnitVisualDefinition, Parts));
		bPartTransformsPending = true;
	}
	else if (Property == GET_MEMBER_NAME_CHECKED(ThisClass, SelectedAnchorX) || Property == GET_MEMBER_NAME_CHECKED(ThisClass, SelectedAnchorZ))
	{
		FVisualPartDefinition* Focus = FindFocusPart(Visual, Part->GameplayPartId);
		if (Focus && FMath::IsFinite(SelectedAnchorX) && FMath::IsFinite(SelectedAnchorZ))
		{
			Visual->SetFlags(RF_Transactional);
			Visual->Modify();
			Focus->FocusLocalTransform.SetLocation(FVector(SelectedAnchorX, Focus->FocusLocalTransform.GetLocation().Y, SelectedAnchorZ));
			NotifyAsset(Visual, GET_MEMBER_NAME_CHECKED(UUnitVisualDefinition, Parts));
		}
	}
	else
	{
		TArray<FPartSelectionLayer> Rows = Definition->PartSelectionLayers;
		if (UUnitDefinition::MovePartInSelectionLayers(Rows, Part->GameplayPartId, SelectedSelectionLayer, SelectedSelectionIndex))
		{
			Definition->SetFlags(RF_Transactional);
			Definition->Modify();
			Definition->PartSelectionLayers = MoveTemp(Rows);
			NotifyAsset(Definition, GET_MEMBER_NAME_CHECKED(UUnitDefinition, PartSelectionLayers));
		}
		FString Error;
		PreviewStatus = Definition->ValidateDefinition(Error) ? FString(TEXT("선택 계층 행이 유효합니다. 디스크 저장은 Save All을 사용하세요."))
			: TEXT("선택 계층 행이 아직 유효하지 않습니다(전 부위가 정확히 한 번 필요): ") + Error;
	}
	// 범위 밖 값이나 자동 정리(빈 행 제거·순번 맞춤) 결과를 원본 기준으로 다시 보여 준다.
	RefreshPartConfig();
	bRedrawPending = true;
}

void ABattleEncounterPreviewActor::HandleSelectionChanged(UObject* Object)
{
	if (!bPartConfigMode || bUpdating || bSuspended || GIsTransacting || !GEditor) return;
	FLevelEditorViewportClient* Client = GCurrentLevelEditingViewportClient;
	if (!Client || !Client->Viewport || Client->GetWorld() != GetWorld()) return;
	// 커서가 뷰포트를 벗어나면 -1이 된다. Outliner 등 뷰포트 밖에서 바꾼 선택은 클릭으로 보지 않는다.
	const FIntPoint Mouse(Client->Viewport->GetMouseX(), Client->Viewport->GetMouseY());
	if (Mouse.X < 0 || Mouse.Y < 0) return;
	const FPreviewUnit* Unit = UnitHandles.FindByPredicate([](const FPreviewUnit& Entry)
		{ return Entry.View.IsValid() && GEditor->GetSelectedActors()->IsSelected(Entry.View.Get()); });
	if (!Unit) return;
	FSceneViewFamilyContext Family(FSceneViewFamily::ConstructionValues(Client->Viewport, Client->GetScene(), Client->EngineShowFlags)
		.SetRealtimeUpdate(Client->IsRealtime()));
	const FSceneView* SceneView = Client->CalcSceneView(&Family);
	if (!SceneView) return;
	FVector Origin, Direction;
	SceneView->DeprojectFVector2D(FVector2D(Mouse), Origin, Direction);
	// 선택 변경 알림 도중에 선택을 다시 바꾸지 않도록 판정과 재선택은 다음 Tick에 한다.
	PendingPickView = Unit->View;
	PendingPickStart = Origin;
	PendingPickEnd = Origin + Direction * 1.0e6;
}

void ABattleEncounterPreviewActor::PickPendingPart()
{
	ABattleUnitViewActor* View = PendingPickView.Get();
	PendingPickView.Reset();
	const FPreviewUnit* Unit = View ? UnitHandles.FindByPredicate([View](const FPreviewUnit& Entry) { return Entry.View.Get() == View; }) : nullptr;
	FName PartId, PickedVisualPartId;
	double HitDistance;
	if (!Unit || !GEditor || !View->TraceGameplayPart(PendingPickStart, PendingPickEnd, PartId, HitDistance, &PickedVisualPartId)) return;
	SelectedPart = FName(*MakePartOption(*Unit, PickedVisualPartId));
	RefreshPartConfig();
	TGuardValue<bool> Guard(bUpdating, true);
	GEditor->SelectNone(false, true, false);
	GEditor->SelectActor(this, true, true);
	bRedrawPending = true;
}

void ABattleEncounterPreviewActor::DrawPartLabels(UCanvas* Canvas, APlayerController* Controller)
{
	if (!bPartConfigMode || bSuspended || !Canvas || !Canvas->SceneView || !Canvas->SceneView->Family
		|| !Canvas->SceneView->Family->Scene || Canvas->SceneView->Family->Scene->GetWorld() != GetWorld()) return;
	const FPreviewUnit* SelectedUnit = nullptr;
	FVisualPartDefinition* Selected = nullptr;
	FindSelectedPart(SelectedUnit, Selected);
	for (const FPreviewUnit& Unit : UnitHandles)
	{
		const UUnitVisualDefinition* Visual = Unit.Visual.Get();
		if (!Unit.View.IsValid() || !Visual || !Visual->UnitDefinition) continue;
		for (const FPartDefinition& Part : Visual->UnitDefinition->Parts)
		{
			FTransform Focus;
			if (!Unit.View->GetGameplayPartFocusTransform(Part.PartId, Focus)) continue;
			int32 Layer, Index;
			const FString Label = FindSelectionSlot(Visual->UnitDefinition, Part.PartId, Layer, Index)
				? FString::Printf(TEXT("L%d #%d"), Layer, Index) : FString(TEXT("L- #-"));
			const FVector Screen = Canvas->Project(Focus.GetLocation());
			Canvas->SetDrawColor(&Unit == SelectedUnit && Selected->GameplayPartId == Part.PartId ? FColor::Yellow : FColor::White);
			Canvas->DrawText(GEngine->GetSmallFont(), Label, Screen.X, Screen.Y);
		}
	}
}

bool ABattleEncounterPreviewActor::CanEditChange(const FProperty* InProperty) const
{
	return Super::CanEditChange(InProperty)
		&& (!InProperty || InProperty->GetFName() != GET_MEMBER_NAME_CHECKED(ABattleCameraActor, BattleRotation));
}

bool ABattleEncounterPreviewActor::CanPreview(FString& Error) const
{
	if (!GetWorld() || GetWorld()->WorldType != EWorldType::Editor || !Encounter)
	{ Error = TEXT("에디터 맵에서 Encounter를 선택하세요."); return false; }
	for (TActorIterator<ABattleEncounterPreviewActor> It(GetWorld()); It; ++It)
		if (*It != this) { Error = TEXT("Stage 맵에는 PreviewActor를 하나만 배치하세요."); return false; }
	if (!FMath::IsFinite(PreviewAspectRatio) || PreviewAspectRatio <= 0.0f
		|| !FMath::IsFinite(PreviewHUDHeightFraction) || PreviewHUDHeightFraction < 0.0f || PreviewHUDHeightFraction >= 1.0f)
	{ Error = TEXT("미리보기 화면비 또는 HUD 높이가 유효하지 않습니다."); return false; }
	if (!Encounter->ValidateForBattle(GetWorld(), AllyVisuals.Num(), Error)) return false;
	for (UUnitVisualDefinition* Visual : AllyVisuals)
		if (!Visual || !Visual->ValidateDefinition(Error))
		{ if (Error.IsEmpty()) Error = TEXT("아군 미리보기 외형이 없습니다."); return false; }
	return true;
}

void ABattleEncounterPreviewActor::NotifyAsset(UObject* Asset, FName PropertyName)
{
	FPropertyChangedEvent Event(FindFProperty<FProperty>(Asset->GetClass(), PropertyName), EPropertyChangeType::ValueSet);
	Asset->PostEditChangeProperty(Event);
	Asset->MarkPackageDirty();
}

void ABattleEncounterPreviewActor::HandleActorMoved(AActor* Actor)
{
	if (bUpdating || bSuspended || GIsTransacting || !Actor) return;
	FString Error;
	if (!CanPreview(Error)) { PreviewStatus = Error; return; }
	bool bRefreshAfterMove = false;
	{
		TGuardValue<bool> Guard(bUpdating, true);
		if (Actor == this)
		{
			const FBattleCameraState State = CaptureCamera();
			if (!State.IsValid()) { PreviewStatus = TEXT("유효하지 않은 카메라 값은 저장하지 않습니다."); return; }
			Encounter->SetFlags(RF_Transactional);
			Encounter->Modify();
			// PreviewShot에 맞는 구도 슬롯에 역기록한다. Focus N을 지정했지만 Encounter 범위를 벗어난 경우 Overall로 되돌린다.
			int32 FocusIndex = INDEX_NONE;
			if (PreviewShot != OverallShotName)
			{
				for (int32 Index = 0; Index < Encounter->FocusCameras.Num(); ++Index)
					if (PreviewShot == FocusShotName(Index)) { FocusIndex = Index; break; }
			}
			if (FocusIndex != INDEX_NONE)
			{
				Encounter->FocusCameras[FocusIndex] = State;
				NotifyAsset(Encounter, GET_MEMBER_NAME_CHECKED(UBattleEncounterDefinition, FocusCameras));
			}
			else
			{
				Encounter->OverallCamera = State;
				NotifyAsset(Encounter, GET_MEMBER_NAME_CHECKED(UBattleEncounterDefinition, OverallCamera));
			}
		}
		else if (FPreviewSlot* SlotHandle = SlotHandles.FindByPredicate([&](const auto& Entry) { return Entry.Anchor.Get() == Actor; }))
		{
			if (!Actor->GetActorLocation().ContainsNaN())
			{
				FBattleSlotPosition* Entry = Encounter->SlotLayout->Slots.FindByPredicate([&](const auto& Item) { return Item.SlotId == SlotHandle->Slot; });
				if (Entry)
				{
					Encounter->SlotLayout->SetFlags(RF_Transactional);
					Encounter->SlotLayout->Modify();
					Entry->Position = Actor->GetActorLocation();
					NotifyAsset(Encounter->SlotLayout, GET_MEMBER_NAME_CHECKED(UBattleSlotLayoutDefinition, Slots));
					bRefreshAfterMove = true;
				}
			}
		}
		else if (FPreviewUnit* UnitHandle = UnitHandles.FindByPredicate([&](const auto& Entry) { return Entry.View.Get() == Actor; }))
		{
			const FBattleSlotPosition* Slot = Encounter->SlotLayout->Slots.FindByPredicate([&](const auto& Item) { return Item.SlotId == UnitHandle->Slot; });
			FBattleUnitPlacement* Entry = Encounter->UnitLayout->Units.FindByPredicate([&](const auto& Item) { return Item.SlotId == UnitHandle->Slot; });
			const FTransform Transform = Actor->GetActorTransform();
			const FVector Scale = Transform.GetScale3D();
			if (Slot && Entry && Transform.IsValid() && !FMath::IsNearlyZero(Scale.X) && !FMath::IsNearlyZero(Scale.Y) && !FMath::IsNearlyZero(Scale.Z))
			{
				Encounter->UnitLayout->SetFlags(RF_Transactional);
				Encounter->UnitLayout->Modify();
				Entry->RelativeTransform = Transform.GetRelativeTransform(FTransform(Slot->Position));
				NotifyAsset(Encounter->UnitLayout, GET_MEMBER_NAME_CHECKED(UBattleUnitLayoutDefinition, Units));
			}
		}
		else return;
	}
	// 속성 알림이 끝나 컴포넌트가 재등록된 다음 Tick에 화면을 갱신한다.
	// Unit과 Camera는 이미 이동했으므로 Slot의 종속 배치만 다시 계산한다.
	bRefreshPending |= bRefreshAfterMove;
	bRedrawPending = true;
}

bool ABattleEncounterPreviewActor::VisualUses(const UUnitVisualDefinition* Visual, const UObject* Object) const
{
	if (!Visual || !Object) return false;
	if (Object == Visual || Object == Visual->UnitDefinition) return true;
	for (const FVisualPartDefinition& Part : Visual->Parts)
		for (const UPaperFlipbook* Flipbook : {Part.NormalFlipbook.Get(), Part.DisabledFlipbook.Get(), Part.DamagedFlipbook.Get(),
			Part.ActionFlipbook.Get(), Part.HitFlipbook.Get(), Part.DeathFlipbook.Get(),
			Part.BackNormalFlipbook.Get(), Part.BackDisabledFlipbook.Get(), Part.BackDamagedFlipbook.Get(),
			Part.BackActionFlipbook.Get(), Part.BackHitFlipbook.Get(), Part.BackDeathFlipbook.Get()})
		{
			if (!Flipbook) continue;
			if (Object == Flipbook) return true;
			for (int32 Index = 0; Index < Flipbook->GetNumKeyFrames(); ++Index)
				if (Object == Flipbook->GetKeyFrameChecked(Index).Sprite) return true;
		}
	return false;
}

void ABattleEncounterPreviewActor::HandlePropertyChanged(UObject* Object, FPropertyChangedEvent& Event)
{
	if (bUpdating || bSuspended || !Object || GIsTransacting) return;
	const FName Property = Event.GetMemberPropertyName();
	const bool bTransform = Property == TEXT("RelativeLocation") || Property == TEXT("RelativeRotation") || Property == TEXT("RelativeScale3D");
	if (const USceneComponent* Component = Cast<USceneComponent>(Object))
	{
		AActor* ComponentOwner = Component->GetOwner();
		if ((Component == (ComponentOwner ? ComponentOwner->GetRootComponent() : nullptr) && bTransform)
			|| (Component == GetCameraComponent() && (Property == TEXT("FieldOfView") || Property == TEXT("OrthoWidth") || Property == TEXT("ProjectionMode"))))
		{ HandleActorMoved(ComponentOwner); return; }
		if (bTransform)
		{
			const FPreviewUnit* UnitHandle = UnitHandles.FindByPredicate([&](const auto& Entry) { return Entry.View.Get() == ComponentOwner; });
			if (!UnitHandle || !UnitHandle->View.IsValid() || !UnitHandle->Visual.IsValid()) return;
			const FName VisualPartId = UnitHandle->View->FindPreviewVisualPartId(Component);
			UUnitVisualDefinition* Visual = UnitHandle->Visual.Get();
			FVisualPartDefinition* Part = Visual->Parts.FindByPredicate([&](const auto& Entry) { return Entry.VisualPartId == VisualPartId; });
			const FTransform Transform = UnitHandle->View->RemovePreviewRenderOffset(VisualPartId, Component->GetRelativeTransform());
			if (VisualPartId.IsNone() || !Part || !Transform.IsValid()) return;
			TGuardValue<bool> Guard(bUpdating, true);
			Visual->SetFlags(RF_Transactional);
			Visual->Modify();
			Part->RelativeTransform = Transform;
			NotifyAsset(Visual, GET_MEMBER_NAME_CHECKED(UUnitVisualDefinition, Parts));
			bPartTransformsPending = true;
			bRedrawPending = true;
			return;
		}
	}
	if (Object == this)
	{
		if (Property == GET_MEMBER_NAME_CHECKED(ThisClass, SelectedPart)) { RefreshPartConfig(); bRedrawPending = true; return; }
		if (Property == GET_MEMBER_NAME_CHECKED(ThisClass, SelectedRenderLayer)
			|| Property == GET_MEMBER_NAME_CHECKED(ThisClass, SelectedSelectionLayer)
			|| Property == GET_MEMBER_NAME_CHECKED(ThisClass, SelectedSelectionIndex)
			|| Property == GET_MEMBER_NAME_CHECKED(ThisClass, SelectedAnchorX)
			|| Property == GET_MEMBER_NAME_CHECKED(ThisClass, SelectedAnchorZ)) { ApplyPartConfigEdit(Property); return; }
		if (Property == GET_MEMBER_NAME_CHECKED(ThisClass, bPartConfigMode)) { bRedrawPending = true; return; }
		if (Property == GET_MEMBER_NAME_CHECKED(ThisClass, Encounter)
			|| Property == GET_MEMBER_NAME_CHECKED(ThisClass, AllyVisuals)
			|| Property == GET_MEMBER_NAME_CHECKED(ThisClass, PreviewAspectRatio)
			|| Property == GET_MEMBER_NAME_CHECKED(ThisClass, PreviewHUDHeightFraction)
			|| Property == GET_MEMBER_NAME_CHECKED(ThisClass, PreviewShot)) bRefreshPending = true;
		return;
	}
	if (!Encounter) return;
	bool bRelevant = Object == Encounter || Object == Encounter->SlotLayout || Object == Encounter->UnitLayout;
	for (const auto* Visuals : {&AllyVisuals, &Encounter->EnemyVisuals})
		for (UUnitVisualDefinition* Visual : *Visuals)
			if (VisualUses(Visual, Object))
			{
				if (Object == Visual && Property == GET_MEMBER_NAME_CHECKED(UUnitVisualDefinition, Parts)
					&& Event.GetPropertyName() == GET_MEMBER_NAME_CHECKED(FVisualPartDefinition, RelativeTransform))
				{
					bPartTransformsPending = true;
					bRedrawPending = true;
				}
				else { ChangedVisuals.Add(Visual); bRelevant = true; }
			}
	if (bRelevant) bRefreshPending = true;
}

void ABattleEncounterPreviewActor::ClearPreview()
{
	if (UWorld* World = GetWorld())
	{
		for (const FPreviewSlot& Handle : SlotHandles)
			if (Handle.Anchor.IsValid()) World->DestroyActor(Handle.Anchor.Get(), false, false);
		for (const FPreviewUnit& Handle : UnitHandles)
			if (Handle.View.IsValid()) World->DestroyActor(Handle.View.Get(), false, false);
	}
	SlotHandles.Reset();
	UnitHandles.Reset();
	ChangedVisuals.Reset();
	bPartTransformsPending = false;
}

void ABattleEncounterPreviewActor::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	if (!GetWorld() || GetWorld()->WorldType != EWorldType::Editor || IsTemplate()) return;
	if (!PropertyHandle.IsValid())
	{
		PropertyHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddUObject(this, &ThisClass::HandlePropertyChanged);
		MovingHandle = GEngine->OnActorMoving().AddUObject(this, &ThisClass::HandleActorMoved);
		MovedHandle = GEngine->OnActorMoved().AddUObject(this, &ThisClass::HandleActorMoved);
		UndoHandle = FEditorDelegates::PostUndoRedo.AddUObject(this, &ThisClass::HandleUndo);
		PrePIEHandle = FEditorDelegates::PreBeginPIE.AddUObject(this, &ThisClass::HandlePrePIE);
		EndPIEHandle = FEditorDelegates::EndPIE.AddUObject(this, &ThisClass::HandleEndPIE);
		SelectObjectHandle = USelection::SelectObjectEvent.AddUObject(this, &ThisClass::HandleSelectionChanged);
		SelectionChangedHandle = USelection::SelectionChangedEvent.AddUObject(this, &ThisClass::HandleSelectionChanged);
		DrawLabelsHandle = UDebugDrawService::Register(TEXT("Editor"), FDebugDrawDelegate::CreateUObject(this, &ThisClass::DrawPartLabels));
	}
	bRefreshPending = true;
	SetActorTickEnabled(true);
}

void ABattleEncounterPreviewActor::UnbindEditor()
{
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(PropertyHandle);
	if (GEngine) { GEngine->OnActorMoving().Remove(MovingHandle); GEngine->OnActorMoved().Remove(MovedHandle); }
	FEditorDelegates::PostUndoRedo.Remove(UndoHandle);
	FEditorDelegates::PreBeginPIE.Remove(PrePIEHandle);
	FEditorDelegates::EndPIE.Remove(EndPIEHandle);
	USelection::SelectObjectEvent.Remove(SelectObjectHandle);
	USelection::SelectionChangedEvent.Remove(SelectionChangedHandle);
	if (DrawLabelsHandle.IsValid()) UDebugDrawService::Unregister(DrawLabelsHandle);
	DrawLabelsHandle.Reset();
	PropertyHandle.Reset();
}

void ABattleEncounterPreviewActor::Destroyed()
{
	UnbindEditor();
	TGuardValue<bool> Guard(bUpdating, true);
	ClearPreview();
	Super::Destroyed();
}

void ABattleEncounterPreviewActor::BeginDestroy()
{
	UnbindEditor();
	Super::BeginDestroy();
}

void ABattleEncounterPreviewActor::Tick(float DeltaSeconds)
{
	if (GetWorld() && GetWorld()->WorldType == EWorldType::Editor)
	{
		if (!bSuspended && !GIsTransacting)
		{
			if (bRefreshPending) RefreshPreview();
			if (PendingPickView.IsValid()) PickPendingPart();
			if (bPartTransformsPending)
			{
				TGuardValue<bool> Guard(bUpdating, true);
				for (const FPreviewUnit& Handle : UnitHandles)
					if (Handle.View.IsValid()) Handle.View->ApplyPreviewPartTransforms();
				bPartTransformsPending = false;
			}
			if (bRedrawPending)
			{
				if (GEditor) GEditor->RedrawLevelEditingViewports();
				bRedrawPending = false;
			}
		}
		return;
	}
	Super::Tick(DeltaSeconds);
}

void ABattleEncounterPreviewActor::HandleUndo()
{
	for (const FPreviewUnit& Handle : UnitHandles) ChangedVisuals.Add(Handle.Visual);
	bRefreshPending = true;
}

void ABattleEncounterPreviewActor::PostEditUndo()
{
	Super::PostEditUndo();
	HandleUndo();
}

void ABattleEncounterPreviewActor::HandlePrePIE(bool bSimulating)
{
	bSuspended = true;
	TGuardValue<bool> Guard(bUpdating, true);
	ClearPreview();
}

void ABattleEncounterPreviewActor::HandleEndPIE(bool bSimulating)
{
	bSuspended = false;
	bRefreshPending = true;
}
#endif
