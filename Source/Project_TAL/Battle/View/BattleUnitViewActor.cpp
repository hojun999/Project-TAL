#include "BattleUnitViewActor.h"

#include "PaperFlipbook.h"
#include "PaperFlipbookComponent.h"
#include "Materials/MaterialInterface.h"
#include "Battle/Runtime/UnitDefinition.h"
#include "UnitVisualDefinition.h"

namespace
{
	// RenderLayer 1 차이당 스프라이트 면의 수직(로컬 Y) 방향 간격(cm). 직교 카메라 깊이 정밀도에 충분하고 화면 위치 차이는 거의 없다.
	constexpr double RenderLayerDepthGap = 1.0;
}

ABattleUnitViewActor::ABattleUnitViewActor()
{
	PrimaryActorTick.bCanEverTick = false;
	ViewRoot = CreateDefaultSubobject<USceneComponent>(TEXT("ViewRoot"));
	SetRootComponent(ViewRoot);
}

void ABattleUnitViewActor::SetTurnMarker(const bool bVisible)
{
	// 화면 표시는 HUD가 머리 위 화살표로 그린다(UBattleHUDWidget::NativePaint). 여기서는 표시 대상 여부만 기억한다.
	bTurnMarker = bVisible;
}

bool ABattleUnitViewActor::IsTurnMarkerVisible() const
{
	return bTurnMarker;
}

FVector ABattleUnitViewActor::GetSpriteTopLocation() const
{
	// 머리 위 화살표 기준점: 스프라이트 파츠 경계 위 끝, 가로 가운데.
	FBox SpriteBounds(ForceInit);
	for (const TPair<FName, FVisualPartRuntime>& Entry : RuntimeParts)
	{
		if (Entry.Value.Component) SpriteBounds += Entry.Value.Component->Bounds.GetBox();
	}
	if (!SpriteBounds.IsValid) return GetActorLocation();
	const FVector Center = SpriteBounds.GetCenter();
	return FVector(Center.X, Center.Y, SpriteBounds.Max.Z);
}

void ABattleUnitViewActor::SetUseBackView(const bool bInUseBackView)
{
	if (bUseBackView == bInUseBackView) return;
	bUseBackView = bInUseBackView;
	// 재생 중이 아닌 파츠만 정면/백뷰 Flipbook을 바꾼다. 재생 중인 파츠는 끝난 뒤 RestoreVisualPart가 반영한다.
	if (!Definition) return;
	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		FVisualPartRuntime& Runtime = RuntimeParts.FindChecked(Part.VisualPartId);
		if (Runtime.bHidden || ActiveParticipants.Contains(Part.VisualPartId)) continue;
		Runtime.Component->SetFlipbook(GetStateFlipbook(Part, Runtime.LastState));
	}
}

void ABattleUnitViewActor::ClearView()
{
	for (TPair<FName, FVisualPartRuntime>& Entry : RuntimeParts)
	{
		if (Entry.Value.Component)
		{
			Entry.Value.Component->DestroyComponent();
		}
	}
	RuntimeParts.Reset();
	PartRenderOffsets.Reset();
	ActiveParticipants.Reset();
	ActivePlayback = EPlayback::None;
	bDeathAccepted = false;
	Definition = nullptr;
	UnitInstanceId.Invalidate();
}

bool ABattleUnitViewActor::InitializeView(const FGuid InUnitInstanceId, UUnitVisualDefinition* InDefinition,
	const FTransform& SlotTransform)
{
	FString Error;
	if (bInitialized || bEndingPlay || !GetWorld() || !InUnitInstanceId.IsValid() || !InDefinition
		|| !SlotTransform.IsValid() || !InDefinition->ValidateDefinition(Error))
	{
		return false;
	}

	SetActorTransform(SlotTransform);
	Definition = InDefinition;
	if (!Definition->ValidatePickingMasks(Error))
	{
		// 마스크 누락은 초기화 때 한 번 보고한다. 매 프레임의 호버 판정에서는 재출력하지 않는다.
		UE_LOG(LogTemp, Warning, TEXT("%s 해당 부위의 마우스 선택을 사용할 수 없습니다."), *Error);
	}
	UnitInstanceId = InUnitInstanceId;
	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		UPaperFlipbookComponent* Component = NewObject<UPaperFlipbookComponent>(this,
			MakeUniqueObjectName(this, UPaperFlipbookComponent::StaticClass(), Part.VisualPartId));
		if (!Component)
		{
			ClearView();
			return false;
		}
		AddInstanceComponent(Component);
		FVisualPartRuntime& Runtime = RuntimeParts.Add(Part.VisualPartId);
		Runtime.Component = Component;
	}

	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		FVisualPartRuntime& Runtime = RuntimeParts.FindChecked(Part.VisualPartId);
		USceneComponent* Parent = ViewRoot;
		if (!Part.ParentVisualPartId.IsNone())
		{
			Parent = RuntimeParts.FindChecked(Part.ParentVisualPartId).Component;
		}
		Runtime.Component->SetupAttachment(Parent);
		Runtime.Component->SetRelativeTransform(Part.RelativeTransform);
		Runtime.Component->SetTranslucentSortPriority(Part.RenderLayer);
		Runtime.Component->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Runtime.Component->SetCollisionResponseToAllChannels(ECR_Ignore);
		Runtime.Component->SetLooping(true);
		Runtime.Component->SetFlipbook(GetStateFlipbook(Part, EPartState::Normal));
		Runtime.Component->OnFinishedPlaying.AddDynamic(this, &ABattleUnitViewActor::HandleFlipbookFinished);
		Runtime.Component->RegisterComponent();
		if (!Runtime.Component->IsRegistered())
		{
			ClearView();
			return false;
		}
		Runtime.Component->PlayFromStart();
	}
	ApplyPartTransforms();
	bInitialized = true;

	return true;
}

void ABattleUnitViewActor::ApplyPartTransforms()
{
	if (!Definition) return;
	// SetRelative*는 월드 변환을 거쳐 상대값을 다시 구하므로, 음수 축척 파츠가 회전·비균등 축척 부모 아래 있으면 회전이 틀어진다.
	// 상대값을 그대로 넣고 월드 변환만 다시 계산한다(자식은 부모 갱신 때 함께 갱신됨).
	const auto SetRelative = [](USceneComponent* Component, const FTransform& Transform)
	{
		Component->SetRelativeLocation_Direct(Transform.GetLocation());
		Component->SetRelativeRotation_Direct(Transform.Rotator());
		Component->SetRelativeScale3D_Direct(Transform.GetScale3D());
		Component->UpdateComponentToWorld();
	};
	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		FVisualPartRuntime* Runtime = RuntimeParts.Find(Part.VisualPartId);
		if (Runtime && IsValid(Runtime->Component) && Part.RelativeTransform.IsValid())
			SetRelative(Runtime->Component, Part.RelativeTransform);
	}
	// 오프셋은 위치만 바꾸므로 부모 회전·축척에 기대는 아래 계산은 파츠 순서와 무관하다.
	// 부모와의 Layer 차이만 더하므로 월드 깊이는 자기 Layer × 간격이 되고 누적되지 않는다.
	PartRenderOffsets.Reset();
	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		const FVisualPartDefinition* ParentPart = Definition->FindVisualPart(Part.ParentVisualPartId);
		const int32 LayerDelta = Part.RenderLayer - (ParentPart ? ParentPart->RenderLayer : 0);
		FVisualPartRuntime* Runtime = RuntimeParts.Find(Part.VisualPartId);
		const USceneComponent* Parent = Runtime && IsValid(Runtime->Component) ? Runtime->Component->GetAttachParent() : nullptr;
		if (LayerDelta == 0 || !Parent || !Part.RelativeTransform.IsValid()) continue;
		// shortcut: 전투 카메라가 월드 +Y 쪽(BattleRotation yaw -50)에 있다고 보고 스프라이트 법선(로컬 Y) 중 +Y 쪽을 고른다.
		// 유닛이 yaw ±90 근처로 돌거나 카메라가 -Y 쪽으로 가면 틀린다. 그런 카메라·배치가 생길 때 카메라 방향을 인자로 받도록 바꾼다.
		// shortcut: 부모·자식 스프라이트 면이 서로 다른 각도(예: 부모 yaw 회전)면 법선이 달라 '누적 없음'이 정확하지 않다. 그런 파츠 배치가 생기면 월드 깊이를 직접 맞추도록 바꾼다.
		FVector Normal = Runtime->Component->GetComponentTransform().GetUnitAxis(EAxis::Y);
		if (Normal.Y < 0.0) Normal = -Normal;
		const FVector Offset = Parent->GetComponentTransform().InverseTransformVector(Normal * (LayerDelta * RenderLayerDepthGap));
		FTransform Moved = Part.RelativeTransform;
		Moved.AddToTranslation(Offset);
		SetRelative(Runtime->Component, Moved);
		PartRenderOffsets.Add(Part.VisualPartId, Offset);
	}
}

#if WITH_EDITOR
FName ABattleUnitViewActor::FindPreviewVisualPartId(const USceneComponent* Component) const
{
	for (const auto& Entry : RuntimeParts)
		if (Entry.Value.Component == Component) return Entry.Key;
	return NAME_None;
}

void ABattleUnitViewActor::ApplyPreviewPartTransforms()
{
	ApplyPartTransforms();
}

FTransform ABattleUnitViewActor::RemovePreviewRenderOffset(const FName VisualPartId, FTransform RelativeTransform) const
{
	if (const FVector* Offset = PartRenderOffsets.Find(VisualPartId)) RelativeTransform.AddToTranslation(-*Offset);
	return RelativeTransform;
}
#endif

UPaperFlipbook* ABattleUnitViewActor::GetStateFlipbook(const FVisualPartDefinition& Part, const EPartState State) const
{
	// 아군 백뷰 일지라도 Back*Flipbook이 비어 있으면(이번 업무 기준) 기존 정면 Flipbook을 그대로 쓴다.
	const auto Pick = [this](UPaperFlipbook* Back, UPaperFlipbook* Front) { return bUseBackView && Back ? Back : Front; };
	switch (State)
	{
	case EPartState::Normal: return Pick(Part.BackNormalFlipbook, Part.NormalFlipbook);
	case EPartState::Disabled: return Pick(Part.BackDisabledFlipbook, Part.DisabledFlipbook);
	case EPartState::Damaged: return Pick(Part.BackDamagedFlipbook, Part.DamagedFlipbook);
	default: return nullptr;
	}
}

bool ABattleUnitViewActor::SetGameplayPartState(const FName GameplayPartId, const EPartState State)
{
	if (!Definition || (State != EPartState::Normal && State != EPartState::Disabled && State != EPartState::Damaged)
		|| !Definition->UnitDefinition->FindPartDefinition(GameplayPartId))
	{
		return false;
	}
	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		if (Part.GameplayPartId != GameplayPartId)
		{
			continue;
		}
		FVisualPartRuntime& Runtime = RuntimeParts.FindChecked(Part.VisualPartId);
		Runtime.LastState = State;
		if (!bDeathAccepted && !Runtime.bHidden && !ActiveParticipants.Contains(Part.VisualPartId))
		{
			RestoreVisualPart(Part.VisualPartId);
		}
	}
	return true;
}

bool ABattleUnitViewActor::SeverGameplayPart(const FName GameplayPartId)
{
	if (!Definition || !Definition->UnitDefinition->FindPartDefinition(GameplayPartId))
	{
		return false;
	}
	TSet<FName> HiddenIds;
	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		if (Part.GameplayPartId == GameplayPartId)
		{
			HiddenIds.Add(Part.VisualPartId);
		}
	}
	for (bool bAdded = true; bAdded;)
	{
		bAdded = false;
		for (const FVisualPartDefinition& Part : Definition->Parts)
		{
			if (!HiddenIds.Contains(Part.VisualPartId) && HiddenIds.Contains(Part.ParentVisualPartId))
			{
				HiddenIds.Add(Part.VisualPartId);
				bAdded = true;
			}
		}
	}
	for (const FName VisualPartId : HiddenIds)
	{
		FVisualPartRuntime& Runtime = RuntimeParts.FindChecked(VisualPartId);
		Runtime.bHidden = true;
		Runtime.Component->SetMaterial(0, nullptr);
		Runtime.Component->Stop();
		Runtime.Component->SetVisibility(false, true);
		ActiveParticipants.Remove(VisualPartId);
	}
	if (ActivePlayback != EPlayback::None && ActiveParticipants.IsEmpty())
	{
		FinishPlayback(false);
	}
	else if (ActivePlayback != EPlayback::None)
	{
		HandleFlipbookFinished();
	}
	return !HiddenIds.IsEmpty();
}

bool ABattleUnitViewActor::PlayAction()
{
	return RequestPlayback(EPlayback::Action, NAME_None);
}

bool ABattleUnitViewActor::PlayHit(const FName GameplayPartId)
{
	return RequestPlayback(EPlayback::Hit, GameplayPartId);
}

bool ABattleUnitViewActor::PlayDeath()
{
	SetSelectedGameplayPart(NAME_None);
	return RequestPlayback(EPlayback::Death, NAME_None);
}

void ABattleUnitViewActor::SetSelectedGameplayPart(const FName GameplayPartId)
{
	SetHighlightedGameplayParts(GameplayPartId, {});
}

void ABattleUnitViewActor::SetHighlightedGameplayParts(const FName MainPartId, const TArray<FName>& RangePartIds)
{
	if (!Definition) return;
	if (!RangePartIds.IsEmpty() && !bWarnedMissingRangeMaterial
		&& (!Definition->RangePartMaterial || !Definition->MainRangePartMaterial))
	{
		bWarnedMissingRangeMaterial = true;
		UE_LOG(LogTemp, Warning, TEXT("%s 범위 강조 재질(RangePartMaterial·MainRangePartMaterial)이 비어 있습니다."),
			*GetNameSafe(Definition));
	}
	const bool bMainInRange = RangePartIds.Contains(MainPartId);
	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		FVisualPartRuntime& Runtime = RuntimeParts.FindChecked(Part.VisualPartId);
		UMaterialInterface* Material = nullptr;
		if (!bDeathAccepted && !Runtime.bHidden)
		{
			if (Part.GameplayPartId == MainPartId)
			{
				Material = bMainInRange ? Definition->MainRangePartMaterial.Get() : Definition->SelectedPartMaterial.Get();
			}
			else if (RangePartIds.Contains(Part.GameplayPartId))
			{
				Material = Definition->RangePartMaterial.Get();
			}
		}
		Runtime.Component->SetMaterial(0, Material);
	}
}

bool ABattleUnitViewActor::RequestPlayback(const EPlayback Playback, const FName GameplayPartId)
{
	if (!Definition || bEndingPlay || bReplacingPlayback || Playback == EPlayback::None || bDeathAccepted)
	{
		return false;
	}
	if (Playback == EPlayback::Hit && !Definition->UnitDefinition->FindPartDefinition(GameplayPartId))
	{
		return false;
	}
	const auto FindParticipants = [this, Playback, GameplayPartId]()
	{
		TSet<FName> Result;
		for (const FVisualPartDefinition& Part : Definition->Parts)
		{
			const FVisualPartRuntime& Runtime = RuntimeParts.FindChecked(Part.VisualPartId);
			if (!Runtime.bHidden && (Playback != EPlayback::Hit || Part.GameplayPartId == GameplayPartId))
			{
				Result.Add(Part.VisualPartId);
			}
		}
		return Result;
	};
	TSet<FName> Participants = FindParticipants();
	if (Participants.IsEmpty())
	{
		return false;
	}
	if (ActivePlayback != EPlayback::None)
	{
		const bool bCanReplace = static_cast<uint8>(Playback) > static_cast<uint8>(ActivePlayback)
			|| (Playback == EPlayback::Hit && ActivePlayback == EPlayback::Hit);
		if (!bCanReplace)
		{
			return false;
		}
		bReplacingPlayback = true;
		FinishPlayback(false);
		bReplacingPlayback = false;
		if (!Definition || bEndingPlay)
		{
			return false;
		}
		Participants = FindParticipants();
		if (Participants.IsEmpty())
		{
			return false;
		}
	}

	ActivePlayback = Playback;
	ActiveParticipants = MoveTemp(Participants);
	bDeathAccepted |= Playback == EPlayback::Death;
	for (const FName VisualPartId : ActiveParticipants)
	{
		const FVisualPartDefinition& Part = *Definition->FindVisualPart(VisualPartId);
		FVisualPartRuntime& Runtime = RuntimeParts.FindChecked(VisualPartId);
		// 백뷰 아군은 Back* 재생 Flipbook이 있으면 그걸 쓴다. 비면 정면 Flipbook으로 돌아간다.
		const auto Pick = [this](UPaperFlipbook* Back, UPaperFlipbook* Front) { return bUseBackView && Back ? Back : Front; };
		UPaperFlipbook* Flipbook = Playback == EPlayback::Action ? Pick(Part.BackActionFlipbook, Part.ActionFlipbook)
			: Playback == EPlayback::Hit ? Pick(Part.BackHitFlipbook, Part.HitFlipbook)
			: Pick(Part.BackDeathFlipbook, Part.DeathFlipbook);
		Runtime.Component->SetLooping(false);
		Runtime.Component->SetFlipbook(Flipbook);
		Runtime.Component->PlayFromStart();
	}
	return true;
}

void ABattleUnitViewActor::FinishPlayback(const bool bCompleted)
{
	if (ActivePlayback == EPlayback::None)
	{
		return;
	}
	const EPlayback FinishedPlayback = ActivePlayback;
	const TSet<FName> FinishedParticipants = MoveTemp(ActiveParticipants);
	ActiveParticipants.Reset();
	ActivePlayback = EPlayback::None;
	if (FinishedPlayback != EPlayback::Death)
	{
		for (const FName VisualPartId : FinishedParticipants)
		{
			RestoreVisualPart(VisualPartId);
		}
	}
	OnPlaybackFinished.Broadcast(bCompleted);
}

void ABattleUnitViewActor::RestoreVisualPart(const FName VisualPartId)
{
	FVisualPartRuntime& Runtime = RuntimeParts.FindChecked(VisualPartId);
	if (Runtime.bHidden)
	{
		return;
	}
	const FVisualPartDefinition& Part = *Definition->FindVisualPart(VisualPartId);
	Runtime.Component->SetSpriteColor(Runtime.LastState == EPartState::Damaged ? Definition->DamagedTint
		: Runtime.LastState == EPartState::Disabled ? Definition->DisabledTint : FLinearColor::White);
	Runtime.Component->SetLooping(true);
	Runtime.Component->SetFlipbook(GetStateFlipbook(Part, Runtime.LastState));
	Runtime.Component->PlayFromStart();
}

void ABattleUnitViewActor::HandleFlipbookFinished()
{
	if (ActivePlayback == EPlayback::None)
	{
		return;
	}
	for (const FName VisualPartId : ActiveParticipants)
	{
		if (RuntimeParts.FindChecked(VisualPartId).Component->IsPlaying())
		{
			return;
		}
	}
	FinishPlayback(true);
}

bool ABattleUnitViewActor::GetGameplayPartFocusTransform(const FName GameplayPartId, FTransform& OutWorldTransform) const
{
	OutWorldTransform = FTransform::Identity;
	if (!Definition)
	{
		return false;
	}
	const FVisualPartDefinition* FocusPart = Definition->Parts.FindByPredicate([GameplayPartId](const FVisualPartDefinition& Part)
	{
		return Part.GameplayPartId == GameplayPartId && Part.bGameplayPartFocus;
	});
	const FVisualPartRuntime* Runtime = FocusPart ? RuntimeParts.Find(FocusPart->VisualPartId) : nullptr;
	if (!Runtime || Runtime->bHidden || !Runtime->Component)
	{
		return false;
	}
	OutWorldTransform = FocusPart->FocusLocalTransform * Runtime->Component->GetComponentTransform();
	return true;
}

bool ABattleUnitViewActor::GetSelectionAnchorX(const FName GameplayPartId, double& OutLocalX) const
{
	OutLocalX = 0.0;
	const FVisualPartDefinition* FocusPart = Definition ? Definition->Parts.FindByPredicate([GameplayPartId](const FVisualPartDefinition& Part)
	{
		return Part.GameplayPartId == GameplayPartId && Part.bGameplayPartFocus;
	}) : nullptr;
	const FVisualPartRuntime* Runtime = FocusPart ? RuntimeParts.Find(FocusPart->VisualPartId) : nullptr;
	if (!Runtime || !Runtime->Component) return false;
	const FVector World = (FocusPart->FocusLocalTransform * Runtime->Component->GetComponentTransform()).GetLocation();
	OutLocalX = GetActorTransform().InverseTransformPosition(World).X;
	return true;
}

bool ABattleUnitViewActor::GetGameplayPartDamageLocation(const FName GameplayPartId, FVector& OutLocation) const
{
	OutLocation = FVector::ZeroVector;
	FBox Bounds;
	if (!GetGameplayPartBounds(GameplayPartId, Bounds)) return false;
	OutLocation = Bounds.GetCenter();
	OutLocation.Z = Bounds.Max.Z;
	return true;
}

bool ABattleUnitViewActor::GetGameplayPartBounds(const FName GameplayPartId, FBox& OutBounds) const
{
	OutBounds = FBox(ForceInit);
	if (!Definition) return false;
	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		if (Part.GameplayPartId != GameplayPartId) continue;
		const FVisualPartRuntime* Visual = RuntimeParts.Find(Part.VisualPartId);
		// 절단 뒤 출혈도 숨겨진 원래 부위의 위치를 사용한다.
		if (Visual && IsValid(Visual->Component)) OutBounds += Visual->Component->Bounds.GetBox();
	}
	return bool(OutBounds.IsValid);
}

bool ABattleUnitViewActor::GetUnitFocusTransform(FTransform& OutWorldTransform) const
{
	OutWorldTransform = FTransform::Identity;
	if (!Definition)
	{
		return false;
	}
	OutWorldTransform = Definition->UnitFocusLocalTransform * GetActorTransform();
	return true;
}

bool ABattleUnitViewActor::TraceGameplayPart(const FVector& Start, const FVector& End,
	FName& OutPartId, double& OutDistance, FName* OutVisualPartId) const
{
	OutPartId = NAME_None;
	if (OutVisualPartId) *OutVisualPartId = NAME_None;
	OutDistance = TNumericLimits<double>::Max();
	if (!Definition || bEndingPlay || bDeathAccepted) return false;
	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		const FVisualPartRuntime* Visual = RuntimeParts.Find(Part.VisualPartId);
		if (!Visual || Visual->bHidden || !IsValid(Visual->Component) || !Visual->Component->IsVisible()) continue;
		const UPaperFlipbook* Flipbook = Visual->Component->GetFlipbook();
		const FVisualSpriteAlphaMask* Mask = Flipbook ? Definition->FindPickingMask(
			Flipbook->GetSpriteAtTime(Visual->Component->GetPlaybackPosition())) : nullptr;
		const UMaterialInterface* Material = Flipbook ? Flipbook->GetDefaultMaterial() : nullptr;
		if (!Mask || !Mask->IsValid() || !Material) continue;
		const FTransform& Transform = Visual->Component->GetComponentTransform();
		const FVector Scale = Transform.GetScale3D();
		if (FMath::IsNearlyZero(Scale.X) || FMath::IsNearlyZero(Scale.Y) || FMath::IsNearlyZero(Scale.Z)) continue;
		const FVector LocalStart = Transform.InverseTransformPosition(Start);
		const FVector LocalDelta = Transform.InverseTransformPosition(End) - LocalStart;
		if (LocalStart.ContainsNaN() || LocalDelta.ContainsNaN() || FMath::IsNearlyZero(LocalDelta.Y)) continue;
		const double T = -LocalStart.Y / LocalDelta.Y;
		if (!FMath::IsFinite(T) || T < 0.0 || T > 1.0) continue;
		const FVector LocalHit = LocalStart + LocalDelta * T;
		const FVector2D Pixel = Mask->PixelOrigin + Mask->PixelAxisX * LocalHit.X + Mask->PixelAxisZ * LocalHit.Z;
		if (Pixel.ContainsNaN() || Pixel.X < 0 || Pixel.Y < 0 || Pixel.X >= Mask->Size.X || Pixel.Y >= Mask->Size.Y) continue;
		const uint8 Alpha = Mask->Alpha[FMath::FloorToInt(Pixel.Y) * Mask->Size.X + FMath::FloorToInt(Pixel.X)];
		if (Alpha / 255.0f < Material->GetOpacityMaskClipValue()) continue;
		const double Distance = FVector::Distance(Start, FMath::Lerp(Start, End, T));
		if (Distance < OutDistance)
		{
			OutPartId = Part.GameplayPartId;
			OutDistance = Distance;
			if (OutVisualPartId) *OutVisualPartId = Part.VisualPartId;
		}
	}
	return !OutPartId.IsNone();
}

void ABattleUnitViewActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bEndingPlay = true;
	FinishPlayback(false);
	ClearView();
	Super::EndPlay(EndPlayReason);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include <limits>

namespace
{
	UPaperFlipbook* MakeTestFlipbook(const int32 Frames = 1)
	{
		UPaperFlipbook* Flipbook = NewObject<UPaperFlipbook>();
		FScopedFlipbookMutator Mutator(Flipbook);
		Mutator.FramesPerSecond = 10.0f;
		FPaperFlipbookKeyFrame& KeyFrame = Mutator.KeyFrames.AddDefaulted_GetRef();
		KeyFrame.FrameRun = Frames;
		return Flipbook;
	}

	UUnitVisualDefinition* MakeTestDefinition()
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		FPartDefinition& RootPart = Unit->Parts.AddDefaulted_GetRef();
		RootPart.PartId = TEXT("root");
		RootPart.VisualPartIds = {TEXT("root"), TEXT("hand")};
		FPartDefinition& ChildPart = Unit->Parts.AddDefaulted_GetRef();
		ChildPart.PartId = TEXT("child");
		ChildPart.ParentPartId = TEXT("root");
		ChildPart.VisualPartIds = {TEXT("child")};
		Unit->InitialTargetPartId = TEXT("root");

		UUnitVisualDefinition* Visual = NewObject<UUnitVisualDefinition>();
		Visual->UnitDefinition = Unit;
		Visual->UnitFocusLocalTransform = FTransform(FVector(0.0, 0.0, 20.0));
		UPaperFlipbook* State = MakeTestFlipbook();
		UPaperFlipbook* OneShot = MakeTestFlipbook(2);
		const auto AddVisualPart = [Visual, State, OneShot](const FName VisualId, const FName GameplayId,
			const FName ParentId, const FVector Location, const bool bFocus)
		{
			FVisualPartDefinition& Part = Visual->Parts.AddDefaulted_GetRef();
			Part.VisualPartId = VisualId;
			Part.GameplayPartId = GameplayId;
			Part.ParentVisualPartId = ParentId;
			Part.RelativeTransform = FTransform(Location);
			Part.bGameplayPartFocus = bFocus;
			Part.NormalFlipbook = State;
			Part.DisabledFlipbook = State;
			Part.DamagedFlipbook = State;
			Part.ActionFlipbook = OneShot;
			Part.HitFlipbook = OneShot;
			Part.DeathFlipbook = OneShot;
		};
		// 자식이 먼저 와도 두 번의 초기화 패스로 올바르게 부모에 부착되어야 한다.
		AddVisualPart(TEXT("child"), TEXT("child"), TEXT("hand"), FVector(0.0, 0.0, 30.0), true);
		AddVisualPart(TEXT("hand"), TEXT("root"), TEXT("root"), FVector(0.0, 0.0, 20.0), false);
		AddVisualPart(TEXT("root"), TEXT("root"), NAME_None, FVector(0.0, 0.0, 10.0), true);
		return Visual;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnitViewTest, "ProjectTAL.P19.UnitView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSavedPartPickingTest, "ProjectTAL.P23.SavedPartPicking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSavedPartPickingTest::RunTest(const FString& Parameters)
{
	UUnitVisualDefinition* Definition = LoadObject<UUnitVisualDefinition>(nullptr,
		TEXT("/Game/TAL/Debug/UnitView/Definitions/DA_P19_JangsanVisual.DA_P19_JangsanVisual"));
	if (!TestNotNull(TEXT("저장된 장산범 시각 정의"), Definition)) return false;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	World->InitializeActorsForPlay(FURL());
	ABattleUnitViewActor* View = World->SpawnActor<ABattleUnitViewActor>();
	TestTrue(TEXT("저장된 7부위 초기화"), View->InitializeView(FGuid::NewGuid(), Definition,
		FTransform(FRotator(0.0, 180.0, 0.0))));
	TMap<FName, FVector> ReachableParts;
	for (int32 X = -160; X <= 180; X += 2)
	{
		for (int32 Z = 0; Z <= 320; Z += 2)
		{
			FName Part;
			double Distance;
			if (View->TraceGameplayPart(FVector(X, -1000, Z), FVector(X, 1000, Z), Part, Distance))
				ReachableParts.FindOrAdd(Part, FVector(X, 0, Z));
		}
	}
	for (const FVisualPartDefinition& Part : Definition->Parts)
		TestTrue(*FString::Printf(TEXT("%s 노출된 클릭 영역"), *Part.GameplayPartId.ToString()), ReachableParts.Contains(Part.GameplayPartId));
	FName HitPart;
	double Distance;
	TestFalse(TEXT("스프라이트 바깥 투명 여백"), View->TraceGameplayPart(FVector(170, -1000, 300), FVector(170, 1000, 300), HitPart, Distance));
	View->SeverGameplayPart(TEXT("j_tail"));
	if (const FVector* Tail = ReachableParts.Find(TEXT("j_tail")))
	{
		View->TraceGameplayPart(*Tail + FVector(0, -1000, 0), *Tail + FVector(0, 1000, 0), HitPart, Distance);
		TestTrue(TEXT("절단 꼬리 선택 제외"), HitPart != TEXT("j_tail"));
	}
	View->PlayDeath();
	TestFalse(TEXT("사망 유닛 선택 제외"), View->TraceGameplayPart(FVector(0, -1000, 150), FVector(0, 1000, 150), HitPart, Distance));
	World->DestroyWorld(false);
	return true;
}

bool FUnitViewTest::RunTest(const FString& Parameters)
{
	UUnitVisualDefinition* Definition = MakeTestDefinition();
	FString Error;
	TestTrue(TEXT("1:N 양방향 정의와 자식 우선 배열 검증"), Definition->ValidateDefinition(Error));
	for (FLinearColor* Tint : {&Definition->DisabledTint, &Definition->DamagedTint})
	{
		for (const FLinearColor InvalidTint : {FLinearColor::Black, FLinearColor(-0.1f, 1, 1, 1),
			FLinearColor(1, 1.1f, 1, 1), FLinearColor(1, 1, 1, 0.5f),
			FLinearColor(1, 1, std::numeric_limits<float>::infinity(), 1),
			FLinearColor(std::numeric_limits<float>::quiet_NaN(), 1, 1, 1)})
		{
			*Tint = InvalidTint;
			TestFalse(TEXT("P24 무효 상태색 거절"), Definition->ValidateDefinition(Error));
		}
		*Tint = FLinearColor::White;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	World->InitializeActorsForPlay(FURL());
	const auto SpawnView = [World, Definition]()
	{
		ABattleUnitViewActor* View = World->SpawnActor<ABattleUnitViewActor>();
		return View && View->InitializeView(FGuid::NewGuid(), Definition,
			FTransform(FVector(100.0, 0.0, 0.0))) ? View : nullptr;
	};

	ABattleUnitViewActor* View = World->SpawnActor<ABattleUnitViewActor>();
	TestFalse(TEXT("무효 UnitInstanceId 거절"), View->InitializeView(FGuid(), Definition, FTransform::Identity));
	TestTrue(TEXT("초기화 실패 시 Component 정리"), View->RuntimeParts.IsEmpty());
	TestTrue(TEXT("유효 초기화"), View->InitializeView(FGuid::NewGuid(), Definition,
		FTransform(FVector(100.0, 0.0, 0.0))));
	TestFalse(TEXT("재초기화 거절"), View->InitializeView(FGuid::NewGuid(), Definition, FTransform::Identity));
	TestEqual(TEXT("자식 우선 배열 계층 월드 Z"), View->RuntimeParts.FindChecked(TEXT("child")).Component->GetComponentLocation().Z, 60.0);
	FTransform Focus;
	TestTrue(TEXT("명시 Focus 조회"), View->GetGameplayPartFocusTransform(TEXT("child"), Focus));
	TestEqual(TEXT("Focus 월드 Z"), Focus.GetLocation().Z, 60.0);
	TestFalse(TEXT("범위 밖 enum 거절"), View->SetGameplayPartState(TEXT("root"), static_cast<EPartState>(255)));
	UPaperFlipbookComponent* RootComponent = View->RuntimeParts.FindChecked(TEXT("root")).Component;
	View->SetGameplayPartState(TEXT("root"), EPartState::Disabled);
	TestEqual(TEXT("P24 기존 정의의 무력화 색 유지"), RootComponent->GetSpriteColor(), FLinearColor::White);
	Definition->DisabledTint = FLinearColor(0.85f, 0.85f, 0.85f, 1.0f);
	Definition->DamagedTint = FLinearColor(0.65f, 0.65f, 0.65f, 1.0f);
	View->SetGameplayPartState(TEXT("root"), EPartState::Disabled);
	TestEqual(TEXT("P24 무력화 색"), RootComponent->GetSpriteColor(), Definition->DisabledTint);
	TestTrue(TEXT("P24 피격 재생"), View->PlayHit(TEXT("root")));
	View->SetGameplayPartState(TEXT("root"), EPartState::Damaged);
	View->FinishPlayback(true);
	TestEqual(TEXT("P24 피격 후 최신 손상 색 복원"), RootComponent->GetSpriteColor(), Definition->DamagedTint);
	TestTrue(TEXT("P24 공격 재생"), View->PlayAction());
	View->SetGameplayPartState(TEXT("root"), EPartState::Disabled);
	View->FinishPlayback(true);
	TestEqual(TEXT("P24 공격 후 최신 무력화 색 복원"), RootComponent->GetSpriteColor(), Definition->DisabledTint);
	View->SetGameplayPartState(TEXT("root"), EPartState::Normal);
	TestEqual(TEXT("P24 정상 색 복원"), RootComponent->GetSpriteColor(), FLinearColor::White);

	int32 EngineCompleteCount = 0;
	FDelegateHandle EngineCompleteHandle = View->OnPlaybackFinished.AddLambda([&](const bool bCompleted)
	{
		EngineCompleteCount += bCompleted ? 1 : 100;
	});
	TestTrue(TEXT("공격 수락"), View->PlayAction());
	const TSet<FName> EngineParticipants = View->ActiveParticipants;
	for (const FName VisualPartId : EngineParticipants)
	{
		View->RuntimeParts.FindChecked(VisualPartId).Component->TickComponent(0.21f, LEVELTICK_All, nullptr);
	}
	TestTrue(TEXT("실제 0.2초 재생 종료 delegate 1회와 상태 복원"), EngineCompleteCount == 1
		&& View->ActivePlayback == ABattleUnitViewActor::EPlayback::None
		&& View->RuntimeParts.FindChecked(TEXT("root")).Component->GetFlipbook()
			== Definition->FindVisualPart(TEXT("root"))->NormalFlipbook);
	View->OnPlaybackFinished.Remove(EngineCompleteHandle);

	int32 CompleteCount = 0;
	bool bCallbackStartedAction = false;
	FDelegateHandle CompleteHandle = View->OnPlaybackFinished.AddLambda([&](const bool bCompleted)
	{
		++CompleteCount;
		if (bCompleted)
		{
			bCallbackStartedAction = View->PlayAction();
		}
	});
	TestTrue(TEXT("callback 재진입용 공격 수락"), View->PlayAction());
	View->FinishPlayback(true);
	TestTrue(TEXT("정상 완료 callback 다음 공격 재진입"), CompleteCount == 1 && bCallbackStartedAction
		&& View->ActivePlayback == ABattleUnitViewActor::EPlayback::Action);
	View->OnPlaybackFinished.Remove(CompleteHandle);

	bool bCancelCallbackRequest = true;
	int32 CancelCount = 0;
	FDelegateHandle CancelHandle = View->OnPlaybackFinished.AddLambda([&](const bool bCompleted)
	{
		if (!bCompleted)
		{
			++CancelCount;
			bCancelCallbackRequest = View->PlayAction();
		}
	});
	TestTrue(TEXT("사망이 공격 교체"), View->PlayDeath());
	TestTrue(TEXT("교체 취소 1회와 취소 callback 재요청 거절"), CancelCount == 1 && !bCancelCallbackRequest);
	View->OnPlaybackFinished.Remove(CancelHandle);
	View->FinishPlayback(true);
	UPaperFlipbook* DeathFrame = View->RuntimeParts.FindChecked(TEXT("root")).Component->GetFlipbook();
	TestTrue(TEXT("사망 후 상태값은 받되 마지막 프레임 유지"), View->SetGameplayPartState(TEXT("root"), EPartState::Disabled)
		&& View->RuntimeParts.FindChecked(TEXT("root")).Component->GetFlipbook() == DeathFrame);

	ABattleUnitViewActor* SeverView = SpawnView();
	int32 SeverCompletion = 0;
	bool bSeverCompleted = false;
	SeverView->OnPlaybackFinished.AddLambda([&](const bool bCompleted)
	{
		++SeverCompletion;
		bSeverCompleted = bCompleted;
	});
	TestTrue(TEXT("완료/재생중 혼합 참여자 재생 시작"), SeverView->PlayAction());
	SeverView->RuntimeParts.FindChecked(TEXT("root")).Component->Stop();
	SeverView->RuntimeParts.FindChecked(TEXT("hand")).Component->Stop();
	TestTrue(TEXT("마지막 재생 파츠 절단 시 남은 완료 파츠를 검사하여 종료"), SeverView->SeverGameplayPart(TEXT("child"))
		&& SeverCompletion == 1 && bSeverCompleted);

	ABattleUnitViewActor* HierarchyView = SpawnView();
	TestTrue(TEXT("다른 GameplayPart인 시각 자손까지 절단"), HierarchyView->SeverGameplayPart(TEXT("root"))
		&& HierarchyView->RuntimeParts.FindChecked(TEXT("child")).bHidden);
	Focus = FTransform(FRotator(1.0, 2.0, 3.0), FVector(1.0), FVector(2.0));
	TestFalse(TEXT("숨긴 Focus 실패"), HierarchyView->GetGameplayPartFocusTransform(TEXT("child"), Focus));
	TestTrue(TEXT("Focus 실패 out Identity"), Focus.Equals(FTransform::Identity));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartRenderOrderTest, "ProjectTAL.P55.PartRenderOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPartRenderOrderTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	World->InitializeActorsForPlay(FURL());
	const auto Spawn = [World](UUnitVisualDefinition* Definition, const double Yaw) -> ABattleUnitViewActor*
	{
		ABattleUnitViewActor* View = World->SpawnActor<ABattleUnitViewActor>();
		return View && View->InitializeView(FGuid::NewGuid(), Definition,
			FTransform(FRotator(0.0, Yaw, 0.0), FVector(100.0, 0.0, 0.0))) ? View : nullptr;
	};

	// Layer 0만 있는 정의는 원본 RelativeTransform 위치 그대로다.
	UUnitVisualDefinition* Flat = MakeTestDefinition();
	ABattleUnitViewActor* FlatView = Spawn(Flat, 0.0);
	if (!TestNotNull(TEXT("Layer 0 유닛 초기화"), FlatView) || !TestEqual(TEXT("Layer 0 파츠 수"), FlatView->RuntimeParts.Num(), 3))
	{
		World->DestroyWorld(false);
		return false;
	}
	TestEqual(TEXT("Layer 0 오프셋 없음"), FlatView->PartRenderOffsets.Num(), 0);
	for (const FVisualPartDefinition& Part : Flat->Parts)
		TestTrue(*FString::Printf(TEXT("Layer 0 %s 상대 위치 기존과 동일"), *Part.VisualPartId.ToString()),
			FlatView->RuntimeParts.FindChecked(Part.VisualPartId).Component->GetRelativeLocation() == Part.RelativeTransform.GetLocation());

	// root(2) → hand(3) → child(1) 부착 구조. 월드 깊이는 누적 합(2, 5, 6)이 아니라 자기 Layer × 간격이어야 한다.
	UUnitVisualDefinition* Layered = MakeTestDefinition();
	const TMap<FName, int32> Layers = {{TEXT("root"), 2}, {TEXT("hand"), 3}, {TEXT("child"), 1}};
	for (FVisualPartDefinition& Part : Layered->Parts) Part.RenderLayer = Layers.FindChecked(Part.VisualPartId);
	for (const double Yaw : {0.0, 180.0})
	{
		ABattleUnitViewActor* BaseView = Spawn(Flat, Yaw);
		ABattleUnitViewActor* View = Spawn(Layered, Yaw);
		if (!TestNotNull(TEXT("비교용 Layer 0 유닛"), BaseView) || !TestNotNull(TEXT("Layer 유닛"), View)
			|| !TestEqual(TEXT("Layer 유닛 파츠 수"), View->RuntimeParts.Num(), 3)) continue;
		const auto CheckDepth = [&](const TCHAR* Stage)
		{
			for (const TPair<FName, int32>& Entry : Layers)
			{
				const FVector Base = BaseView->RuntimeParts.FindChecked(Entry.Key).Component->GetComponentLocation();
				const FVector Moved = View->RuntimeParts.FindChecked(Entry.Key).Component->GetComponentLocation();
				const FString Label = FString::Printf(TEXT("%s yaw %.0f %s"), Stage, Yaw, *Entry.Key.ToString());
				TestEqual(*(Label + TEXT(" 카메라(+Y) 쪽 깊이 = Layer × 간격")), Moved.Y - Base.Y, Entry.Value * RenderLayerDepthGap, 1e-6);
				TestEqual(*(Label + TEXT(" X 불변")), Moved.X, Base.X, 1e-6);
				TestEqual(*(Label + TEXT(" Z 불변")), Moved.Z, Base.Z, 1e-6);
			}
		};
		CheckDepth(TEXT("초기화"));
#if WITH_EDITOR
		View->ApplyPreviewPartTransforms();
		View->ApplyPreviewPartTransforms();
		CheckDepth(TEXT("미리보기 재적용 2회"));
		// 사용자가 미리보기에서 hand를 X로 5 옮긴 상황. 역기록 값에는 깊이 오프셋이 없어야 한다.
		UPaperFlipbookComponent* Hand = View->RuntimeParts.FindChecked(TEXT("hand")).Component;
		TestTrue(TEXT("hand 오프셋 있음"), View->PartRenderOffsets.Contains(TEXT("hand")));
		Hand->SetRelativeLocation(Hand->GetRelativeLocation() + FVector(5.0, 0.0, 0.0));
		const FTransform Authored = View->RemovePreviewRenderOffset(TEXT("hand"), Hand->GetRelativeTransform());
		TestEqual(TEXT("미리보기 역기록 위치 = 원본 + 사용자 이동"), Authored.GetLocation(),
			Layered->FindVisualPart(TEXT("hand"))->RelativeTransform.GetLocation() + FVector(5.0, 0.0, 0.0), 1e-6f);
#endif
	}

	// 회전·축척 있는 부모(root: pitch 30, 축척 2·1·1.5)와 좌우 반전 자식(hand: X 축척 -1, pitch 10).
	// pitch는 로컬 Y축 회전이라 스프라이트 면이 평행하게 남으므로 깊이는 여전히 자기 Layer × 간격이어야 한다.
	// SetRelative*로 넣으면 엔진이 월드 변환을 거쳐 hand 회전을 10 → 10.76도로 틀었다(ApplyPartTransforms는 상대값을 직접 넣어 막음).
	UUnitVisualDefinition* FlatTilted = MakeTestDefinition();
	for (FVisualPartDefinition& Part : FlatTilted->Parts)
	{
		if (Part.VisualPartId == TEXT("root"))
			Part.RelativeTransform = FTransform(FRotator(30.0, 0.0, 0.0), Part.RelativeTransform.GetLocation(), FVector(2.0, 1.0, 1.5));
		else if (Part.VisualPartId == TEXT("hand"))
			Part.RelativeTransform = FTransform(FRotator(10.0, 0.0, 0.0), Part.RelativeTransform.GetLocation(), FVector(-1.0, 1.0, 1.0));
	}
	UUnitVisualDefinition* Tilted = DuplicateObject<UUnitVisualDefinition>(FlatTilted, GetTransientPackage());
	for (FVisualPartDefinition& Part : Tilted->Parts) Part.RenderLayer = Layers.FindChecked(Part.VisualPartId);
	for (const double Yaw : {0.0, 180.0})
	{
		ABattleUnitViewActor* BaseView = Spawn(FlatTilted, Yaw);
		ABattleUnitViewActor* View = Spawn(Tilted, Yaw);
		if (!TestNotNull(TEXT("회전 부모 비교용 유닛"), BaseView) || !TestNotNull(TEXT("회전 부모 Layer 유닛"), View)
			|| !TestEqual(TEXT("회전 부모 파츠 수"), View->RuntimeParts.Num(), 3)) continue;
		for (const TPair<FName, int32>& Entry : Layers)
		{
			const FVector Base = BaseView->RuntimeParts.FindChecked(Entry.Key).Component->GetComponentLocation();
			const FVector Moved = View->RuntimeParts.FindChecked(Entry.Key).Component->GetComponentLocation();
			const FString Label = FString::Printf(TEXT("회전 부모·반전 yaw %.0f %s"), Yaw, *Entry.Key.ToString());
			TestEqual(*(Label + TEXT(" 카메라(+Y) 쪽 깊이 = Layer × 간격")), Moved.Y - Base.Y, Entry.Value * RenderLayerDepthGap, 1e-4);
			TestEqual(*(Label + TEXT(" X 불변")), Moved.X, Base.X, 1e-4);
			TestEqual(*(Label + TEXT(" Z 불변")), Moved.Z, Base.Z, 1e-4);
		}
#if WITH_EDITOR
		// 역기록은 위치 오프셋만 빼고 회전·축척(좌우 반전 포함)은 그대로 돌려줘야 한다.
		for (const FName Id : {FName(TEXT("root")), FName(TEXT("hand"))})
		{
			const FTransform& Source = Tilted->FindVisualPart(Id)->RelativeTransform;
			const FTransform Authored = View->RemovePreviewRenderOffset(Id, View->RuntimeParts.FindChecked(Id).Component->GetRelativeTransform());
			const FString Label = FString::Printf(TEXT("회전 부모·반전 yaw %.0f %s 역기록"), Yaw, *Id.ToString());
			TestTrue(*(Label + TEXT(" 위치")), Authored.GetLocation().Equals(Source.GetLocation(), 1e-4));
			TestTrue(*(Label + TEXT(" 회전")), Authored.GetRotation().Equals(Source.GetRotation(), 1e-4));
			TestTrue(*(Label + TEXT(" 축척")), Authored.GetScale3D().Equals(Source.GetScale3D(), 1e-4));
		}
#endif
	}

	// 클릭 검사는 저장 장산범의 복제본에서 모든 파츠의 로컬 Y를 0으로 만든 사본을 쓴다.
	// TASK-55 3단계에서 저장 자산의 손 입력 로컬 Y를 0으로 정리했다(깊이는 RenderLayer 하나로 정함). 아래에서 그 상태를 함께 검사한다.
	UUnitVisualDefinition* Saved = LoadObject<UUnitVisualDefinition>(nullptr,
		TEXT("/Game/TAL/Debug/UnitView/Definitions/DA_P19_JangsanVisual.DA_P19_JangsanVisual"));
	if (TestNotNull(TEXT("저장된 장산범 시각 정의"), Saved) && TestTrue(TEXT("장산범 파츠 2개 이상"), Saved->Parts.Num() > 1))
	{
		for (const FVisualPartDefinition& Part : Saved->Parts)
		{
			TestEqual(*FString::Printf(TEXT("저장 장산범 %s 로컬 Y = 0"), *Part.VisualPartId.ToString()),
				Part.RelativeTransform.GetLocation().Y, 0.0);
		}
		UUnitVisualDefinition* Flattened = DuplicateObject<UUnitVisualDefinition>(Saved, GetTransientPackage());
		for (FVisualPartDefinition& Part : Flattened->Parts)
		{
			FVector Location = Part.RelativeTransform.GetLocation();
			Location.Y = 0.0;
			Part.RelativeTransform.SetLocation(Location);
		}
		TArray<FIntPoint> Points;
		for (int32 X = -60; X <= 280; X += 4)
			for (int32 Z = 0; Z <= 320; Z += 4) Points.Add(FIntPoint(X, Z));
		// 카메라가 있는 +Y 쪽에서 쏜다.
		const auto Trace = [](const ABattleUnitViewActor* View, const FIntPoint& Point, const double DX = 0.0, const double DZ = 0.0)
		{
			FName Part;
			double Distance;
			View->TraceGameplayPart(FVector(Point.X + DX, 1000, Point.Y + DZ), FVector(Point.X + DX, -1000, Point.Y + DZ), Part, Distance);
			return Part;
		};

		// 파츠마다 나머지를 숨겨 덮는 위치를 구한다. 오프셋은 스프라이트 법선 방향뿐이라 Layer를 바꿔도 덮는 위치는 같다.
		// 마스크 픽셀 경계에 정확히 걸린 점은 제외한다. yaw 180 회전의 1e-13 오차가 깊이(Y)에 따라 달라져 경계 픽셀이 바뀐다
		// (실측: 오른뒷발 (96,20)에서 픽셀 X가 Layer 2는 4.00000000000004, Layer 8은 3.99999999999997). 0.01cm 밀어도 판정이 같은 점만 쓴다.
		TMap<FIntPoint, TArray<int32>> Cover;
		TSet<FIntPoint> OnPixelEdge;
		if (ABattleUnitViewActor* View = Spawn(Flattened, 180.0); TestNotNull(TEXT("덮는 위치 검사 유닛"), View))
		{
			for (int32 Index = 0; Index < Flattened->Parts.Num(); ++Index)
			{
				for (int32 Other = 0; Other < Flattened->Parts.Num(); ++Other)
					View->RuntimeParts.FindChecked(Flattened->Parts[Other].VisualPartId).Component->SetVisibility(Other == Index);
				for (const FIntPoint& Point : Points)
				{
					const bool bHit = !Trace(View, Point).IsNone();
					for (const FVector2D Nudge : {FVector2D(0.01, 0.0), FVector2D(-0.01, 0.0), FVector2D(0.0, 0.01), FVector2D(0.0, -0.01)})
						if (Trace(View, Point, Nudge.X, Nudge.Y).IsNone() == bHit) OnPixelEdge.Add(Point);
					if (bHit) Cover.FindOrAdd(Point).Add(Index);
				}
			}
		}
		for (const FIntPoint& Point : OnPixelEdge) Cover.Remove(Point);
		const auto TopIndex = [](const UUnitVisualDefinition* Definition, const TArray<int32>& Indices)
		{
			int32 Top = INDEX_NONE;
			bool bUnique = false;
			for (const int32 Index : Indices)
			{
				const int32 Layer = Definition->Parts[Index].RenderLayer;
				if (Top == INDEX_NONE || Layer > Definition->Parts[Top].RenderLayer) { Top = Index; bUnique = true; }
				else if (Layer == Definition->Parts[Top].RenderLayer) bUnique = false;
			}
			return bUnique ? Top : INDEX_NONE;
		};

		// (1) 원래 RenderLayer 그대로: 서로 다른 Gameplay Part가 겹친 위치에서 Layer가 가장 큰 파츠가 선택된다.
		int32 OverlapCount = 0;
		int32 MaxLayer = 0;
		for (const FVisualPartDefinition& Part : Flattened->Parts) MaxLayer = FMath::Max(MaxLayer, Part.RenderLayer);
		if (ABattleUnitViewActor* View = Spawn(Flattened, 180.0); TestNotNull(TEXT("원래 Layer 클릭 유닛"), View))
		{
			int32 Wrong = 0;
			for (const TPair<FIntPoint, TArray<int32>>& Entry : Cover)
			{
				const int32 Top = TopIndex(Flattened, Entry.Value);
				if (Top == INDEX_NONE || !Entry.Value.ContainsByPredicate([&](const int32 Index)
					{ return Flattened->Parts[Index].GameplayPartId != Flattened->Parts[Top].GameplayPartId; })) continue;
				++OverlapCount;
				Wrong += Trace(View, Entry.Key) != Flattened->Parts[Top].GameplayPartId;
			}
			TestTrue(TEXT("서로 다른 부위가 겹친 위치를 하나 이상 찾음"), OverlapCount > 0);
			TestEqual(TEXT("원래 Layer: 겹친 위치는 Layer 가장 큰 파츠 선택"), Wrong, 0);
		}

		// (2) 겹친 위치에서 가려진 파츠를 겹친 모든 파츠보다 큰 Layer로 올리면 그 파츠가 선택된다.
		int32 RaisedCount = 0;
		for (int32 Index = 0; Index < Flattened->Parts.Num(); ++Index)
		{
			const FVisualPartDefinition& Part = Flattened->Parts[Index];
			TArray<FIntPoint> Hidden;
			for (const TPair<FIntPoint, TArray<int32>>& Entry : Cover)
			{
				const int32 Top = TopIndex(Flattened, Entry.Value);
				if (Top != INDEX_NONE && Entry.Value.Contains(Index) && Flattened->Parts[Top].GameplayPartId != Part.GameplayPartId)
					Hidden.Add(Entry.Key);
			}
			if (Hidden.IsEmpty()) continue;
			UUnitVisualDefinition* Raised = DuplicateObject<UUnitVisualDefinition>(Flattened, GetTransientPackage());
			Raised->Parts[Index].RenderLayer = MaxLayer + 1;
			ABattleUnitViewActor* View = Spawn(Raised, 180.0);
			if (!TestNotNull(TEXT("Layer 올린 클릭 유닛"), View)) continue;
			++RaisedCount;
			int32 Wrong = 0;
			for (const FIntPoint& Point : Hidden) Wrong += Trace(View, Point) != Part.GameplayPartId;
			TestEqual(*FString::Printf(TEXT("%s Layer %d로 올림: 가려졌던 위치 %d곳에서 선택"), *Part.VisualPartId.ToString(),
				MaxLayer + 1, Hidden.Num()), Wrong, 0);
		}
		TestTrue(TEXT("Layer를 올려 검사한 파츠가 하나 이상"), RaisedCount > 0);
	}
	// 액터는 따로 Destroy하지 않고 월드 파괴에 맡긴다(개별 Destroy가 'World has no context!' 경고를 냄).
	World->DestroyWorld(false);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRangeHighlightMaterialTest, "ProjectTAL.P52.RangeHighlightMaterial",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRangeHighlightMaterialTest::RunTest(const FString& Parameters)
{
	UUnitVisualDefinition* Definition = MakeTestDefinition();
	UMaterialInterface* Selected = NewObject<UMaterial>();
	UMaterialInterface* Range = NewObject<UMaterial>();
	UMaterialInterface* MainRange = NewObject<UMaterial>();
	TestTrue(TEXT("P52 세 재질이 서로 다름"), Selected != Range && Range != MainRange && Selected != MainRange);
	Definition->SelectedPartMaterial = Selected;
	Definition->RangePartMaterial = Range;
	Definition->MainRangePartMaterial = MainRange;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	World->InitializeActorsForPlay(FURL());
	ABattleUnitViewActor* View = World->SpawnActor<ABattleUnitViewActor>();
	if (TestTrue(TEXT("P52 유닛 초기화"), View && View->InitializeView(FGuid::NewGuid(), Definition, FTransform::Identity)))
	{
		const auto Material = [View](const TCHAR* VisualPartId) -> UMaterialInterface*
		{
			const UPaperFlipbookComponent* Component = View->RuntimeParts.FindChecked(VisualPartId).Component;
			return Component->OverrideMaterials.IsValidIndex(0) ? Component->OverrideMaterials[0].Get() : nullptr;
		};
		// root 부위는 시각 파츠 root·hand 두 개, child 부위는 child 하나.
		View->SetHighlightedGameplayParts(TEXT("root"), {TEXT("child"), TEXT("root")});
		TestTrue(TEXT("P52 범위 안 주 부위 = MainRange"), Material(TEXT("root")) == MainRange && Material(TEXT("hand")) == MainRange);
		TestTrue(TEXT("P52 범위의 나머지 = Range"), Material(TEXT("child")) == Range);
		View->SetHighlightedGameplayParts(TEXT("root"), {TEXT("root")});
		TestTrue(TEXT("P52 범위 밖 = 없음"), Material(TEXT("child")) == nullptr);
		View->SetHighlightedGameplayParts(TEXT("root"), {});
		TestTrue(TEXT("P52 범위 없이 주 부위만 = Selected"), Material(TEXT("root")) == Selected && Material(TEXT("child")) == nullptr);
		View->SetHighlightedGameplayParts(NAME_None, {});
		TestTrue(TEXT("P52 선택 없음 = 모두 없음"), !Material(TEXT("root")) && !Material(TEXT("hand")) && !Material(TEXT("child")));
	}
	World->DestroyWorld(false);

	const UUnitVisualDefinition* Saved = LoadObject<UUnitVisualDefinition>(nullptr,
		TEXT("/Game/TAL/Debug/UnitView/Definitions/DA_P19_JangsanVisual.DA_P19_JangsanVisual"));
	if (TestNotNull(TEXT("P52 저장된 장산범 시각 정의"), Saved))
	{
		TestNotNull(TEXT("P52 저장 범위 재질"), Saved->RangePartMaterial.Get());
		TestNotNull(TEXT("P52 저장 주 부위 범위 재질"), Saved->MainRangePartMaterial.Get());
		TestTrue(TEXT("P52 저장 재질 3개가 서로 다름"), Saved->RangePartMaterial != Saved->SelectedPartMaterial
			&& Saved->MainRangePartMaterial != Saved->SelectedPartMaterial
			&& Saved->RangePartMaterial != Saved->MainRangePartMaterial);
	}
	return true;
}

#endif
