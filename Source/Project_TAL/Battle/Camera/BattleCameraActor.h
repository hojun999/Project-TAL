#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraActor.h"
#include "BattleCameraPreset.h"
#include "BattleCameraActor.generated.h"

DECLARE_MULTICAST_DELEGATE(FOnBattleCameraMoveFinished);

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
	// 차례 구도 임시값(게임 규칙 아님). 현재 아군 Focus 기준 cm, 피치는 아래로 내려다보는 각도(도).
	// 시작값은 Stage2(원근 FOV 50) 기준 GDD-014 v6 시안 구도(아군 좌하단 전경·적 중앙~우상단)에 맞춘 값이다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Turn View", meta = (ClampMin = "1")) float TurnBackDistance = 350.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Turn View") float TurnHeight = 60.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Turn View") float TurnSideOffset = 100.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Turn View", meta = (ClampMin = "-89", ClampMax = "89")) float TurnPitch = 8.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Turn View", meta = (ClampMin = "0")) float TurnSeconds = 0.6f;

	bool InitializeFraming(const FBox& Bounds, float AspectRatio, float HUDHeightFraction);
	bool InitializeSavedCamera(const FBattleCameraState& State, const FBox& Bounds, float AspectRatio, float HUDHeightFraction);
	FBattleCameraState CaptureCamera() const;
	void ApplyCamera(const FBattleCameraState& State);
	void Focus(const FVector& UnitFocus, const FVector& PartFocus, const FBox& UnitBounds);
	UFUNCTION(BlueprintCallable, Category = "Battle Camera") void ReturnToDefault();
	// 회전 = BattleForward 수평 방향 + TurnPitch, 위치 = AllyFocus 뒤·위·오른쪽. 직교면 Bounds(현재 아군 + 생존 적)가 들어오는 폭.
	// 이 구도를 새 기본 구도로 삼아 이동한다. 이후 ReturnToDefault는 이 구도로 돌아온다.
	void SetTurnView(const FVector& AllyFocus, const FVector& BattleForward, const FBox& Bounds, float Seconds);
	bool IsMoving() const { return bMoving; }
	// 보간이 끝까지 진행됐을 때만 방송한다. 다른 이동으로 끊긴 이동은 방송하지 않는다.
	FOnBattleCameraMoveFinished OnMoveFinished;
	virtual void Tick(float DeltaSeconds) override;
private:
	bool bInitialized = false;
	bool bMoving = false;
	FBattleCameraState DefaultCamera;
	float Aspect = 1.0f;
	float HUDHeight = 0.0f;
	FVector DefaultLocation, StartLocation, TargetLocation;
	FQuat StartRotation = FQuat::Identity, TargetRotation = FQuat::Identity;
	float DefaultWidth = 0.0f, StartWidth = 0.0f, TargetWidth = 0.0f;
	float Elapsed = 0.0f, Duration = 0.0f;
	float RequiredWidth(const FBox& Bounds, const FVector& FocusPoint) const;
	FVector CameraLocation(const FVector& FocusPoint, float Width) const;
	void MoveTo(const FVector& Location, const FRotator& Rotation, float Width, float Seconds);
	void FinishMove();
#if WITH_DEV_AUTOMATION_TESTS
	friend class FBattleTurnBackViewTest;
#endif
};
