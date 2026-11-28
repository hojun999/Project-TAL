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
	ApplyCamera(Encounter->CameraPreset->Camera);
	GetCameraComponent()->SetAspectRatio(PreviewAspectRatio);
	PreviewStatus = TEXT("Outliner에서 Preview Slot / Preview Unit / PreviewActor를 선택해 수정하면 해당 배치 / 카메라 원본에 자동 반영됩니다. 원본 DataAsset도 직접 편집할 수 있습니다. 디스크 저장은 Save All을 사용하세요.");
	if (GEditor) GEditor->RedrawLevelEditingViewports();
#endif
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
	Encounter->CameraPreset->SetFlags(RF_Transactional);
	Encounter->CameraPreset->Modify();
	Encounter->CameraPreset->Camera = CaptureCamera();
	NotifyAsset(Encounter->CameraPreset, GET_MEMBER_NAME_CHECKED(UBattleCameraPreset, Camera));
	SetActorTickEnabled(true);
#endif
}

#if WITH_EDITOR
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
			Encounter->CameraPreset->SetFlags(RF_Transactional);
			Encounter->CameraPreset->Modify();
			Encounter->CameraPreset->Camera = State;
			NotifyAsset(Encounter->CameraPreset, GET_MEMBER_NAME_CHECKED(UBattleCameraPreset, Camera));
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
			Part.ActionFlipbook.Get(), Part.HitFlipbook.Get(), Part.DeathFlipbook.Get()})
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
			const FTransform Transform = Component->GetRelativeTransform();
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
		if (Property == GET_MEMBER_NAME_CHECKED(ThisClass, Encounter)
			|| Property == GET_MEMBER_NAME_CHECKED(ThisClass, AllyVisuals)
			|| Property == GET_MEMBER_NAME_CHECKED(ThisClass, PreviewAspectRatio)
			|| Property == GET_MEMBER_NAME_CHECKED(ThisClass, PreviewHUDHeightFraction)) bRefreshPending = true;
		return;
	}
	if (!Encounter) return;
	bool bRelevant = Object == Encounter || Object == Encounter->SlotLayout || Object == Encounter->UnitLayout || Object == Encounter->CameraPreset;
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
