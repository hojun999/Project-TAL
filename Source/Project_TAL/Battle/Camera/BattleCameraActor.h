#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraActor.h"
#include "BattleCameraPreset.h"
#include "BattleCameraActor.generated.h"

// 고정 화면 계산에 넘기는 유닛 하나의 그림 범위·머리 위 표식 범위·진영.
struct FBattleFixedViewUnit
{
	FBox Sprite = FBox(ForceInit);
	FBox Marker = FBox(ForceInit);
	bool bAlly = false;
};

UCLASS(Blueprintable)
class PROJECT_TAL_API ABattleCameraActor : public ACameraActor
{
	GENERATED_BODY()
public:
	ABattleCameraActor();
	// 전투 중에는 UBattlePresentation::AttachCamera가 전투 고정 회전(전투 방향 yaw, -FixedPitch)으로 덮어쓴다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera") FRotator BattleRotation = FRotator(0, -50, 0);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "1")) float Distance = 1500.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "1")) float MinimumWidth = 1200.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "0")) float Margin = 120.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "0")) float FocusSeconds = 0.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera", meta = (ClampMin = "0")) float ReturnSeconds = 0.25f;
	// 고정 화면 임시값(게임 규칙 아님). 아래로 내려다보는 각도(도).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Fixed View", meta = (ClampMin = "-89", ClampMax = "89")) float FixedPitch = 4.9f;
	// 포커스한 적의 중심이 놓일 화면 좌표(-1~1, X 오른쪽+, Y 위+). 시안의 '빨간 원' 중심(원 범위 x -0.06~0.40, y 0.01~0.91).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Fixed View") FVector2D FocusScreenPoint = FVector2D(0.17, 0.46);

	// 고정 화면에서 적 그림 전체가 들어갈 화면 범위(-1~1, 시안 v10 01 구도). 아군은 제한하지 않는다(구도 우선, 막대·화면 밖으로 잘려도 됨).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Fixed View") FBox2D FillScreen = FBox2D(FVector2D(-0.34, -0.16), FVector2D(0.93, 0.67));

	// 원근 카메라: 고정 회전(BattleRotation)에서 적 그림이 FillScreen 안에 드는 가장 가까운 위치를 구하고, 적 그림을 FillScreen 가운데에 맞춘다.
	// 직교 카메라는 모든 범위를 합쳐 InitializeFraming을 쓴다.
	bool InitializeFixedView(const TArray<FBattleFixedViewUnit>& Units, float AspectRatio, float HUDHeightFraction);
	// 미리보기·직교 카메라용 범위 상자 맞춤.
	bool InitializeFraming(const FBox& Bounds, float AspectRatio, float HUDHeightFraction);
	FBattleCameraState CaptureCamera() const;
	void ApplyCamera(const FBattleCameraState& State);
	UFUNCTION(BlueprintCallable, Category = "Battle Camera") void ReturnToDefault();
	// 위치는 고정 화면 그대로 두고 회전만 바꿔 TargetBounds 중심을 FocusScreenPoint에 둔다.
	// ProtectBounds(현재 아군 그림 위쪽 절반·머리 위 표식) 중 유효한 상자의 꼭짓점이 x ±0.95, y ≥ -0.5 안에 남는 데까지만 돌린다.
	// 상자를 합치면 표식의 앞뒤 폭만큼 없는 꼭짓점이 생기므로 따로 받는다. 원근 카메라만 지원한다.
	bool FocusAt(const FBox& TargetBounds, const TArray<FBox>& ProtectBounds);
	// 원근 화면 좌표(X 오른쪽+, Y 위+, -1~1)와 깊이(Z). 깊이가 0 이하면 카메라 뒤다.
	FVector ProjectToScreen(const FVector& Point) const { return ProjectWith(GetActorLocation(), GetActorQuat(), Point); }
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
	float DefaultWidth = 0.0f, StartWidth = 0.0f, TargetWidth = 0.0f;
	float Elapsed = 0.0f, Duration = 0.0f;
	float RequiredWidth(const FBox& Bounds, const FVector& FocusPoint) const;
	FVector CameraLocation(const FVector& FocusPoint, float Width) const;
	FVector ProjectWith(const FVector& Location, const FQuat& Rotation, const FVector& Point) const;
	void MoveTo(const FVector& Location, const FRotator& Rotation, float Width, float Seconds);
	void FinishMove();
};
