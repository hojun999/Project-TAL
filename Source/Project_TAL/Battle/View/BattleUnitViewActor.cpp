#include "BattleUnitViewActor.h"

#include "PaperFlipbook.h"
#include "PaperFlipbookComponent.h"
#include "Materials/MaterialInterface.h"
#include "Battle/Runtime/UnitDefinition.h"
#include "UnitVisualDefinition.h"

ABattleUnitViewActor::ABattleUnitViewActor()
{
	PrimaryActorTick.bCanEverTick = false;
	ViewRoot = CreateDefaultSubobject<USceneComponent>(TEXT("ViewRoot"));
	SetRootComponent(ViewRoot);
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
		Runtime.Component->SetFlipbook(Part.NormalFlipbook);
		Runtime.Component->OnFinishedPlaying.AddDynamic(this, &ABattleUnitViewActor::HandleFlipbookFinished);
		Runtime.Component->RegisterComponent();
		if (!Runtime.Component->IsRegistered())
		{
			ClearView();
			return false;
		}
		Runtime.Component->PlayFromStart();
	}
	bInitialized = true;
	return true;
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
	if (!Definition) return;
	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		FVisualPartRuntime* Runtime = RuntimeParts.Find(Part.VisualPartId);
		if (Runtime && IsValid(Runtime->Component) && Part.RelativeTransform.IsValid())
			Runtime->Component->SetRelativeTransform(Part.RelativeTransform);
	}
}
#endif

UPaperFlipbook* ABattleUnitViewActor::GetStateFlipbook(const FVisualPartDefinition& Part, const EPartState State) const
{
	switch (State)
	{
	case EPartState::Normal: return Part.NormalFlipbook;
	case EPartState::Disabled: return Part.DisabledFlipbook;
	case EPartState::Damaged: return Part.DamagedFlipbook;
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
	if (!Definition) return;
	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		FVisualPartRuntime& Runtime = RuntimeParts.FindChecked(Part.VisualPartId);
		Runtime.Component->SetMaterial(0, !bDeathAccepted && !Runtime.bHidden
			&& Part.GameplayPartId == GameplayPartId ? Definition->SelectedPartMaterial.Get() : nullptr);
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
		UPaperFlipbook* Flipbook = Playback == EPlayback::Action ? Part.ActionFlipbook
			: Playback == EPlayback::Hit ? Part.HitFlipbook : Part.DeathFlipbook;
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

bool ABattleUnitViewActor::GetGameplayPartDamageLocation(const FName GameplayPartId, FVector& OutLocation) const
{
	OutLocation = FVector::ZeroVector;
	if (!Definition) return false;
	FBox Bounds(ForceInit);
	for (const FVisualPartDefinition& Part : Definition->Parts)
	{
		if (Part.GameplayPartId != GameplayPartId) continue;
		const FVisualPartRuntime* Visual = RuntimeParts.Find(Part.VisualPartId);
		// 절단 뒤 출혈도 숨겨진 원래 부위의 위치를 사용한다.
		if (Visual && IsValid(Visual->Component)) Bounds += Visual->Component->Bounds.GetBox();
	}
	if (!Bounds.IsValid) return false;
	OutLocation = Bounds.GetCenter();
	OutLocation.Z = Bounds.Max.Z;
	return true;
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
	FName& OutPartId, double& OutDistance) const
{
	OutPartId = NAME_None;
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
#endif
