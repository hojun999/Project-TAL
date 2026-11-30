#include "SkillDefinition.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

bool USkillDefinition::IsWeaponClassAllowed(const FName WeaponClassId) const
{
	return RequiredWeaponClassId.IsNone() || RequiredWeaponClassId == WeaponClassId;
}

bool USkillDefinition::ValidateDefinition(FString& OutError) const
{
	OutError.Reset();
	const auto Fail = [this, &OutError](const TCHAR* Message)
	{
		OutError = FString::Printf(TEXT("%s: %s"), *GetPathName(), Message);
		return false;
	};

	if (SkillId.IsNone() || DisplayName.IsEmpty())
	{
		return Fail(TEXT("SkillId and DisplayName are required."));
	}
	if (ActionType != EBattleActionType::BasicAttack && ActionType != EBattleActionType::Skill)
	{
		return Fail(TEXT("ActionType must be BasicAttack or Skill."));
	}
	if (AttackType != EAttackType::Blunt && AttackType != EAttackType::Slash)
	{
		return Fail(TEXT("AttackType must be Blunt or Slash."));
	}
	if (TargetMode < ESkillTargetMode::Single || TargetMode > ESkillTargetMode::All)
	{
		return Fail(TEXT("TargetMode is invalid."));
	}
	if (!FMath::IsFinite(BaseDamage) || BaseDamage < 0.0f
		|| !FMath::IsFinite(HitChanceModifier)
		|| !FMath::IsFinite(FractureChance) || FractureChance < 0.0f || FractureChance > 1.0f
		|| !FMath::IsFinite(BleedingChance) || BleedingChance < 0.0f || BleedingChance > 1.0f)
	{
		return Fail(TEXT("Damage, hit modifier, and status chances must be finite; damage must be non-negative and chances within [0, 1]."));
	}
	if (ActionPointCost < 0
		|| (ActionType == EBattleActionType::BasicAttack && (ActionPointCost != 0 || bEndsActivation)))
	{
		return Fail(TEXT("ActionPointCost must be non-negative; BasicAttack requires zero cost and must not end activation."));
	}
	if (UsageParts.PartIds.IsEmpty()
		|| UsageParts.MinimumRemainingCount < 1
		|| UsageParts.MinimumRemainingCount > UsageParts.PartIds.Num())
	{
		return Fail(TEXT("UsageParts requires IDs and MinimumRemainingCount within [1, PartIds.Num]."));
	}

	if (bOverrideBodyStatePenalties
		&& (!FMath::IsFinite(DisabledPenalty.DamageMultiplier) || !FMath::IsFinite(DisabledPenalty.AccuracyModifier)
			|| !FMath::IsFinite(DamagedPenalty.DamageMultiplier) || !FMath::IsFinite(DamagedPenalty.AccuracyModifier)
			|| DisabledPenalty.DamageMultiplier <= 0.0f || DisabledPenalty.DamageMultiplier >= 1.0f
			|| DisabledPenalty.AccuracyModifier >= 0.0f
			|| DamagedPenalty.DamageMultiplier <= 0.0f || DamagedPenalty.DamageMultiplier >= DisabledPenalty.DamageMultiplier
			|| DamagedPenalty.AccuracyModifier >= DisabledPenalty.AccuracyModifier))
	{
		return Fail(TEXT("Body state penalties must be finite: Disabled requires 0 < damage < 1 and accuracy < 0; Damaged requires positive damage and both values below Disabled."));
	}

	TSet<FName> PartIds;
	for (const FName PartId : UsageParts.PartIds)
	{
		if (PartId.IsNone() || PartIds.Contains(PartId))
		{
			return Fail(TEXT("UsageParts PartIds cannot contain None or duplicates."));
		}
		PartIds.Add(PartId);
	}
	return true;
}

#if WITH_EDITOR
EDataValidationResult USkillDefinition::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult SuperResult = Super::IsDataValid(Context);
	FString Error;
	if (!ValidateDefinition(Error))
	{
		Context.AddError(FText::FromString(Error));
		return EDataValidationResult::Invalid;
	}
	return SuperResult == EDataValidationResult::Invalid ? SuperResult : EDataValidationResult::Valid;
}
#endif
