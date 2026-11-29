#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraActor.h"
#include "BattleCameraPreset.h"
#include "BattleCameraActor.generated.h"

UCLASS(Blueprintable)
class PROJECT_TAL_API ABattleCameraActor : public ACameraActor
{
	GENERATED_BODY()
public:
	ABattleCameraActor();
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera") FRotator BattleRotation = FRotator(0, -50, 0);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "1")) float Distance = 1500.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "1")) float MinimumWidth = 1200.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "0")) float Margin = 120.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "0", ClampMax = "1")) float PartFocusBlend = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "0.01")) float FocusWidthScale = 0.9f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "0")) float FocusSeconds = 0.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "0")) float ReturnSeconds = 0.25f;

	bool InitializeFraming(const FBox& Bounds, float AspectRatio, float HUDHeightFraction);
	bool InitializeSavedCamera(const FBattleCameraState& State, const FBox& Bounds, float AspectRatio, float HUDHeightFraction);
	FBattleCameraState CaptureCamera() const;
	void ApplyCamera(const FBattleCameraState& State);
	void Focus(const FVector& UnitFocus, const FVector& PartFocus, const FBox& UnitBounds);
	UFUNCTION(BlueprintCallable, Category = "Battle Camera") void ReturnToDefault();
	virtual void Tick(float DeltaSeconds) override;
private:
	bool bInitialized = false;
	FBattleCameraState DefaultCamera;
	float Aspect = 1.0f;
	float HUDHeight = 0.0f;
	FVector DefaultLocation, StartLocation, TargetLocation;
	float DefaultWidth = 0.0f, StartWidth = 0.0f, TargetWidth = 0.0f;
	float Elapsed = 0.0f, Duration = 0.0f;
	float RequiredWidth(const FBox& Bounds, const FVector& FocusPoint) const;
	FVector CameraLocation(const FVector& FocusPoint, float Width) const;
	void MoveTo(const FVector& Location, float Width, float Seconds);
};
