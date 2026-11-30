#include "UnitDefinition.h"

#include "Battle/Skills/SkillDefinition.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace
{
	bool IsNonNegativeFinite(const float Value)
	{
		return FMath::IsFinite(Value) && Value >= 0.0f;
	}
}

const FPartDefinition* UUnitDefinition::FindPartDefinition(const FName PartId) const
{
	return PartId.IsNone() ? nullptr : Parts.FindByPredicate([PartId](const FPartDefinition& Part)
	{
		return Part.PartId == PartId;
	});
}

bool UUnitDefinition::GetPartDefinition(const FName PartId, FPartDefinition& OutDefinition) const
{
	OutDefinition = FPartDefinition();
	const FPartDefinition* Part = FindPartDefinition(PartId);
	if (!Part)
	{
		return false;
	}
	OutDefinition = *Part;
	return true;
}

bool UUnitDefinition::GetPartBaseDefense(const FName PartId, float& OutDefense) const
{
	OutDefense = 0.0f;
	const FPartDefinition* Part = FindPartDefinition(PartId);
	if (!Part)
	{
		return false;
	}
	const float Value = Part->bOverrideDefense ? Part->DefenseOverride : Defense;
	if (!IsNonNegativeFinite(Value))
	{
		return false;
	}
	OutDefense = Value;
	return true;
}

bool UUnitDefinition::GetPartDamageMultiplier(const FName PartId, const EAttackType AttackType,
	float& OutMultiplier) const
{
	OutMultiplier = 0.0f;
	if (AttackType != EAttackType::Blunt && AttackType != EAttackType::Slash)
	{
		return false;
	}
	const FPartDefinition* Part = FindPartDefinition(PartId);
	const FPartTypeDefinition* Type = Part ? Part->AttackTypes.Find(AttackType) : nullptr;
	const float* UnitMultiplier = AttackTypeMultipliers.Find(AttackType);
	if (!Type || !UnitMultiplier)
	{
		return false;
	}
	const float Value = Type->bOverrideDamageMultiplier ? Type->DamageMultiplier : *UnitMultiplier;
	if (!IsNonNegativeFinite(Value))
	{
		return false;
	}
	OutMultiplier = Value;
	return true;
}

bool UUnitDefinition::GetInitialTargetPartId(FName& OutPartId) const
{
	OutPartId = NAME_None;
	if (!FindPartDefinition(InitialTargetPartId))
	{
		return false;
	}
	OutPartId = InitialTargetPartId;
	return true;
}

TArray<FString> UUnitDefinition::GetPartIdOptions() const
{
	TArray<FString> Options;
	for (const FPartDefinition& Part : Parts)
	{
		if (!Part.PartId.IsNone())
		{
			Options.AddUnique(Part.PartId.ToString());
		}
	}
	return Options;
}

bool UUnitDefinition::MovePartInSelectionLayers(TArray<FPartSelectionLayer>& Layers, const FName PartId, const int32 Layer, const int32 Index)
{
	if (PartId.IsNone() || Layer < 0 || Layer > Layers.Num()) return false;
	TArray<FPartSelectionLayer> Result = Layers;
	for (FPartSelectionLayer& Row : Result) Row.PartIds.Remove(PartId);
	if (Layer == Result.Num()) Result.AddDefaulted();
	TArray<FName>& Target = Result[Layer].PartIds;
	Target.Insert(PartId, FMath::Clamp(Index, 0, Target.Num()));
	Result.RemoveAll([](const FPartSelectionLayer& Row) { return Row.PartIds.IsEmpty(); });
	bool bChanged = Result.Num() != Layers.Num();
	for (int32 Row = 0; !bChanged && Row < Result.Num(); ++Row) bChanged = Result[Row].PartIds != Layers[Row].PartIds;
	if (bChanged) Layers = MoveTemp(Result);
	return bChanged;
}

bool UUnitDefinition::ValidateDefinition(FString& OutError) const
{
	OutError.Reset();
	const auto Fail = [this, &OutError](const FString& Message)
	{
		OutError = FString::Printf(TEXT("%s: %s"), *GetPathName(), *Message);
		return false;
	};

	for (const TArray<FName>* ClassIds : {&AllowedWeaponClassIds, &AllowedArmorClassIds})
	{
		TSet<FName> Seen;
		for (const FName ClassId : *ClassIds)
		{
			if (ClassId.IsNone() || Seen.Contains(ClassId))
			{
				return Fail(TEXT("허용 장비 클래스 목록에는 None 또는 중복을 넣을 수 없습니다."));
			}
			Seen.Add(ClassId);
		}
	}
	TSet<FName> MappedPartIds;
	for (const TPair<EEquipmentSlot, FName>& Mapping : EquipmentSlotPartIds)
	{
		if (Mapping.Key < EEquipmentSlot::Head || Mapping.Key > EEquipmentSlot::RightLeg
			|| Mapping.Value.IsNone() || !FindPartDefinition(Mapping.Value) || MappedPartIds.Contains(Mapping.Value))
		{
			return Fail(TEXT("EquipmentSlotPartIds must uniquely map armor slots to existing parts."));
		}
		MappedPartIds.Add(Mapping.Value);
	}

	if (MaxTotalHP < 1 || MaxActionPoints < 0)
	{
		return Fail(TEXT("MaxTotalHP must be positive and MaxActionPoints must be non-negative."));
	}
	if (InitialActionPoints < 0 || InitialActionPoints > MaxActionPoints
		|| (!bUsesActionPoints && (InitialActionPoints != 0 || MaxActionPoints != 0)))
	{
		return Fail(TEXT("InitialActionPoints must be within [0, MaxActionPoints]; unused AP values must be zero."));
	}
	if (!IsNonNegativeFinite(Guard.BaseDamageReduction) || Guard.BaseDamageReduction > 1.0f
		|| (Guard.PartId.IsNone() ? Guard.BaseDamageReduction != 0.0f : !FindPartDefinition(Guard.PartId)))
	{
		return Fail(TEXT("Guard requires an existing PartId and finite reduction within [0, 1], or None with zero reduction."));
	}
	if (!IsNonNegativeFinite(Speed) || !IsNonNegativeFinite(Accuracy)
		|| !IsNonNegativeFinite(EvasionRate) || !IsNonNegativeFinite(Defense))
	{
		return Fail(TEXT("Speed, Accuracy, EvasionRate, and Defense must be finite and non-negative."));
	}
	for (int32 Index = 0; Index < AIActionOptions.Num(); ++Index)
	{
		const FAIActionDefinition& Action = AIActionOptions[Index];
		FString SkillError;
		if ((Action.Source != EAIActionSource::OwnSkill && Action.Source != EAIActionSource::Mimic)
			|| !Action.Skill || !Action.Skill->ValidateDefinition(SkillError))
		{
			return Fail(FString::Printf(TEXT("AIActionOptions[%d] requires a valid Source and Skill."), Index));
		}
		for (const FName UsagePartId : Action.Skill->UsageParts.PartIds)
		{
			if (!FindPartDefinition(UsagePartId))
			{
				return Fail(FString::Printf(TEXT("AIActionOptions[%d] Skill usage PartId=%s is missing."),
					Index, *UsagePartId.ToString()));
			}
		}
		for (const TPair<int32, int32>& Override : Action.RemainingUsagePartCountWeights)
		{
			if (Override.Key < 1 || Override.Key > Action.Skill->UsageParts.PartIds.Num())
			{
				return Fail(FString::Printf(TEXT("AIActionOptions[%d] remaining-part Weight keys must be within the Skill usage-part count."), Index));
			}
		}
	}
	if (AttackTypeMultipliers.Num() != 2 || !AttackTypeMultipliers.Contains(EAttackType::Blunt)
		|| !AttackTypeMultipliers.Contains(EAttackType::Slash))
	{
		return Fail(TEXT("AttackTypeMultipliers requires exactly Blunt and Slash."));
	}
	for (const auto& Entry : AttackTypeMultipliers)
	{
		if (!IsNonNegativeFinite(Entry.Value))
		{
			return Fail(FString::Printf(TEXT("AttackTypeMultipliers Type=%d must be finite and non-negative."),
				static_cast<int32>(Entry.Key)));
		}
	}

	TSet<FName> PartIds;
	for (const FPartDefinition& Part : Parts)
	{
		if (Part.PartId.IsNone() || PartIds.Contains(Part.PartId))
		{
			return Fail(FString::Printf(TEXT("PartId=%s is None or duplicated."), *Part.PartId.ToString()));
		}
		PartIds.Add(Part.PartId);
	}
	if (Parts.IsEmpty() ? !InitialTargetPartId.IsNone() : !PartIds.Contains(InitialTargetPartId))
	{
		return Fail(FString::Printf(TEXT("InitialTargetPartId=%s must reference an existing Part (None only when Parts is empty)."),
			*InitialTargetPartId.ToString()));
	}
	if (!PartSelectionLayers.IsEmpty())
	{
		TSet<FName> LayeredIds;
		for (int32 Row = 0; Row < PartSelectionLayers.Num(); ++Row)
		{
			const TArray<FName>& RowIds = PartSelectionLayers[Row].PartIds;
			if (RowIds.IsEmpty())
			{
				return Fail(FString::Printf(TEXT("PartSelectionLayers[%d] is empty."), Row));
			}
			for (const FName Id : RowIds)
			{
				if (!PartIds.Contains(Id) || LayeredIds.Contains(Id))
				{
					return Fail(FString::Printf(TEXT("PartSelectionLayers[%d] PartId=%s: None, missing or duplicated."),
						Row, *Id.ToString()));
				}
				LayeredIds.Add(Id);
			}
		}
		if (LayeredIds.Num() != PartIds.Num())
		{
			return Fail(TEXT("PartSelectionLayers must contain every Part exactly once."));
		}
	}

	TSet<FName> VisualIds;
	for (const FPartDefinition& Part : Parts)
	{
		const FString Label = FString::Printf(TEXT("Part=%s"), *Part.PartId.ToString());
		if (Part.MaxHP < 1 || Part.HorizontalLayer < 0)
		{
			return Fail(Label + TEXT(": MaxHP must be positive and HorizontalLayer must be non-negative."));
		}
		if (!IsNonNegativeFinite(Part.DefenseOverride))
		{
			return Fail(Label + TEXT(": DefenseOverride must be finite and non-negative."));
		}
		if (!FMath::IsFinite(Part.PartEvasionModifier))
		{
			return Fail(Label + TEXT(": PartEvasionModifier must be finite."));
		}
		if (!IsNonNegativeFinite(Part.ConnectionCoefficient) || Part.ConnectionCoefficient > 1.0f)
		{
			return Fail(Label + TEXT(": ConnectionCoefficient must be within [0, 1]."));
		}
		if (Part.AttackTypes.Num() != 2 || !Part.AttackTypes.Contains(EAttackType::Blunt)
			|| !Part.AttackTypes.Contains(EAttackType::Slash))
		{
			return Fail(Label + TEXT(": AttackTypes requires exactly Blunt and Slash."));
		}
		for (const auto& Entry : Part.AttackTypes)
		{
			if (!IsNonNegativeFinite(Entry.Value.DamageMultiplier) || Entry.Value.DestructionResistance < 0)
			{
				return Fail(FString::Printf(TEXT("%s Type=%d: DamageMultiplier must be finite/non-negative and DestructionResistance non-negative."),
					*Label, static_cast<int32>(Entry.Key)));
			}
		}
		if (!Part.ParentPartId.IsNone()
			&& (Part.ParentPartId == Part.PartId || !PartIds.Contains(Part.ParentPartId)))
		{
			return Fail(Label + TEXT(": ParentPartId is missing or references itself."));
		}
		const auto ValidateReferences = [&](const TArray<FName>& References, const TCHAR* Field, const bool bReciprocal)
		{
			TSet<FName> Seen;
			for (const FName Id : References)
			{
				const FPartDefinition* Other = FindPartDefinition(Id);
				if (!Other || Id == Part.PartId || Seen.Contains(Id))
				{
					return Fail(FString::Printf(TEXT("%s %s=%s: missing, self or duplicate reference."),
						*Label, Field, *Id.ToString()));
				}
				if (bReciprocal && !Other->ConnectedPartIds.Contains(Part.PartId))
				{
					return Fail(FString::Printf(TEXT("%s %s=%s: reciprocal ConnectedPartIds entry is missing."),
						*Label, Field, *Id.ToString()));
				}
				Seen.Add(Id);
			}
			return true;
		};
		if (!ValidateReferences(Part.ConnectedPartIds, TEXT("ConnectedPartIds"), true)
			|| !ValidateReferences(Part.SeveredDependentPartIds, TEXT("SeveredDependentPartIds"), false))
		{
			return false;
		}
		for (const FName Id : Part.VisualPartIds)
		{
			if (Id.IsNone() || VisualIds.Contains(Id))
			{
				return Fail(FString::Printf(TEXT("%s VisualPartIds=%s: None or duplicate visual mapping."),
					*Label, *Id.ToString()));
			}
			VisualIds.Add(Id);
		}
	}

	// ponytail: 작은 부위 배열을 선형 검색한다. 대규모 부위 그래프가 필요해지면 ID 인덱스와 단일 DFS로 변경한다.
	for (const FPartDefinition& Part : Parts)
	{
		TSet<FName> Parents;
		for (const FPartDefinition* Parent = &Part; Parent; Parent = FindPartDefinition(Parent->ParentPartId))
		{
			if (Parents.Contains(Parent->PartId))
			{
				return Fail(FString::Printf(TEXT("Part=%s: ParentPartId cycle."), *Part.PartId.ToString()));
			}
			Parents.Add(Parent->PartId);
		}
		TArray<FName> Pending = Part.SeveredDependentPartIds;
		TSet<FName> Visited;
		while (!Pending.IsEmpty())
		{
			const FName Id = Pending.Pop(EAllowShrinking::No);
			if (Id == Part.PartId)
			{
				return Fail(FString::Printf(TEXT("Part=%s: SeveredDependentPartIds cycle."), *Part.PartId.ToString()));
			}
			if (!Visited.Contains(Id))
			{
				Visited.Add(Id);
				Pending.Append(FindPartDefinition(Id)->SeveredDependentPartIds);
			}
		}
	}

	for (int32 Index = 0; Index < DeathConditions.Num(); ++Index)
	{
		const FDeathConditionDefinition& Condition = DeathConditions[Index];
		if (Condition.Type == EDeathConditionType::TotalHPDepleted)
		{
			continue;
		}
		if ((Condition.Type != EDeathConditionType::AnyPartDepleted
			&& Condition.Type != EDeathConditionType::AllPartsDepleted) || Condition.PartIds.IsEmpty())
		{
			return Fail(FString::Printf(TEXT("DeathConditions[%d]: invalid Type or empty PartIds."), Index));
		}
		for (const FName Id : Condition.PartIds)
		{
			const FPartDefinition* Part = FindPartDefinition(Id);
			if (!Part || !Part->bCorePart)
			{
				return Fail(FString::Printf(TEXT("DeathConditions[%d] Part=%s: must reference a core part."),
					Index, *Id.ToString()));
			}
		}
	}
	return true;
}

#if WITH_EDITOR
EDataValidationResult UUnitDefinition::IsDataValid(FDataValidationContext& Context) const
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
