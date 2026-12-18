#include "BattlePresentation.h"

#include "Battle/Camera/BattleCameraActor.h"
#include "Battle/Encounter/BattleEncounterDefinition.h"
#include "PaperFlipbookComponent.h"
#include "Battle/Placement/BattleSlotAnchor.h"
#include "Battle/Runtime/BattleRuntime.h"
#include "Battle/Runtime/UnitDefinition.h"
#include "Battle/UI/BattleHUDWidget.h"
#include "BattleUnitViewActor.h"
#include "Engine/Engine.h"
#include "Misc/App.h"
#include "Algo/StableSort.h"
#include "Misc/ScopeExit.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Project_TAL.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "UnitVisualDefinition.h"

namespace
{
	FBox VisibleBounds(ABattleUnitViewActor* View)
	{
		FBox Bounds(ForceInit);
		TInlineComponentArray<UPaperFlipbookComponent*> Components(View);
		for (const UPaperFlipbookComponent* Component : Components)
		{
			if (Component->IsVisible()) Bounds += Component->Bounds.GetBox();
		}
		return Bounds;
	}

	bool FailPresentation(FBattlePresentationInitResult& Result, const EBattlePresentationFailure Failure,
		const TCHAR* Reason, const UUnitVisualDefinition* Visual = nullptr)
	{
		Result.Failure = Failure;
		UE_LOG(LogProject_TAL, Error,
			TEXT("Battle presentation failed: %s Unit=%s Slot=%d:%d Visual=%s"), Reason,
			*Result.UnitInstanceId.ToString(), static_cast<int32>(Result.SlotId.Side), Result.SlotId.Index,
			*GetPathNameSafe(Visual));
		return false;
	}
}

UBattlePresentation::UBattlePresentation()
{
	// 기존 자산 재사용(임시값): 템플릿 점프대 이펙트의 색만 바꾼다.
	// 효과음은 비워 둔다(2026-12-18 사용자 결정, 사운드는 별도 업무).
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> BloomEffect(
		TEXT("/Game/LevelPrototyping/Interactable/JumpPad/Assets/NS_JumpPad.NS_JumpPad"));
	FocusBloomCue.Effect = BloomEffect.Object;
	SwitchBloomCue.Effect = BloomEffect.Object;
	FocusBloomCue.EffectColor = FLinearColor(1.0f, 0.25f, 0.05f, 2.0f);
	FocusBloomCue.EffectScale = 0.4f;
	SwitchBloomCue.EffectColor = FLinearColor(0.1f, 0.85f, 0.65f, 2.0f);
	SwitchBloomCue.EffectScale = 0.3f;
}

bool UBattlePresentation::Initialize(UObject* WorldContextObject, UBattleRuntime* InRuntime,
	const TArray<FBattleUnitViewSpawnRequest>& SpawnRequests, FBattlePresentationInitResult& OutResult)
{
	return InitializeInternal(WorldContextObject, InRuntime, SpawnRequests, nullptr, OutResult);
}

bool UBattlePresentation::InitializeEncounter(UObject* WorldContextObject, UBattleRuntime* InRuntime,
	const TArray<FBattleUnitViewSpawnRequest>& SpawnRequests, UBattleEncounterDefinition* Encounter,
	FBattlePresentationInitResult& OutResult)
{
	OutResult = FBattlePresentationInitResult();
	FString Error = TEXT("encounter missing");
	if (!Encounter || !Encounter->ValidateDefinition(Error))
		return FailPresentation(OutResult, EBattlePresentationFailure::InvalidRequest, *Error);
	return InitializeInternal(WorldContextObject, InRuntime, SpawnRequests, Encounter, OutResult);
}

bool UBattlePresentation::InitializeInternal(UObject* WorldContextObject, UBattleRuntime* InRuntime,
	const TArray<FBattleUnitViewSpawnRequest>& SpawnRequests, const UBattleEncounterDefinition* Encounter,
	FBattlePresentationInitResult& OutResult)
{
	OutResult = FBattlePresentationInitResult();
	if (bReady || Runtime || !InRuntime || InRuntime->GetBattlePhase() != EBattlePhase::InProgress)
	{
		return FailPresentation(OutResult, EBattlePresentationFailure::InvalidRuntime, TEXT("invalid runtime"));
	}
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject,
		EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!World)
	{
		return FailPresentation(OutResult, EBattlePresentationFailure::InvalidWorld, TEXT("invalid world"));
	}

	const int32 UnitCount = InRuntime->GetAllies().Num() + InRuntime->GetEnemies().Num();
	if (Encounter && (!Encounter->MatchesWorld(World) || Encounter->EnemyVisuals.Num() != InRuntime->GetEnemies().Num()))
		return FailPresentation(OutResult, EBattlePresentationFailure::InvalidRequest, TEXT("encounter stage or enemy count mismatch"));
	if (SpawnRequests.Num() != UnitCount)
	{
		return FailPresentation(OutResult, EBattlePresentationFailure::InvalidRequest, TEXT("request count mismatch"));
	}

	TMap<FGuid, const FBattleUnitViewSpawnRequest*> RequestsById;
	for (const FBattleUnitViewSpawnRequest& Request : SpawnRequests)
	{
		OutResult.UnitInstanceId = Request.UnitInstanceId;
		if (!Request.UnitInstanceId.IsValid() || !Request.VisualDefinition || !Request.ViewActorClass
			|| Request.ViewActorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
		{
			return FailPresentation(OutResult, EBattlePresentationFailure::InvalidRequest,
				TEXT("invalid unit, visual, or view class"), Request.VisualDefinition);
		}
		if (RequestsById.Contains(Request.UnitInstanceId))
		{
			return FailPresentation(OutResult, EBattlePresentationFailure::DuplicateUnit,
				TEXT("duplicate unit request"), Request.VisualDefinition);
		}
		const FBattleUnitRuntime* Unit = InRuntime->FindUnitRuntime(Request.UnitInstanceId);
		if (!Unit)
		{
			return FailPresentation(OutResult, EBattlePresentationFailure::MissingUnit,
				TEXT("runtime unit missing"), Request.VisualDefinition);
		}
		FString Error;
		if (Request.VisualDefinition->UnitDefinition != Unit->Definition
			|| !Request.VisualDefinition->ValidateDefinition(Error))
		{
			return FailPresentation(OutResult, EBattlePresentationFailure::InvalidVisualDefinition,
				TEXT("visual definition mismatch or validation failure"), Request.VisualDefinition);
		}
		RequestsById.Add(Request.UnitInstanceId, &Request);
		if (Encounter && Unit->SlotId.Side == EBattleSide::Enemy
			&& (!Encounter->EnemyVisuals.IsValidIndex(Unit->SlotId.Index)
				|| Encounter->EnemyVisuals[Unit->SlotId.Index] != Request.VisualDefinition))
			return FailPresentation(OutResult, EBattlePresentationFailure::InvalidVisualDefinition, TEXT("encounter enemy visual mismatch"));
	}

	TArray<ABattleSlotAnchor*> Anchors;
	TMap<FGuid, FTransform> Transforms;
	if (!Encounter)
	{
		for (TActorIterator<ABattleSlotAnchor> It(World); It; ++It)
		{
			ABattleSlotAnchor* Anchor = *It;
			if (!Anchor->SlotId.IsValid() || !Anchor->GetActorTransform().IsValid())
			{
				return FailPresentation(OutResult, EBattlePresentationFailure::InvalidRequest,
					TEXT("invalid slot anchor"));
			}
			if (Anchors.ContainsByPredicate([Anchor](const ABattleSlotAnchor* Existing)
			{
				return Existing->SlotId == Anchor->SlotId;
			}))
			{
				OutResult.SlotId = Anchor->SlotId;
				return FailPresentation(OutResult, EBattlePresentationFailure::DuplicateSlotAnchor,
					TEXT("duplicate slot anchor"));
			}
			Anchors.Add(Anchor);
		}
	}
	const auto ResolveUnitTransforms = [&](const TArray<FBattleUnitRuntime>& Units)
	{
		for (const FBattleUnitRuntime& Unit : Units)
		{
			OutResult.UnitInstanceId = Unit.UnitInstanceId;
			OutResult.SlotId = Unit.SlotId;
			FTransform Transform;
			if (Encounter)
			{
				FString Error;
				if (!Encounter->ResolveTransform(Unit.SlotId, Transform, Error))
					return FailPresentation(OutResult, EBattlePresentationFailure::InvalidRequest, *Error);
			}
			else
			{
				ABattleSlotAnchor** Anchor = Anchors.FindByPredicate([&Unit](const ABattleSlotAnchor* Anchor)
				{
					return Anchor->SlotId == Unit.SlotId;
				});
				if (!Anchor)
				{
					return FailPresentation(OutResult, EBattlePresentationFailure::MissingSlotAnchor,
						TEXT("slot anchor missing"), RequestsById.FindChecked(Unit.UnitInstanceId)->VisualDefinition);
				}
				Transform = (*Anchor)->GetActorTransform();
			}
			Transforms.Add(Unit.UnitInstanceId, Transform);
		}
		return true;
	};
	if (!ResolveUnitTransforms(InRuntime->GetAllies()) || !ResolveUnitTransforms(InRuntime->GetEnemies()))
	{
		return false;
	}

	TArray<ABattleUnitViewActor*> SpawnedViews;
	const auto Rollback = [&SpawnedViews]()
	{
		for (ABattleUnitViewActor* View : SpawnedViews)
		{
			if (IsValid(View) && !View->IsActorBeingDestroyed())
			{
				View->Destroy();
			}
		}
	};
	const auto SpawnUnits = [&](const TArray<FBattleUnitRuntime>& Units)
	{
		for (const FBattleUnitRuntime& Unit : Units)
		{
			OutResult.UnitInstanceId = Unit.UnitInstanceId;
			OutResult.SlotId = Unit.SlotId;
			const FBattleUnitViewSpawnRequest* const* Request = RequestsById.Find(Unit.UnitInstanceId);
			if (!Request)
			{
				return FailPresentation(OutResult, EBattlePresentationFailure::MissingUnit,
					TEXT("spawn request missing"));
			}
			const FTransform SpawnTransform = Transforms.FindChecked(Unit.UnitInstanceId);
			ABattleUnitViewActor* View = World->SpawnActorDeferred<ABattleUnitViewActor>(
				(*Request)->ViewActorClass, SpawnTransform, nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (!View)
			{
				return FailPresentation(OutResult, EBattlePresentationFailure::SpawnFailed,
					TEXT("deferred spawn failed"), (*Request)->VisualDefinition);
			}
			SpawnedViews.Add(View);
			View->FinishSpawning(SpawnTransform);
			if (!IsValid(View) || View->IsActorBeingDestroyed()
				|| !View->InitializeView(Unit.UnitInstanceId, (*Request)->VisualDefinition, SpawnTransform))
			{
				return FailPresentation(OutResult, EBattlePresentationFailure::InitializeViewFailed,
					TEXT("view initialization failed"), (*Request)->VisualDefinition);
			}
			// 아군은 백뷰(뒷모습)로 표시. Back*Flipbook이 비어 있으면 정면 Flipbook을 그대로 쓴다(이번 업무 기준).
			View->SetUseBackView(Unit.SlotId.Side == EBattleSide::Ally);
			for (const FPartRuntime& Part : Unit.Parts)
			{
				const bool bApplied = Part.State == EPartState::Severed
					? View->SeverGameplayPart(Part.PartId)
					: View->SetGameplayPartState(Part.PartId, Part.State);
				if (!bApplied)
				{
					return FailPresentation(OutResult, EBattlePresentationFailure::InitialStateFailed,
						TEXT("initial part state failed"), (*Request)->VisualDefinition);
				}
			}
			Registry.Add(Unit.UnitInstanceId, View);
			View->OnDestroyed.AddDynamic(this, &UBattlePresentation::HandleViewDestroyed);
		}
		return true;
	};

	if (!SpawnUnits(InRuntime->GetAllies()) || !SpawnUnits(InRuntime->GetEnemies()))
	{
		Registry.Reset();
		Rollback();
		return false;
	}

	Runtime = InRuntime;
	bShuttingDown = false;
	bBattleEnded = false;
	BindRuntime();
	for (const FBattleUnitRuntime& Unit : Runtime->GetAllies())
	{
		if (Unit.IsDead())
		{
			HandleUnitDied(Unit.UnitInstanceId);
		}
	}
	for (const FBattleUnitRuntime& Unit : Runtime->GetEnemies())
	{
		if (Unit.IsDead())
		{
			HandleUnitDied(Unit.UnitInstanceId);
		}
	}
	bReady = true;
	OutResult = FBattlePresentationInitResult();
	return true;
}

void UBattlePresentation::BindRuntime()
{
	ActionPreparedHandle = Runtime->OnActionPrepared.AddUObject(this, &UBattlePresentation::HandleActionPrepared);
	HitHandle = Runtime->OnUnitHit.AddUObject(this, &UBattlePresentation::HandleUnitHit);
	DamageHandle = Runtime->OnDamageReported.AddUObject(this, &UBattlePresentation::HandleDamageReported);
	PartStateHandle = Runtime->OnPartStateChanged.AddUObject(this, &UBattlePresentation::HandlePartStateChanged);
	DeathHandle = Runtime->OnUnitDied.AddUObject(this, &UBattlePresentation::HandleUnitDied);
	BattleEndedHandle = Runtime->OnBattleEnded.AddUObject(this, &UBattlePresentation::HandleBattleEnded);
	GajiBloomHandle = Runtime->OnGajiBloomHit.AddUObject(this, &UBattlePresentation::HandleGajiBloomHit);
}

void UBattlePresentation::UnbindRuntime()
{
	if (!Runtime)
	{
		return;
	}
	Runtime->OnActionPrepared.Remove(ActionPreparedHandle);
	Runtime->OnUnitHit.Remove(HitHandle);
	Runtime->OnDamageReported.Remove(DamageHandle);
	Runtime->OnPartStateChanged.Remove(PartStateHandle);
	Runtime->OnUnitDied.Remove(DeathHandle);
	Runtime->OnBattleEnded.Remove(BattleEndedHandle);
	Runtime->OnGajiBloomHit.Remove(GajiBloomHandle);
}

ABattleUnitViewActor* UBattlePresentation::GetUnitView(const FGuid& UnitInstanceId) const
{
	const TWeakObjectPtr<ABattleUnitViewActor>* View = Registry.Find(UnitInstanceId);
	return View ? View->Get() : nullptr;
}

bool UBattlePresentation::GetUnitFocusTransform(const FGuid& UnitInstanceId, FTransform& OutWorldTransform) const
{
	OutWorldTransform = FTransform::Identity;
	ABattleUnitViewActor* View = GetUnitView(UnitInstanceId);
	return bReady && IsValid(View) && View->GetUnitFocusTransform(OutWorldTransform);
}

bool UBattlePresentation::GetPartFocusTransform(const FGuid& UnitInstanceId, const FName PartId,
	FTransform& OutWorldTransform) const
{
	OutWorldTransform = FTransform::Identity;
	ABattleUnitViewActor* View = GetUnitView(UnitInstanceId);
	return bReady && IsValid(View) && View->GetGameplayPartFocusTransform(PartId, OutWorldTransform);
}

bool UBattlePresentation::AttachCamera(ABattleCameraActor* InCamera, UBattleEncounterDefinition* InEncounter)
{
	if (!bReady || !IsValid(InCamera) || !Runtime || !InEncounter) return false;
	FString Error;
	if (!InEncounter->ValidateDefinition(Error))
	{
		UE_LOG(LogProject_TAL, Error, TEXT("AttachCamera 거부: Encounter 검증 실패: %s"), *Error);
		return false;
	}
	OverallCamera = InEncounter->OverallCamera;
	FocusCameras = InEncounter->FocusCameras;
	EnemyLinks = InEncounter->EnemyLinks;
	bCameraStatesValid = true;
	if (!InCamera->ApplyOverall(OverallCamera, 0.0f))
	{
		UE_LOG(LogProject_TAL, Error, TEXT("AttachCamera 거부: OverallCamera 적용 실패"));
		bCameraStatesValid = false;
		FocusCameras.Reset();
		EnemyLinks.Reset();
		return false;
	}
	Camera = InCamera;
	FocusedUnitId.Invalidate();
	return true;
}

bool UBattlePresentation::BeginTurnView(const FGuid AllyUnitInstanceId)
{
	const FBattleUnitRuntime* Ally = Runtime ? Runtime->FindUnitRuntime(AllyUnitInstanceId) : nullptr;
	if (!bReady || bBattleEnded || bShuttingDown || !Ally || Ally->IsDead() || Ally->SlotId.Side != EBattleSide::Ally
		|| !IsValid(GetUnitView(AllyUnitInstanceId))) return false;
	TurnAllyId = AllyUnitInstanceId;
	for (const auto& Entry : Registry)
	{
		if (ABattleUnitViewActor* View = Entry.Value.Get()) View->SetTurnMarker(Entry.Key == AllyUnitInstanceId);
	}
	// 적 행동 재생 중이면 재생 종료 때 FinishPlaybacksIfDone이 포커스를 풀고 입력을 연다.
	const bool bWaiting = !PendingPlaybacks.IsEmpty();
	if (!bWaiting) ReleaseFocus();
	if (UBattleHUDWidget* HUD = DamageHUD.Get()) HUD->SetTurnReady(!bWaiting);
	return true;
}

bool UBattlePresentation::FocusEnemy(const FGuid EnemyId)
{
	const FBattleUnitRuntime* Enemy = Runtime ? Runtime->FindUnitRuntime(EnemyId) : nullptr;
	ABattleUnitViewActor* View = GetUnitView(EnemyId);
	ABattleCameraActor* Active = Camera.Get();
	if (!bReady || bBattleEnded || bShuttingDown || !Active || !Enemy || Enemy->IsDead()
		|| Enemy->SlotId.Side != EBattleSide::Enemy || !IsValid(View) || !bCameraStatesValid) return false;
	if (!FocusCameras.IsValidIndex(Enemy->SlotId.Index))
	{
		UE_LOG(LogProject_TAL, Error, TEXT("FocusEnemy 거부: 적 슬롯 %d의 포커스 구도가 없습니다."), Enemy->SlotId.Index);
		return false;
	}
	if (!Active->ApplyFocus(FocusCameras[Enemy->SlotId.Index], Active->FocusSeconds)) return false;
	FocusedUnitId = EnemyId;
	return true;
}

void UBattlePresentation::ReleaseFocus()
{
	FocusedUnitId.Invalidate();
	ABattleCameraActor* Active = Camera.Get();
	if (!Active) return;
	if (bCameraStatesValid) Active->ApplyOverall(OverallCamera, Active->ReturnSeconds);
	else Active->ReturnToDefault();
}

bool UBattlePresentation::IsCameraMoving() const
{
	const ABattleCameraActor* Active = Camera.Get();
	return Active && Active->IsMoving();
}

TArray<const FBattleUnitRuntime*> UBattlePresentation::GetEnemiesBySlot() const
{
	TArray<const FBattleUnitRuntime*> Slots;
	if (!Runtime) return Slots;
	for (const FBattleUnitRuntime& Enemy : Runtime->GetEnemies())
	{
		const int32 Index = Enemy.SlotId.Index;
		if (Enemy.SlotId.Side != EBattleSide::Enemy || Index < 0) continue;
		if (Slots.Num() <= Index) Slots.SetNumZeroed(Index + 1);
		Slots[Index] = &Enemy;
	}
	return Slots;
}

FGuid UBattlePresentation::ResolveEnemyByDirection(const FGuid& From, const EPartMoveDirection Direction) const
{
	if (!bReady || bBattleEnded || bShuttingDown || EnemyLinks.IsEmpty()) return FGuid();
	const TArray<const FBattleUnitRuntime*> Slots = GetEnemiesBySlot();
	const int32 FromSlot = Slots.IndexOfByPredicate([&From](const FBattleUnitRuntime* Unit)
	{
		return Unit && Unit->UnitInstanceId == From;
	});
	const int32 Next = ResolveEnemyLink(EnemyLinks, FromSlot, Direction, [&Slots](const int32 Slot)
	{
		return Slots.IsValidIndex(Slot) && Slots[Slot] && !Slots[Slot]->IsDead();
	});
	return Slots.IsValidIndex(Next) && Slots[Next] ? Slots[Next]->UnitInstanceId : FGuid();
}

FGuid UBattlePresentation::FindFirstLivingEnemy() const
{
	if (!bReady || bBattleEnded || bShuttingDown) return FGuid();
	const TArray<const FBattleUnitRuntime*> Slots = GetEnemiesBySlot();
	const int32 First = FindFirstSelectableSlot(Slots.Num(), [&Slots](const int32 Slot)
	{
		return Slots[Slot] && !Slots[Slot]->IsDead();
	});
	return Slots.IsValidIndex(First) ? Slots[First]->UnitInstanceId : FGuid();
}

FGuid UBattlePresentation::GetTurnMarkerUnitId() const
{
	if (!bReady || bShuttingDown) return FGuid();
	for (const auto& Entry : Registry)
	{
		const ABattleUnitViewActor* View = Entry.Value.Get();
		if (IsValid(View) && View->IsTurnMarkerVisible()) return Entry.Key;
	}
	return FGuid();
}

bool UBattlePresentation::GetUnitTopLocation(const FGuid& UnitInstanceId, FVector& OutLocation) const
{
	OutLocation = FVector::ZeroVector;
	const ABattleUnitViewActor* View = GetUnitView(UnitInstanceId);
	if (!bReady || bShuttingDown || !IsValid(View)) return false;
	OutLocation = View->GetSpriteTopLocation();
	return true;
}

void UBattlePresentation::SortUnitsLeftToRight(TArray<FGuid>& UnitIds) const
{
	if (!bCameraStatesValid) return;
	// 카메라 액터의 현재 회전은 ReleaseFocus 보간 중일 수 있어 쓰지 않는다.
	const FVector Right = FRotationMatrix(OverallCamera.Rotation).GetUnitAxis(EAxis::Y);
	TArray<TPair<FGuid, double>> Placed;
	TArray<FGuid> Unplaced;
	for (const FGuid& Id : UnitIds)
	{
		const ABattleUnitViewActor* View = GetUnitView(Id);
		if (IsValid(View)) Placed.Emplace(Id, FVector::DotProduct(View->GetActorLocation(), Right));
		else Unplaced.Add(Id);
	}
	Algo::StableSort(Placed, [](const TPair<FGuid, double>& A, const TPair<FGuid, double>& B) { return A.Value < B.Value; });
	UnitIds.Reset();
	for (const TPair<FGuid, double>& Entry : Placed) UnitIds.Add(Entry.Key);
	UnitIds.Append(Unplaced);
}

void UBattlePresentation::ClearPendingPlaybacks()
{
	++FocusRevision;
	for (const TPair<TWeakObjectPtr<ABattleUnitViewActor>, FDelegateHandle>& Entry : PendingPlaybacks)
	{
		if (ABattleUnitViewActor* View = Entry.Key.Get()) View->OnPlaybackFinished.Remove(Entry.Value);
	}
	PendingPlaybacks.Reset();
	bActionPlaying = false;
}

void UBattlePresentation::TrackPlayback(ABattleUnitViewActor* View)
{
	const uint64 Revision = FocusRevision;
	const TWeakObjectPtr<ABattleUnitViewActor> WeakView = View;
	const FDelegateHandle Handle = View->OnPlaybackFinished.AddWeakLambda(this, [this, Revision, WeakView](bool)
	{
		if (Revision != FocusRevision) return;
		RemovePendingView(WeakView.Get());
	});
	PendingPlaybacks.Emplace(View, Handle);
}

void UBattlePresentation::RemovePendingView(const ABattleUnitViewActor* View)
{
	const int32 Removed = PendingPlaybacks.RemoveAll([View](const TPair<TWeakObjectPtr<ABattleUnitViewActor>, FDelegateHandle>& Entry)
	{
		if (Entry.Key.Get() != View && Entry.Key.IsValid()) return false;
		if (ABattleUnitViewActor* Owner = Entry.Key.Get()) Owner->OnPlaybackFinished.Remove(Entry.Value);
		return true;
	});
	if (Removed > 0) FinishPlaybacksIfDone();
}

void UBattlePresentation::FinishPlaybacksIfDone()
{
	if (bAddingPlayback || !bActionPlaying || !PendingPlaybacks.IsEmpty()) return;
	bActionPlaying = false;
	// 행동 시작 직전에 ReleaseFocus()가 이미 전체 구도로 돌려 놨으므로, 끝난 뒤에는 그대로 둔다.
	FocusedUnitId.Invalidate();
	if (UBattleHUDWidget* HUD = DamageHUD.Get()) HUD->SetTurnReady(true);
}

bool UBattlePresentation::TraceEnemyPart(const FVector& Start, const FVector& End,
	FBattleTargetSelection& OutSelection, const FGuid& OnlyUnitId) const
{
	OutSelection = FBattleTargetSelection();
	if (!bReady || bBattleEnded || bShuttingDown || !Runtime) return false;
	double Nearest = TNumericLimits<double>::Max();
	for (const FBattleUnitRuntime& Unit : Runtime->GetEnemies())
	{
		ABattleUnitViewActor* View = GetUnitView(Unit.UnitInstanceId);
		if (Unit.IsDead() || !IsValid(View) || (OnlyUnitId.IsValid() && Unit.UnitInstanceId != OnlyUnitId)) continue;
		FName PartId;
		double Distance;
		if (!View->TraceGameplayPart(Start, End, PartId, Distance) || Distance >= Nearest) continue;
		const FPartRuntime* Part = Unit.FindPart(PartId);
		if (!Part || Part->State == EPartState::Severed) continue;
		Nearest = Distance;
		OutSelection.UnitInstanceId = Unit.UnitInstanceId;
		OutSelection.PartId = PartId;
	}
	return OutSelection.UnitInstanceId.IsValid();
}

void UBattlePresentation::HighlightSelection(const FBattleTargetSelection& Selection)
{
	HighlightTargetRange(Selection, {});
}

void UBattlePresentation::HighlightTargetRange(const FBattleTargetSelection& Selection, const TArray<FName>& RangePartIds)
{
	if (HighlightedSelection.UnitInstanceId == Selection.UnitInstanceId
		&& HighlightedSelection.PartId == Selection.PartId && HighlightedRangeParts == RangePartIds) return;
	if (ABattleUnitViewActor* Previous = GetUnitView(HighlightedSelection.UnitInstanceId))
	{
		Previous->SetSelectedGameplayPart(NAME_None);
	}
	HighlightedSelection = FBattleTargetSelection();
	HighlightedRangeParts.Reset();
	const FBattleUnitRuntime* Unit = Runtime ? Runtime->FindUnitRuntime(Selection.UnitInstanceId) : nullptr;
	const FPartRuntime* Part = Unit ? Unit->FindPart(Selection.PartId) : nullptr;
	ABattleUnitViewActor* View = GetUnitView(Selection.UnitInstanceId);
	if (!bReady || bBattleEnded || bShuttingDown || !IsValid(View) || !Unit || Unit->IsDead()
		|| !Part || Part->State == EPartState::Severed) return;
	View->SetHighlightedGameplayParts(Selection.PartId, RangePartIds);
	HighlightedSelection = Selection;
	HighlightedRangeParts = RangePartIds;
}

void UBattlePresentation::HandleActionPrepared(const FGuid UnitInstanceId, const FGuid TargetUnitInstanceId,
	const FName TargetPartId)
{
	// 아군·적 모두 행동 재생을 시작하기 직전에 포커스를 풀어 전체 구도에서 재생한다. 끝날 때까지 HUD 입력을 막는다.
	ClearPendingPlaybacks();
	ReleaseFocus();
	GajiBloomCueIndex = 0;
	if (UBattleHUDWidget* HUD = DamageHUD.Get()) HUD->SetTurnReady(false);
	// 적 행동이면 피격 표시를 시작한다(대상이 아군이면 그 아군). 아군 행동은 피격 표시를 바꾸지 않는다.
	const FBattleUnitRuntime* Actor = Runtime ? Runtime->FindUnitRuntime(UnitInstanceId) : nullptr;
	if (UBattleHUDWidget* HUD = DamageHUD.Get(); HUD && bReady && !bShuttingDown && Actor && Actor->SlotId.Side == EBattleSide::Enemy)
	{
		const FBattleUnitRuntime* Target = Runtime->FindUnitRuntime(TargetUnitInstanceId);
		HUD->BeginHitView(Target && Target->SlotId.Side == EBattleSide::Ally ? TargetUnitInstanceId : FGuid());
	}
	bActionPlaying = true;
	ABattleUnitViewActor* View = GetUnitView(UnitInstanceId);
	bAddingPlayback = true;
	if (IsValid(View) && View->PlayAction()) TrackPlayback(View);
	bAddingPlayback = false;
	FinishPlaybacksIfDone();
}

void UBattlePresentation::SetDamageHUD(UBattleHUDWidget* InHUD)
{
	DamageHUD = InHUD;
}

void UBattlePresentation::HandleDamageReported(const FGuid UnitInstanceId, const FName PartId,
	const int32 Amount, const EBattleDamageKind Kind)
{
	ABattleUnitViewActor* View = GetUnitView(UnitInstanceId);
	FVector Location;
	if (!bReady || bShuttingDown || (Amount <= 0 && Kind != EBattleDamageKind::Miss) || !DamageHUD.IsValid()
		|| !IsValid(View) || !View->GetGameplayPartDamageLocation(PartId, Location)) return;
	if (Kind == EBattleDamageKind::Miss)
	{
		DamageHUD->AddFloatingText(UnitInstanceId, PartId, Location, TEXT("Miss"), false);
		return;
	}
	const bool bSmall = Kind == EBattleDamageKind::Connected || Kind == EBattleDamageKind::DisabledDispersion
		|| Kind == EBattleDamageKind::DamagedDispersion;
	DamageHUD->AddDamageNumber(UnitInstanceId, PartId, Location, Amount, bSmall);
}

void UBattlePresentation::HandleUnitHit(const FGuid UnitInstanceId, const FName PartId)
{
	// 맞은 아군을 피격 표시에 더한다(아군은 적 행동에만 맞는다). View 유무와 무관하다.
	const FBattleUnitRuntime* Unit = Runtime ? Runtime->FindUnitRuntime(UnitInstanceId) : nullptr;
	if (UBattleHUDWidget* HUD = DamageHUD.Get(); HUD && bReady && !bShuttingDown && Unit && Unit->SlotId.Side == EBattleSide::Ally)
	{
		HUD->AddHitAlly(UnitInstanceId);
	}
	ABattleUnitViewActor* View = GetUnitView(UnitInstanceId);
	if (!View) return;
	// 같은 View의 이전 재생이 이 Hit로 교체되며 대기 목록이 잠깐 비어도 끝난 것으로 치지 않는다.
	bAddingPlayback = true;
	const bool bPlayed = View->PlayHit(PartId);
	if (bPlayed && bActionPlaying) TrackPlayback(View);
	bAddingPlayback = false;
	FinishPlaybacksIfDone();
}

void UBattlePresentation::HandleGajiBloomHit(const FGuid UnitInstanceId, const FName PartId, const EGajiBloomKind Kind)
{
	ABattleUnitViewActor* View = GetUnitView(UnitInstanceId);
	if (!bReady || bShuttingDown || Kind == EGajiBloomKind::None || !IsValid(View)) return;
	FBox Bounds;
	if (!View->GetGameplayPartBounds(PartId, Bounds))
	{
		UE_LOG(LogProject_TAL, Warning, TEXT("GajiBloomCue 건너뜀: 부위 범위 없음 Unit=%s Part=%s"),
			*UnitInstanceId.ToString(), *PartId.ToString());
		return;
	}
	// 피해 숫자(범위 위쪽)와 겹치지 않게 부위 가운데에서 재생한다.
	const FVector Location = Bounds.GetCenter();
	const FGajiBloomCue Cue = Kind == EGajiBloomKind::Switch ? SwitchBloomCue : FocusBloomCue;
	const int32 Index = GajiBloomCueIndex++;
	UWorld* World = View->GetWorld();
	const float Delay = Index * GajiBloomCueInterval;
	// SetTimer는 0 이하 지연이면 실행하지 않는다.
	if (Delay <= 0.0f || !World)
	{
		PlayGajiBloomCueNow(Cue, Location, PartId, Kind, Index, World);
		return;
	}
	// 다타는 한 프레임에 모두 알리므로 순번만큼 늦춰 횟수가 보이게 한다. 전투가 끝나도 예약분은 재생한다.
	const TWeakObjectPtr<UWorld> WeakWorld = World;
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this,
		[this, Cue, Location, PartId, Kind, Index, WeakWorld]()
		{
			PlayGajiBloomCueNow(Cue, Location, PartId, Kind, Index, WeakWorld.Get());
		}), Delay, false);
}

void UBattlePresentation::PlayGajiBloomCueNow(const FGajiBloomCue& Cue, const FVector& Location, const FName PartId,
	const EGajiBloomKind Kind, const int32 Index, UWorld* World)
{
#if WITH_DEV_AUTOMATION_TESTS
	PlayedGajiBloomCues.Emplace(PartId, Kind, Index);
#endif
	UE_LOG(LogProject_TAL, Log, TEXT("GajiBloomCue Kind=%s Part=%s Index=%d"),
		*UEnum::GetValueAsString(Kind), *PartId.ToString(), Index);
	if (!World) return;
	// -nullrhi(자동 테스트)에서는 GPU 이미터가 있는 이펙트를 만들지 않는다.
	if (Cue.Effect && FApp::CanEverRender())
	{
		if (UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Cue.Effect, Location,
			FRotator::ZeroRotator, FVector(Cue.EffectScale), true, false))
		{
			Effect->SetVariableLinearColor(TEXT("User.Color"), Cue.EffectColor);
			Effect->Activate();
			// 무한 반복 이펙트라 잠깐 켠 뒤 끈다. 자동 삭제는 입자가 모두 사라진 뒤 된다.
			if (GajiBloomEffectSeconds > 0.0f)
			{
				FTimerHandle Handle;
				World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateUObject(Effect, &UNiagaraComponent::Deactivate),
					GajiBloomEffectSeconds, false);
			}
			else
			{
				Effect->Deactivate();
			}
		}
	}
	if (Cue.Sound) UGameplayStatics::PlaySoundAtLocation(World, Cue.Sound, Location, Cue.Volume, Cue.Pitch);
}

void UBattlePresentation::HandlePartStateChanged(const FGuid UnitInstanceId, const FName PartId,
	const EPartState State)
{
	if (State == EPartState::Severed && HighlightedSelection.UnitInstanceId == UnitInstanceId
		&& HighlightedSelection.PartId == PartId) HighlightSelection(FBattleTargetSelection());
	if (ABattleUnitViewActor* View = GetUnitView(UnitInstanceId))
	{
		State == EPartState::Severed ? View->SeverGameplayPart(PartId) : View->SetGameplayPartState(PartId, State);
	}
}

void UBattlePresentation::HandleUnitDied(const FGuid UnitInstanceId)
{
	if (HighlightedSelection.UnitInstanceId == UnitInstanceId) HighlightSelection(FBattleTargetSelection());
	ABattleUnitViewActor* View = GetUnitView(UnitInstanceId);
	if (bShuttingDown || !IsValid(View) || PendingDeaths.Contains(UnitInstanceId))
	{
		return;
	}
	PendingDeaths.Add(UnitInstanceId, FDelegateHandle());
	// 사망 재생이 같은 View의 피격 재생을 교체하며 대기 목록이 잠깐 비어도 끝난 것으로 치지 않고, 사망 재생이 끝날 때까지 기다린다.
	bool bAccepted;
	{
		TGuardValue<bool> Adding(bAddingPlayback, true);
		bAccepted = View->PlayDeath();
		if (bAccepted && bActionPlaying && IsValid(View)) TrackPlayback(View);
	}
	ON_SCOPE_EXIT { FinishPlaybacksIfDone(); };
	const TWeakObjectPtr<ABattleUnitViewActor>* CurrentView = Registry.Find(UnitInstanceId);
	if (bShuttingDown || !CurrentView || CurrentView->Get() != View || !IsValid(View))
	{
		PendingDeaths.Remove(UnitInstanceId);
		return;
	}
	if (!bAccepted)
	{
		CleanupView(UnitInstanceId);
		if (bBattleEnded && PendingDeaths.IsEmpty())
		{
			Shutdown();
		}
		return;
	}
	FDelegateHandle& Handle = PendingDeaths.FindChecked(UnitInstanceId);
	Handle = View->OnPlaybackFinished.AddWeakLambda(this, [this, UnitInstanceId](const bool bCompleted)
	{
		HandleDeathFinished(UnitInstanceId, bCompleted);
	});
}

void UBattlePresentation::HandleBattleEnded(const EBattleResult Result)
{
	HighlightSelection(FBattleTargetSelection());
	ClearPendingPlaybacks();
	ReleaseFocus();
	bBattleEnded = true;
	if (PendingDeaths.IsEmpty())
	{
		Shutdown();
	}
}

void UBattlePresentation::HandleDeathFinished(const FGuid UnitInstanceId, const bool bCompleted)
{
	if (bShuttingDown || !PendingDeaths.Contains(UnitInstanceId))
	{
		return;
	}
	CleanupView(UnitInstanceId);
	if (bBattleEnded && PendingDeaths.IsEmpty())
	{
		Shutdown();
	}
}

void UBattlePresentation::CleanupView(const FGuid UnitInstanceId)
{
	if (HighlightedSelection.UnitInstanceId == UnitInstanceId) HighlightSelection(FBattleTargetSelection());
	ABattleUnitViewActor* View = GetUnitView(UnitInstanceId);
	if (FocusedUnitId == UnitInstanceId) ReleaseFocus();
	if (View) RemovePendingView(View);
	if (FDelegateHandle* Handle = PendingDeaths.Find(UnitInstanceId); View && Handle && Handle->IsValid())
	{
		View->OnPlaybackFinished.Remove(*Handle);
	}
	PendingDeaths.Remove(UnitInstanceId);
	Registry.Remove(UnitInstanceId);
	if (IsValid(View))
	{
		View->OnDestroyed.RemoveDynamic(this, &UBattlePresentation::HandleViewDestroyed);
		if (!View->IsActorBeingDestroyed())
		{
			View->Destroy();
		}
	}
}

void UBattlePresentation::HandleViewDestroyed(AActor* DestroyedActor)
{
	if (bShuttingDown)
	{
		return;
	}
	ABattleUnitViewActor* View = Cast<ABattleUnitViewActor>(DestroyedActor);
	const FGuid UnitInstanceId = View ? View->GetUnitInstanceId() : FGuid();
	if (HighlightedSelection.UnitInstanceId == UnitInstanceId)
	{
		HighlightedSelection = FBattleTargetSelection();
		HighlightedRangeParts.Reset();
	}
	if (FocusedUnitId == UnitInstanceId) ReleaseFocus();
	if (View) RemovePendingView(View);
	const TWeakObjectPtr<ABattleUnitViewActor>* Registered = Registry.Find(UnitInstanceId);
	if (Registered && Registered->Get() == View)
	{
		PendingDeaths.Remove(UnitInstanceId);
		Registry.Remove(UnitInstanceId);
	}
	if (bBattleEnded && PendingDeaths.IsEmpty())
	{
		Shutdown();
	}
}

void UBattlePresentation::Shutdown()
{
	if (bShuttingDown)
	{
		return;
	}
	bShuttingDown = true;
	HighlightSelection(FBattleTargetSelection());
	ClearPendingPlaybacks();
	ReleaseFocus();
	Camera.Reset();
	EnemyLinks.Reset();
	TurnAllyId.Invalidate();
	bReady = false;
	UnbindRuntime();
	DamageHUD.Reset();
	TArray<TWeakObjectPtr<ABattleUnitViewActor>> Views;
	Registry.GenerateValueArray(Views);
	for (const TPair<FGuid, FDelegateHandle>& Entry : PendingDeaths)
	{
		if (ABattleUnitViewActor* View = GetUnitView(Entry.Key); View && Entry.Value.IsValid())
		{
			View->OnPlaybackFinished.Remove(Entry.Value);
		}
	}
	PendingDeaths.Reset();
	Registry.Reset();
	Runtime = nullptr;
	for (const TWeakObjectPtr<ABattleUnitViewActor>& WeakView : Views)
	{
		if (ABattleUnitViewActor* View = WeakView.Get(); IsValid(View) && !View->IsActorBeingDestroyed())
		{
			View->OnDestroyed.RemoveDynamic(this, &UBattlePresentation::HandleViewDestroyed);
			View->Destroy();
		}
	}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Battle/Encounter/BattleEncounterDefinition.h"
#include "Battle/Placement/BattleSlotLayoutDefinition.h"
#include "Battle/Placement/BattleUnitLayoutDefinition.h"
#include "Battle/Skills/SkillDefinition.h"
#include "Camera/CameraComponent.h"
#include "Equipment/PartyEquipmentState.h"
#include "Misc/AutomationTest.h"
#include "PaperFlipbook.h"
#include "PaperFlipbookComponent.h"

namespace
{
	UUnitDefinition* MakePresentationUnit(const EDeathConditionType DeathType)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->DisplayName = FText::FromString(TEXT("P20 Test Unit"));
		Unit->MaxTotalHP = 10;
		Unit->InitialTargetPartId = TEXT("core");
		FPartDefinition& Part = Unit->Parts.AddDefaulted_GetRef();
		Part.PartId = TEXT("core");
		Part.DisplayName = FText::FromString(TEXT("Core"));
		Part.MaxHP = 10;
		Part.bCorePart = true;
		Part.VisualPartIds = {TEXT("core")};
		FDeathConditionDefinition& Death = Unit->DeathConditions.AddDefaulted_GetRef();
		Death.Type = DeathType;
		if (DeathType != EDeathConditionType::TotalHPDepleted)
		{
			Death.PartIds = {TEXT("core")};
		}
		return Unit;
	}

	UUnitVisualDefinition* MakePresentationVisual(UUnitDefinition* Unit)
	{
		UPaperFlipbook* State = NewObject<UPaperFlipbook>();
		UPaperFlipbook* OneShot = NewObject<UPaperFlipbook>();
		{
			FScopedFlipbookMutator Mutator(State);
			Mutator.FramesPerSecond = 10.0f;
			Mutator.KeyFrames.AddDefaulted_GetRef().FrameRun = 1;
		}
		{
			FScopedFlipbookMutator Mutator(OneShot);
			Mutator.FramesPerSecond = 10.0f;
			Mutator.KeyFrames.AddDefaulted_GetRef().FrameRun = 2;
		}
		UUnitVisualDefinition* Visual = NewObject<UUnitVisualDefinition>();
		Visual->UnitDefinition = Unit;
		FVisualPartDefinition& Part = Visual->Parts.AddDefaulted_GetRef();
		Part.VisualPartId = TEXT("core");
		Part.GameplayPartId = TEXT("core");
		Part.bGameplayPartFocus = true;
		Part.NormalFlipbook = State;
		Part.DisabledFlipbook = State;
		Part.DamagedFlipbook = State;
		Part.ActionFlipbook = OneShot;
		Part.HitFlipbook = OneShot;
		Part.DeathFlipbook = OneShot;
		return Visual;
	}

	FBattleUnitViewSpawnRequest MakeSpawnRequest(const FGuid UnitId, UUnitVisualDefinition* Visual)
	{
		FBattleUnitViewSpawnRequest Request;
		Request.UnitInstanceId = UnitId;
		Request.VisualDefinition = Visual;
		Request.ViewActorClass = ABattleUnitViewActor::StaticClass();
		return Request;
	}

	ABattleSlotAnchor* AddPresentationAnchor(UWorld* World, const EBattleSide Side, const int32 Index)
	{
		ABattleSlotAnchor* Anchor = World->SpawnActor<ABattleSlotAnchor>();
		Anchor->SlotId.Side = Side;
		Anchor->SlotId.Index = Index;
		Anchor->SetActorLocation(FVector(Index * 100.0, Side == EBattleSide::Ally ? 0.0 : 500.0, 0.0));
		return Anchor;
	}

	// 수동 카메라 기준 Encounter(StageMap 참조만 있고 적 수에 맞는 FocusCameras를 가진다). AttachCamera의 ValidateDefinition만 통과하면 된다.
	UBattleEncounterDefinition* BuildCameraOnlyEncounter(const int32 EnemyCount, const TArray<UUnitVisualDefinition*>& EnemyVisuals)
	{
		UBattleEncounterDefinition* Encounter = NewObject<UBattleEncounterDefinition>();
		Encounter->StageMap = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Engine/Transient.TransientWorld")));
		Encounter->SlotLayout = NewObject<UBattleSlotLayoutDefinition>();
		Encounter->UnitLayout = NewObject<UBattleUnitLayoutDefinition>();
		for (int32 Index = 0; Index < EnemyCount; ++Index)
		{
			FBattleSlotPosition& Slot = Encounter->SlotLayout->Slots.AddDefaulted_GetRef();
			Slot.SlotId.Side = EBattleSide::Enemy;
			Slot.SlotId.Index = Index;
			Slot.Position = FVector(Index * 100.0, -200.0, 0.0);
			FBattleUnitPlacement& Unit = Encounter->UnitLayout->Units.AddDefaulted_GetRef();
			Unit.SlotId = Slot.SlotId;
			Unit.RelativeTransform = FTransform::Identity;
		}
		for (UUnitVisualDefinition* Visual : EnemyVisuals) Encounter->EnemyVisuals.Add(Visual);
		FBattleCameraState Overall;
		Overall.Location = FVector(-800.0, 600.0, 180.0);
		Overall.Rotation = FRotator(-8.0, -90.0, 0.0);
		Overall.Projection = ECameraProjectionMode::Perspective;
		Overall.FOV = 50.0f;
		Overall.OrthoWidth = 1200.0f;
		Encounter->OverallCamera = Overall;
		for (int32 Index = 0; Index < EnemyCount; ++Index)
		{
			FBattleCameraState Focus = Overall;
			// 포커스별로 눈에 띄는 차이를 둬 전환을 검증한다. yaw/pitch/위치 세 축이 모두 바뀌어야 전환 자체는 확인할 수 있다.
			Focus.Rotation.Yaw += static_cast<float>((Index + 1) * 10);
			Focus.Rotation.Pitch -= static_cast<float>((Index + 1) * 2);
			Focus.Location.X += static_cast<float>((Index + 1) * 50);
			Encounter->FocusCameras.Add(Focus);
		}
		return Encounter;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattlePresentationTest, "ProjectTAL.P20.BattlePresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattlePresentationTest::RunTest(const FString& Parameters)
{
	UUnitDefinition* AllyDefinition = MakePresentationUnit(EDeathConditionType::TotalHPDepleted);
	UUnitDefinition* TotalDeathDefinition = MakePresentationUnit(EDeathConditionType::TotalHPDepleted);
	FDeathConditionDefinition& PartDeath = TotalDeathDefinition->DeathConditions.AddDefaulted_GetRef();
	PartDeath.Type = EDeathConditionType::AnyPartDepleted;
	PartDeath.PartIds = {TEXT("core")};
	UUnitVisualDefinition* AllyVisual = MakePresentationVisual(AllyDefinition);
	UUnitVisualDefinition* TotalDeathVisual = MakePresentationVisual(TotalDeathDefinition);
	UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
	const FGuid AllyOneId = FGuid::NewGuid();
	const FGuid AllyTwoId = FGuid::NewGuid();
	TestTrue(TEXT("아군 2명 등록"), Party->RegisterCharacter(AllyOneId, AllyDefinition)
		&& Party->RegisterCharacter(AllyTwoId, AllyDefinition));
	FBattleParticipantInput AllyOne;
	AllyOne.Definition = AllyDefinition;
	AllyOne.PartyEquipmentState = Party;
	AllyOne.CharacterId = AllyOneId;
	FBattleParticipantInput AllyTwo = AllyOne;
	AllyTwo.CharacterId = AllyTwoId;
	FBattleParticipantInput EnemyOne;
	EnemyOne.Definition = TotalDeathDefinition;
	FBattleParticipantInput EnemyTwo;
	EnemyTwo.Definition = TotalDeathDefinition;
	UBattleRuntime* TestRuntime = NewObject<UBattleRuntime>();
	TestTrue(TEXT("2:2 Runtime 시작"), TestRuntime->StartBattle({AllyOne, AllyTwo}, {EnemyOne, EnemyTwo}, 20));
	TArray<FGuid> EnemyIds;
	TestRuntime->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);
	TestTrue(TEXT("두 적 GUID 독립"), EnemyIds.Num() == 2 && EnemyIds[0] != EnemyIds[1]);
	TestTrue(TEXT("초기 손상 설정"), TestRuntime->SetPartState(AllyOneId, TEXT("core"), EPartState::Damaged));
	FBattleUnitRuntime BeforePresentation;
	TestTrue(TEXT("Presentation 전 Runtime 복사"), TestRuntime->GetUnitRuntime(AllyOneId, BeforePresentation));

	// 최소 명중률 5% 때문에 회피가 나올 때까지 시드를 바꾼다.
	UUnitDefinition* MissAttacker = MakePresentationUnit(EDeathConditionType::TotalHPDepleted);
	MissAttacker->Speed = 100.0f;
	MissAttacker->bUsesActionPoints = true;
	MissAttacker->MaxActionPoints = 10;
	MissAttacker->InitialActionPoints = 10;
	MissAttacker->Accuracy = 0.0f;
	UUnitDefinition* MissTarget = MakePresentationUnit(EDeathConditionType::TotalHPDepleted);
	MissTarget->EvasionRate = 1000.0f;
	USkillDefinition* MissSkill = NewObject<USkillDefinition>();
	MissSkill->SkillId = TEXT("P20MissSkill");
	MissSkill->DisplayName = FText::FromString(TEXT("P20 Miss Skill"));
	MissSkill->AttackType = EAttackType::Slash;
	MissSkill->BaseDamage = 5.0f;
	MissSkill->UsageParts.PartIds.Add(TEXT("core"));
	MissSkill->ActionPointCost = 1;
	MissSkill->bAlwaysHits = false;
	const FGuid MissTargetCharacterId = FGuid::NewGuid();
	TestTrue(TEXT("회피 대상 등록"), Party->RegisterCharacter(MissTargetCharacterId, MissTarget));
	FBattleParticipantInput MissTargetInput;
	MissTargetInput.Definition = MissTarget;
	MissTargetInput.PartyEquipmentState = Party;
	MissTargetInput.CharacterId = MissTargetCharacterId;
	FBattleParticipantInput MissAttackerInput;
	MissAttackerInput.Definition = MissAttacker;
	bool bMissed = false;
	TArray<TPair<int32, EBattleDamageKind>> MissReports;
	for (int32 Seed = 0; Seed < 50 && !bMissed; ++Seed)
	{
		UBattleRuntime* MissRuntime = NewObject<UBattleRuntime>();
		FSkillExecutionRequest MissRequest;
		if (!MissRuntime->StartBattle({MissTargetInput}, {MissAttackerInput}, Seed)
			|| !MissRuntime->BeginCurrentActivation(MissRequest.UnitInstanceId, MissRequest.ExpectedRoundNumber)) break;
		MissReports.Reset();
		MissRuntime->OnDamageReported.AddLambda([&MissReports](FGuid, FName, const int32 Amount, const EBattleDamageKind Kind)
		{
			MissReports.Emplace(Amount, Kind);
		});
		MissRequest.Skill = MissSkill;
		MissRequest.TargetUnitInstanceId = MissRuntime->GetAllies()[0].UnitInstanceId;
		MissRequest.TargetPartId = TEXT("core");
		FSkillExecutionResult MissResult;
		if (!MissRuntime->ExecuteSkill(MissRequest, MissResult)) break;
		bMissed = MissResult.DirectResults.Num() == 1 && MissResult.DirectResults[0].Outcome == ESkillTargetOutcome::Miss;
	}
	TestTrue(TEXT("회피 실행"), bMissed);
	TestTrue(TEXT("회피 시 Miss 신호 1회, 피해 0"), MissReports.Num() == 1 && MissReports[0].Key == 0
		&& MissReports[0].Value == EBattleDamageKind::Miss);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	AddPresentationAnchor(World, EBattleSide::Ally, 0);
	AddPresentationAnchor(World, EBattleSide::Ally, 1);
	AddPresentationAnchor(World, EBattleSide::Enemy, 0);
	TArray<FBattleUnitViewSpawnRequest> Requests = {
		MakeSpawnRequest(AllyOneId, AllyVisual), MakeSpawnRequest(AllyTwoId, AllyVisual),
		MakeSpawnRequest(EnemyIds[0], TotalDeathVisual), MakeSpawnRequest(EnemyIds[1], TotalDeathVisual)};
	UBattlePresentation* Presentation = NewObject<UBattlePresentation>();
	FBattlePresentationInitResult InitResult;
	AddExpectedError(TEXT("Battle presentation failed: slot anchor missing"),
		EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Anchor 누락 선검증"), Presentation->Initialize(World, TestRuntime, Requests, InitResult));
	TestEqual(TEXT("누락 Slot 오류"), InitResult.Failure, EBattlePresentationFailure::MissingSlotAnchor);
	TArray<AActor*> ExistingViews;
	for (TActorIterator<ABattleUnitViewActor> It(World); It; ++It)
	{
		ExistingViews.Add(*It);
	}
	TestTrue(TEXT("선검증 실패 Spawn 0"), ExistingViews.IsEmpty());
	AddPresentationAnchor(World, EBattleSide::Enemy, 1);
	TestTrue(TEXT("4개 View Ready"), Presentation->Initialize(World, TestRuntime, Requests, InitResult)
		&& Presentation->IsReady());
	UBattleHUDWidget* DamageHUD = NewObject<UBattleHUDWidget>();
	Presentation->SetDamageHUD(DamageHUD);
	TestRuntime->OnDamageReported.Broadcast(EnemyIds[0], TEXT("core"), 0, EBattleDamageKind::Miss);
	TestTrue(TEXT("회피 시 큰 Miss 글자"), DamageHUD->DamageNumbers.Num() == 1
		&& DamageHUD->DamageNumbers[0].Text == TEXT("Miss") && !DamageHUD->DamageNumbers[0].bSmall);
	TestRuntime->OnDamageReported.Broadcast(EnemyIds[0], TEXT("core"), 0, EBattleDamageKind::Direct);
	TestEqual(TEXT("피해 0 숫자는 계속 무시"), DamageHUD->DamageNumbers.Num(), 1);
	ABattleUnitViewActor* EnemyOneView = Presentation->GetUnitView(EnemyIds[0]);
	ABattleUnitViewActor* EnemyTwoView = Presentation->GetUnitView(EnemyIds[1]);
	ABattleUnitViewActor* AllyTwoView = Presentation->GetUnitView(AllyTwoId);
	TestTrue(TEXT("동일 Definition 두 적 View 독립"), IsValid(EnemyOneView) && IsValid(EnemyTwoView)
		&& EnemyOneView != EnemyTwoView);
	FTransform Focus;
	TestTrue(TEXT("Unit Focus"), Presentation->GetUnitFocusTransform(AllyOneId, Focus));
	TestTrue(TEXT("Part Focus"), Presentation->GetPartFocusTransform(AllyOneId, TEXT("core"), Focus));
	FBattleUnitRuntime AfterPresentation;
	TestTrue(TEXT("Presentation 후 Runtime 복사"), TestRuntime->GetUnitRuntime(AllyOneId, AfterPresentation));
	TestTrue(TEXT("View 초기화가 Runtime 불변"), BeforePresentation.CurrentTotalHP == AfterPresentation.CurrentTotalHP
		&& BeforePresentation.Parts[0].State == AfterPresentation.Parts[0].State);
	TestTrue(TEXT("절단 이벤트"), TestRuntime->SetPartState(AllyOneId, TEXT("core"), EPartState::Severed));
	TestFalse(TEXT("절단 Part Focus 실패"), Presentation->GetPartFocusTransform(AllyOneId, TEXT("core"), Focus));

	TestTrue(TEXT("사망 재생 시작"), TestRuntime->ChangeTotalHP(AllyTwoId, -10));
	TestTrue(TEXT("사망 재생 중 절단 취소"), AllyTwoView->SeverGameplayPart(TEXT("core")));
	TestTrue(TEXT("사망 취소는 전체를 종료하지 않음"), Presentation->IsReady()
		&& Presentation->GetUnitView(AllyTwoId) == nullptr);

	TestTrue(TEXT("Hit 재생 시작"), EnemyOneView->PlayHit(TEXT("core")));
	bool bNestedDeathTriggered = false;
	EBattleResult NestedBattleResult = EBattleResult::None;
	const FDelegateHandle ReentryHandle = EnemyOneView->OnPlaybackFinished.AddLambda(
		[&](const bool bCompleted)
		{
			if (!bCompleted && !bNestedDeathTriggered)
			{
				bNestedDeathTriggered = true;
				TestRuntime->ChangePartHP(EnemyIds[1], TEXT("core"), -10);
				NestedBattleResult = TestRuntime->EvaluateBattleResult();
			}
		});
	TestTrue(TEXT("TotalHP 사망이 Hit를 교체"), TestRuntime->ChangeTotalHP(EnemyIds[0], -10));
	EnemyOneView->OnPlaybackFinished.Remove(ReentryHandle);
	TestTrue(TEXT("Hit 취소 콜백 중 PartHP 사망 재진입"), bNestedDeathTriggered
		&& NestedBattleResult == EBattleResult::Victory
		&& EnemyOneView->ActivePlayback == ABattleUnitViewActor::EPlayback::Death
		&& EnemyTwoView->ActivePlayback == ABattleUnitViewActor::EPlayback::Death
		&& Presentation->PendingDeaths.Num() == 2);
	TestEqual(TEXT("Runtime 승리 즉시 확정"), TestRuntime->EvaluateBattleResult(), EBattleResult::Victory);
	TestTrue(TEXT("Death 진행 중 Ready 유지"), Presentation->IsReady());
	const TSet<FName> DeathParticipants = EnemyOneView->ActiveParticipants;
	for (const FName VisualPartId : DeathParticipants)
	{
		EnemyOneView->RuntimeParts.FindChecked(VisualPartId).Component->TickComponent(0.21f,
			LEVELTICK_All, nullptr);
	}
	TestTrue(TEXT("첫 Death 뒤 둘째 View 유지"), Presentation->IsReady()
		&& Presentation->GetUnitView(EnemyIds[0]) == nullptr && Presentation->GetUnitView(EnemyIds[1]) == EnemyTwoView);
	EnemyTwoView->Destroy();
	TestFalse(TEXT("외부 Actor 파괴로 마지막 Death 대기 해제"), Presentation->IsReady());
	Presentation->Shutdown();
	Presentation->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);

	// TASK-86 수동 카메라: 공격 시작 직전(HandleActionPrepared)에 무조건 ReleaseFocus 하고 전체 구도에서 재생한다.
	// 공격·피격 재생이 모두 끝날 때까지 HUD 입력을 막고, 끝난 뒤에도 전체 구도를 유지한다.
	{
		UBattleRuntime* ViewRuntime = NewObject<UBattleRuntime>();
		if (!TestTrue(TEXT("수동 카메라 2:2 Runtime 시작"), ViewRuntime->StartBattle({AllyOne, AllyTwo}, {EnemyOne, EnemyTwo}, 85))) return false;
		TArray<FGuid> Allies, Enemies;
		ViewRuntime->GetUnitInstanceIds(EBattleSide::Ally, Allies);
		ViewRuntime->GetUnitInstanceIds(EBattleSide::Enemy, Enemies);
		UWorld* ViewWorld = UWorld::CreateWorld(EWorldType::Game, false);
		FWorldContext& ViewContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		ViewContext.SetCurrentWorld(ViewWorld);
		ViewWorld->InitializeActorsForPlay(FURL());
		for (const EBattleSide Side : {EBattleSide::Ally, EBattleSide::Enemy})
		{
			AddPresentationAnchor(ViewWorld, Side, 0);
			AddPresentationAnchor(ViewWorld, Side, 1);
		}
		UBattlePresentation* View = NewObject<UBattlePresentation>();
		FBattlePresentationInitResult ViewResult;
		ABattleCameraActor* ViewCamera = ViewWorld->SpawnActor<ABattleCameraActor>();
		ViewCamera->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Perspective);
		ViewCamera->GetCameraComponent()->SetFieldOfView(50.0f);
		UBattleEncounterDefinition* ViewEncounter = BuildCameraOnlyEncounter(2, {TotalDeathVisual, TotalDeathVisual});
		const bool bViewReady = View->Initialize(ViewWorld, ViewRuntime, {MakeSpawnRequest(Allies[0], AllyVisual),
			MakeSpawnRequest(Allies[1], AllyVisual), MakeSpawnRequest(Enemies[0], TotalDeathVisual), MakeSpawnRequest(Enemies[1], TotalDeathVisual)},
			ViewResult) && View->AttachCamera(ViewCamera, ViewEncounter);
		if (TestTrue(TEXT("수동 카메라 Presentation·Encounter 준비"), bViewReady))
		{
			UBattleHUDWidget* ViewHUD = NewObject<UBattleHUDWidget>();
			View->SetDamageHUD(ViewHUD);
			TMap<FGuid, FTransform> Transforms;
			TMap<FGuid, FBattleSlotId> Slots;
			for (const FGuid& Id : {Allies[0], Allies[1], Enemies[0], Enemies[1]})
			{
				Transforms.Add(Id, View->GetUnitView(Id)->GetActorTransform());
				ViewRuntime->GetSlotId(Id, Slots.Add(Id));
			}
			const FVector OverallLocation = ViewEncounter->OverallCamera.Location;
			const FRotator OverallRotation = ViewEncounter->OverallCamera.Rotation;
			TestTrue(TEXT("AttachCamera가 전체 구도 즉시 적용"),
				ViewCamera->GetActorLocation().Equals(OverallLocation, 0.01) && ViewCamera->GetActorRotation().Equals(OverallRotation, 0.001f));
			TestTrue(TEXT("아군 차례 시작"), View->BeginTurnView(Allies[0]) && ViewHUD->bTurnReady);

			// 포커스: FocusCameras[0]로 이동.
			TestTrue(TEXT("적 포커스"), View->FocusEnemy(Enemies[0]));
			ViewCamera->Tick(1.0f);
			TestTrue(TEXT("포커스 위치는 FocusCameras[0]"),
				ViewCamera->GetActorLocation().Equals(ViewEncounter->FocusCameras[0].Location, 0.01)
				&& ViewCamera->GetActorRotation().Equals(ViewEncounter->FocusCameras[0].Rotation, 0.001f));

			// 아군 행동: HandleActionPrepared 즉시 포커스 해제 → 전체 구도로 복귀 중.
			View->HandleActionPrepared(Allies[0], Enemies[0], TEXT("core"));
			View->HandleUnitHit(Enemies[0], TEXT("core"));
			TestFalse(TEXT("아군 행동 시작 즉시 포커스 해제"), View->FocusedUnitId.IsValid());
			ViewCamera->Tick(1.0f);
			TestTrue(TEXT("재생 중 카메라는 전체 구도"),
				ViewCamera->GetActorLocation().Equals(OverallLocation, 0.01) && ViewCamera->GetActorRotation().Equals(OverallRotation, 0.001f));
			TestTrue(TEXT("아군 행동 재생 중 입력 대기·대기 2개(공격·피격)"), !ViewHUD->bTurnReady && View->PendingPlaybacks.Num() == 2);
			View->GetUnitView(Allies[0])->OnPlaybackFinished.Broadcast(true);
			TestTrue(TEXT("공격만 끝나면 입력 대기 유지"), !ViewHUD->bTurnReady);
			View->GetUnitView(Enemies[0])->OnPlaybackFinished.Broadcast(true);
			TestTrue(TEXT("모두 끝나면 입력 열림·전체 유지"), !View->FocusedUnitId.IsValid() && ViewHUD->bTurnReady);
			ViewCamera->Tick(1.0f);
			TestTrue(TEXT("재생 끝난 뒤 전체 구도 유지"),
				ViewCamera->GetActorLocation().Equals(OverallLocation, 0.01) && ViewCamera->GetActorRotation().Equals(OverallRotation, 0.001f));

			// 적 행동: 포커스 없음, 다음 차례를 시작해도 재생이 끝날 때까지 입력 대기.
			View->HandleActionPrepared(Enemies[1], Allies[1], TEXT("core"));
			View->HandleUnitHit(Allies[1], TEXT("core"));
			ViewCamera->Tick(1.0f);
			TestTrue(TEXT("적 행동도 포커스 없음·전체 구도"), !View->FocusedUnitId.IsValid()
				&& ViewCamera->GetActorRotation().Equals(OverallRotation, 0.01f) && ViewCamera->GetActorLocation().Equals(OverallLocation, 0.01));
			TestFalse(TEXT("적 행동 재생 중 입력 대기"), ViewHUD->bTurnReady);
			TestTrue(TEXT("재생 중 다음 아군 차례 시작"), View->BeginTurnView(Allies[0]));
			TestFalse(TEXT("재생 중에는 차례가 바뀌어도 입력 대기"), ViewHUD->bTurnReady);
			View->GetUnitView(Enemies[1])->OnPlaybackFinished.Broadcast(true);
			TestFalse(TEXT("피격 재생이 남으면 입력 대기"), ViewHUD->bTurnReady);
			View->GetUnitView(Allies[1])->OnPlaybackFinished.Broadcast(true);
			TestTrue(TEXT("적 행동 재생이 모두 끝나면 입력 열림"), ViewHUD->bTurnReady);
			View->GetUnitView(Enemies[1])->OnPlaybackFinished.Broadcast(true);
			TestTrue(TEXT("늦은 알림은 무시"), ViewHUD->bTurnReady && View->PendingPlaybacks.IsEmpty());
			TestTrue(TEXT("전 과정 카메라 위치 불변"), ViewCamera->GetActorLocation().Equals(OverallLocation, 0.01));
			for (const TPair<FGuid, FTransform>& Pair : Transforms)
			{
				FBattleSlotId Slot;
				TestTrue(TEXT("유닛 Transform 불변"), View->GetUnitView(Pair.Key)->GetActorTransform().Equals(Pair.Value));
				TestTrue(TEXT("유닛 SlotId 불변"), ViewRuntime->GetSlotId(Pair.Key, Slot) && Slot == Slots[Pair.Key]);
			}

			// 사망 재생이 피격 재생을 교체해도 사망 재생이 끝날 때까지 입력 대기(포커스는 이미 HandleActionPrepared에서 해제됨).
			View->GetUnitView(Allies[0])->FinishPlayback(true);
			View->GetUnitView(Enemies[0])->FinishPlayback(true);
			View->HandleActionPrepared(Allies[0], Enemies[0], TEXT("core"));
			View->HandleUnitHit(Enemies[0], TEXT("core"));
			View->GetUnitView(Allies[0])->FinishPlayback(true);
			TestTrue(TEXT("사망 경우: 피격 재생 대기"), !ViewHUD->bTurnReady && View->PendingPlaybacks.Num() == 1);
			View->HandleUnitDied(Enemies[0]);
			TestTrue(TEXT("사망 재생이 피격을 교체해도 입력 대기 유지"), !ViewHUD->bTurnReady && View->PendingPlaybacks.Num() == 1);
			View->GetUnitView(Enemies[0])->FinishPlayback(true);
			TestTrue(TEXT("사망 재생이 끝나면 입력 열림"), !View->FocusedUnitId.IsValid() && ViewHUD->bTurnReady
				&& View->PendingPlaybacks.IsEmpty());

			// 포커스 수 불일치 Encounter는 ValidateDefinition 실패로 AttachCamera 거부.
			UBattleEncounterDefinition* BadEncounter = BuildCameraOnlyEncounter(2, {TotalDeathVisual, TotalDeathVisual});
			BadEncounter->FocusCameras.Pop();
			AddExpectedError(TEXT("FocusCameras"), EAutomationExpectedErrorFlags::Contains, 1);
			TestFalse(TEXT("포커스 수 불일치는 AttachCamera 거부"), View->AttachCamera(ViewCamera, BadEncounter));
		}
		View->Shutdown();
		GEngine->DestroyWorldContext(ViewWorld);
		ViewWorld->DestroyWorld(false);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleSlotPlacementTest, "ProjectTAL.P03.BattleSlotPlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleSlotPlacementTest::RunTest(const FString& Parameters)
{
	UUnitDefinition* AllyDefinition = MakePresentationUnit(EDeathConditionType::TotalHPDepleted);
	UUnitDefinition* EnemyDefinition = MakePresentationUnit(EDeathConditionType::TotalHPDepleted);
	const auto StartRuntime = [&](const int32 AllyCount, const int32 EnemyCount)
	{
		UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
		TArray<FBattleParticipantInput> Allies;
		for (int32 Index = 0; Index < AllyCount; ++Index)
		{
			FBattleParticipantInput& Ally = Allies.AddDefaulted_GetRef();
			Ally.Definition = AllyDefinition;
			Ally.PartyEquipmentState = Party;
			Ally.CharacterId = FGuid::NewGuid();
			Party->RegisterCharacter(Ally.CharacterId, AllyDefinition);
		}
		TArray<FBattleParticipantInput> Enemies;
		Enemies.SetNum(EnemyCount);
		for (FBattleParticipantInput& Enemy : Enemies)
		{
			Enemy.Definition = EnemyDefinition;
		}
		UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
		return Runtime->StartBattle(Allies, Enemies, 3) ? Runtime : nullptr;
	};
	const auto CheckSide = [&](UBattleRuntime* Runtime, const EBattleSide Side, const int32 Count, const FString& Label)
	{
		TArray<FGuid> Ids;
		Runtime->GetUnitInstanceIds(Side, Ids);
		bool bValid = Ids.Num() == Count;
		for (int32 Index = 0; bValid && Index < Ids.Num(); ++Index)
		{
			FBattleSlotId SlotId;
			// Index 0..N-1 순서 일치는 진영 내 중복 없음도 함께 보장한다.
			bValid = Runtime->GetSlotId(Ids[Index], SlotId) && SlotId.Side == Side && SlotId.Index == Index;
		}
		TestTrue(Label, bValid);
	};

	// A: N개 슬롯
	const TArray<TPair<int32, int32>> Counts = {{1, 1}, {2, 1}, {2, 2}, {4, 4}};
	for (const TPair<int32, int32>& Count : Counts)
	{
		const FString Label = FString::Printf(TEXT("%dvs%d"), Count.Key, Count.Value);
		UBattleRuntime* Runtime = StartRuntime(Count.Key, Count.Value);
		if (!TestNotNull(Label + TEXT(" 시작"), Runtime)) return false;
		CheckSide(Runtime, EBattleSide::Ally, Count.Key, Label + TEXT(" 아군 SlotId"));
		CheckSide(Runtime, EBattleSide::Enemy, Count.Value, Label + TEXT(" 적 SlotId"));
		TArray<FGuid> AllyIds, EnemyIds;
		Runtime->GetUnitInstanceIds(EBattleSide::Ally, AllyIds);
		Runtime->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);
		FBattleSlotId AllyZero, EnemyZero;
		TestTrue(Label + TEXT(" Ally 0 != Enemy 0"), Runtime->GetSlotId(AllyIds[0], AllyZero)
			&& Runtime->GetSlotId(EnemyIds[0], EnemyZero) && !(AllyZero == EnemyZero));
	}

	// B: 조회 경계
	UBattleRuntime* Runtime = StartRuntime(2, 2);
	if (!TestNotNull(TEXT("2vs2 시작"), Runtime)) return false;
	FBattleSlotId MissingSlot;
	MissingSlot.Index = 7;
	TestFalse(TEXT("없는 GUID 조회 실패"), Runtime->GetSlotId(FGuid::NewGuid(), MissingSlot));
	TestFalse(TEXT("없는 GUID 결과 무효"), MissingSlot.IsValid());
	TArray<FGuid> AllyIds, EnemyIds;
	Runtime->GetUnitInstanceIds(EBattleSide::Ally, AllyIds);
	Runtime->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);
	FBattleUnitRuntime DeadAlly;
	TestTrue(TEXT("Ally 0 사망"), Runtime->ChangeTotalHP(AllyIds[0], -10)
		&& Runtime->GetUnitRuntime(AllyIds[0], DeadAlly) && DeadAlly.IsDead());
	CheckSide(Runtime, EBattleSide::Ally, 2, TEXT("사망 후 아군 SlotId 불변"));

	// C: SlotId와 위치 분리 (View 4개를 모두 검사하려고 사망자 없는 새 2vs2를 쓴다)
	Runtime = StartRuntime(2, 2);
	if (!TestNotNull(TEXT("위치 분리용 2vs2 시작"), Runtime)) return false;
	Runtime->GetUnitInstanceIds(EBattleSide::Ally, AllyIds);
	Runtime->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);
	TMap<FGuid, FBattleSlotId> Recorded;
	for (const FGuid& Id : AllyIds)
	{
		Runtime->GetSlotId(Id, Recorded.Add(Id));
	}
	for (const FGuid& Id : EnemyIds)
	{
		Runtime->GetSlotId(Id, Recorded.Add(Id));
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	TArray<ABattleSlotAnchor*> Anchors;
	for (const EBattleSide Side : {EBattleSide::Ally, EBattleSide::Enemy})
	{
		for (int32 Index = 0; Index < 2; ++Index)
		{
			ABattleSlotAnchor* Anchor = AddPresentationAnchor(World, Side, Index);
			// 번호와 반대 순서: Index 0이 오른쪽(x=100), Index 1이 왼쪽(x=0).
			Anchor->SetActorLocation(FVector((1 - Index) * 100.0, Side == EBattleSide::Ally ? 0.0 : 500.0, 0.0));
			Anchors.Add(Anchor);
		}
	}
	UUnitVisualDefinition* AllyVisual = MakePresentationVisual(AllyDefinition);
	UUnitVisualDefinition* EnemyVisual = MakePresentationVisual(EnemyDefinition);
	TArray<FBattleUnitViewSpawnRequest> Requests = {
		MakeSpawnRequest(AllyIds[0], AllyVisual), MakeSpawnRequest(AllyIds[1], AllyVisual),
		MakeSpawnRequest(EnemyIds[0], EnemyVisual), MakeSpawnRequest(EnemyIds[1], EnemyVisual)};
	UBattlePresentation* Presentation = NewObject<UBattlePresentation>();
	FBattlePresentationInitResult InitResult;
	TestTrue(TEXT("반대 순서 Anchor로 Presentation 시작"), Presentation->Initialize(World, Runtime, Requests, InitResult));
	for (const TPair<FGuid, FBattleSlotId>& Pair : Recorded)
	{
		const FString Label = FString::Printf(TEXT("%s %d"),
			Pair.Value.Side == EBattleSide::Ally ? TEXT("Ally") : TEXT("Enemy"), Pair.Value.Index);
		const ABattleUnitViewActor* View = Presentation->GetUnitView(Pair.Key);
		ABattleSlotAnchor* const* Anchor = Anchors.FindByPredicate([&Pair](const ABattleSlotAnchor* Candidate)
		{
			return Candidate->SlotId == Pair.Value;
		});
		TestTrue(Label + TEXT(" View 위치 == Anchor 위치"), IsValid(View) && Anchor
			&& View->GetActorLocation().Equals((*Anchor)->GetActorLocation()));
		FBattleSlotId After;
		TestTrue(Label + TEXT(" SlotId 기록과 동일"), Runtime->GetSlotId(Pair.Key, After) && After == Pair.Value);
	}
	Presentation->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattlePointerPartTraceTest, "ProjectTAL.P56.PointerPartTrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 마우스 광선 → 적 부위 판정. 부위 선택 단계는 선택한 적만 검사해 앞의 적에 가려도 그 적의 부위가 잡혀야 한다.
bool FBattlePointerPartTraceTest::RunTest(const FString& Parameters)
{
	UUnitVisualDefinition* Visual = LoadObject<UUnitVisualDefinition>(nullptr,
		TEXT("/Game/TAL/Debug/UnitView/Definitions/DA_P19_JangsanVisual.DA_P19_JangsanVisual"));
	if (!TestNotNull(TEXT("저장된 장산범 시각 정의"), Visual) || !TestNotNull(TEXT("장산범 유닛 정의"), Visual->UnitDefinition.Get())) return false;
	UUnitDefinition* Definition = Visual->UnitDefinition;
	UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
	FBattleParticipantInput Ally;
	Ally.Definition = Definition;
	Ally.PartyEquipmentState = Party;
	Ally.CharacterId = FGuid::NewGuid();
	Party->RegisterCharacter(Ally.CharacterId, Definition);
	FBattleParticipantInput Enemy;
	Enemy.Definition = Definition;
	UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
	if (!TestTrue(TEXT("1:2 Runtime 시작"), Runtime->StartBattle({Ally}, {Enemy, Enemy}, 56))) return false;
	TArray<FGuid> AllyIds, EnemyIds;
	Runtime->GetUnitInstanceIds(EBattleSide::Ally, AllyIds);
	Runtime->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);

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
	// 적1이 광선(+Y) 기준 적2 바로 앞에 겹쳐 선다.
	AddAnchor(EBattleSide::Ally, 0, FVector(0.0, -500.0, 0.0));
	AddAnchor(EBattleSide::Enemy, 0, FVector(0.0, 500.0, 0.0));
	AddAnchor(EBattleSide::Enemy, 1, FVector(0.0, 800.0, 0.0));
	TArray<FBattleUnitViewSpawnRequest> Requests;
	for (const FGuid& Id : {AllyIds[0], EnemyIds[0], EnemyIds[1]})
	{
		FBattleUnitViewSpawnRequest& Request = Requests.AddDefaulted_GetRef();
		Request.UnitInstanceId = Id;
		Request.VisualDefinition = Visual;
		Request.ViewActorClass = ABattleUnitViewActor::StaticClass();
	}
	UBattlePresentation* Presentation = NewObject<UBattlePresentation>();
	FBattlePresentationInitResult InitResult;
	if (!TestTrue(TEXT("Presentation 준비"), Presentation->Initialize(World, Runtime, Requests, InitResult)))
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return false;
	}
	bool bBlockedPoint = false;
	bool bOnlyFrontLeaks = false;
	for (int32 X = -160; X <= 180 && !bBlockedPoint; X += 4)
	{
		for (int32 Z = 0; Z <= 320; Z += 4)
		{
			const FVector Start(X, 0.0, Z);
			const FVector End(X, 2000.0, Z);
			FBattleTargetSelection Any, Back, Front;
			const bool bAny = Presentation->TraceEnemyPart(Start, End, Any);
			const bool bBack = Presentation->TraceEnemyPart(Start, End, Back, EnemyIds[1]);
			if (Presentation->TraceEnemyPart(Start, End, Front, EnemyIds[0]) && Front.UnitInstanceId != EnemyIds[0]) bOnlyFrontLeaks = true;
			if (bAny && bBack && Any.UnitInstanceId == EnemyIds[0] && Back.UnitInstanceId == EnemyIds[1] && !Back.PartId.IsNone())
			{
				bBlockedPoint = true;
				break;
			}
		}
	}
	TestTrue(TEXT("앞 적에 가린 지점도 선택 적만 검사하면 그 적의 부위"), bBlockedPoint);
	TestFalse(TEXT("검사 대상 적 밖의 결과 없음"), bOnlyFrontLeaks);
	Presentation->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleGajiBloomCueTest, "ProjectTAL.P53.GajiBloomCue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 꽃 보정 명중 알림 → 종류별 연출 선택, 행동마다 0부터 다시 세는 순번, 연결 해제. 연출은 Runtime 상태를 바꾸지 않는다.
bool FBattleGajiBloomCueTest::RunTest(const FString& Parameters)
{
	UUnitDefinition* Definition = MakePresentationUnit(EDeathConditionType::TotalHPDepleted);
	UUnitVisualDefinition* Visual = MakePresentationVisual(Definition);
	UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
	FBattleParticipantInput Ally;
	Ally.Definition = Definition;
	Ally.PartyEquipmentState = Party;
	Ally.CharacterId = FGuid::NewGuid();
	FBattleParticipantInput Enemy;
	Enemy.Definition = Definition;
	UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
	if (!TestTrue(TEXT("1:1 Runtime 시작"), Party->RegisterCharacter(Ally.CharacterId, Definition)
		&& Runtime->StartBattle({Ally}, {Enemy}, 53))) return false;
	const FGuid AllyId = Runtime->GetAllies()[0].UnitInstanceId;
	const FGuid EnemyId = Runtime->GetEnemies()[0].UnitInstanceId;

	UBattlePresentation* Presentation = NewObject<UBattlePresentation>();
	TestNotNull(TEXT("집중 기본 이펙트 로드"), Presentation->FocusBloomCue.Effect.Get());
	TestNotNull(TEXT("전환 기본 이펙트 로드"), Presentation->SwitchBloomCue.Effect.Get());
	TestNull(TEXT("집중 효과음 없음(사용자 결정)"), Presentation->FocusBloomCue.Sound.Get());
	TestNull(TEXT("전환 효과음 없음(사용자 결정)"), Presentation->SwitchBloomCue.Sound.Get());
	TestFalse(TEXT("집중·전환 이펙트 색 다름"),
		Presentation->FocusBloomCue.EffectColor.Equals(Presentation->SwitchBloomCue.EffectColor));

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	AddPresentationAnchor(World, EBattleSide::Ally, 0);
	AddPresentationAnchor(World, EBattleSide::Enemy, 0);
	FBattlePresentationInitResult InitResult;
	if (TestTrue(TEXT("Presentation 준비"), Presentation->Initialize(World, Runtime,
		{MakeSpawnRequest(AllyId, Visual), MakeSpawnRequest(EnemyId, Visual)}, InitResult)))
	{
		// 즉시 재생 경로로 "알림 수 = 재생 수"를 본다. 지연 경로는 PIE 로그로 확인한다.
		Presentation->GajiBloomCueInterval = 0.0f;
		FBattleUnitRuntime AllyBefore, EnemyBefore;
		Runtime->GetUnitRuntime(AllyId, AllyBefore);
		Runtime->GetUnitRuntime(EnemyId, EnemyBefore);
		const FName Core(TEXT("core"));
		Runtime->OnGajiBloomHit.Broadcast(EnemyId, Core, EGajiBloomKind::FocusAccumulation);
		Runtime->OnGajiBloomHit.Broadcast(EnemyId, Core, EGajiBloomKind::Switch);
		Runtime->OnGajiBloomHit.Broadcast(EnemyId, Core, EGajiBloomKind::None);
		Runtime->OnGajiBloomHit.Broadcast(FGuid::NewGuid(), Core, EGajiBloomKind::FocusAccumulation);
		Runtime->OnActionPrepared.Broadcast(AllyId, EnemyId, Core);
		Runtime->OnGajiBloomHit.Broadcast(EnemyId, Core, EGajiBloomKind::FocusDispersion);
		const TArray<TTuple<FName, EGajiBloomKind, int32>> Expected = {
			MakeTuple(Core, EGajiBloomKind::FocusAccumulation, 0), MakeTuple(Core, EGajiBloomKind::Switch, 1),
			MakeTuple(Core, EGajiBloomKind::FocusDispersion, 0)};
		TestTrue(TEXT("집중·전환만 재생(None·없는 유닛 무시), 새 행동은 순번 0부터"),
			Presentation->PlayedGajiBloomCues == Expected);

		const auto SameUnit = [](const FBattleUnitRuntime& Before, const FBattleUnitRuntime& After)
		{
			return Before.CurrentTotalHP == After.CurrentTotalHP && Before.Parts[0].CurrentHP == After.Parts[0].CurrentHP
				&& Before.Parts[0].State == After.Parts[0].State && Before.GajiState.FocusStack == After.GajiState.FocusStack
				&& Before.GajiState.FocusBloomActivations == After.GajiState.FocusBloomActivations
				&& Before.GajiState.SwitchBloomActivations == After.GajiState.SwitchBloomActivations
				&& Before.GajiState.LastPartId == After.GajiState.LastPartId;
		};
		FBattleUnitRuntime AllyAfter, EnemyAfter;
		Runtime->GetUnitRuntime(AllyId, AllyAfter);
		Runtime->GetUnitRuntime(EnemyId, EnemyAfter);
		TestTrue(TEXT("연출은 Runtime 유닛 상태 불변"), SameUnit(AllyBefore, AllyAfter) && SameUnit(EnemyBefore, EnemyAfter));

		Presentation->Shutdown();
		Runtime->OnGajiBloomHit.Broadcast(EnemyId, Core, EGajiBloomKind::Switch);
		TestEqual(TEXT("Shutdown 뒤 알림은 연결 해제로 재생 안 함"), Presentation->PlayedGajiBloomCues.Num(), Expected.Num());
	}
	Presentation->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}
#endif
