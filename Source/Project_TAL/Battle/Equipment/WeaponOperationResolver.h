#pragma once

#include "CoreMinimal.h"

struct FWeaponOperationProfile;
struct FBattleUnitRuntime;

enum class EWeaponOperationState : uint8
{
	Normal,
	Minimum,
	Alternative,
	Unavailable
};

struct PROJECT_TAL_API FWeaponOperationResult
{
	EWeaponOperationState State = EWeaponOperationState::Unavailable;
	TArray<FName> PartIds;
	double DamageMultiplier = 1.0;
	float AccuracyModifier = 0.0f;
};

class PROJECT_TAL_API FWeaponOperationResolver
{
public:
	// false는 잘못된 입력, true + Unavailable은 정상적인 운용 불가다.
	static bool Resolve(const FWeaponOperationProfile& Profile, const FBattleUnitRuntime& Unit,
		FWeaponOperationResult& OutResult, FString& OutError);
};
