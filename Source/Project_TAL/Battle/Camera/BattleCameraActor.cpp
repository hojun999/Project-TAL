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
			RequiredDistance = FMath::Max(RequiredDistance, (Y + Margin - Z * TanY) / ((1.0 - HUDHeight) * TanY));
			RequiredDistance = FMath::Max(RequiredDistance,
				(-Y + Margin + (2.0 * HUDHeight - 1.0) * Z * TanY) / ((1.0 - HUDHeight) * TanY));
		}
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
	MoveTo(DefaultLocation, BattleRotation, DefaultWidth, GetCameraComponent()->FieldOfView, 0.0f);
	DefaultCamera = CaptureCamera();
	DefaultProjection = DefaultCamera.Projection;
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

void ABattleCameraActor::ReturnToDefault()
{
	if (!bInitialized) return;
	const FVector CurrentLocation = GetActorLocation();
	const FQuat CurrentRotation = GetActorQuat();
	const float CurrentWidth = GetCameraComponent()->OrthoWidth;
	const float CurrentFOV = GetCameraComponent()->FieldOfView;
	ApplyCamera(DefaultCamera);
	SetActorLocationAndRotation(CurrentLocation, CurrentRotation);
	GetCameraComponent()->SetFieldOfView(CurrentFOV);
	if (DefaultCamera.Projection == ECameraProjectionMode::Orthographic) GetCameraComponent()->SetOrthoWidth(CurrentWidth);
	MoveTo(DefaultLocation, DefaultCamera.Rotation, DefaultWidth, DefaultCamera.FOV, ReturnSeconds);
}

bool ABattleCameraActor::ApplyOverall(const FBattleCameraState& State, const float Seconds)
{
	if (!State.IsValid() || !FMath::IsFinite(Seconds) || Seconds < 0.0f) return false;
	// Projection·OrthoWidth·Aspect는 상태를 그대로 받아들인다. 보간은 위치·회전·FOV·OrthoWidth에만 적용된다.
	GetCameraComponent()->SetProjectionMode(State.Projection);
	GetCameraComponent()->bOverrideAspectRatioAxisConstraint = true;
	GetCameraComponent()->SetAspectRatioAxisConstraint(AspectRatio_MaintainXFOV);
	if (!bInitialized || Seconds <= 0.0f)
	{
		ApplyCamera(State);
	}
	DefaultCamera = State;
	DefaultLocation = State.Location;
	DefaultProjection = State.Projection;
	DefaultWidth = State.OrthoWidth;
	BattleRotation = State.Rotation;
	bInitialized = true;
	MoveTo(State.Location, State.Rotation, State.OrthoWidth, State.FOV, Seconds);
	return true;
}

bool ABattleCameraActor::ApplyFocus(const FBattleCameraState& State, const float Seconds)
{
	if (!bInitialized || !State.IsValid() || !FMath::IsFinite(Seconds) || Seconds < 0.0f) return false;
	// 포커스 구도 적용 중 Projection을 바꾸지 않는다. 지금까지의 전체 구도와 같은 프로젝션 전제.
	MoveTo(State.Location, State.Rotation, State.OrthoWidth, State.FOV, Seconds);
	return true;
}

void ABattleCameraActor::MoveTo(const FVector& Location, const FRotator& Rotation, float Width, float FOV, float Seconds)
{
	StartLocation = GetActorLocation();
	StartRotation = GetActorQuat();
	StartWidth = GetCameraComponent()->OrthoWidth;
	StartFOV = GetCameraComponent()->FieldOfView;
	TargetLocation = Location;
	TargetRotation = Rotation.Quaternion();
	TargetWidth = Width;
	TargetFOV = FOV;
	Elapsed = 0.0f;
	Duration = Seconds;
	bMoving = true;
	SetActorTickEnabled(true);
	if (Seconds == 0.0f)
	{
		SetActorLocationAndRotation(TargetLocation, TargetRotation);
		if (GetCameraComponent()->ProjectionMode == ECameraProjectionMode::Orthographic) GetCameraComponent()->SetOrthoWidth(TargetWidth);
		if (GetCameraComponent()->ProjectionMode == ECameraProjectionMode::Perspective && FMath::IsFinite(TargetFOV) && TargetFOV > 0.0f && TargetFOV < 180.0f)
			GetCameraComponent()->SetFieldOfView(TargetFOV);
		FinishMove();
	}
}

void ABattleCameraActor::FinishMove()
{
	SetActorTickEnabled(false);
	bMoving = false;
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
	else if (FMath::IsFinite(TargetFOV) && TargetFOV > 0.0f && TargetFOV < 180.0f
		&& FMath::IsFinite(StartFOV) && StartFOV > 0.0f && StartFOV < 180.0f)
	{
		GetCameraComponent()->SetFieldOfView(FMath::Lerp(StartFOV, TargetFOV, Alpha));
	}
	if (T >= 1.0f) FinishMove();
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Camera/CameraComponent.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleCameraShotsTest, "ProjectTAL.P85.ManualCameraShots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleCameraShotsTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	ABattleCameraActor* Camera = World->SpawnActor<ABattleCameraActor>();
	Camera->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Perspective);
	Camera->GetCameraComponent()->SetFieldOfView(50.0f);

	FBattleCameraState Overall;
	Overall.Location = FVector(-800.0, 600.0, 180.0);
	Overall.Rotation = FRotator(-8.0, -90.0, 0.0);
	Overall.Projection = ECameraProjectionMode::Perspective;
	Overall.FOV = 50.0f;
	Overall.OrthoWidth = 1200.0f;
	TestTrue(TEXT("전체 구도 즉시 적용"), Camera->ApplyOverall(Overall, 0.0f));
	TestTrue(TEXT("전체 구도 위치 즉시 반영"), Camera->GetActorLocation().Equals(Overall.Location, 0.01));
	TestTrue(TEXT("전체 구도 회전 즉시 반영"), Camera->GetActorRotation().Equals(Overall.Rotation, 0.001f));
	TestEqual(TEXT("전체 구도 FOV 즉시 반영"), Camera->GetCameraComponent()->FieldOfView, Overall.FOV, 0.001f);
	TestFalse(TEXT("즉시 적용 뒤 이동 중이 아님"), Camera->IsMoving());

	FBattleCameraState Focus;
	Focus.Location = FVector(-600.0, 400.0, 170.0);
	Focus.Rotation = FRotator(-6.0, -70.0, 0.0);
	Focus.Projection = ECameraProjectionMode::Perspective;
	Focus.FOV = 45.0f;
	Focus.OrthoWidth = 1200.0f;
	TestTrue(TEXT("포커스 적용"), Camera->ApplyFocus(Focus, 0.2f));
	TestTrue(TEXT("포커스 보간 시작"), Camera->IsMoving());
	Camera->Tick(0.21f);
	TestFalse(TEXT("포커스 보간 종료"), Camera->IsMoving());
	TestTrue(TEXT("포커스 위치 도착"), Camera->GetActorLocation().Equals(Focus.Location, 0.01));
	TestTrue(TEXT("포커스 회전 도착"), Camera->GetActorRotation().Equals(Focus.Rotation, 0.001f));
	TestEqual(TEXT("포커스 FOV 도착"), Camera->GetCameraComponent()->FieldOfView, Focus.FOV, 0.01f);

	// 복귀는 가장 최근 전체 구도로. ReturnToDefault는 DefaultCamera(=마지막 ApplyOverall)로 간다.
	Camera->ReturnToDefault();
	TestTrue(TEXT("복귀 보간 시작"), Camera->IsMoving());
	Camera->Tick(0.26f);
	TestFalse(TEXT("복귀 보간 종료"), Camera->IsMoving());
	TestTrue(TEXT("복귀 위치 = 전체"), Camera->GetActorLocation().Equals(Overall.Location, 0.01));
	TestTrue(TEXT("복귀 회전 = 전체"), Camera->GetActorRotation().Equals(Overall.Rotation, 0.001f));
	TestEqual(TEXT("복귀 FOV = 전체"), Camera->GetCameraComponent()->FieldOfView, Overall.FOV, 0.01f);

	// 잘못된 State는 거절한다.
	FBattleCameraState BadState = Overall;
	BadState.FOV = -1.0f;
	TestFalse(TEXT("잘못된 State 거절(Overall)"), Camera->ApplyOverall(BadState, 0.0f));
	TestFalse(TEXT("잘못된 State 거절(Focus)"), Camera->ApplyFocus(BadState, 0.2f));

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}
#endif
