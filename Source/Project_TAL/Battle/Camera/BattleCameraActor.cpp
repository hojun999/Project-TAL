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
	MoveTo(DefaultLocation, DefaultWidth, 0.0f);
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
	const FVector Center = FMath::Lerp(UnitFocus, PartFocus, PartFocusBlend);
	const float Width = FMath::Max(DefaultWidth * FocusWidthScale, RequiredWidth(UnitBounds, Center));
	MoveTo(CameraLocation(Center, Width), Width, FocusSeconds);
}

void ABattleCameraActor::ReturnToDefault()
{
	if (!bInitialized) return;
	const FVector CurrentLocation = GetActorLocation();
	const float CurrentWidth = GetCameraComponent()->OrthoWidth;
	ApplyCamera(DefaultCamera);
	SetActorLocation(CurrentLocation);
	if (DefaultCamera.Projection == ECameraProjectionMode::Orthographic) GetCameraComponent()->SetOrthoWidth(CurrentWidth);
	MoveTo(DefaultLocation, DefaultWidth, ReturnSeconds);
}

void ABattleCameraActor::MoveTo(const FVector& Location, float Width, float Seconds)
{
	StartLocation = GetActorLocation();
	StartWidth = GetCameraComponent()->OrthoWidth;
	TargetLocation = Location;
	TargetWidth = Width;
	Elapsed = 0.0f;
	Duration = Seconds;
	SetActorTickEnabled(true);
	if (Seconds == 0.0f)
	{
		SetActorLocation(TargetLocation);
		if (GetCameraComponent()->ProjectionMode == ECameraProjectionMode::Orthographic) GetCameraComponent()->SetOrthoWidth(TargetWidth);
		SetActorTickEnabled(false);
	}
}

void ABattleCameraActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Elapsed += DeltaSeconds;
	const float T = Duration > 0.0f ? FMath::Clamp(Elapsed / Duration, 0.0f, 1.0f) : 1.0f;
	const float Alpha = T * T * (3.0f - 2.0f * T);
	SetActorLocation(FMath::Lerp(StartLocation, TargetLocation, Alpha));
	if (GetCameraComponent()->ProjectionMode == ECameraProjectionMode::Orthographic)
	{
		GetCameraComponent()->SetOrthoWidth(FMath::Lerp(StartWidth, TargetWidth, Alpha));
	}
	if (T >= 1.0f) SetActorTickEnabled(false);
}
