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

FVector ABattleCameraActor::ProjectWith(const FVector& Location, const FQuat& Rotation, const FVector& Point) const
{
	const double TanX = FMath::Tan(FMath::DegreesToRadians(GetCameraComponent()->FieldOfView * 0.5));
	const FVector Rel = Point - Location;
	const double Depth = FVector::DotProduct(Rel, Rotation.GetForwardVector());
	return FVector(FVector::DotProduct(Rel, Rotation.GetRightVector()) / (Depth * TanX),
		FVector::DotProduct(Rel, Rotation.GetUpVector()) * Aspect / (Depth * TanX), Depth);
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
	MoveTo(DefaultLocation, BattleRotation, DefaultWidth, 0.0f);
	DefaultCamera = CaptureCamera();
	return true;
}

bool ABattleCameraActor::InitializeFixedView(const TArray<FBattleFixedViewUnit>& Units, float AspectRatio, float HUDHeightFraction)
{
	FBox All(ForceInit);
	for (const FBattleFixedViewUnit& Unit : Units)
	{
		All += Unit.Sprite;
		All += Unit.Marker;
	}
	// 회전·화면비·검증은 기존 맞춤과 같다. 직교 카메라는 그 결과를 그대로 쓴다.
	if (!InitializeFraming(All, AspectRatio, HUDHeightFraction)) return false;
	if (GetCameraComponent()->ProjectionMode != ECameraProjectionMode::Perspective) return true;
	const FBox2D Fill = FillScreen;
	if (!Fill.bIsValid || Fill.Min.ContainsNaN() || Fill.Max.ContainsNaN() || Fill.Min.X >= 0.0 || Fill.Max.X <= 0.0
		|| Fill.Min.Y >= 0.0 || Fill.Max.Y <= 0.0) return false;

	// 카메라 위치 = O + cx·오른쪽 + cy·위 - d·앞. 점의 카메라 기준 좌표가 (px-cx, py-cy, pz+d)이므로
	// 화면 한도 x ∈ [XMin, XMax]는 cx에 대한 일차 구간 px - XMax·tanX·(pz+d) ≤ cx ≤ px - XMin·tanX·(pz+d)가 된다(y도 같다).
	struct FPointLimit
	{
		FVector Local;
		double XMin, XMax, YMin, YMax;
	};
	constexpr double Free = 1.0e6;
	const FVector Origin = All.GetCenter();
	const FVector Right = GetActorRightVector(), Up = GetActorUpVector(), Forward = GetActorForwardVector();
	TArray<FPointLimit> Limits;
	TArray<FVector> SpriteCorners;
	const auto AddBox = [&](const FBox& Box, const double ZAlpha, const double XMin, const double XMax, const double YMin,
		const double YMax, const bool bSprite)
	{
		if (!Box.IsValid) return;
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			const FVector Point(Corner & 1 ? Box.Max.X : Box.Min.X, Corner & 2 ? Box.Max.Y : Box.Min.Y,
				FMath::Lerp(Box.Min.Z, Box.Max.Z, ZAlpha));
			const FVector Delta = Point - Origin;
			const FVector Local(FVector::DotProduct(Delta, Right), FVector::DotProduct(Delta, Up), FVector::DotProduct(Delta, Forward));
			Limits.Add({Local, XMin, XMax, YMin, YMax});
			if (bSprite) SpriteCorners.Add(Local);
		}
	};
	for (const FBattleFixedViewUnit& Unit : Units)
	{
		// 구도 우선: 적 그림만 화면 범위에 맞춘다. 아군·머리 위 표식은 제한하지 않는다.
		if (Unit.bAlly) continue;
		AddBox(Unit.Sprite, 0.0, Fill.Min.X, Fill.Max.X, Fill.Min.Y, Fill.Max.Y, true);
		AddBox(Unit.Sprite, 1.0, Fill.Min.X, Fill.Max.X, Fill.Min.Y, Fill.Max.Y, true);
	}
	if (SpriteCorners.IsEmpty()) return false;

	const double TanX = FMath::Tan(FMath::DegreesToRadians(GetCameraComponent()->FieldOfView * 0.5));
	const double TanY = TanX / Aspect;
	double CxLo, CxHi, CyLo, CyHi;
	const auto Solve = [&](const double D)
	{
		CxLo = CyLo = TNumericLimits<double>::Lowest();
		CxHi = CyHi = TNumericLimits<double>::Max();
		for (const FPointLimit& Limit : Limits)
		{
			const double Depth = Limit.Local.Z + D;
			CxLo = FMath::Max(CxLo, Limit.Local.X - Limit.XMax * TanX * Depth);
			CxHi = FMath::Min(CxHi, Limit.Local.X - Limit.XMin * TanX * Depth);
			CyLo = FMath::Max(CyLo, Limit.Local.Y - Limit.YMax * TanY * Depth);
			CyHi = FMath::Min(CyHi, Limit.Local.Y - Limit.YMin * TanY * Depth);
		}
		return CxLo <= CxHi && CyLo <= CyHi;
	};
	// 거리가 멀수록 구간이 넓어지므로(한도가 0을 사이에 둠) 가장 가까운 거리를 이분 탐색한다.
	double Low = 0.0;
	for (const FPointLimit& Limit : Limits) Low = FMath::Max(Low, GNearClippingPlane + 1.0 - Limit.Local.Z);
	double High = Low;
	for (int32 Step = 0; !Solve(High); ++Step)
	{
		if (Step >= 40) return false;
		High = Low + 1000.0 * FMath::Pow(2.0, Step);
	}
	if (!Solve(Low))
	{
		for (int32 Step = 0; Step < 60; ++Step)
		{
			const double Mid = 0.5 * (Low + High);
			(Solve(Mid) ? High : Low) = Mid;
		}
	}
	const double D = High;
	Solve(D);
	// 감소 함수 F의 근을 [A, B]에서 찾는다. 근이 구간 밖이면 가까운 끝을 쓴다.
	const auto Root = [](const TFunctionRef<double(double)> F, double A, double B)
	{
		if (F(A) <= 0.0) return A;
		if (F(B) >= 0.0) return B;
		for (int32 Step = 0; Step < 60; ++Step)
		{
			const double Mid = 0.5 * (A + B);
			(F(Mid) > 0.0 ? A : B) = Mid;
		}
		return 0.5 * (A + B);
	};
	// cx: 적 그림의 화면 가로 가운데가 FillScreen 가로 가운데. cx가 커지면 모든 x가 줄어든다.
	const double Cx = Root([&](const double Value)
	{
		double MinX = TNumericLimits<double>::Max(), MaxX = TNumericLimits<double>::Lowest();
		for (const FVector& Local : SpriteCorners)
		{
			const double X = (Local.X - Value) / (TanX * (Local.Z + D));
			MinX = FMath::Min(MinX, X);
			MaxX = FMath::Max(MaxX, X);
		}
		return MinX + MaxX - (Fill.Min.X + Fill.Max.X);
	}, CxLo, CxHi);
	// cy: 위 한도까지 남는 화면 여유와 아래 한도까지 남는 여유가 같은 가운데. cy가 커지면 모든 y가 줄어 위 여유는 늘고 아래 여유는 준다.
	const double Cy = Root([&](const double Value)
	{
		double TopSlack = TNumericLimits<double>::Max(), BottomSlack = TNumericLimits<double>::Max();
		for (const FPointLimit& Limit : Limits)
		{
			const double Y = (Limit.Local.Y - Value) / (TanY * (Limit.Local.Z + D));
			if (Limit.YMax < Free) TopSlack = FMath::Min(TopSlack, Limit.YMax - Y);
			if (Limit.YMin > -Free) BottomSlack = FMath::Min(BottomSlack, Y - Limit.YMin);
		}
		return BottomSlack - TopSlack;
	}, CyLo, CyHi);
	const FVector Location = Origin + Right * Cx + Up * Cy - Forward * D;
	if (Location.ContainsNaN()) return false;
	DefaultLocation = Location;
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

bool ABattleCameraActor::FocusAt(const FBox& TargetBounds, const TArray<FBox>& ProtectBounds)
{
	const float FOV = GetCameraComponent()->FieldOfView;
	// shortcut: 직교 카메라는 회전만으로 화면 위치를 맞추는 식이 없어 포커스하지 않는다. 직교 전투 카메라를 다시 쓰면 그때 식을 추가한다.
	if (!bInitialized || DefaultCamera.Projection != ECameraProjectionMode::Perspective || !TargetBounds.IsValid
		|| TargetBounds.Min.ContainsNaN() || TargetBounds.Max.ContainsNaN() || !FMath::IsFinite(FOV) || FOV <= 0.0f || FOV >= 180.0f
		|| FocusScreenPoint.ContainsNaN() || !FMath::IsFinite(FocusSeconds) || FocusSeconds < 0.0f) return false;
	const FVector Location = DefaultCamera.Location;
	const FVector Direction = (TargetBounds.GetCenter() - Location).GetSafeNormal();
	if (Direction.IsNearlyZero()) return false;
	// 카메라 기준 방향 (앞 1, 오른쪽 sx·tanX, 위 sy·tanY)이 대상 방향과 같아지는 피치·요를 구한다(롤 0).
	const double TanX = FMath::Tan(FMath::DegreesToRadians(FOV * 0.5));
	const FVector Local = FVector(1.0, FocusScreenPoint.X * TanX, FocusScreenPoint.Y * TanX / Aspect).GetSafeNormal();
	const double Reach = FMath::Sqrt(Local.X * Local.X + Local.Z * Local.Z);
	const double Pitch = FMath::Asin(FMath::Clamp(Direction.Z / Reach, -1.0, 1.0)) - FMath::Atan2(Local.Z, Local.X);
	const double Yaw = FMath::Atan2(Direction.Y, Direction.X)
		- FMath::Atan2(Local.Y, Local.X * FMath::Cos(Pitch) - Local.Z * FMath::Sin(Pitch));
	const FRotator Start = DefaultCamera.Rotation;
	const FRotator Delta = (FRotator(FMath::RadiansToDegrees(Pitch), FMath::RadiansToDegrees(Yaw), Start.Roll) - Start).GetNormalized();
	const auto RotationAt = [&Start, &Delta](const double Alpha)
	{
		return FRotator(Start.Pitch + Delta.Pitch * Alpha, Start.Yaw + Delta.Yaw * Alpha, Start.Roll);
	};
	// 하단 HUD 막대 윗변(HUD 0.25면 y -0.5)과 좌우 0.95 안에 보호 대상이 남는지 본다.
	const double BottomY = 2.0 * HUDHeight - 1.0;
	const auto Protected = [&](const double Alpha)
	{
		const FQuat Rotation = RotationAt(Alpha).Quaternion();
		for (const FBox& Box : ProtectBounds)
		{
			if (!Box.IsValid) continue;
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				const FVector Screen = ProjectWith(Location, Rotation, FVector(Corner & 1 ? Box.Max.X : Box.Min.X,
					Corner & 2 ? Box.Max.Y : Box.Min.Y, Corner & 4 ? Box.Max.Z : Box.Min.Z));
				if (Screen.Z <= 0.0 || FMath::Abs(Screen.X) > 0.95 || Screen.Y < BottomY) return false;
			}
		}
		return true;
	};
	double Alpha = 1.0;
	// 고정 화면에서부터 이미 벗어나 있으면 한도를 걸 기준이 없으므로 끝까지 돌린다.
	if (!Protected(1.0) && Protected(0.0))
	{
		double Low = 0.0, High = 1.0;
		for (int32 Step = 0; Step < 24; ++Step)
		{
			const double Mid = 0.5 * (Low + High);
			(Protected(Mid) ? Low : High) = Mid;
		}
		Alpha = Low;
	}
	const FRotator Rotation = RotationAt(Alpha);
	if (Rotation.ContainsNaN()) return false;
	MoveTo(Location, Rotation, DefaultWidth, FocusSeconds);
	return true;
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
#include "PaperFlipbookComponent.h"

namespace
{
	// 저장된 아군·적 외형으로 고정 화면을 만든다. 아군 y +190(축척 0.6, yaw 0), 적 y -190(축척 1, yaw 180).
	struct FFixedViewScene
	{
		UWorld* World = nullptr;
		UBattleRuntime* Runtime = nullptr;
		UBattlePresentation* Presentation = nullptr;
		ABattleCameraActor* Camera = nullptr;
		UBattleHUDWidget* HUD = nullptr;
		TArray<FGuid> AllyIds, EnemyIds;

		bool Build(FAutomationTestBase& Test, const TArray<double>& AllyX, const TArray<double>& EnemyX, const float AspectRatio = 16.0f / 9.0f)
		{
			const TCHAR* Root = TEXT("/Game/TAL/Debug/UnitView/Definitions/");
			UUnitVisualDefinition* Musa = LoadObject<UUnitVisualDefinition>(nullptr, *FString::Printf(TEXT("%sDA_P19_BakMusaVisual.DA_P19_BakMusaVisual"), Root));
			UUnitVisualDefinition* Mokjung = LoadObject<UUnitVisualDefinition>(nullptr, *FString::Printf(TEXT("%sDA_P19_MokjungVisual.DA_P19_MokjungVisual"), Root));
			UUnitVisualDefinition* Jangsan = LoadObject<UUnitVisualDefinition>(nullptr, *FString::Printf(TEXT("%sDA_P19_JangsanVisual.DA_P19_JangsanVisual"), Root));
			if (!Test.TestTrue(TEXT("저장된 박무사·목중·장산범 외형"), Musa && Mokjung && Jangsan && Musa->UnitDefinition
				&& Mokjung->UnitDefinition && Jangsan->UnitDefinition)) return false;
			// 박무사·목중을 번갈아 재사용한다(4:3은 2명씩).
			const auto AllyVisual = [Musa, Mokjung](const int32 Index) { return Index % 2 == 0 ? Musa : Mokjung; };
			UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>();
			TArray<FBattleParticipantInput> Allies, Enemies;
			for (int32 Index = 0; Index < AllyX.Num(); ++Index)
			{
				FBattleParticipantInput& Ally = Allies.AddDefaulted_GetRef();
				Ally.Definition = AllyVisual(Index)->UnitDefinition;
				Ally.PartyEquipmentState = Party;
				Ally.CharacterId = FGuid::NewGuid();
				Party->RegisterCharacter(Ally.CharacterId, Ally.Definition);
			}
			for (int32 Index = 0; Index < EnemyX.Num(); ++Index) Enemies.AddDefaulted_GetRef().Definition = Jangsan->UnitDefinition;
			Runtime = NewObject<UBattleRuntime>();
			if (!Test.TestTrue(TEXT("Runtime 시작"), Runtime->StartBattle(Allies, Enemies, 85))) return false;
			Runtime->GetUnitInstanceIds(EBattleSide::Ally, AllyIds);
			Runtime->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);

			World = UWorld::CreateWorld(EWorldType::Game, false);
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			const auto AddAnchor = [this](const EBattleSide Side, const int32 Index, const FTransform& Transform)
			{
				ABattleSlotAnchor* Anchor = World->SpawnActor<ABattleSlotAnchor>();
				Anchor->SlotId.Side = Side;
				Anchor->SlotId.Index = Index;
				Anchor->SetActorTransform(Transform);
			};
			TArray<FBattleUnitViewSpawnRequest> Requests;
			const auto AddRequest = [&Requests](const FGuid& Id, UUnitVisualDefinition* Visual)
			{
				FBattleUnitViewSpawnRequest& Request = Requests.AddDefaulted_GetRef();
				Request.UnitInstanceId = Id;
				Request.VisualDefinition = Visual;
				Request.ViewActorClass = ABattleUnitViewActor::StaticClass();
			};
			for (int32 Index = 0; Index < AllyX.Num(); ++Index)
			{
				AddAnchor(EBattleSide::Ally, Index, FTransform(FRotator::ZeroRotator, FVector(AllyX[Index], 190.0, 0.0), FVector(0.6)));
				AddRequest(AllyIds[Index], AllyVisual(Index));
			}
			for (int32 Index = 0; Index < EnemyX.Num(); ++Index)
			{
				AddAnchor(EBattleSide::Enemy, Index, FTransform(FRotator(0.0, 180.0, 0.0), FVector(EnemyX[Index], -190.0, 0.0)));
				AddRequest(EnemyIds[Index], Jangsan);
			}
			Presentation = NewObject<UBattlePresentation>();
			Camera = World->SpawnActor<ABattleCameraActor>();
			// BP ConfigureBattleCamera와 같은 원근 FOV 50.
			Camera->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Perspective);
			Camera->GetCameraComponent()->SetFieldOfView(50.0f);
			HUD = NewObject<UBattleHUDWidget>();
			FBattlePresentationInitResult InitResult;
			if (!Test.TestTrue(TEXT("Presentation·카메라 준비"), Presentation->Initialize(World, Runtime, Requests, InitResult)
				&& Presentation->AttachCamera(Camera, AspectRatio, UBattleHUDWidget::GetBottomBarHeightFraction()))) return false;
			Presentation->SetDamageHUD(HUD);
			return true;
		}

		void Destroy()
		{
			if (Presentation) Presentation->Shutdown();
			if (World)
			{
				GEngine->DestroyWorldContext(World);
				World->DestroyWorld(false);
			}
		}

		FBox Bounds(const FGuid& Id) const
		{
			FBox Box(ForceInit);
			if (ABattleUnitViewActor* View = Presentation->GetUnitView(Id))
			{
				TInlineComponentArray<UPaperFlipbookComponent*> Components(View);
				for (const UPaperFlipbookComponent* Component : Components)
				{
					if (Component->IsVisible()) Box += Component->Bounds.GetBox();
				}
			}
			return Box;
		}

		// 상자의 높이 ZFrom~ZTo(0 아래 끝, 1 위 끝) 구간 꼭짓점들의 화면 좌표 최소·최대와 가장 가까운 깊이.
		void BoxScreenRange(const FBox& Box, const double ZFrom, const double ZTo, FVector2D& OutMin, FVector2D& OutMax, double& OutMinDepth) const
		{
			OutMin = FVector2D(TNumericLimits<double>::Max());
			OutMax = FVector2D(TNumericLimits<double>::Lowest());
			OutMinDepth = TNumericLimits<double>::Max();
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				const FVector Screen = Camera->ProjectToScreen(FVector(Corner & 1 ? Box.Max.X : Box.Min.X,
					Corner & 2 ? Box.Max.Y : Box.Min.Y, FMath::Lerp(Box.Min.Z, Box.Max.Z, Corner & 4 ? ZTo : ZFrom)));
				OutMin = FVector2D(FMath::Min(OutMin.X, Screen.X), FMath::Min(OutMin.Y, Screen.Y));
				OutMax = FVector2D(FMath::Max(OutMax.X, Screen.X), FMath::Max(OutMax.Y, Screen.Y));
				OutMinDepth = FMath::Min(OutMinDepth, Screen.Z);
			}
		}
	};

	struct FFixedViewLayout
	{
		const TCHAR* Label;
		TArray<double> AllyX;
		TArray<double> EnemyX;
	};

	// Stage1(2:1), Stage2(2:2), 4:3 최대 인원 배치. 앞줄 아군 y +190(간격 260), 뒷줄 적 y -190(간격 400).
	TArray<FFixedViewLayout> FixedViewLayouts()
	{
		return {
			{TEXT("2:1"), {-20.0, -280.0}, {-150.0}},
			{TEXT("2:2"), {-20.0, -280.0}, {-350.0, 50.0}},
			{TEXT("4:3"), {-540.0, -280.0, -20.0, 240.0}, {-550.0, -150.0, 250.0}}};
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleFixedViewTest, "ProjectTAL.P85.FixedBattleView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleFixedViewTest::RunTest(const FString& Parameters)
{
	constexpr double Tolerance = 0.002;
	for (const float AspectRatio : {1.5f, 16.0f / 9.0f})
	for (const FFixedViewLayout& Layout : FixedViewLayouts())
	{
		FFixedViewScene Scene;
		if (!Scene.Build(*this, Layout.AllyX, Layout.EnemyX, AspectRatio))
		{
			Scene.Destroy();
			return false;
		}
		const FString Label = FString::Printf(TEXT("%s 화면비 %.2f"), Layout.Label, AspectRatio);
		const FBox2D Fill = Scene.Camera->FillScreen;
		TestEqual(Label + TEXT(" 고정 피치"), Scene.Camera->GetActorRotation().Pitch, -double(Scene.Camera->FixedPitch), 0.01);
		// 구도 우선: 적 그림만 FillScreen 안에 들고, 가로·세로 가운데가 FillScreen 가운데이며, 한 방향은 양 끝까지 채운다. 아군은 검사하지 않는다.
		FVector2D EnemyMin(TNumericLimits<double>::Max()), EnemyMax(TNumericLimits<double>::Lowest());
		for (int32 Index = 0; Index < Scene.EnemyIds.Num(); ++Index)
		{
			FVector2D Min, Max;
			double Depth;
			Scene.BoxScreenRange(Scene.Bounds(Scene.EnemyIds[Index]), 0.0, 1.0, Min, Max, Depth);
			TestTrue(FString::Printf(TEXT("%s 적%d 그림이 화면 범위 안(x %.3f~%.3f, y %.3f~%.3f)"), *Label, Index, Min.X, Max.X, Min.Y, Max.Y),
				Depth > 0.0 && Min.X >= Fill.Min.X - Tolerance && Max.X <= Fill.Max.X + Tolerance
				&& Min.Y >= Fill.Min.Y - Tolerance && Max.Y <= Fill.Max.Y + Tolerance);
			EnemyMin = FVector2D(FMath::Min(EnemyMin.X, Min.X), FMath::Min(EnemyMin.Y, Min.Y));
			EnemyMax = FVector2D(FMath::Max(EnemyMax.X, Max.X), FMath::Max(EnemyMax.Y, Max.Y));
		}
		const bool bFillX = EnemyMin.X <= Fill.Min.X + 0.01 && EnemyMax.X >= Fill.Max.X - 0.01;
		const bool bFillY = EnemyMin.Y <= Fill.Min.Y + 0.01 && EnemyMax.Y >= Fill.Max.Y - 0.01;
		TestTrue(FString::Printf(TEXT("%s 적이 가로 또는 세로 양 끝까지 채움(x %.3f~%.3f, y %.3f~%.3f)"), *Label,
			EnemyMin.X, EnemyMax.X, EnemyMin.Y, EnemyMax.Y), bFillX || bFillY);
		TestTrue(Label + TEXT(" 적 가로 가운데 = 범위 가운데"), FMath::Abs((EnemyMin.X + EnemyMax.X) - (Fill.Min.X + Fill.Max.X)) <= 0.01);
		TestTrue(Label + TEXT(" 적 세로 가운데 = 범위 가운데"), FMath::Abs((EnemyMin.Y + EnemyMax.Y) - (Fill.Min.Y + Fill.Max.Y)) <= 0.01);

		// 차례가 바뀌어도 카메라는 그대로다. 머리 위 표식만 현재 아군으로 옮긴다.
		const FVector Location = Scene.Camera->GetActorLocation();
		const FRotator Rotation = Scene.Camera->GetActorRotation();
		for (const FGuid& AllyId : Scene.AllyIds)
		{
			TestTrue(Label + TEXT(" 차례 시작"), Scene.Presentation->BeginTurnView(AllyId));
			Scene.Camera->Tick(1.0f);
			TestTrue(Label + TEXT(" 차례 전환 후 카메라 위치 불변"), Scene.Camera->GetActorLocation().Equals(Location, 0.01));
			TestTrue(Label + TEXT(" 차례 전환 후 카메라 회전 불변"), Scene.Camera->GetActorRotation().Equals(Rotation, 0.001f));
			TestTrue(Label + TEXT(" 재생 대기 없으면 HUD 준비"), Scene.HUD->bTurnReady);
			for (const FGuid& Other : Scene.AllyIds)
			{
				TestEqual(Label + TEXT(" 머리 위 표식은 현재 아군에만"), Scene.Presentation->GetUnitView(Other)->IsTurnMarkerVisible(), Other == AllyId);
			}
		}
		Scene.Destroy();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleFocusScreenPointTest, "ProjectTAL.P85.FocusScreenPoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleFocusScreenPointTest::RunTest(const FString& Parameters)
{
	const double BottomY = 2.0 * UBattleHUDWidget::GetBottomBarHeightFraction() - 1.0;
	struct FFocusCase
	{
		int32 Layout;
		int32 Ally;
		int32 Enemy;
		bool bInCircle;
	};
	// 2:1 적, 2:2 오른쪽 적(x 15), 4:3 가운데 적은 원 안. 4:3 양끝 적은 반대편 끝 아군 보호 한도만 본다.
	const TArray<FFocusCase> Cases = {{0, 0, 0, true}, {0, 1, 0, true}, {1, 0, 1, true}, {1, 1, 0, true}, {1, 0, 0, false}, {1, 1, 1, false}, {2, 2, 1, true}, {2, 3, 0, false}, {2, 0, 2, false}};
	const TArray<FFixedViewLayout> Layouts = FixedViewLayouts();
	for (const FFocusCase& Case : Cases)
	{
		const FFixedViewLayout& Layout = Layouts[Case.Layout];
		FFixedViewScene Scene;
		if (!Scene.Build(*this, Layout.AllyX, Layout.EnemyX))
		{
			Scene.Destroy();
			return false;
		}
		const FString Label = FString::Printf(TEXT("%s 아군%d→적%d"), Layout.Label, Case.Ally, Case.Enemy);
		const FGuid AllyId = Scene.AllyIds[Case.Ally];
		const FGuid EnemyId = Scene.EnemyIds[Case.Enemy];
		TestTrue(Label + TEXT(" 차례 시작"), Scene.Presentation->BeginTurnView(AllyId));
		const FVector Location = Scene.Camera->GetActorLocation();
		const FRotator Rotation = Scene.Camera->GetActorRotation();
		TestTrue(Label + TEXT(" FocusEnemy 성공"), Scene.Presentation->FocusEnemy(EnemyId));
		TestTrue(Label + TEXT(" 포커스 대상 기록"), Scene.Presentation->FocusedUnitId == EnemyId);
		Scene.Camera->Tick(0.1f);
		TestTrue(Label + TEXT(" 0.1초에는 회전 중"), Scene.Camera->IsMoving());
		Scene.Camera->Tick(0.11f);
		TestFalse(Label + TEXT(" 0.2초 뒤 도착"), Scene.Camera->IsMoving());
		TestTrue(Label + TEXT(" 카메라 위치 불변"), Scene.Camera->GetActorLocation().Equals(Location, 0.01));
		const FVector Center = Scene.Camera->ProjectToScreen(Scene.Bounds(EnemyId).GetCenter());
		if (Case.bInCircle)
		{
			TestTrue(FString::Printf(TEXT("%s 대상 중심이 빨간 원 안(x %.2f, y %.2f)"), *Label, Center.X, Center.Y),
				Center.Z > 0.0 && Center.X >= -0.06 && Center.X <= 0.40 && Center.Y >= 0.01 && Center.Y <= 0.91);
		}
		else AddInfo(FString::Printf(TEXT("%s 대상 중심(x %.2f, y %.2f)"), *Label, Center.X, Center.Y));
		// 보호 대상: 현재 아군 그림 위쪽 절반과 머리 위 표식.
		FVector2D Min, Max, MarkerMin, MarkerMax;
		double Depth, MarkerDepth;
		Scene.BoxScreenRange(Scene.Bounds(AllyId), 0.5, 1.0, Min, Max, Depth);
		Scene.BoxScreenRange(Scene.Presentation->GetUnitView(AllyId)->GetTurnMarkerBounds(), 0.0, 1.0, MarkerMin, MarkerMax, MarkerDepth);
		TestTrue(FString::Printf(TEXT("%s 현재 아군 위쪽 절반·표식이 보호 한도 안(x %.2f~%.2f, y %.2f~%.2f / 표식 x %.2f~%.2f)"), *Label,
			Min.X, Max.X, Min.Y, Max.Y, MarkerMin.X, MarkerMax.X), Depth > 0.0 && MarkerDepth > 0.0 && Min.X >= -0.951 && Max.X <= 0.951
			&& MarkerMin.X >= -0.951 && MarkerMax.X <= 0.951 && Min.Y >= BottomY - 0.001 && MarkerMin.Y >= BottomY - 0.001);
		// 해제하면 고정 화면 회전으로 돌아온다.
		Scene.Presentation->ReleaseFocus();
		TestFalse(Label + TEXT(" 해제 후 포커스 없음"), Scene.Presentation->FocusedUnitId.IsValid());
		Scene.Camera->Tick(0.26f);
		TestTrue(Label + TEXT(" 해제 후 원래 회전"), !Scene.Camera->IsMoving() && Scene.Camera->GetActorRotation().Equals(Rotation, 0.001f)
			&& Scene.Camera->GetActorLocation().Equals(Location, 0.01));
		Scene.Destroy();
	}

	// 아군 ID·없는 GUID·죽은 적은 거절하고 카메라를 건드리지 않는다.
	FFixedViewScene Scene;
	if (!Scene.Build(*this, Layouts[1].AllyX, Layouts[1].EnemyX))
	{
		Scene.Destroy();
		return false;
	}
	Scene.Presentation->BeginTurnView(Scene.AllyIds[0]);
	Scene.Camera->Tick(1.0f);
	TestTrue(TEXT("적1 사망"), Scene.Runtime->ChangeTotalHP(Scene.EnemyIds[1], -100000) && Scene.Runtime->FindUnitRuntime(Scene.EnemyIds[1])->IsDead());
	const FRotator Rest = Scene.Camera->GetActorRotation();
	TestFalse(TEXT("아군 ID 거절"), Scene.Presentation->FocusEnemy(Scene.AllyIds[0]));
	TestFalse(TEXT("없는 GUID 거절"), Scene.Presentation->FocusEnemy(FGuid::NewGuid()));
	TestFalse(TEXT("죽은 적 거절"), Scene.Presentation->FocusEnemy(Scene.EnemyIds[1]));
	TestTrue(TEXT("거절 시 카메라 그대로"), !Scene.Camera->IsMoving() && Scene.Camera->GetActorRotation().Equals(Rest));
	Scene.Destroy();
	return true;
}
#endif
