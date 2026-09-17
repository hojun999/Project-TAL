#include "BattleCameraActor.h"
#include "Camera/CameraComponent.h"

ABattleCameraActor::ABattleCameraActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Orthographic);
	GetCameraComponent()->bConstrainAspectRatio = false;
}

float ABattleCameraActor::RequiredWidth(const FBox& Bounds, const FVector& FocusPoint) const
{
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
	return FocusPoint - GetActorForwardVector() * Distance - GetActorUpVector() * (HUDHeight * 0.5f * Width / Aspect);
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
	Aspect = AspectRatio;
	HUDHeight = HUDHeightFraction;
	SetActorRotation(BattleRotation);
	GetCameraComponent()->SetAspectRatio(Aspect);
	DefaultWidth = FMath::Max(MinimumWidth, RequiredWidth(Bounds, Bounds.GetCenter()));
	DefaultLocation = CameraLocation(Bounds.GetCenter(), DefaultWidth);
	bInitialized = true;
	MoveTo(DefaultLocation, DefaultWidth, 0.0f);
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
	if (bInitialized) MoveTo(DefaultLocation, DefaultWidth, ReturnSeconds);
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
	if (Seconds == 0.0f) Tick(0.0f);
}

void ABattleCameraActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Elapsed += DeltaSeconds;
	const float T = Duration > 0.0f ? FMath::Clamp(Elapsed / Duration, 0.0f, 1.0f) : 1.0f;
	const float Alpha = T * T * (3.0f - 2.0f * T);
	SetActorLocation(FMath::Lerp(StartLocation, TargetLocation, Alpha));
	GetCameraComponent()->SetOrthoWidth(FMath::Lerp(StartWidth, TargetWidth, Alpha));
	if (T >= 1.0f) SetActorTickEnabled(false);
}
