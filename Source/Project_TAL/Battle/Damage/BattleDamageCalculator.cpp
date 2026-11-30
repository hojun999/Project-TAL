#include "BattleDamageCalculator.h"

namespace
{
	bool IsNonNegativeFinite(const double Value)
	{
		return FMath::IsFinite(Value) && Value >= 0.0;
	}
}

bool FBattleDamageCalculator::CalculateDirectDamage(const FDirectDamageInput& Input,
	FDirectDamageResult& OutResult)
{
	OutResult = FDirectDamageResult();
	if (!IsNonNegativeFinite(Input.SkillDamage)
		|| !IsNonNegativeFinite(Input.AttackerModifier)
		|| !IsNonNegativeFinite(Input.EquipmentModifier)
		|| !IsNonNegativeFinite(Input.WeaponOperationModifier)
		|| !IsNonNegativeFinite(Input.BodyStateModifier)
		|| !FMath::IsFinite(Input.EffectiveDefense)
		|| !IsNonNegativeFinite(Input.AttackTypeMultiplier)
		|| !FMath::IsFinite(Input.GuardReduction)
		|| Input.GuardReduction < 0.0 || Input.GuardReduction > 1.0)
	{
		return false;
	}

	OutResult.TargetUnitInstanceId = Input.TargetUnitInstanceId;
	OutResult.TargetPartId = Input.TargetPartId;
	OutResult.AttackType = Input.AttackType;
	OutResult.SkillDamage = Input.SkillDamage;
	OutResult.AfterAttackerModifier = OutResult.SkillDamage * Input.AttackerModifier;
	OutResult.AfterEquipmentModifier = OutResult.AfterAttackerModifier * Input.EquipmentModifier;
	OutResult.AfterWeaponOperationModifier = OutResult.AfterEquipmentModifier * Input.WeaponOperationModifier;
	OutResult.AfterBodyStateModifier = OutResult.AfterWeaponOperationModifier * Input.BodyStateModifier;
	OutResult.AfterDefense = OutResult.AfterBodyStateModifier * 100.0 / (100.0 + FMath::Max(0.0, Input.EffectiveDefense));
	OutResult.AfterAttackTypeMultiplier = OutResult.AfterDefense * Input.AttackTypeMultiplier;
	OutResult.AfterGuardReduction = OutResult.AfterAttackTypeMultiplier * (1.0 - Input.GuardReduction);
	const double TruncatedDamage = FMath::FloorToDouble(OutResult.AfterGuardReduction);
	if (!IsNonNegativeFinite(TruncatedDamage)
		|| TruncatedDamage > static_cast<double>(MAX_int32))
	{
		OutResult = FDirectDamageResult();
		return false;
	}

	OutResult.FinalDamage = FMath::Max(1, static_cast<int32>(TruncatedDamage));
	return true;
}

bool FBattleDamageCalculator::CalculateSecondaryDamage(const FSecondaryDamageInput& Input,
	TArray<FSecondaryDamageAllocation>& OutAllocations)
{
	OutAllocations.Reset();
	if (Input.FinalDirectDamage < 0 || !FMath::IsFinite(Input.ConnectionCoefficient)
		|| Input.ConnectionCoefficient < 0.0 || Input.ConnectionCoefficient > 1.0
		|| (Input.DamageType != ESecondaryDamageType::Connected
			&& Input.DamageType != ESecondaryDamageType::DisabledDispersion
			&& Input.DamageType != ESecondaryDamageType::DamagedDispersion))
	{
		return false;
	}
	if (Input.ReceiverPartIds.IsEmpty())
	{
		return true;
	}

	const int32 Pool = static_cast<int32>(FMath::FloorToDouble(
		static_cast<double>(Input.FinalDirectDamage) * Input.ConnectionCoefficient));
	const int32 DamagePerPart = Pool / Input.ReceiverPartIds.Num();
	const int32 Remainder = Pool % Input.ReceiverPartIds.Num();
	OutAllocations.Reserve(Input.ReceiverPartIds.Num());
	for (int32 Index = 0; Index < Input.ReceiverPartIds.Num(); ++Index)
	{
		FSecondaryDamageAllocation& Allocation = OutAllocations.AddDefaulted_GetRef();
		Allocation.StartingPartId = Input.StartingPartId;
		Allocation.ReceiverPartId = Input.ReceiverPartIds[Index];
		Allocation.DamageType = Input.DamageType;
		Allocation.AllocatedDamage = DamagePerPart + (Index < Remainder ? 1 : 0);
	}
	return true;
}
