#include "WeaponOperationResolver.h"

#include "Equipment/EquipmentTypes.h"
#include "Battle/Runtime/BattleRuntimeTypes.h"
#include "Battle/Runtime/UnitDefinition.h"

bool FWeaponOperationResolver::Resolve(const FWeaponOperationProfile& Profile, const FBattleUnitRuntime& Unit,
	FWeaponOperationResult& OutResult, FString& OutError)
{
	OutResult = FWeaponOperationResult();
	if (!Profile.Validate(OutError))
	{
		return false;
	}
	if (!IsValid(Unit.Definition))
	{
		OutError = TEXT("무기 운용에는 유효한 유닛 정의가 필요합니다.");
		return false;
	}
	const auto CollectParts = [&Unit, &OutError](const TArray<FName>& Ids, TArray<FName>& OutParts)
	{
		for (const FName Id : Ids)
		{
			const FPartRuntime* Part = Unit.FindPart(Id);
			if (!Unit.Definition->FindPartDefinition(Id) || !Part)
			{
				OutError = FString::Printf(TEXT("무기 운용 부위 %s가 유닛 정의 또는 실행 상태에 없습니다."), *Id.ToString());
				return false;
			}
			if (Part->State != EPartState::Severed)
			{
				OutParts.Add(Id);
			}
		}
		return true;
	};
	TArray<FName> PrimaryParts;
	TArray<FName> AlternativeParts;
	if (!CollectParts(Profile.PrimaryPartIds, PrimaryParts)
		|| (Profile.bAlternativeAllowed && !CollectParts(Profile.AlternativePartIds, AlternativeParts)))
	{
		return false;
	}
	if (PrimaryParts.Num() >= Profile.NormalRequiredPartCount)
	{
		OutResult.State = EWeaponOperationState::Normal;
		OutResult.PartIds = MoveTemp(PrimaryParts);
	}
	else if (PrimaryParts.Num() >= Profile.MinimumRequiredPartCount)
	{
		OutResult.State = EWeaponOperationState::Minimum;
		OutResult.PartIds = MoveTemp(PrimaryParts);
		OutResult.DamageMultiplier = Profile.MinimumDamageMultiplier;
		OutResult.AccuracyModifier = Profile.MinimumAccuracyModifier;
	}
	else if (Profile.bAlternativeAllowed && AlternativeParts.Num() >= Profile.MinimumRequiredPartCount)
	{
		OutResult.State = EWeaponOperationState::Alternative;
		OutResult.PartIds = MoveTemp(AlternativeParts);
		OutResult.DamageMultiplier = Profile.AlternativeDamageMultiplier;
		OutResult.AccuracyModifier = Profile.AlternativeAccuracyModifier;
	}
	return true;
}
