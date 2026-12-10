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
	// 직교/미리보기 맞춤 전용 기본 회전. 전투 중에는 ApplyOverall/ApplyFocus가 Encounter의 Camera State로 덮어쓴다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera") FRotator BattleRotation = FRotator(0, -50, 0);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "1")) float Distance = 1500.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "1")) float MinimumWidth = 1200.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "0")) float Margin = 120.0f;
	// 적 선택으로 전환할 때의 보간 시간(초).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "0")) float FocusSeconds = 0.25f;
	// 포커스에서 전체 구도로 복귀할 때의 보간 시간(초).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "0")) float ReturnSeconds = 0.25f;

	// 미리보기·직교 카메라용 범위 상자 맞춤. 전투 중에는 쓰지 않는다.
	bool InitializeFraming(const FBox& Bounds, float AspectRatio, float HUDHeightFraction);
	FBattleCameraState CaptureCamera() const;
	void ApplyCamera(const FBattleCameraState& State);
	UFUNCTION(BlueprintCallable, Category = "Battle Camera") void ReturnToDefault();
	// 전체 구도 적용. Seconds가 0이면 즉시 적용, 그 외에는 smoothstep 보간.
	bool ApplyOverall(const FBattleCameraState& State, float Seconds);
	// 포커스 구도 적용(Seconds 보간). 이후 ReturnToDefault는 가장 최근에 적용된 전체 구도로 돌아간다.
	bool ApplyFocus(const FBattleCameraState& State, float Seconds);
	const FBattleCameraState& GetDefaultCamera() const { return DefaultCamera; }
	bool IsMoving() const { return bMoving; }
	virtual void Tick(float DeltaSeconds) override;
private:
	bool bInitialized = false;
	bool bMoving = false;
	FBattleCameraState DefaultCamera;
	float Aspect = 1.0f;
	float HUDHeight = 0.0f;
	FVector DefaultLocation, StartLocation, TargetLocation;
	FQuat StartRotation = FQuat::Identity, TargetRotation = FQuat::Identity;
	float DefaultWidth = 0.0f, StartWidth = 0.0f, TargetWidth = 0.0f, StartFOV = 0.0f, TargetFOV = 0.0f;
	ECameraProjectionMode::Type DefaultProjection = ECameraProjectionMode::Perspective;
	float Elapsed = 0.0f, Duration = 0.0f;
	float RequiredWidth(const FBox& Bounds, const FVector& FocusPoint) const;
	FVector CameraLocation(const FVector& FocusPoint, float Width) const;
	void MoveTo(const FVector& Location, const FRotator& Rotation, float Width, float FOV, float Seconds);
	void FinishMove();
};
