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
	const TArray<FBattleParticipantInput>& EnemyParticipants, const int32 RandomSeed)
{
	if (Phase != EBattlePhase::NotStarted || AllyParticipants.IsEmpty() || EnemyParticipants.IsEmpty())
	{
		return false;
	}

	Reset();
	RandomStream.Initialize(RandomSeed);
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
	return Phase == EBattlePhase::Finished || StartNextRound();
}

bool UBattleRuntime::StartNextRound()
{
	if (Phase != EBattlePhase::InProgress || RoundState.bActivationInProgress
		|| (RoundState.RoundNumber > 0 && RoundState.CurrentEntryIndex < RoundState.OrderedEntries.Num()))
	{
		return false;
	}

	TArray<FRoundOrderEntry> Entries;
	Entries.Reserve(Allies.Num() + Enemies.Num());
	const auto AddAliveEntries = [this, &Entries](const TArray<FBattleUnitRuntime>& Units)
	{
		for (const FBattleUnitRuntime& Unit : Units)
		{
			if (Unit.IsDead())
			{
				continue;
			}

			FRoundOrderEntry& Entry = Entries.AddDefaulted_GetRef();
			Entry.UnitInstanceId = Unit.UnitInstanceId;
			Entry.SlotId = Unit.SlotId;
			Entry.BaseSpeed = Unit.Definition->Speed;
			Entry.RandomRoll = RandomStream.RandRange(1, 8);
			Entry.FinalSpeed = Entry.BaseSpeed + Entry.RandomRoll;
		}
	};
	AddAliveEntries(Allies);
	AddAliveEntries(Enemies);
	if (Entries.IsEmpty())
	{
		return false;
	}

	Entries.Sort([](const FRoundOrderEntry& A, const FRoundOrderEntry& B)
	{
		if (A.FinalSpeed != B.FinalSpeed)
		{
			return A.FinalSpeed > B.FinalSpeed;
		}
		if (A.BaseSpeed != B.BaseSpeed)
		{
			return A.BaseSpeed > B.BaseSpeed;
		}
		if (A.SlotId.Side != B.SlotId.Side)
		{
			return A.SlotId.Side == EBattleSide::Ally;
		}
		return A.SlotId.Index < B.SlotId.Index;
	});

	++RoundState.RoundNumber;
	RoundState.OrderedEntries = MoveTemp(Entries);
	RoundState.CurrentEntryIndex = 0;
	RoundState.bActivationInProgress = false;
	return true;
}

bool UBattleRuntime::BeginCurrentActivation(FGuid& OutUnitInstanceId, int32& OutRoundNumber)
{
	OutUnitInstanceId.Invalidate();
	OutRoundNumber = 0;
	if (Phase != EBattlePhase::InProgress || RoundState.bActivationInProgress)
	{
		return false;
	}

	if (EvaluateBattleResult() != EBattleResult::None)
	{
		return false;
	}
	if (RoundState.CurrentEntryIndex >= RoundState.OrderedEntries.Num() && !StartNextRound())
	{
		return false;
	}
	if (!RoundState.OrderedEntries.IsValidIndex(RoundState.CurrentEntryIndex))
	{
		return false;
	}

	const FRoundOrderEntry& Entry = RoundState.OrderedEntries[RoundState.CurrentEntryIndex];
	if (!ensureAlwaysMsgf(CanAcceptAction() && !IsUnitDead(Entry.UnitInstanceId),
		TEXT("Round order points to a dead or unavailable unit.")))
	{
		return false;
	}

	RoundState.bActivationInProgress = true;
	OutUnitInstanceId = Entry.UnitInstanceId;
	OutRoundNumber = RoundState.RoundNumber;
	return true;
}

bool UBattleRuntime::CompleteCurrentActivation(const FGuid& ExpectedUnitInstanceId, const int32 ExpectedRoundNumber)
{
	if (Phase != EBattlePhase::InProgress || !RoundState.bActivationInProgress
		|| ExpectedRoundNumber != RoundState.RoundNumber
		|| !RoundState.OrderedEntries.IsValidIndex(RoundState.CurrentEntryIndex)
		|| RoundState.OrderedEntries[RoundState.CurrentEntryIndex].UnitInstanceId != ExpectedUnitInstanceId)
	{
		return false;
	}

	if (EvaluateBattleResult() != EBattleResult::None)
	{
		return true;
	}

	RoundState.bActivationInProgress = false;
	++RoundState.CurrentEntryIndex;
	return true;
}

bool UBattleRuntime::GetCurrentRoundView(FBattleRoundState& OutView, FGuid& OutCurrentUnitInstanceId) const
{
	OutView = FBattleRoundState();
	OutCurrentUnitInstanceId.Invalidate();
	if (RoundState.RoundNumber == 0)
	{
		return false;
	}

	OutView = RoundState;
	if (Phase == EBattlePhase::InProgress && RoundState.OrderedEntries.IsValidIndex(RoundState.CurrentEntryIndex))
	{
		OutCurrentUnitInstanceId = RoundState.OrderedEntries[RoundState.CurrentEntryIndex].UnitInstanceId;
	}
	return true;
}

bool UBattleRuntime::CanAcceptAction() const
{
	return Phase == EBattlePhase::InProgress;
}

bool UBattleRuntime::CanUnitAct(const FGuid& UnitInstanceId) const
{
	const FBattleUnitRuntime* Unit = FindUnitRuntime(UnitInstanceId);
	return CanAcceptAction() && RoundState.bActivationInProgress
		&& RoundState.OrderedEntries.IsValidIndex(RoundState.CurrentEntryIndex)
		&& RoundState.OrderedEntries[RoundState.CurrentEntryIndex].UnitInstanceId == UnitInstanceId
		&& Unit && !Unit->IsDead();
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
	RoundState.bActivationInProgress = false;
	RoundState.CurrentEntryIndex = RoundState.OrderedEntries.Num();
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
	RoundState = FBattleRoundState();
	RandomStream.Initialize(0);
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
	RemoveDeadUnitsFromRound();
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
	RemoveDeadUnitsFromRound();
	return true;
}

void UBattleRuntime::RemoveDeadUnitsFromRound()
{
	if (RoundState.RoundNumber == 0 || RoundState.OrderedEntries.IsEmpty())
	{
		return;
	}

	const int32 OldIndex = RoundState.CurrentEntryIndex;
	const FGuid ActiveUnitId = RoundState.bActivationInProgress
		&& RoundState.OrderedEntries.IsValidIndex(OldIndex)
		? RoundState.OrderedEntries[OldIndex].UnitInstanceId
		: FGuid();
	int32 RemovedBeforeCurrent = 0;
	bool bRemovedActiveUnit = false;
	for (int32 Index = RoundState.OrderedEntries.Num() - 1; Index >= 0; --Index)
	{
		const FGuid UnitId = RoundState.OrderedEntries[Index].UnitInstanceId;
		if (!IsUnitDead(UnitId))
		{
			continue;
		}

		RemovedBeforeCurrent += Index < OldIndex ? 1 : 0;
		bRemovedActiveUnit |= UnitId == ActiveUnitId;
		RoundState.OrderedEntries.RemoveAt(Index);
	}

	RoundState.CurrentEntryIndex = FMath::Clamp(OldIndex - RemovedBeforeCurrent, 0,
		RoundState.OrderedEntries.Num());
	if (bRemovedActiveUnit)
	{
		RoundState.bActivationInProgress = false;
	}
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
