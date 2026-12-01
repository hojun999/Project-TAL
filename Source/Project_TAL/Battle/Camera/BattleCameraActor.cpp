#include "BattleCameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"

ABattleCameraActor::ABattleCameraActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Orthographic);
	GetCameraComponent()->bConstrainAspectRatio = false;
}

float ABattleCameraActor::RequiredWidth(const FBox& Bounds, const FVector& FocusPoint) const
{
	if (GetCameraComponent()->ProjectionMode == ECameraProjectionMode::Perspective)
	{
		const double TanX = FMath::Tan(FMath::DegreesToRadians(GetCameraComponent()->FieldOfView * 0.5));
		const double TanY = TanX / Aspect;
		double RequiredDistance = 0.0;
		for (int32 Corner = 0; Corner < 8; ++Corner)
		{
			const FVector Point(Corner & 1 ? Bounds.Max.X : Bounds.Min.X,
				Corner & 2 ? Bounds.Max.Y : Bounds.Min.Y, Corner & 4 ? Bounds.Max.Z : Bounds.Min.Z);
			const FVector Delta = Point - FocusPoint;
			const double X = FVector::DotProduct(Delta, GetActorRightVector());
			const double Y = FVector::DotProduct(Delta, GetActorUpVector());
			const double Z = FVector::DotProduct(Delta, GetActorForwardVector());
			RequiredDistance = FMath::Max(RequiredDistance, GNearClippingPlane + Margin - Z);
			RequiredDistance = FMath::Max(RequiredDistance, (FMath::Abs(X) + Margin) / TanX - Z);
			// 화면 아래 HUD를 제외한 위·아래 경계를 각각 만족시킨다. Z는 꼭짓점별 깊이다.
			RequiredDistance = FMath::Max(RequiredDistance, (Y + Margin - Z * TanY) / ((1.0 - HUDHeight) * TanY));
			RequiredDistance = FMath::Max(RequiredDistance,
				(-Y + Margin + (2.0 * HUDHeight - 1.0) * Z * TanY) / ((1.0 - HUDHeight) * TanY));
		}
		// 기존 폭 설정은 초점 깊이에서의 화면 폭으로 재사용한다.
		return RequiredDistance * 2.0 * TanX;
	}
	const FVector Extent = Bounds.GetExtent();
	const FVector Delta = Bounds.GetCenter() - FocusPoint;
	const FVector Right = GetActorRightVector();
	const FVector Up = GetActorUpVector();
	const double HalfWidth = FVector::DotProduct(Extent, Right.GetAbs()) + FMath::Abs(FVector::DotProduct(Delta, Right));
	const double HalfHeight = FVector::DotProduct(Extent, Up.GetAbs()) + FMath::Abs(FVector::DotProduct(Delta, Up));
	return FMath::Max(2.0 * (HalfWidth + Margin), Aspect * 2.0 * (HalfHeight + Margin) / (1.0 - HUDHeight));
}

FVector ABattleCameraActor::CameraLocation(const FVector& FocusPoint, float Width) const
{
	const double CameraDistance = GetCameraComponent()->ProjectionMode == ECameraProjectionMode::Perspective
		? Width / (2.0 * FMath::Tan(FMath::DegreesToRadians(GetCameraComponent()->FieldOfView * 0.5))) : Distance;
	return FocusPoint - GetActorForwardVector() * CameraDistance - GetActorUpVector() * (HUDHeight * 0.5f * Width / Aspect);
}

bool ABattleCameraActor::InitializeFraming(const FBox& Bounds, float AspectRatio, float HUDHeightFraction)
{
	if (!Bounds.IsValid || !FMath::IsFinite(AspectRatio) || AspectRatio <= 0.0f
		|| !FMath::IsFinite(HUDHeightFraction) || HUDHeightFraction < 0.0f || HUDHeightFraction >= 1.0f
		|| BattleRotation.ContainsNaN() || !FMath::IsFinite(Distance) || Distance <= 0.0f
		|| !FMath::IsFinite(MinimumWidth) || MinimumWidth <= 0.0f || !FMath::IsFinite(Margin) || Margin < 0.0f
		|| !FMath::IsFinite(PartFocusBlend) || PartFocusBlend < 0.0f || PartFocusBlend > 1.0f
		|| !FMath::IsFinite(FocusWidthScale) || FocusWidthScale <= 0.0f
		|| !FMath::IsFinite(FocusSeconds) || FocusSeconds < 0.0f || !FMath::IsFinite(ReturnSeconds) || ReturnSeconds < 0.0f) return false;
	if (GetCameraComponent()->ProjectionMode == ECameraProjectionMode::Perspective)
	{
		const float FOV = GetCameraComponent()->FieldOfView;
		if (!FMath::IsFinite(FOV) || FOV <= 0.0f || FOV >= 180.0f) return false;
		GetCameraComponent()->bOverrideAspectRatioAxisConstraint = true;
		GetCameraComponent()->SetAspectRatioAxisConstraint(AspectRatio_MaintainXFOV);
	}
	Aspect = AspectRatio;
	HUDHeight = HUDHeightFraction;
	SetActorRotation(BattleRotation);
	GetCameraComponent()->SetAspectRatio(Aspect);
	DefaultWidth = FMath::Max(MinimumWidth, RequiredWidth(Bounds, Bounds.GetCenter()));
	DefaultLocation = CameraLocation(Bounds.GetCenter(), DefaultWidth);
	bInitialized = true;
	MoveTo(DefaultLocation, BattleRotation, DefaultWidth, 0.0f);
	DefaultCamera = CaptureCamera();
	return true;
}

FBattleCameraState ABattleCameraActor::CaptureCamera() const
{
	FBattleCameraState State;
	State.Location = GetActorLocation();
	State.Rotation = GetActorRotation();
	State.Projection = GetCameraComponent()->ProjectionMode;
	State.FOV = GetCameraComponent()->FieldOfView;
	State.OrthoWidth = GetCameraComponent()->OrthoWidth;
	return State;
}

void ABattleCameraActor::ApplyCamera(const FBattleCameraState& State)
{
	SetActorLocationAndRotation(State.Location, State.Rotation);
	BattleRotation = State.Rotation;
	GetCameraComponent()->SetProjectionMode(State.Projection);
	GetCameraComponent()->SetFieldOfView(State.FOV);
	GetCameraComponent()->SetOrthoWidth(State.OrthoWidth);
	GetCameraComponent()->bOverrideAspectRatioAxisConstraint = true;
	GetCameraComponent()->SetAspectRatioAxisConstraint(AspectRatio_MaintainXFOV);
}

bool ABattleCameraActor::InitializeSavedCamera(const FBattleCameraState& State, const FBox& Bounds,
	float AspectRatio, float HUDHeightFraction)
{
	if (!State.IsValid() || !Bounds.IsValid || Bounds.Min.ContainsNaN() || Bounds.Max.ContainsNaN()
		|| !FMath::IsFinite(AspectRatio) || AspectRatio <= 0.0f
		|| !FMath::IsFinite(HUDHeightFraction) || HUDHeightFraction < 0.0f || HUDHeightFraction >= 1.0f
		|| !FMath::IsFinite(Distance) || Distance <= 0.0f || !FMath::IsFinite(Margin) || Margin < 0.0f
		|| !FMath::IsFinite(PartFocusBlend) || PartFocusBlend < 0.0f || PartFocusBlend > 1.0f
		|| !FMath::IsFinite(FocusWidthScale) || FocusWidthScale <= 0.0f
		|| !FMath::IsFinite(FocusSeconds) || FocusSeconds < 0.0f
		|| !FMath::IsFinite(ReturnSeconds) || ReturnSeconds < 0.0f) return false;
	const double Depth = FVector::DotProduct(Bounds.GetCenter() - State.Location, State.Rotation.Vector());
	const double Width = State.Projection == ECameraProjectionMode::Perspective
		? 2.0 * Depth * FMath::Tan(FMath::DegreesToRadians(State.FOV * 0.5)) : State.OrthoWidth;
	if (!FMath::IsFinite(Width) || Width <= 0.0 || Width > TNumericLimits<float>::Max()) return false;
	Aspect = AspectRatio;
	HUDHeight = HUDHeightFraction;
	DefaultCamera = State;
	DefaultWidth = Width;
	DefaultLocation = State.Location;
	ApplyCamera(State);
	GetCameraComponent()->SetAspectRatio(Aspect);
	SetActorTickEnabled(false);
	bInitialized = true;
	return true;
}

void ABattleCameraActor::Focus(const FVector& UnitFocus, const FVector& PartFocus, const FBox& UnitBounds)
{
	if (!bInitialized || !UnitBounds.IsValid) return;
	// 회전 보간 중에도 도착 구도(기본 회전) 축으로 계산한다.
	const FQuat CurrentRotation = GetActorQuat();
	SetActorRotation(DefaultCamera.Rotation);
	const FVector Center = FMath::Lerp(UnitFocus, PartFocus, PartFocusBlend);
	const float Width = FMath::Max(DefaultWidth * FocusWidthScale, RequiredWidth(UnitBounds, Center));
	const FVector Location = CameraLocation(Center, Width);
	SetActorRotation(CurrentRotation);
	MoveTo(Location, DefaultCamera.Rotation, Width, FocusSeconds);
}

void ABattleCameraActor::ReturnToDefault()
{
	if (!bInitialized) return;
	const FVector CurrentLocation = GetActorLocation();
	const FQuat CurrentRotation = GetActorQuat();
	const float CurrentWidth = GetCameraComponent()->OrthoWidth;
	ApplyCamera(DefaultCamera);
	SetActorLocationAndRotation(CurrentLocation, CurrentRotation);
	if (DefaultCamera.Projection == ECameraProjectionMode::Orthographic) GetCameraComponent()->SetOrthoWidth(CurrentWidth);
	MoveTo(DefaultLocation, DefaultCamera.Rotation, DefaultWidth, ReturnSeconds);
}

void ABattleCameraActor::SetTurnView(const FVector& AllyFocus, const FVector& BattleForward, const FBox& Bounds, const float Seconds)
{
	const FVector Forward = BattleForward.GetSafeNormal2D();
	if (!bInitialized) return;
	// 값이 잘못되면 기본 구도로라도 이동해 도착 알림(HUD 입력 열기)이 끊기지 않게 한다.
	if (AllyFocus.ContainsNaN() || Forward.IsNearlyZero() || !Bounds.IsValid || Bounds.Min.ContainsNaN()
		|| Bounds.Max.ContainsNaN() || !FMath::IsFinite(Seconds) || Seconds < 0.0f || !FMath::IsFinite(TurnBackDistance)
		|| !FMath::IsFinite(TurnHeight) || !FMath::IsFinite(TurnSideOffset) || !FMath::IsFinite(TurnPitch))
	{
		ReturnToDefault();
		return;
	}
	const FRotator Rotation(-TurnPitch, Forward.Rotation().Yaw, 0.0);
	const FVector Location = AllyFocus - Forward * TurnBackDistance + FVector::UpVector * TurnHeight
		+ FVector::CrossProduct(FVector::UpVector, Forward) * TurnSideOffset;
	float Width = DefaultWidth;
	if (DefaultCamera.Projection == ECameraProjectionMode::Orthographic)
	{
		// 카메라 중심은 위 규칙으로 고정하고, 하단 HUD를 뺀 화면에 범위가 들어오는 폭만 고른다.
		const FVector Right = FRotationMatrix(Rotation).GetScaledAxis(EAxis::Y);
		const FVector Up = FRotationMatrix(Rotation).GetScaledAxis(EAxis::Z);
		double Required = 1.0;
		for (int32 Corner = 0; Corner < 8; ++Corner)
		{
			const FVector Point(Corner & 1 ? Bounds.Max.X : Bounds.Min.X,
				Corner & 2 ? Bounds.Max.Y : Bounds.Min.Y, Corner & 4 ? Bounds.Max.Z : Bounds.Min.Z);
			const double X = FVector::DotProduct(Point - Location, Right);
			const double Y = FVector::DotProduct(Point - Location, Up);
			Required = FMath::Max(Required, 2.0 * (FMath::Abs(X) + Margin));
			Required = FMath::Max(Required, 2.0 * Aspect * (Y + Margin));
			if (HUDHeight < 0.5f) Required = FMath::Max(Required, Aspect * (Margin - Y) / (0.5 - HUDHeight));
		}
		Width = Required;
	}
	if (Rotation.ContainsNaN() || Location.ContainsNaN() || !FMath::IsFinite(Width) || Width <= 0.0f)
	{
		ReturnToDefault();
		return;
	}
	DefaultCamera.Location = Location;
	DefaultCamera.Rotation = Rotation;
	BattleRotation = Rotation;
	DefaultLocation = Location;
	if (DefaultCamera.Projection == ECameraProjectionMode::Orthographic)
	{
		DefaultCamera.OrthoWidth = Width;
		DefaultWidth = Width;
	}
	MoveTo(Location, Rotation, Width, Seconds);
}

void ABattleCameraActor::MoveTo(const FVector& Location, const FRotator& Rotation, float Width, float Seconds)
{
	StartLocation = GetActorLocation();
	StartRotation = GetActorQuat();
	StartWidth = GetCameraComponent()->OrthoWidth;
	TargetLocation = Location;
	TargetRotation = Rotation.Quaternion();
	TargetWidth = Width;
	Elapsed = 0.0f;
	Duration = Seconds;
	bMoving = true;
	SetActorTickEnabled(true);
	if (Seconds == 0.0f)
	{
		SetActorLocationAndRotation(TargetLocation, TargetRotation);
		if (GetCameraComponent()->ProjectionMode == ECameraProjectionMode::Orthographic) GetCameraComponent()->SetOrthoWidth(TargetWidth);
		FinishMove();
	}
}

void ABattleCameraActor::FinishMove()
{
	SetActorTickEnabled(false);
	bMoving = false;
	OnMoveFinished.Broadcast();
}

void ABattleCameraActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bMoving) return;
	Elapsed += DeltaSeconds;
	const float T = Duration > 0.0f ? FMath::Clamp(Elapsed / Duration, 0.0f, 1.0f) : 1.0f;
	const float Alpha = T * T * (3.0f - 2.0f * T);
	SetActorLocationAndRotation(FMath::Lerp(StartLocation, TargetLocation, Alpha),
		FQuat::Slerp(StartRotation, TargetRotation, Alpha));
	if (GetCameraComponent()->ProjectionMode == ECameraProjectionMode::Orthographic)
	{
		GetCameraComponent()->SetOrthoWidth(FMath::Lerp(StartWidth, TargetWidth, Alpha));
	}
	if (T >= 1.0f) FinishMove();
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Battle/Placement/BattleSlotAnchor.h"
#include "Battle/Runtime/BattleRuntime.h"
#include "Battle/Runtime/UnitDefinition.h"
#include "Battle/UI/BattleHUDWidget.h"
#include "Battle/View/BattlePresentation.h"
#include "Battle/View/BattleUnitViewActor.h"
#include "Battle/View/UnitVisualDefinition.h"
#include "Equipment/PartyEquipmentState.h"
#include "Misc/AutomationTest.h"
#include "PaperFlipbook.h"

namespace
{
	UUnitDefinition* MakeTurnViewUnit()
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->DisplayName = FText::FromString(TEXT("P56 Unit"));
		Unit->MaxTotalHP = 10;
		Unit->InitialTargetPartId = TEXT("core");
		FPartDefinition& Part = Unit->Parts.AddDefaulted_GetRef();
		Part.PartId = TEXT("core");
		Part.MaxHP = 10;
		Part.bCorePart = true;
		Part.VisualPartIds = {TEXT("core")};
		Unit->DeathConditions.AddDefaulted_GetRef().Type = EDeathConditionType::TotalHPDepleted;
		return Unit;
	}

	UUnitVisualDefinition* MakeTurnViewVisual(UUnitDefinition* Unit)
	{
		UPaperFlipbook* Flipbook = NewObject<UPaperFlipbook>();
		{
			FScopedFlipbookMutator Mutator(Flipbook);
			Mutator.FramesPerSecond = 10.0f;
			Mutator.KeyFrames.AddDefaulted_GetRef().FrameRun = 1;
		}
		UUnitVisualDefinition* Visual = NewObject<UUnitVisualDefinition>();
		Visual->UnitDefinition = Unit;
		FVisualPartDefinition& Part = Visual->Parts.AddDefaulted_GetRef();
		Part.VisualPartId = TEXT("core");
		Part.GameplayPartId = TEXT("core");
		Part.bGameplayPartFocus = true;
		Part.NormalFlipbook = Part.DisabledFlipbook = Part.DamagedFlipbook = Flipbook;
		Part.ActionFlipbook = Part.HitFlipbook = Part.DeathFlipbook = Flipbook;
		return Visual;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleTurnBackViewTest, "ProjectTAL.P56.TurnBackView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleTurnBackViewTest::RunTest(const FString& Parameters)
{
	UUnitDefinition* Definition = MakeTurnViewUnit();
	UUnitVisualDefinition* Visual = MakeTurnViewVisual(Definition);
	UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
	TArray<FBattleParticipantInput> AllyInputs;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FBattleParticipantInput& Ally = AllyInputs.AddDefaulted_GetRef();
		Ally.Definition = Definition;
		Ally.PartyEquipmentState = Party;
		Ally.CharacterId = FGuid::NewGuid();
		Party->RegisterCharacter(Ally.CharacterId, Definition);
	}
	FBattleParticipantInput EnemyInput;
	EnemyInput.Definition = Definition;
	UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
	if (!TestTrue(TEXT("2:1 Runtime 시작"), Runtime->StartBattle(AllyInputs, {EnemyInput}, 56))) return false;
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
	AddAnchor(EBattleSide::Ally, 0, FVector(0.0, 0.0, 0.0));
	AddAnchor(EBattleSide::Ally, 1, FVector(100.0, 0.0, 0.0));
	AddAnchor(EBattleSide::Enemy, 0, FVector(50.0, 500.0, 0.0));
	TArray<FBattleUnitViewSpawnRequest> Requests;
	for (const FGuid& Id : {AllyIds[0], AllyIds[1], EnemyIds[0]})
	{
		FBattleUnitViewSpawnRequest& Request = Requests.AddDefaulted_GetRef();
		Request.UnitInstanceId = Id;
		Request.VisualDefinition = Visual;
		Request.ViewActorClass = ABattleUnitViewActor::StaticClass();
	}
	UBattlePresentation* Presentation = NewObject<UBattlePresentation>();
	FBattlePresentationInitResult InitResult;
	ABattleCameraActor* Camera = World->SpawnActor<ABattleCameraActor>();
	// Stage2와 같은 원근 FOV 50으로 검사한다.
	Camera->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Perspective);
	Camera->GetCameraComponent()->SetFieldOfView(50.0f);
	UBattleHUDWidget* HUD = NewObject<UBattleHUDWidget>();
	const bool bSetup = Presentation->Initialize(World, Runtime, Requests, InitResult)
		&& Presentation->AttachCamera(Camera, 16.0f / 9.0f, 0.3f);
	if (!TestTrue(TEXT("Presentation·카메라 준비"), bSetup))
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return false;
	}
	Presentation->SetDamageHUD(HUD);
	int32 Arrivals = 0;
	Camera->OnMoveFinished.AddLambda([&Arrivals]() { ++Arrivals; });
	TMap<FGuid, FTransform> AllyTransforms;
	for (const FGuid& Id : AllyIds) AllyTransforms.Add(Id, Presentation->GetUnitView(Id)->GetActorTransform());

	const float FramingWidth = Camera->DefaultWidth;
	// 원근 투영 화면 좌표(-1~1 기준 tan 값). X 오른쪽+, Y 위+.
	const double TanX = FMath::Tan(FMath::DegreesToRadians(25.0));
	const auto Screen = [Camera](const FVector& Point)
	{
		const FVector Rel = Point - Camera->GetActorLocation();
		const double Depth = FVector::DotProduct(Rel, Camera->GetActorForwardVector());
		return FVector(FVector::DotProduct(Rel, Camera->GetActorRightVector()) / Depth,
			FVector::DotProduct(Rel, Camera->GetActorUpVector()) / Depth, Depth);
	};
	const auto InView = [&](const FVector& Point)
	{
		const FVector P = Screen(Point);
		return P.Z > 0.0 && FMath::Abs(P.X) <= TanX && FMath::Abs(P.Y) <= TanX / Camera->Aspect;
	};
	const auto Focus = [Presentation](const FGuid& Id)
	{
		FTransform Transform;
		Presentation->GetUnitFocusTransform(Id, Transform);
		return Transform.GetLocation();
	};
	const FVector EnemyFocus = Focus(EnemyIds[0]);
	// 아군 대열 중심(50,0) → 적(50,500): 전투 방향 +Y, 오른쪽 -X.
	const FRotator TurnRotation(-Camera->TurnPitch, 90.0, 0.0);
	const auto CheckTurn = [&](const TCHAR* Label, const FGuid& AllyId)
	{
		const FVector Ally = Focus(AllyId);
		const FVector Expected = Ally - FVector(0, 1, 0) * Camera->TurnBackDistance + FVector::UpVector * Camera->TurnHeight
			+ FVector(-1, 0, 0) * Camera->TurnSideOffset;
		TestTrue(FString::Printf(TEXT("%s 위치 = 아군 뒤·위·오른쪽"), Label), Camera->GetActorLocation().Equals(Expected, 0.1));
		TestTrue(FString::Printf(TEXT("%s 회전 = 전투 방향 + 피치"), Label), Camera->GetActorRotation().Equals(TurnRotation, 0.01f));
		const FVector A = Screen(Ally);
		const FVector E = Screen(EnemyFocus);
		TestTrue(FString::Printf(TEXT("%s 아군·적 화면 안"), Label), InView(Ally) && InView(EnemyFocus));
		TestTrue(FString::Printf(TEXT("%s 아군이 적보다 카메라에 가까움"), Label), A.Z < E.Z);
		TestTrue(FString::Printf(TEXT("%s 아군은 화면 왼쪽·적보다 아래"), Label), A.X < 0.0 && A.Y < E.Y);
		TestTrue(FString::Printf(TEXT("%s 적은 아군보다 화면 오른쪽"), Label), E.X > A.X);
		TestEqual(FString::Printf(TEXT("%s 원근 기본 폭 유지(Focus 최소 폭 보존)"), Label), Camera->DefaultWidth, FramingWidth);
	};

	TestTrue(TEXT("차례 구도 시작"), Presentation->BeginTurnView(AllyIds[0]));
	TestFalse(TEXT("도착 전 HUD 준비 안 됨"), HUD->bTurnReady);
	TestTrue(TEXT("도착 전 IsMoving"), Camera->IsMoving());
	Camera->Tick(0.3f);
	TestTrue(TEXT("0.3초에는 이동 중"), Camera->IsMoving() && Arrivals == 0 && !HUD->bTurnReady);
	Camera->Tick(0.31f);
	TestFalse(TEXT("0.6초 뒤 도착"), Camera->IsMoving());
	TestEqual(TEXT("도착 알림 1회"), Arrivals, 1);
	TestTrue(TEXT("도착 후 HUD 준비 완료"), HUD->bTurnReady);
	Camera->Tick(1.0f);
	TestEqual(TEXT("도착 뒤 추가 알림 없음"), Arrivals, 1);
	CheckTurn(TEXT("첫째 아군"), AllyIds[0]);
	const FVector FirstLocation = Camera->GetActorLocation();
	const FRotator FirstRotation = Camera->GetActorRotation();
	for (const FGuid& Id : AllyIds)
	{
		TestTrue(TEXT("아군 Transform 불변"), Presentation->GetUnitView(Id)->GetActorTransform().Equals(AllyTransforms[Id]));
	}

	// 다른 아군 차례: 회전은 그대로, 위치만 보간. 도중 대상 포커스가 끼어들면 그 이동의 도착은 늦은 알림으로 버린다.
	TestTrue(TEXT("둘째 아군 차례 구도 시작"), Presentation->BeginTurnView(AllyIds[1]));
	Camera->Tick(0.3f);
	TestTrue(TEXT("차례 전환 중에도 회전 고정"), Camera->GetActorRotation().Equals(FirstRotation, 0.01f));
	FBattleTargetSelection EnemySelection;
	EnemySelection.UnitInstanceId = EnemyIds[0];
	EnemySelection.PartId = TEXT("core");
	Presentation->FocusSelection(EnemySelection);
	const int32 BeforeFocusArrival = Arrivals;
	Camera->Tick(1.0f);
	TestEqual(TEXT("포커스 이동 도착 알림"), Arrivals, BeforeFocusArrival + 1);
	TestFalse(TEXT("늦은 알림은 준비 완료로 치지 않음"), HUD->bTurnReady);
	Presentation->ReturnToTurnView();
	Camera->Tick(1.0f);
	TestTrue(TEXT("차례 구도로 복귀 후 준비 완료"), HUD->bTurnReady);
	CheckTurn(TEXT("둘째 아군"), AllyIds[1]);
	TestTrue(TEXT("두 차례 회전 같음"), Camera->GetActorRotation().Equals(FirstRotation, 0.01f));
	TestFalse(TEXT("두 차례 위치 다름"), Camera->GetActorLocation().Equals(FirstLocation, 1.0));
	for (const FGuid& Id : AllyIds)
	{
		TestTrue(TEXT("둘째 차례 뒤 아군 Transform 불변"),
			Presentation->GetUnitView(Id)->GetActorTransform().Equals(AllyTransforms[Id]));
	}

	Presentation->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}
#endif
