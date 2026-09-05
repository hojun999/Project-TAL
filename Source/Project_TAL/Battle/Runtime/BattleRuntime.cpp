#include "BattleRuntime.h"

#include "UnitDefinition.h"
#include "Project_TAL.h"

namespace
{
	bool IsValidAttackType(const EAttackType AttackType)
	{
		return AttackType == EAttackType::Blunt || AttackType == EAttackType::Slash;
	}

	bool IsValidPartState(const EPartState State)
	{
		return State == EPartState::Normal
			|| State == EPartState::Disabled
			|| State == EPartState::Damaged
			|| State == EPartState::Severed;
	}

	bool ValidateStageState(const UUnitDefinition& Definition, const FStageUnitState& StageState)
	{
		if (!StageState.UnitInstanceId.IsValid()
			|| StageState.CurrentTotalHP < 0
			|| StageState.CurrentTotalHP > Definition.MaxTotalHP)
		{
			return false;
		}

		if (Definition.bUsesActionPoints
			&& (StageState.CurrentActionPoints < 0 || StageState.CurrentActionPoints > Definition.MaxActionPoints))
		{
			return false;
		}

		if (StageState.Parts.Num() != Definition.Parts.Num())
		{
			return false;
		}

		TSet<FName> StagePartIds;
		for (const FStagePartState& StagePart : StageState.Parts)
		{
			const FPartDefinition* DefinitionPart = Definition.FindPartDefinition(StagePart.PartId);
			if (!DefinitionPart
				|| StagePartIds.Contains(StagePart.PartId)
				|| StagePart.CurrentHP < 0
				|| StagePart.CurrentHP > DefinitionPart->MaxHP
				|| !IsValidPartState(StagePart.State)
				|| StagePart.TypeAccumulations.Num() != DefinitionPart->AttackTypes.Num())
			{
				return false;
			}

			for (const TPair<EAttackType, FPartTypeDefinition>& TypeDefinition : DefinitionPart->AttackTypes)
			{
				const int32* Accumulation = StagePart.TypeAccumulations.Find(TypeDefinition.Key);
				if (!Accumulation || *Accumulation < 0 || (*Accumulation > 0 && !TypeDefinition.Value.bCanDestroy))
				{
					return false;
				}
			}
			StagePartIds.Add(StagePart.PartId);
		}

		return true;
	}
}

bool UBattleRuntime::StartBattle(const TArray<FBattleParticipantInput>& AllyParticipants,
	const TArray<FBattleParticipantInput>& EnemyParticipants)
{
	if (Phase != EBattlePhase::NotStarted || AllyParticipants.IsEmpty() || EnemyParticipants.IsEmpty())
	{
		return false;
	}

	Reset();
	for (const FBattleParticipantInput& Participant : AllyParticipants)
	{
		if (!CreateAllyRuntime(Participant.Definition, Participant.StageState, Participant.EquipmentSnapshot).IsValid())
		{
			Reset();
			return false;
		}
	}

	for (const FBattleParticipantInput& Participant : EnemyParticipants)
	{
		if (!CreateEnemyRuntime(Participant.Definition, Participant.StageState, Participant.EquipmentSnapshot).IsValid())
		{
			Reset();
			return false;
		}
	}

	Phase = EBattlePhase::InProgress;
	EvaluateBattleResult();
	return true;
}

bool UBattleRuntime::CanAcceptAction() const
{
	return Phase == EBattlePhase::InProgress;
}

bool UBattleRuntime::CanUnitAct(const FGuid& UnitInstanceId) const
{
	const FBattleUnitRuntime* Unit = FindUnitRuntime(UnitInstanceId);
	return CanAcceptAction() && Unit && !Unit->IsDead();
}

EBattleResult UBattleRuntime::EvaluateBattleResult()
{
	if (Phase != EBattlePhase::InProgress)
	{
		return Result;
	}

	const bool bAnyAllyAlive = Allies.ContainsByPredicate([](const FBattleUnitRuntime& Unit)
	{
		return !Unit.IsDead();
	});
	const bool bAnyEnemyAlive = Enemies.ContainsByPredicate([](const FBattleUnitRuntime& Unit)
	{
		return !Unit.IsDead();
	});

	if (!bAnyAllyAlive && !bAnyEnemyAlive)
	{
		Result = EBattleResult::Invalid;
	}
	else if (!bAnyEnemyAlive)
	{
		Result = EBattleResult::Victory;
	}
	else if (!bAnyAllyAlive)
	{
		Result = EBattleResult::Defeat;
	}
	else
	{
		return EBattleResult::None;
	}

	FBattleEndResult IgnoredResult;
	FinishBattle(IgnoredResult);
	return Result;
}

bool UBattleRuntime::FinishBattle(FBattleEndResult& OutResult)
{
	if (Phase == EBattlePhase::Finished)
	{
		OutResult = CachedEndResult;
		return true;
	}

	if (Phase != EBattlePhase::InProgress || Result == EBattleResult::None)
	{
		return false;
	}

	Phase = EBattlePhase::Finished;
	CachedEndResult = FBattleEndResult();
	CachedEndResult.Result = Result;

	for (const FBattleUnitRuntime& Unit : Allies)
	{
		FStageUnitState StageState;
		if (ensure(BuildStageUnitState(Unit.UnitInstanceId, StageState)))
		{
			CachedEndResult.AllyStates.Add(MoveTemp(StageState));
		}
		else
		{
			Result = CachedEndResult.Result = EBattleResult::Invalid;
		}
	}

	for (const FBattleUnitRuntime& Unit : Enemies)
	{
		FStageUnitState StageState;
		if (ensure(BuildStageUnitState(Unit.UnitInstanceId, StageState)))
		{
			CachedEndResult.EnemyStates.Add(MoveTemp(StageState));
		}
		else
		{
			Result = CachedEndResult.Result = EBattleResult::Invalid;
		}
	}

	OutResult = CachedEndResult;
	return true;
}

void UBattleRuntime::Reset()
{
	Phase = EBattlePhase::NotStarted;
	Result = EBattleResult::None;
	CachedEndResult = FBattleEndResult();
	Allies.Reset();
	Enemies.Reset();
}

FGuid UBattleRuntime::CreateAllyRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
	const FEquipmentSnapshot& EquipmentSnapshot)
{
	return CreateUnitRuntime(Definition, StageState, EquipmentSnapshot, EBattleSide::Ally, Allies);
}

FGuid UBattleRuntime::CreateEnemyRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
	const FEquipmentSnapshot& EquipmentSnapshot)
{
	return CreateUnitRuntime(Definition, StageState, EquipmentSnapshot, EBattleSide::Enemy, Enemies);
}

FGuid UBattleRuntime::CreateUnitRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
	const FEquipmentSnapshot& EquipmentSnapshot, const EBattleSide Side, TArray<FBattleUnitRuntime>& TargetUnits)
{
	if (!Definition)
	{
		return FGuid();
	}

	FString DefinitionError;
	if (!Definition->ValidateDefinition(DefinitionError))
	{
		UE_LOG(LogProject_TAL, Error, TEXT("%s"), *DefinitionError);
		return FGuid();
	}

	const bool bRestoreStageState = StageState.UnitInstanceId.IsValid();
	if (bRestoreStageState && !ValidateStageState(*Definition, StageState))
	{
		return FGuid();
	}

	const FGuid UnitInstanceId = bRestoreStageState ? StageState.UnitInstanceId : FGuid::NewGuid();
	if (FindUnitRuntime(UnitInstanceId))
	{
		return FGuid();
	}

	FBattleUnitRuntime Runtime;
	Runtime.Definition = Definition;
	Runtime.UnitInstanceId = UnitInstanceId;
	Runtime.SlotId.Side = Side;
	Runtime.SlotId.Index = TargetUnits.Num();
	Runtime.CurrentTotalHP = bRestoreStageState ? StageState.CurrentTotalHP : Definition->MaxTotalHP;
	Runtime.MaxActionPoints = Definition->bUsesActionPoints ? Definition->MaxActionPoints : 0;
	Runtime.CurrentActionPoints = bRestoreStageState && Definition->bUsesActionPoints
		? StageState.CurrentActionPoints
		: Runtime.MaxActionPoints;
	Runtime.StageEntryActionPoints = Runtime.CurrentActionPoints;
	Runtime.RoundSpeed = Definition->Speed;
	Runtime.EquipmentSnapshot = EquipmentSnapshot;
	Runtime.Parts.Reserve(Definition->Parts.Num());

	for (const FPartDefinition& DefinitionPart : Definition->Parts)
	{
		FPartRuntime& RuntimePart = Runtime.Parts.AddDefaulted_GetRef();
		RuntimePart.PartId = DefinitionPart.PartId;

		if (bRestoreStageState)
		{
			const FStagePartState* StagePart = StageState.Parts.FindByPredicate([&DefinitionPart](const FStagePartState& Part)
			{
				return Part.PartId == DefinitionPart.PartId;
			});
			RuntimePart.CurrentHP = StagePart->CurrentHP;
			RuntimePart.State = StagePart->State;
			RuntimePart.TypeAccumulations = StagePart->TypeAccumulations;
		}
		else
		{
			RuntimePart.CurrentHP = DefinitionPart.MaxHP;
		}
	}

	TargetUnits.Add(MoveTemp(Runtime));
	return UnitInstanceId;
}

const FBattleUnitRuntime* UBattleRuntime::FindUnitRuntime(const FGuid& UnitInstanceId) const
{
	if (const FBattleUnitRuntime* Unit = Allies.FindByPredicate([&UnitInstanceId](const FBattleUnitRuntime& Candidate)
	{
		return Candidate.UnitInstanceId == UnitInstanceId;
	}))
	{
		return Unit;
	}

	return Enemies.FindByPredicate([&UnitInstanceId](const FBattleUnitRuntime& Candidate)
	{
		return Candidate.UnitInstanceId == UnitInstanceId;
	});
}

FBattleUnitRuntime* UBattleRuntime::FindMutableUnitRuntime(const FGuid& UnitInstanceId)
{
	if (FBattleUnitRuntime* Unit = Allies.FindByPredicate([&UnitInstanceId](const FBattleUnitRuntime& Candidate)
	{
		return Candidate.UnitInstanceId == UnitInstanceId;
	}))
	{
		return Unit;
	}

	return Enemies.FindByPredicate([&UnitInstanceId](const FBattleUnitRuntime& Candidate)
	{
		return Candidate.UnitInstanceId == UnitInstanceId;
	});
}

bool UBattleRuntime::GetUnitRuntime(const FGuid& UnitInstanceId, FBattleUnitRuntime& OutRuntime) const
{
	const FBattleUnitRuntime* Unit = FindUnitRuntime(UnitInstanceId);
	if (!Unit)
	{
		return false;
	}

	OutRuntime = *Unit;
	return true;
}

bool UBattleRuntime::GetPartRuntime(const FGuid& UnitInstanceId, const FName PartId, FPartRuntime& OutPart) const
{
	OutPart = FPartRuntime();
	const FBattleUnitRuntime* Unit = FindUnitRuntime(UnitInstanceId);
	const FPartRuntime* Part = Unit ? Unit->FindPart(PartId) : nullptr;
	if (!Part)
	{
		return false;
	}

	OutPart = *Part;
	return true;
}

bool UBattleRuntime::GetSlotId(const FGuid& UnitInstanceId, FBattleSlotId& OutSlotId) const
{
	OutSlotId = FBattleSlotId();
	const FBattleUnitRuntime* Unit = FindUnitRuntime(UnitInstanceId);
	if (!Unit || !Unit->SlotId.IsValid())
	{
		return false;
	}

	OutSlotId = Unit->SlotId;
	return true;
}

bool UBattleRuntime::ChangeTotalHP(const FGuid& UnitInstanceId, const int32 Delta)
{
	if (!CanAcceptAction())
	{
		return false;
	}

	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	if (!Unit || !Unit->Definition)
	{
		return false;
	}

	Unit->CurrentTotalHP = static_cast<int32>(FMath::Clamp<int64>(
		static_cast<int64>(Unit->CurrentTotalHP) + Delta, 0, Unit->Definition->MaxTotalHP));
	return true;
}

bool UBattleRuntime::ChangePartHP(const FGuid& UnitInstanceId, const FName PartId, const int32 Delta)
{
	if (!CanAcceptAction())
	{
		return false;
	}

	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	if (!Unit || !Unit->Definition)
	{
		return false;
	}

	FPartRuntime* Part = Unit->Parts.FindByPredicate([PartId](const FPartRuntime& Candidate)
	{
		return Candidate.PartId == PartId;
	});
	const FPartDefinition* DefinitionPart = Unit->Definition->FindPartDefinition(PartId);
	if (!Part || !DefinitionPart)
	{
		return false;
	}

	Part->CurrentHP = static_cast<int32>(FMath::Clamp<int64>(
		static_cast<int64>(Part->CurrentHP) + Delta, 0, DefinitionPart->MaxHP));
	return true;
}

bool UBattleRuntime::SetPartTypeAccumulation(const FGuid& UnitInstanceId, const FName PartId,
	const EAttackType AttackType, const int32 Value)
{
	if (!CanAcceptAction() || !IsValidAttackType(AttackType) || Value < 0)
	{
		return false;
	}

	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	FPartRuntime* Part = Unit ? Unit->Parts.FindByPredicate([PartId](const FPartRuntime& Candidate)
	{
		return Candidate.PartId == PartId;
	}) : nullptr;
	const FPartDefinition* DefinitionPart = Unit && Unit->Definition
		? Unit->Definition->FindPartDefinition(PartId)
		: nullptr;
	const FPartTypeDefinition* TypeDefinition = DefinitionPart
		? DefinitionPart->AttackTypes.Find(AttackType)
		: nullptr;
	int32* Accumulation = Part ? Part->TypeAccumulations.Find(AttackType) : nullptr;
	if (!Accumulation || !TypeDefinition || (Value > 0 && !TypeDefinition->bCanDestroy))
	{
		return false;
	}

	*Accumulation = Value;
	return true;
}

bool UBattleRuntime::SetPartState(const FGuid& UnitInstanceId, const FName PartId, const EPartState State)
{
	if (!CanAcceptAction() || !IsValidPartState(State))
	{
		return false;
	}

	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	FPartRuntime* Part = Unit ? Unit->Parts.FindByPredicate([PartId](const FPartRuntime& Candidate)
	{
		return Candidate.PartId == PartId;
	}) : nullptr;
	if (!Part)
	{
		return false;
	}

	Part->State = State;
	return true;
}

bool UBattleRuntime::ChangeActionPoints(const FGuid& UnitInstanceId, const int32 Delta)
{
	if (!CanAcceptAction())
	{
		return false;
	}

	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	if (!Unit || !Unit->Definition || !Unit->Definition->bUsesActionPoints)
	{
		return false;
	}

	Unit->CurrentActionPoints = static_cast<int32>(FMath::Clamp<int64>(
		static_cast<int64>(Unit->CurrentActionPoints) + Delta, 0, Unit->MaxActionPoints));
	return true;
}

bool UBattleRuntime::SetRoundSpeed(const FGuid& UnitInstanceId, const float RoundSpeed)
{
	if (!CanAcceptAction())
	{
		return false;
	}

	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	if (!Unit)
	{
		return false;
	}

	Unit->RoundSpeed = FMath::Max(0.0f, RoundSpeed);
	return true;
}

bool UBattleRuntime::SetGuarding(const FGuid& UnitInstanceId, const bool bIsGuarding)
{
	if (!CanAcceptAction())
	{
		return false;
	}

	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	if (!Unit)
	{
		return false;
	}

	Unit->bIsGuarding = bIsGuarding;
	return true;
}

bool UBattleRuntime::SetActivationComplete(const FGuid& UnitInstanceId, const bool bActivationComplete)
{
	if (!CanAcceptAction())
	{
		return false;
	}

	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	if (!Unit)
	{
		return false;
	}

	Unit->bActivationComplete = bActivationComplete;
	return true;
}

bool UBattleRuntime::IsUnitDead(const FGuid& UnitInstanceId) const
{
	const FBattleUnitRuntime* Unit = FindUnitRuntime(UnitInstanceId);
	return Unit && Unit->IsDead();
}

bool UBattleRuntime::BuildStageUnitState(const FGuid& UnitInstanceId, FStageUnitState& OutStageState) const
{
	const FBattleUnitRuntime* Unit = FindUnitRuntime(UnitInstanceId);
	if (!Unit)
	{
		return false;
	}

	FStageUnitState StageState;
	StageState.UnitInstanceId = Unit->UnitInstanceId;
	StageState.CurrentTotalHP = Unit->CurrentTotalHP;
	StageState.CurrentActionPoints = Unit->CurrentActionPoints;
	StageState.Parts.Reserve(Unit->Parts.Num());

	for (const FPartRuntime& RuntimePart : Unit->Parts)
	{
		FStagePartState& StagePart = StageState.Parts.AddDefaulted_GetRef();
		StagePart.PartId = RuntimePart.PartId;
		StagePart.CurrentHP = RuntimePart.CurrentHP;
		StagePart.State = RuntimePart.State;
		StagePart.TypeAccumulations = RuntimePart.TypeAccumulations;
	}

	OutStageState = MoveTemp(StageState);
	return true;
}
